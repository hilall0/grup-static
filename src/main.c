#include "utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int main(int argc, char **argv) {
    const char *cfg_yolu = (argc > 1) ? argv[1] : "configs/deney3_deadlock.cfg";
    const char *log_yolu = (argc > 2) ? argv[2] : "deney.log";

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
    for (int i = 0; i < config.thread_sayisi; i++) {
        args[i].thread_idx = i;
        args[i].baglam = &baglam;
        void *(*fn)(void *) = (config.threadler[i].tur == THREAD_TUKETICI)
                                  ? tuketici_calistir
                                  : uretici_calistir;
        pthread_create(&threads[i], NULL, fn, &args[i]);
    }

    /* Süre boyunca çalış ve periyodik deadlock kontrolü yap */
    int sure_sn = (config.calisma_suresi_sn > 0) ? config.calisma_suresi_sn : 60;
    for (int sn = 0; sn < sure_sn; sn++) {
        if (ms_bekle_kontrollu(1000, &calisiyor) != 0) break;
        if (deadlock_kontrol_et(&deadlock, 500)) {
            if (logger) {
                logger_yaz(logger, LOG_DEADLOCK, "MONITOR", NULL,
                           "Dongusel bekleme tespit edildi");
            }
        }
    }

    /* Ölçümü dondur, sonra işçileri durdur */
    DeadlockOzeti ozet = {
        .tespit_sayisi = deadlock.tespit_edilen_deadlock,
        .benzersiz_olay_sayisi = deadlock_benzersiz_sayisi_getir(&deadlock)
    };
    PerformansRaporu rapor;
    memset(&rapor, 0, sizeof(rapor));
    metrics_bitir(metrik, &ozet, &rapor);

    atomic_store(&calisiyor, 0);
    for (int i = 0; i < config.tampon_sayisi; i++) {
        tampon_durdur(&tamponlar[i]);
    }
    for (int i = 0; i < config.thread_sayisi; i++) {
        pthread_join(threads[i], NULL);
    }

    deadlock_rapor_yazdir(&deadlock);
    printf("Sure: %.2fs | Ara: %llu | Nihai: %llu | Throughput: %.2f/sn | Ort. Bekleme: %.2f ms\n",
           rapor.sure_sn,
           (unsigned long long)rapor.ara_tuketim,
           (unsigned long long)rapor.nihai_tuketim,
           rapor.throughput_urun_sn,
           rapor.ortalama_bekleme_ms);

    metrics_temizle(metrik);
    deadlock_temizle(&deadlock);
    if (logger) logger_kapat(logger);
    for (int i = 0; i < config.tampon_sayisi; i++) {
        tampon_temizle(&tamponlar[i]);
    }
    return 0;
}
