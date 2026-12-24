#define _POSIX_C_SOURCE 200809L
#include "utils.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Monoton saati milisaniye cinsinden okur. Başarıda 0, hatada -1 döndürür. */
static int simdi_ms_monoton(double *sonuc_ms) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return -1;
    *sonuc_ms = (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
    return 0;
}

/* Yapay kilitlenme (Deney 3) iş parçacığı argümanları */
typedef struct {
    int thread_idx;
    int ilk_kaynak;
    int ikinci_kaynak;
    OrtakBaglam *baglam;
    atomic_int *hazir;
} YapayDeadlockArg;

/*
 * Gerçek tampon mutex'ini yoklamalı (trylock) olarak alır.
 * Tekrar denemeler tek bir bekleme aralığı sayılır. Deney durduğunda
 * pthread_join kilitlenmesin diye blocking lock yerine trylock kullanılır.
 * Durdurma anında açık kalan bekleme metrics_bitir tarafından dondurulur.
 */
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
                if (bekliyor) {
                    deadlock_bekleme_iptal(b->deadlock, a->thread_idx, kaynak);
                }
                return -1;
            }
            if (bekliyor && b->metrik) {
                metrics_bekleme_tamamla(b->metrik, a->thread_idx);
            }
            deadlock_kilit_alindi(b->deadlock, a->thread_idx, kaynak);
            if (b->logger) {
                logger_yaz(b->logger, LOG_KILIT_ALMA, isim, tampon->isim,
                           "Mutex alindi");
            }
            return 0;
        }
        if (rc != EBUSY) {
            fprintf(stderr, "%s mutex hatasi: %s\n", isim, strerror(rc));
            if (bekliyor) {
                deadlock_bekleme_iptal(b->deadlock, a->thread_idx, kaynak);
            }
            atomic_store(b->calisiyor, 0);
            return -1;
        }
        if (!bekliyor) {
            if (!atomic_load(b->calisiyor)) return -1;
            bekliyor = 1;
            if (b->metrik) {
                metrics_bekleme_baslat(b->metrik, a->thread_idx, BEKLEME_MUTEX);
            }
            deadlock_bekleme_bildir(b->deadlock, a->thread_idx, kaynak);
            if (b->logger) {
                logger_yaz(b->logger, LOG_BEKLEME, isim, tampon->isim,
                           "Mutex bekleniyor");
            }
        }
        ms_bekle_kontrollu(10, b->calisiyor);
    }

    if (bekliyor) {
        deadlock_bekleme_iptal(b->deadlock, a->thread_idx, kaynak);
    }
    return -1;
}

/* Yalnızca bu iş parçacığının edindiği gerçek mutex kilidini bırakır. */
static void test_kilidi_birak(YapayDeadlockArg *a, int kaynak) {
    OrtakBaglam *b = a->baglam;
    SinirliTampon *tampon = &b->tamponlar[kaynak];
    const char *isim = b->config->threadler[a->thread_idx].isim;

    deadlock_kilit_birakildi(b->deadlock, a->thread_idx, kaynak);
    int rc = pthread_mutex_unlock(&tampon->kilit);
    if (rc != 0) {
        fprintf(stderr, "%s mutex birakma hatasi: %s\n", isim, strerror(rc));
    }
    if (b->logger) {
        logger_yaz(b->logger, LOG_KILIT_BIRAKMA, isim, tampon->isim,
                   "Mutex birakildi");
    }
}

/* Deney 3'te C3 (A->B) ve C4 (B->A) için deterministik ters sıralı kilit alma. */
static void *yapay_deadlock_thread(void *arg) {
    YapayDeadlockArg *a = (YapayDeadlockArg *)arg;
    if (test_kilidi_al(a, a->ilk_kaynak) != 0) return NULL;

    /* İki giriş kilidi de alınmadan çıkış kilidini isteme (bariyer) */
    atomic_fetch_add(a->hazir, 1);
    while (atomic_load(a->hazir) < 2 && atomic_load(a->baglam->calisiyor)) {
        ms_bekle_kontrollu(1, a->baglam->calisiyor);
    }

    if (atomic_load(a->baglam->calisiyor) &&
        test_kilidi_al(a, a->ikinci_kaynak) == 0) {
        test_kilidi_birak(a, a->ikinci_kaynak);
    }
    test_kilidi_birak(a, a->ilk_kaynak);
    return NULL;
}

int main(int argc, char **argv) {
    const char *cfg_yolu = NULL;
    const char *log_yolu = NULL;
    int yapay_deadlock_modu = 0;

    /* Bayrak konumu bağımsız argüman ayrıştırma */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--deadlock-test") == 0) {
            yapay_deadlock_modu = 1;
        } else if (strncmp(argv[i], "--", 2) == 0) {
            fprintf(stderr, "Bilinmeyen secenek: %s\n", argv[i]);
            return 1;
        } else if (!cfg_yolu) {
            cfg_yolu = argv[i];
        } else if (!log_yolu) {
            log_yolu = argv[i];
        } else {
            fprintf(stderr, "Kullanim: %s [config] [log] [--deadlock-test]\n", argv[0]);
            return 1;
        }
    }
    if (!cfg_yolu) cfg_yolu = "configs/deney3_deadlock.cfg";
    if (!log_yolu) log_yolu = "deney.log";

    SistemConfig config;
    if (config_yukle(cfg_yolu, &config) != 0) {
        fprintf(stderr, "Konfigurasyon yuklenemedi: %s\n", cfg_yolu);
        return 1;
    }
    config_yazdir(&config);

    /* Satır sırası değişse de yalnızca karşılıklı C3 ve C4 zincirlerini seç */
    int c3 = -1, c4 = -1;
    if (yapay_deadlock_modu) {
        for (int i = 0; i < config.thread_sayisi; i++) {
            const IsParcacigiAyar *t = &config.threadler[i];
            if (t->tur != THREAD_ZINCIR) continue;
            if (strcmp(t->isim, "C3") == 0) c3 = i;
            if (strcmp(t->isim, "C4") == 0) c4 = i;
        }
        if (config.tampon_sayisi < 2 || c3 < 0 || c4 < 0 ||
            config.threadler[c3].girdi_tampon_idx < 0 ||
            config.threadler[c3].cikti_tampon_idx < 0 ||
            config.threadler[c4].girdi_tampon_idx < 0 ||
            config.threadler[c4].cikti_tampon_idx < 0 ||
            config.threadler[c3].girdi_tampon_idx == config.threadler[c4].girdi_tampon_idx ||
            config.threadler[c3].girdi_tampon_idx != config.threadler[c4].cikti_tampon_idx ||
            config.threadler[c4].girdi_tampon_idx != config.threadler[c3].cikti_tampon_idx) {
            fprintf(stderr, "--deadlock-test icin karsilikli C3 ve C4 zincirleri gerekli.\n");
            return 1;
        }
    }

    int cikis_kodu = 0;
    int baslatilan_tampon = 0;
    int deadlock_hazir = 0;
    int olusturulan_thread = 0;
    int rapor_ok = 0;
    int saat_hatasi = 0;

    SinirliTampon tamponlar[MAX_TAMPON];
    memset(tamponlar, 0, sizeof(tamponlar));
    Logger *logger = NULL;
    PerformansMetrik *metrik = NULL;
    DeadlockIzleyici deadlock;
    memset(&deadlock, 0, sizeof(deadlock));

    for (int i = 0; i < config.tampon_sayisi; i++) {
        if (tampon_baslat(&tamponlar[i], config.tamponlar[i].isim,
                          config.tamponlar[i].boyut) != 0) {
            fprintf(stderr, "Tampon baslatilamadi: %s\n", config.tamponlar[i].isim);
            cikis_kodu = 1;
            goto temizle;
        }
        baslatilan_tampon++;
    }

    logger = logger_baslat(log_yolu);
    if (!logger) {
        fprintf(stderr, "Log dosyasi acilamadi: %s\n", log_yolu);
        cikis_kodu = 1;
        goto temizle;
    }

    metrik = metrics_baslat(&config);
    if (!metrik) {
        fprintf(stderr, "Performans olcumu baslatilamadi.\n");
        cikis_kodu = 1;
        goto temizle;
    }

    if (deadlock_baslat(&deadlock, &config) != 0) {
        fprintf(stderr, "Deadlock izleyici baslatilamadi.\n");
        cikis_kodu = 1;
        goto temizle;
    }
    deadlock_hazir = 1;

    atomic_int calisiyor;
    atomic_init(&calisiyor, 1);
    atomic_int hazir;
    atomic_init(&hazir, 0);

    OrtakBaglam baglam = {
        .config = &config,
        .tamponlar = tamponlar,
        .logger = logger,
        .metrik = metrik,
        .deadlock = &deadlock,
        .calisiyor = &calisiyor
    };

    if (yapay_deadlock_modu) {
        printf("\n[BILGI] Deney 3 Yapay Deadlock Modu Aktif (%s: %s->%s, %s: %s->%s, toplam %d thread).\n",
               config.threadler[c3].isim,
               config.tamponlar[config.threadler[c3].girdi_tampon_idx].isim,
               config.tamponlar[config.threadler[c3].cikti_tampon_idx].isim,
               config.threadler[c4].isim,
               config.tamponlar[config.threadler[c4].girdi_tampon_idx].isim,
               config.tamponlar[config.threadler[c4].cikti_tampon_idx].isim,
               config.thread_sayisi);
    }

    pthread_t threads[MAX_THREAD];
    ThreadArg args[MAX_THREAD];
    YapayDeadlockArg d_args[2];

    for (int i = 0; i < config.thread_sayisi; i++) {
        const IsParcacigiAyar *t = &config.threadler[i];
        int rc;
        if (i == c3 || i == c4) {
            YapayDeadlockArg *d = &d_args[i == c3 ? 0 : 1];
            *d = (YapayDeadlockArg){
                i, t->girdi_tampon_idx, t->cikti_tampon_idx, &baglam, &hazir
            };
            rc = pthread_create(&threads[i], NULL, yapay_deadlock_thread, d);
        } else {
            args[i] = (ThreadArg){ i, &baglam };
            void *(*fn)(void *) = (t->tur == THREAD_TUKETICI)
                                      ? tuketici_calistir
                                      : uretici_calistir;
            rc = pthread_create(&threads[i], NULL, fn, &args[i]);
        }
        if (rc != 0) {
            fprintf(stderr, "%s baslatilamadi: %s\n", t->isim, strerror(rc));
            atomic_store(&calisiyor, 0);
            cikis_kodu = 1;
            break;
        }
        olusturulan_thread++;
    }

    /* Monoton saat ile hedef süreyi takip et ve saniyede bir deadlock kontrolü yap */
    int sure_sn = (config.calisma_suresi_sn > 0) ? config.calisma_suresi_sn : 60;
    double baslangic_ms = 0.0;
    if (simdi_ms_monoton(&baslangic_ms) != 0) {
        fprintf(stderr, "Monoton saat okunamadi.\n");
        saat_hatasi = 1;
        cikis_kodu = 1;
        atomic_store(&calisiyor, 0);
    }

    double bitis_ms = baslangic_ms + (double)sure_sn * 1000.0;
    double sonraki_kontrol_ms = baslangic_ms + 1000.0;

    while (atomic_load(&calisiyor)) {
        double simdi = 0.0;
        if (simdi_ms_monoton(&simdi) != 0) {
            fprintf(stderr, "Monoton saat okunamadi.\n");
            saat_hatasi = 1;
            cikis_kodu = 1;
            break;
        }
        if (simdi >= bitis_ms) break;

        if (simdi >= sonraki_kontrol_ms) {
            if (deadlock_kontrol_et(&deadlock, 500)) {
                logger_yaz(logger, LOG_DEADLOCK, "MONITOR", NULL,
                           "Dongusel bekleme tespit edildi");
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

    /* metrics.h sözleşmesi gereği ölçümü durdurma uyarılarından önce dondur */
    DeadlockOzeti ozet = {
        .tespit_sayisi = deadlock_tespit_sayisi_getir(&deadlock),
        .benzersiz_olay_sayisi = deadlock_benzersiz_sayisi_getir(&deadlock)
    };
    PerformansRaporu rapor;
    memset(&rapor, 0, sizeof(rapor));
    if (ozet.tespit_sayisi >= 0 && ozet.benzersiz_olay_sayisi >= -1 &&
        metrics_bitir(metrik, &ozet, &rapor) == 0) {
        rapor_ok = 1;
    } else {
        fprintf(stderr, "Performans raporu olusturulamadi.\n");
        cikis_kodu = 1;
    }

    /* Tüm işçileri güvenli şekilde durdur ve birleştir */
    atomic_store(&calisiyor, 0);
    for (int i = 0; i < baslatilan_tampon; i++) {
        tampon_durdur(&tamponlar[i]);
    }
    for (int i = 0; i < olusturulan_thread; i++) {
        pthread_join(threads[i], NULL);
    }

    if (rapor_ok) {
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
        for (int i = 0; i < rapor.thread_sayisi && i < olusturulan_thread; i++) {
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

    printf("Kaynak çekişmeleri:\n");
    for (int i = 0; i < config.tampon_sayisi; i++) {
        int cekisme = deadlock_cekisme_getir(&deadlock, i);
        if (cekisme < 0) {
            printf("  %s: bilinmiyor\n", config.tamponlar[i].isim);
        } else {
            printf("  %s: %d çekişme\n", config.tamponlar[i].isim, cekisme);
        }
    }

temizle:
    metrics_temizle(metrik);
    if (deadlock_hazir) deadlock_temizle(&deadlock);
    if (logger && logger_kapat(logger) != 0) {
        fprintf(stderr, "Log dosyasi kapatma hatasi.\n");
        cikis_kodu = 1;
    }
    for (int i = 0; i < baslatilan_tampon; i++) {
        tampon_temizle(&tamponlar[i]);
    }
    return (cikis_kodu == 0 && olusturulan_thread == config.thread_sayisi && !saat_hatasi)
               ? 0 : 1;
}
