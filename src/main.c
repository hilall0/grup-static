#define _POSIX_C_SOURCE 200809L
#include "utils.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double simdi_ms_monoton(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

/* --- Yapay Deadlock Testi (Deney 3) İçin Yardımcı Yapı ve Fonksiyon --- */
typedef struct {
    int thread_idx;
    int ilk_kaynak;
    int ikinci_kaynak;
    OrtakBaglam *baglam;
    atomic_int *hazir;
} YapayDeadlockArg;

/* Aynı mutex için tekrar denemeler tek bir bekleme aralığıdır.
 * Durdurma sırasında açık kalan aralığı metrics_bitir hesaplar. */
static int test_kilidi_al(YapayDeadlockArg *a, int kaynak) {
    OrtakBaglam *b = a->baglam;
    SinirliTampon *tampon = &b->tamponlar[kaynak];
    const char *isim = b->config->threadler[a->thread_idx].isim;
    int bekliyor = 0;

    while (atomic_load(b->calisiyor)) {
        int rc = pthread_mutex_trylock(&tampon->kilit);
        if (rc == 0) {
            if (!atomic_load(b->calisiyor)) {
                pthread_mutex_unlock(&tampon->kilit);
                return -1;
            }
            if (bekliyor && b->metrik)
                metrics_bekleme_tamamla(b->metrik, a->thread_idx);
            deadlock_kilit_alindi(b->deadlock, a->thread_idx, kaynak);
            if (b->logger)
                logger_yaz(b->logger, LOG_KILIT_ALMA, isim, tampon->isim, "Mutex alindi");
            return 0;
        }
        if (rc != EBUSY) {
            fprintf(stderr, "%s mutex hatası: %s\n", isim, strerror(rc));
            atomic_store(b->calisiyor, 0);
            return -1;
        }
        if (!bekliyor) {
            bekliyor = 1;
            if (b->metrik)
                metrics_bekleme_baslat(b->metrik, a->thread_idx, BEKLEME_MUTEX);
            deadlock_bekleme_bildir(b->deadlock, a->thread_idx, kaynak);
            if (b->logger)
                logger_yaz(b->logger, LOG_BEKLEME, isim, tampon->isim, "Mutex bekleniyor");
        }
        ms_bekle_kontrollu(10, b->calisiyor);
    }
    return -1;
}

/* Yalnızca bu iş parçacığının gerçekten edindiği kilidi bırakır. */
static void test_kilidi_birak(YapayDeadlockArg *a, int kaynak) {
    OrtakBaglam *b = a->baglam;
    SinirliTampon *tampon = &b->tamponlar[kaynak];
    deadlock_kilit_birakildi(b->deadlock, a->thread_idx, kaynak);
    pthread_mutex_unlock(&tampon->kilit);
    if (b->logger)
        logger_yaz(b->logger, LOG_KILIT_BIRAKMA, b->config->threadler[a->thread_idx].isim,
                   tampon->isim, "Mutex birakildi");
}

static void *yapay_deadlock_thread(void *arg) {
    YapayDeadlockArg *a = arg;
    if (test_kilidi_al(a, a->ilk_kaynak) != 0) return NULL;

    /* Her iki giriş kilidi edinilmeden çıkış kilidini deneme.
     * Koordinasyon süresi mutex beklemesi olarak kaydedilmez. */
    atomic_fetch_add(a->hazir, 1);
    while (atomic_load(a->hazir) < 2 && atomic_load(a->baglam->calisiyor))
        ms_bekle_kontrollu(1, a->baglam->calisiyor);

    if (test_kilidi_al(a, a->ikinci_kaynak) == 0)
        test_kilidi_birak(a, a->ikinci_kaynak);
    test_kilidi_birak(a, a->ilk_kaynak);
    return NULL;
}

int main(int argc, char **argv) {
    const char *cfg_yolu = (argc > 1) ? argv[1] : "configs/deney3_deadlock.cfg";
    const char *log_yolu = (argc > 2) ? argv[2] : "deney.log";
    int yapay_deadlock_modu = (argc > 3 && strcmp(argv[3], "--deadlock-test") == 0);

    SistemConfig config;
    if (config_yukle(cfg_yolu, &config) != 0) {
        fprintf(stderr, "Konfigurasyon yuklenemedi: %s\n", cfg_yolu);
        return 1;
    }
    config_yazdir(&config);

    /* Satır sırası değişse de yalnızca karşılıklı C3 ve C4 zincirlerini seç. */
    int c3 = -1, c4 = -1;
    if (yapay_deadlock_modu) {
        for (int i = 0; i < config.thread_sayisi; ++i) {
            const IsParcacigiAyar *t = &config.threadler[i];
            if (t->tur != THREAD_ZINCIR) continue;
            if (strcmp(t->isim, "C3") == 0) c3 = i;
            if (strcmp(t->isim, "C4") == 0) c4 = i;
        }
        if (c3 < 0 || c4 < 0 ||
            config.threadler[c3].girdi_tampon_idx == config.threadler[c4].girdi_tampon_idx ||
            config.threadler[c3].girdi_tampon_idx != config.threadler[c4].cikti_tampon_idx ||
            config.threadler[c4].girdi_tampon_idx != config.threadler[c3].cikti_tampon_idx) {
            fprintf(stderr, "--deadlock-test için karşılıklı C3 ve C4 zincirleri gerekli.\n");
            return 1;
        }
    }

    SinirliTampon tamponlar[MAX_TAMPON];
    memset(tamponlar, 0, sizeof(tamponlar));
    for (int i = 0; i < config.tampon_sayisi; i++) {
        if (tampon_baslat(&tamponlar[i], config.tamponlar[i].isim,
                          config.tamponlar[i].boyut) != 0) {
            fprintf(stderr, "Tampon baslatilamadi: %s\n",
                    config.tamponlar[i].isim);
            return 1;
        }
    }

    Logger *logger = logger_baslat(log_yolu);
    PerformansMetrik *metrik = metrics_baslat(&config);
    DeadlockIzleyici deadlock;
    deadlock_baslat(&deadlock, &config);

    atomic_int calisiyor;
    atomic_init(&calisiyor, 1);

    OrtakBaglam baglam = {
        .config = &config,
        .tamponlar = tamponlar,
        .logger = logger,
        .metrik = metrik,
        .deadlock = &deadlock,
        .calisiyor = &calisiyor
    };

    pthread_t threads[MAX_THREAD];
    ThreadArg args[MAX_THREAD];
    YapayDeadlockArg d_args[2];
    int olusturulan_thread = 0;

    atomic_int hazir = 0;
    for (int i = 0; i < config.thread_sayisi; ++i) {
        const IsParcacigiAyar *t = &config.threadler[i];
        int rc;
        if (i == c3 || i == c4) {
            YapayDeadlockArg *d = &d_args[i == c3 ? 0 : 1];
            *d = (YapayDeadlockArg){ i, t->girdi_tampon_idx, t->cikti_tampon_idx,
                                     &baglam, &hazir };
            rc = pthread_create(&threads[i], NULL, yapay_deadlock_thread, d);
        } else {
            args[i] = (ThreadArg){ i, &baglam };
            void *(*fn)(void *) = t->tur == THREAD_TUKETICI
                                      ? tuketici_calistir : uretici_calistir;
            rc = pthread_create(&threads[i], NULL, fn, &args[i]);
        }
        if (rc != 0) {
            fprintf(stderr, "%s başlatılamadı: %s\n", t->isim, strerror(rc));
            atomic_store(&calisiyor, 0);
            break;
        }
        ++olusturulan_thread;
    }

    /* Monoton saat ile hedef süreyi takip et ve periyodik deadlock kontrolü yap */
    int sure_sn = (config.calisma_suresi_sn > 0) ? config.calisma_suresi_sn : 60;
    double baslangic_ms = simdi_ms_monoton();
    double bitis_ms = baslangic_ms + (double)sure_sn * 1000.0;
    double sonraki_kontrol_ms = baslangic_ms + 1000.0;

    while (atomic_load(&calisiyor)) {
        double simdi = simdi_ms_monoton();
        if (simdi >= bitis_ms) break;

        if (simdi >= sonraki_kontrol_ms) {
            if (deadlock_kontrol_et(&deadlock, 500)) {
                if (logger) {
                    logger_yaz(logger, LOG_DEADLOCK, "MONITOR", NULL,
                               "Dongusel bekleme tespit edildi");
                }
            }
            sonraki_kontrol_ms += 1000.0;
        }

        double kalan_ms = bitis_ms - simdi;
        int uyku_ms = (kalan_ms > 20.0) ? 20 : (int)(kalan_ms > 1.0 ? kalan_ms : 1.0);
        struct timespec ts = {
            .tv_sec = uyku_ms / 1000,
            .tv_nsec = (long)(uyku_ms % 1000) * 1000000L
        };
        nanosleep(&ts, NULL);
    }

    /* Önce işçileri güvenli şekilde durdur, sonra ölçümü dondur */
    atomic_store(&calisiyor, 0);
    for (int i = 0; i < config.tampon_sayisi; i++) {
        tampon_durdur(&tamponlar[i]);
    }
    for (int i = 0; i < olusturulan_thread; i++) {
        pthread_join(threads[i], NULL);
    }

    DeadlockOzeti ozet = {
        .tespit_sayisi = deadlock.tespit_edilen_deadlock,
        .benzersiz_olay_sayisi = deadlock_benzersiz_sayisi_getir(&deadlock)
    };
    PerformansRaporu rapor;
    memset(&rapor, 0, sizeof(rapor));
    /* Bloke süreleri yalnızca metrics raporundan alınır. */
    if (metrics_bitir(metrik, &ozet, &rapor) != 0) {
        fprintf(stderr, "Performans raporu oluşturulamadı.\n");
    } else {
        printf("\n=== Performans raporu ===\n");
        printf("Deney süresi: %.3f sn\n", rapor.sure_sn);
        printf("Ara tüketim: %llu\n", (unsigned long long)rapor.ara_tuketim);
        printf("Nihai tüketim: %llu\n", (unsigned long long)rapor.nihai_tuketim);
        printf("Throughput: %.3f ürün/sn\n", rapor.throughput_urun_sn);
        printf("Ortalama bekleme süresi: %.3f ms\n", rapor.ortalama_bekleme_ms);
        printf("Tamamlanan bekleme sayısı: %llu\n",
               (unsigned long long)rapor.tamamlanan_bekleme);
        printf("Açık bekleme sayısı: %llu\n", (unsigned long long)rapor.acik_bekleme);
        printf("Toplam bloke süresi: %.3f ms\n", rapor.toplam_bloke_ms);
        printf("İş parçacığı başına bloke süresi:\n");
        for (int i = 0; i < rapor.thread_sayisi && i < olusturulan_thread; ++i) {
            printf("  %s: %.3f ms\n", config.threadler[i].isim, rapor.bloke_ms[i]);
        }

        printf("Toplam deadlock tespiti: %d\n", rapor.deadlock_tespiti);
        printf("Deadlock tespit sıklığı: %.6f tespit/sn\n", rapor.deadlock_tespit_sn);
        if (rapor.benzersiz_deadlock < 0) {
            printf("Benzersiz deadlock sayısı: bilinmiyor\n");
            printf("Deadlock olay sıklığı: bilinmiyor\n");
        } else {
            printf("Benzersiz deadlock sayısı: %d\n", rapor.benzersiz_deadlock);
            printf("Deadlock olay sıklığı: %.6f olay/sn\n", rapor.deadlock_olay_sn);
        }
    }

    /* İşçiler sonlandı. İzleyiciden yalnızca kaynak çekişmelerini göster. */
    printf("Kaynak çekişmeleri:\n");
    for (int i = 0; i < deadlock.kaynak_sayisi; ++i) {
        printf("  %s: %d çekişme\n", config.tamponlar[i].isim,
               deadlock.kaynaklar[i].cekisme_sayisi);
    }

    metrics_temizle(metrik);
    deadlock_temizle(&deadlock);
    if (logger) logger_kapat(logger);
    for (int i = 0; i < config.tampon_sayisi; i++) {
        tampon_temizle(&tamponlar[i]);
    }
    return olusturulan_thread == config.thread_sayisi ? 0 : 1;
}
