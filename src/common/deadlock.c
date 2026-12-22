#include "deadlock.h"
#include <stdio.h>
#include <string.h>

/* İki timespec arasındaki farkı milisaniye olarak hesaplar */
static double sure_farki_ms(struct timespec bas, struct timespec son) {
    return (double)(son.tv_sec - bas.tv_sec) * 1000.0 +
           (double)(son.tv_nsec - bas.tv_nsec) / 1000000.0;
}

/*
 * Wait-for Graph üzerinde özyinelemeli (DFS) döngü arama.
 * ziyaret: 0 = görülmedi, 1 = şu an yığında (aktif yol), 2 = tamamlandı.
 */
static int dfs_dongu_ara(DeadlockIzleyici *izleyici, int u,
                         int ziyaret[], int ebeveyn[], int *dongu_bas, int *dongu_son) {
    ziyaret[u] = 1;

    int beklenen_kaynak = izleyici->threadler[u].beklenen_kaynak_idx;
    if (beklenen_kaynak >= 0 && beklenen_kaynak < izleyici->kaynak_sayisi) {
        int sahip = izleyici->kaynaklar[beklenen_kaynak].sahip_thread_idx;
        /* Thread kendi tuttuğu kaynağı beklemiyorsa kenarı takip et */
        if (sahip >= 0 && sahip != u) {
            if (ziyaret[sahip] == 1) {
                *dongu_bas = sahip;
                *dongu_son = u;
                return 1; /* Döngüsel bekleme bulundu! */
            } else if (ziyaret[sahip] == 0) {
                ebeveyn[sahip] = u;
                if (dfs_dongu_ara(izleyici, sahip, ziyaret, ebeveyn, dongu_bas, dongu_son)) {
                    return 1;
                }
            }
        }
    }

    ziyaret[u] = 2;
    return 0;
}

void deadlock_baslat(DeadlockIzleyici *izleyici, const SistemConfig *config) {
    memset(izleyici, 0, sizeof(DeadlockIzleyici));
    pthread_mutex_init(&izleyici->ic_kilit, NULL);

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
        strncpy(izleyici->threadler[i].isim, config->threadler[i].isim, MAX_ISIM_UZUNLUK - 1);
        izleyici->threadler[i].isim[MAX_ISIM_UZUNLUK - 1] = '\0';
        izleyici->threadler[i].beklenen_kaynak_idx = -1;
        izleyici->threadler[i].toplam_bloke_ms = 0.0;
        izleyici->threadler[i].bloke_mi = 0;
    }
}

void deadlock_bekleme_bildir(DeadlockIzleyici *izleyici, int thread_idx, int kaynak_idx) {
    if (thread_idx < 0 || thread_idx >= izleyici->thread_sayisi ||
        kaynak_idx < 0 || kaynak_idx >= izleyici->kaynak_sayisi) {
        return;
    }

    pthread_mutex_lock(&izleyici->ic_kilit);
    izleyici->threadler[thread_idx].beklenen_kaynak_idx = kaynak_idx;
    izleyici->threadler[thread_idx].bloke_mi = 1;
    clock_gettime(CLOCK_MONOTONIC, &izleyici->threadler[thread_idx].bekleme_bas);

    /* Eğer kaynak başka bir thread tarafından tutuluyorsa çekişme (contention) say */
    if (izleyici->kaynaklar[kaynak_idx].sahip_thread_idx != -1) {
        izleyici->kaynaklar[kaynak_idx].cekisme_sayisi++;
    }
    pthread_mutex_unlock(&izleyici->ic_kilit);
}

void deadlock_kilit_alindi(DeadlockIzleyici *izleyici, int thread_idx, int kaynak_idx) {
    if (thread_idx < 0 || thread_idx >= izleyici->thread_sayisi ||
        kaynak_idx < 0 || kaynak_idx >= izleyici->kaynak_sayisi) {
        return;
    }

    pthread_mutex_lock(&izleyici->ic_kilit);
    /* Bekleme süresini hesaplayıp toplam bloke süresine ekle */
    if (izleyici->threadler[thread_idx].bloke_mi) {
        struct timespec simdi;
        clock_gettime(CLOCK_MONOTONIC, &simdi);
        izleyici->threadler[thread_idx].toplam_bloke_ms +=
            sure_farki_ms(izleyici->threadler[thread_idx].bekleme_bas, simdi);
        izleyici->threadler[thread_idx].bloke_mi = 0;
    }

    izleyici->threadler[thread_idx].beklenen_kaynak_idx = -1;
    izleyici->kaynaklar[kaynak_idx].sahip_thread_idx = thread_idx;
    pthread_mutex_unlock(&izleyici->ic_kilit);
}

void deadlock_kilit_birakildi(DeadlockIzleyici *izleyici, int thread_idx, int kaynak_idx) {
    if (thread_idx < 0 || thread_idx >= izleyici->thread_sayisi ||
        kaynak_idx < 0 || kaynak_idx >= izleyici->kaynak_sayisi) {
        return;
    }

    pthread_mutex_lock(&izleyici->ic_kilit);
    if (izleyici->kaynaklar[kaynak_idx].sahip_thread_idx == thread_idx) {
        izleyici->kaynaklar[kaynak_idx].sahip_thread_idx = -1;
    }
    pthread_mutex_unlock(&izleyici->ic_kilit);
}

int deadlock_kontrol_et(DeadlockIzleyici *izleyici, int esik_ms) {
    int ziyaret[MAX_THREAD] = {0};
    int ebeveyn[MAX_THREAD];
    for (int i = 0; i < MAX_THREAD; i++) {
        ebeveyn[i] = -1;
    }

    int dongu_bas = -1, dongu_son = -1;
    int deadlock_var = 0;

    pthread_mutex_lock(&izleyici->ic_kilit);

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

        /* Yalnızca yeni başlayan bir kilitlenme ise benzersiz sayacı artır */
        if (!izleyici->deadlock_aktif_mi) {
            izleyici->deadlock_aktif_mi = 1;
            izleyici->benzersiz_deadlock_sayisi++;

            printf("\n[DEADLOCK TESPIT EDILDI] Yeni dongusel bekleme (Circular Wait) bulundu! (Olay #%d)\n",
                   izleyici->benzersiz_deadlock_sayisi);
            printf("  Bekleme Zinciri: %s", izleyici->threadler[dongu_bas].isim);

            int cur = dongu_son;
            while (cur != dongu_bas && cur != -1) {
                printf(" <- %s", izleyici->threadler[cur].isim);
                cur = ebeveyn[cur];
            }
            printf(" <- %s\n", izleyici->threadler[dongu_bas].isim);
        }
    } else {
        /* Döngü çözüldüyse bayrağı sıfırla ki sonraki yeni kilitlenme sayılabilsin */
        izleyici->deadlock_aktif_mi = 0;
    }

    /* 2) Uzun süredir bloke olmuş iş parçacıklarını uyar */
    struct timespec simdi;
    clock_gettime(CLOCK_MONOTONIC, &simdi);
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

    pthread_mutex_unlock(&izleyici->ic_kilit);
    return deadlock_var;
}

int deadlock_benzersiz_sayisi_getir(DeadlockIzleyici *izleyici) {
    pthread_mutex_lock(&izleyici->ic_kilit);
    int sayi = izleyici->benzersiz_deadlock_sayisi;
    pthread_mutex_unlock(&izleyici->ic_kilit);
    return sayi;
}

void deadlock_rapor_yazdir(DeadlockIzleyici *izleyici) {
    pthread_mutex_lock(&izleyici->ic_kilit);
    printf("\n=== DEADLOCK VE CEKISME RAPORU ===\n");
    printf("Benzersiz deadlock olay sayisi: %d\n", izleyici->benzersiz_deadlock_sayisi);
    printf("Toplam tespit sayisi (kontrol bazli): %d\n", izleyici->tespit_edilen_deadlock);

    printf("Kaynak cekismeleri:\n");
    for (int i = 0; i < izleyici->kaynak_sayisi; i++) {
        printf("  - Kaynak[%d]: %d cekisme olayi\n", i, izleyici->kaynaklar[i].cekisme_sayisi);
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
    pthread_mutex_destroy(&izleyici->ic_kilit);
}
