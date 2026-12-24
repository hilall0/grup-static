#define _POSIX_C_SOURCE 200809L
#include "deadlock.h"
#include <stdio.h>
#include <string.h>

/* İki monoton timespec arasındaki farkı milisaniye olarak hesaplar. */
static double sure_farki_ms(struct timespec bas, struct timespec son) {
    double fark = (double)(son.tv_sec - bas.tv_sec) * 1000.0 +
                  (double)(son.tv_nsec - bas.tv_nsec) / 1000000.0;
    return fark < 0.0 ? 0.0 : fark;
}

/* Thread ve kaynak indekslerinin geçerliliğini doğrular. */
static int indeks_gecerli_mi(const DeadlockIzleyici *izleyici,
                             int thread_idx, int kaynak_idx) {
    return izleyici && izleyici->kilit_hazir &&
           thread_idx >= 0 && thread_idx < izleyici->thread_sayisi &&
           kaynak_idx >= 0 && kaynak_idx < izleyici->kaynak_sayisi;
}

/*
 * Wait-for Graph üzerinde özyinelemeli (DFS) döngü arama.
 * Kenar yönü: u iş parçacığı -> beklediği kaynağın sahibi (sahip).
 * Yazdırılan "A <- B" zinciri, B iş parçacığının A'nın tuttuğu kaynağı beklediğini gösterir.
 * ziyaret: 0 = görülmedi, 1 = aktif arama yığınında, 2 = tamamlandı.
 */
static int dfs_dongu_ara(const DeadlockIzleyici *izleyici, int u,
                         int ziyaret[], int ebeveyn[],
                         int *dongu_bas, int *dongu_son) {
    ziyaret[u] = 1;

    int beklenen_kaynak = izleyici->threadler[u].beklenen_kaynak_idx;
    if (beklenen_kaynak >= 0 && beklenen_kaynak < izleyici->kaynak_sayisi) {
        int sahip = izleyici->kaynaklar[beklenen_kaynak].sahip_thread_idx;
        /* Thread kendi tuttuğu kaynağı beklemiyorsa kenarı takip et */
        if (sahip >= 0 && sahip < izleyici->thread_sayisi && sahip != u) {
            if (ziyaret[sahip] == 1) {
                *dongu_bas = sahip;
                *dongu_son = u;
                return 1; /* Döngüsel bekleme bulundu */
            }
            if (ziyaret[sahip] == 0) {
                ebeveyn[sahip] = u;
                if (dfs_dongu_ara(izleyici, sahip, ziyaret, ebeveyn,
                                  dongu_bas, dongu_son)) {
                    return 1;
                }
            }
        }
    }

    ziyaret[u] = 2;
    return 0;
}

int deadlock_baslat(DeadlockIzleyici *izleyici, const SistemConfig *config) {
    if (!izleyici || !config) return -1;
    memset(izleyici, 0, sizeof(*izleyici));

    if (config->tampon_sayisi < 0 || config->tampon_sayisi > MAX_TAMPON ||
        config->thread_sayisi < 0 || config->thread_sayisi > MAX_THREAD) {
        return -1;
    }

    if (pthread_mutex_init(&izleyici->ic_kilit, NULL) != 0) {
        return -1;
    }
    izleyici->kilit_hazir = 1;
    izleyici->kaynak_sayisi = config->tampon_sayisi;
    izleyici->thread_sayisi = config->thread_sayisi;
    izleyici->tespit_edilen_deadlock = 0;
    izleyici->benzersiz_deadlock_sayisi = 0;
    izleyici->deadlock_aktif_mi = 0;

    for (int i = 0; i < izleyici->kaynak_sayisi; i++) {
        izleyici->kaynaklar[i].sahip_thread_idx = -1;
        izleyici->kaynaklar[i].cekisme_sayisi = 0;
    }

    for (int i = 0; i < izleyici->thread_sayisi; i++) {
        snprintf(izleyici->threadler[i].isim, sizeof(izleyici->threadler[i].isim),
                 "%s", config->threadler[i].isim);
        izleyici->threadler[i].beklenen_kaynak_idx = -1;
        izleyici->threadler[i].toplam_bloke_ms = 0.0;
        izleyici->threadler[i].bloke_mi = 0;
    }
    return 0;
}

void deadlock_bekleme_bildir(DeadlockIzleyici *izleyici, int thread_idx, int kaynak_idx) {
    if (!indeks_gecerli_mi(izleyici, thread_idx, kaynak_idx)) return;
    if (pthread_mutex_lock(&izleyici->ic_kilit) != 0) return;

    ThreadIzleme *t = &izleyici->threadler[thread_idx];
    /* Aynı kaynak için tekrar eden bildirimde başlangıç anı ve çekişme korunur */
    if (t->beklenen_kaynak_idx != kaynak_idx) {
        if (t->bloke_mi) {
            struct timespec simdi;
            if (clock_gettime(CLOCK_MONOTONIC, &simdi) == 0) {
                t->toplam_bloke_ms += sure_farki_ms(t->bekleme_bas, simdi);
            }
        }
        t->beklenen_kaynak_idx = kaynak_idx;
        t->bloke_mi = (clock_gettime(CLOCK_MONOTONIC, &t->bekleme_bas) == 0) ? 1 : 0;

        int sahip = izleyici->kaynaklar[kaynak_idx].sahip_thread_idx;
        /* Yalnızca kaynak başka bir iş parçacığı tarafından tutuluyorsa çekişme say */
        if (sahip != -1 && sahip != thread_idx) {
            izleyici->kaynaklar[kaynak_idx].cekisme_sayisi++;
        }
    }
    pthread_mutex_unlock(&izleyici->ic_kilit);
}

void deadlock_bekleme_iptal(DeadlockIzleyici *izleyici, int thread_idx, int kaynak_idx) {
    if (!indeks_gecerli_mi(izleyici, thread_idx, kaynak_idx)) return;
    if (pthread_mutex_lock(&izleyici->ic_kilit) != 0) return;

    ThreadIzleme *t = &izleyici->threadler[thread_idx];
    if (t->beklenen_kaynak_idx == kaynak_idx) {
        if (t->bloke_mi) {
            struct timespec simdi;
            if (clock_gettime(CLOCK_MONOTONIC, &simdi) == 0) {
                t->toplam_bloke_ms += sure_farki_ms(t->bekleme_bas, simdi);
            }
            t->bloke_mi = 0;
        }
        t->beklenen_kaynak_idx = -1;
    }
    pthread_mutex_unlock(&izleyici->ic_kilit);
}

void deadlock_kilit_alindi(DeadlockIzleyici *izleyici, int thread_idx, int kaynak_idx) {
    if (!indeks_gecerli_mi(izleyici, thread_idx, kaynak_idx)) return;
    if (pthread_mutex_lock(&izleyici->ic_kilit) != 0) return;

    ThreadIzleme *t = &izleyici->threadler[thread_idx];
    if (t->bloke_mi) {
        struct timespec simdi;
        if (clock_gettime(CLOCK_MONOTONIC, &simdi) == 0) {
            t->toplam_bloke_ms += sure_farki_ms(t->bekleme_bas, simdi);
        }
        t->bloke_mi = 0;
    }

    t->beklenen_kaynak_idx = -1;
    izleyici->kaynaklar[kaynak_idx].sahip_thread_idx = thread_idx;
    pthread_mutex_unlock(&izleyici->ic_kilit);
}

void deadlock_kilit_birakildi(DeadlockIzleyici *izleyici, int thread_idx, int kaynak_idx) {
    if (!indeks_gecerli_mi(izleyici, thread_idx, kaynak_idx)) return;
    if (pthread_mutex_lock(&izleyici->ic_kilit) != 0) return;

    if (izleyici->kaynaklar[kaynak_idx].sahip_thread_idx == thread_idx) {
        izleyici->kaynaklar[kaynak_idx].sahip_thread_idx = -1;
    }
    pthread_mutex_unlock(&izleyici->ic_kilit);
}

int deadlock_kontrol_et(DeadlockIzleyici *izleyici, int esik_ms) {
    if (!izleyici || !izleyici->kilit_hazir) return 0;

    int ziyaret[MAX_THREAD] = {0};
    int ebeveyn[MAX_THREAD];
    for (int i = 0; i < MAX_THREAD; i++) {
        ebeveyn[i] = -1;
    }

    int dongu_bas = -1, dongu_son = -1;
    int deadlock_var = 0;

    if (pthread_mutex_lock(&izleyici->ic_kilit) != 0) return 0;

    /* 1) Wait-for Graph üzerinde döngüsel bekleme (circular wait) ara */
    for (int i = 0; i < izleyici->thread_sayisi; i++) {
        if (ziyaret[i] == 0) {
            if (dfs_dongu_ara(izleyici, i, ziyaret, ebeveyn, &dongu_bas, &dongu_son)) {
                deadlock_var = 1;
                break;
            }
        }
    }

    if (deadlock_var) {
        izleyici->tespit_edilen_deadlock++;

        /* Yalnızca yeni başlayan bir kilitlenme için benzersiz sayacı artır */
        if (!izleyici->deadlock_aktif_mi) {
            izleyici->deadlock_aktif_mi = 1;
            izleyici->benzersiz_deadlock_sayisi++;

            printf("\n[DEADLOCK TESPIT EDILDI] Yeni dongusel bekleme (Circular Wait) bulundu! (Olay #%d)\n",
                   izleyici->benzersiz_deadlock_sayisi);
            printf("  Bekleme Zinciri (A <- B: B, A'nin kilidini bekliyor): %s",
                   izleyici->threadler[dongu_bas].isim);

            int cur = dongu_son;
            int adim = 0;
            while (cur != dongu_bas && cur >= 0 && adim < MAX_THREAD) {
                printf(" <- %s", izleyici->threadler[cur].isim);
                cur = ebeveyn[cur];
                adim++;
            }
            printf(" <- %s\n", izleyici->threadler[dongu_bas].isim);
        }
    } else {
        /* Döngü çözüldüyse sonraki bağımsız kilitlenmelerin sayılması için sıfırla */
        izleyici->deadlock_aktif_mi = 0;
    }

    /* 2) Eşik süreyi aşan bloke iş parçacıklarını uyar */
    struct timespec simdi;
    if (clock_gettime(CLOCK_MONOTONIC, &simdi) == 0) {
        for (int i = 0; i < izleyici->thread_sayisi; i++) {
            if (izleyici->threadler[i].bloke_mi) {
                double gecen = sure_farki_ms(izleyici->threadler[i].bekleme_bas, simdi);
                if (gecen >= (double)esik_ms) {
                    printf("[UYARI] Thread %s, %.1f ms'dir Kaynak[%d] icin bloke durumda.\n",
                           izleyici->threadler[i].isim, gecen,
                           izleyici->threadler[i].beklenen_kaynak_idx);
                }
            }
        }
    }

    pthread_mutex_unlock(&izleyici->ic_kilit);
    return deadlock_var;
}

int deadlock_tespit_sayisi_getir(DeadlockIzleyici *izleyici) {
    if (!izleyici || !izleyici->kilit_hazir) return -1;
    if (pthread_mutex_lock(&izleyici->ic_kilit) != 0) return -1;
    int sayi = izleyici->tespit_edilen_deadlock;
    pthread_mutex_unlock(&izleyici->ic_kilit);
    return sayi;
}

int deadlock_benzersiz_sayisi_getir(DeadlockIzleyici *izleyici) {
    if (!izleyici || !izleyici->kilit_hazir) return -1;
    if (pthread_mutex_lock(&izleyici->ic_kilit) != 0) return -1;
    int sayi = izleyici->benzersiz_deadlock_sayisi;
    pthread_mutex_unlock(&izleyici->ic_kilit);
    return sayi;
}

int deadlock_cekisme_getir(DeadlockIzleyici *izleyici, int kaynak_idx) {
    if (!izleyici || !izleyici->kilit_hazir ||
        kaynak_idx < 0 || kaynak_idx >= izleyici->kaynak_sayisi) {
        return -1;
    }
    if (pthread_mutex_lock(&izleyici->ic_kilit) != 0) return -1;
    int sayi = izleyici->kaynaklar[kaynak_idx].cekisme_sayisi;
    pthread_mutex_unlock(&izleyici->ic_kilit);
    return sayi;
}

void deadlock_rapor_yazdir(DeadlockIzleyici *izleyici) {
    if (!izleyici || !izleyici->kilit_hazir) return;
    if (pthread_mutex_lock(&izleyici->ic_kilit) != 0) return;

    printf("\n=== DEADLOCK VE CEKISME RAPORU ===\n");
    printf("Benzersiz deadlock olay sayisi: %d\n", izleyici->benzersiz_deadlock_sayisi);
    printf("Toplam tespit sayisi (kontrol bazli): %d\n", izleyici->tespit_edilen_deadlock);

    printf("Kaynak cekismeleri:\n");
    for (int i = 0; i < izleyici->kaynak_sayisi; i++) {
        printf("  - Kaynak[%d]: %d cekisme olayi\n", i,
               izleyici->kaynaklar[i].cekisme_sayisi);
    }

    printf("Is parcacigi toplam bloke sureleri:\n");
    for (int i = 0; i < izleyici->thread_sayisi; i++) {
        printf("  - %s: %.2f ms\n",
               izleyici->threadler[i].isim,
               izleyici->threadler[i].toplam_bloke_ms);
    }
    printf("==================================\n");
    pthread_mutex_unlock(&izleyici->ic_kilit);
}

void deadlock_temizle(DeadlockIzleyici *izleyici) {
    if (!izleyici || !izleyici->kilit_hazir) return;
    pthread_mutex_destroy(&izleyici->ic_kilit);
    izleyici->kilit_hazir = 0;
}
