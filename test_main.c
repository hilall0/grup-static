#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "src/common/parser.h"
#include "src/common/deadlock.h"

/* Yapılandırmadan thread adına göre indeks döndürür; yoksa -1. */
static int thread_bul(const SistemConfig *cfg, const char *isim) {
    for (int i = 0; i < cfg->thread_sayisi; i++) {
        if (strcmp(cfg->threadler[i].isim, isim) == 0) return i;
    }
    return -1;
}

int main(void) {
    SistemConfig cfg;
    if (config_yukle("configs/deney3_deadlock.cfg", &cfg) != 0) {
        fprintf(stderr, "Config yukleme basarisiz!\n");
        return 1;
    }
    config_yazdir(&cfg);

    int c3_idx = thread_bul(&cfg, "C3");
    int c4_idx = thread_bul(&cfg, "C4");
    int buf_a = tampon_indeks_bul(&cfg, "A");
    int buf_b = tampon_indeks_bul(&cfg, "B");
    if (c3_idx < 0 || c4_idx < 0 || buf_a < 0 || buf_b < 0) {
        fprintf(stderr, "C3, C4 veya A/B tamponlari bulunamadi!\n");
        return 1;
    }

    DeadlockIzleyici izleyici;
    if (deadlock_baslat(&izleyici, &cfg) != 0) {
        fprintf(stderr, "Deadlock izleyici baslatilamadi!\n");
        return 1;
    }

    /* Simüle edilen döngüsel bekleme: C3 (A tutar, B bekler) <-> C4 (B tutar, A bekler) */
    printf("\n--- Deadlock Simulasyonu Basliyor ---\n");
    deadlock_kilit_alindi(&izleyici, c3_idx, buf_a);
    deadlock_kilit_alindi(&izleyici, c4_idx, buf_b);
    deadlock_bekleme_bildir(&izleyici, c3_idx, buf_b);
    deadlock_bekleme_bildir(&izleyici, c4_idx, buf_a);

    /* Bloke süresinin birikmesi için 120 ms bekle */
    struct timespec bekle = { .tv_sec = 0, .tv_nsec = 120000000L };
    nanosleep(&bekle, NULL);

    int ilk_tespit = deadlock_kontrol_et(&izleyici, 100);
    int ikinci_tespit = deadlock_kontrol_et(&izleyici, 100);
    int toplam = deadlock_tespit_sayisi_getir(&izleyici);
    int benzersiz = deadlock_benzersiz_sayisi_getir(&izleyici);

    /* Kilitleri serbest bırak ve aktif deadlock bayrağının sıfırlandığını doğrula */
    deadlock_bekleme_iptal(&izleyici, c3_idx, buf_b);
    deadlock_bekleme_iptal(&izleyici, c4_idx, buf_a);
    deadlock_kilit_birakildi(&izleyici, c3_idx, buf_a);
    deadlock_kilit_birakildi(&izleyici, c4_idx, buf_b);
    int cozuldu_mu = (deadlock_kontrol_et(&izleyici, 100) == 0);

    deadlock_rapor_yazdir(&izleyici);
    deadlock_temizle(&izleyici);

    if (ilk_tespit == 1 && ikinci_tespit == 1 && toplam == 2 &&
        benzersiz == 1 && cozuldu_mu) {
        printf("\n[BASARILI] Tum deadlock birim testleri gecti.\n");
        return 0;
    }

    fprintf(stderr, "\n[BASARISIZ] Beklenen: tespit=2, benzersiz=1, cozuldu=1\n");
    return 1;
}
