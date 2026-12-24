#define _POSIX_C_SOURCE 200809L
#include "utils.h"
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
    DeadlockIzleyici *deadlock;
    Logger *logger;
    atomic_int *calisiyor;
} YapayDeadlockArg;

static void *yapay_deadlock_thread(void *arg) {
    YapayDeadlockArg *a = (YapayDeadlockArg *)arg;

    /* 1. Kaynağı al */
    deadlock_kilit_alindi(a->deadlock, a->thread_idx, a->ilk_kaynak);
    if (a->logger) {
        logger_yaz(a->logger, LOG_KILIT_ALMA,
                   a->deadlock->threadler[a->thread_idx].isim,
                   NULL, "Ilk kaynak kilidi alindi (ters sira testi)");
    }

    /* Diğer thread'in de kendi ilk kaynağını alması için kısa bekleme */
    struct timespec kisa_bekle = { .tv_sec = 0, .tv_nsec = 200000000L }; /* 200 ms */
    nanosleep(&kisa_bekle, NULL);

    /* 2. Kaynağı bekle (döngüsel bekleme burada oluşur!) */
    deadlock_bekleme_bildir(a->deadlock, a->thread_idx, a->ikinci_kaynak);
    if (a->logger) {
        logger_yaz(a->logger, LOG_KILIT_ALMA,
                   a->deadlock->threadler[a->thread_idx].isim,
                   NULL, "Ikinci kaynak bekleniyor (dongusel bekleme)");
    }

    /* Monitor deadlock'u tespit edip durdurana kadar bekle */
    while (atomic_load(a->calisiyor)) {
        struct timespec bekle = { .tv_sec = 0, .tv_nsec = 50000000L }; /* 50 ms */
        nanosleep(&bekle, NULL);
    }

    /* Güvenli çıkış: kilidi bırak */
    deadlock_kilit_birakildi(a->deadlock, a->thread_idx, a->ilk_kaynak);
    if (a->logger) {
        logger_yaz(a->logger, LOG_KILIT_BIRAKMA,
                   a->deadlock->threadler[a->thread_idx].isim,
                   NULL, "Deadlock tespiti sonrasi kilit birakildi");
    }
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

    if (yapay_deadlock_modu && config.tampon_sayisi >= 2 && config.thread_sayisi >= 2) {
        printf("\n[BILGI] Deney 3 Yapay Deadlock Modu Aktif (A->B ve B->A ters sira kilit alma).\n");
        /* Thread 0: A (0) alır, B (1) bekler */
        d_args[0] = (YapayDeadlockArg){ 0, 0, 1, &deadlock, logger, &calisiyor };
        /* Thread 1: B (1) alır, A (0) bekler */
        d_args[1] = (YapayDeadlockArg){ 1, 1, 0, &deadlock, logger, &calisiyor };

        pthread_create(&threads[0], NULL, yapay_deadlock_thread, &d_args[0]);
        pthread_create(&threads[1], NULL, yapay_deadlock_thread, &d_args[1]);
        olusturulan_thread = 2;
    } else {
        for (int i = 0; i < config.thread_sayisi; i++) {
            args[i].thread_idx = i;
            args[i].baglam = &baglam;
            void *(*fn)(void *) = (config.threadler[i].tur == THREAD_TUKETICI)
                                      ? tuketici_calistir
                                      : uretici_calistir;
            pthread_create(&threads[i], NULL, fn, &args[i]);
        }
        olusturulan_thread = config.thread_sayisi;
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
                /* Yapay deadlock modunda tespit yapıldıktan sonra güvenli çıkış yap */
                if (yapay_deadlock_modu) {
                    printf("[BILGI] Deadlock yakalandi, deney guvenli sekilde sonlandiriliyor.\n");
                    atomic_store(&calisiyor, 0);
                    break;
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
        if (yapay_deadlock_modu && config.tampon_sayisi >= 2) {
            printf("  Yapay testte yalnızca iki iş parçacığı çalışır. "
                   "Simüle edilen beklemeler metrics modülüne bildirilmez.\n");
        }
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
    return 0;
}
