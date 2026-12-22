#include <stdio.h>
#include <unistd.h>
#include "src/common/parser.h"
#include "src/common/deadlock.h"

int main(void) {
    SistemConfig cfg;
    if (config_yukle("configs/deney3_deadlock.cfg", &cfg) != 0) {
        printf("Config yukleme basarisiz!\n");
        return 1;
    }

    config_yazdir(&cfg);

    /* Deadlock izleyiciyi baslat */
    DeadlockIzleyici izleyici;
    deadlock_baslat(&izleyici, &cfg);

    /*
     * Simule edilen yapay kilitlenme (Circular Wait):
     * C3 (indeks 6) A'yi (0) tutarken B'yi (1) bekliyor.
     * C4 (indeks 7) B'yi (1) tutarken A'yi (0) bekliyor.
     */
    int c3_idx = 6;
    int c4_idx = 7;
    int buf_a = tampon_indeks_bul(&cfg, "A");
    int buf_b = tampon_indeks_bul(&cfg, "B");

    printf("\n--- Deadlock Simulasyonu Basliyor ---\n");
    deadlock_kilit_alindi(&izleyici, c3_idx, buf_a);
    deadlock_kilit_alindi(&izleyici, c4_idx, buf_b);

    deadlock_bekleme_bildir(&izleyici, c3_idx, buf_b);
    deadlock_bekleme_bildir(&izleyici, c4_idx, buf_a);

    /* Bloke suresini gormek icin kisa bekleme */
    usleep(120000); /* 120 ms */

    /* Kontrol et: C3 <-> C4 dongusu yakalanmali */
    deadlock_kontrol_et(&izleyici, 100);

    /* Kilitleri birak ve raporu yazdir */
    deadlock_kilit_alindi(&izleyici, c3_idx, buf_b);
    deadlock_kilit_alindi(&izleyici, c4_idx, buf_a);
    deadlock_kilit_birakildi(&izleyici, c3_idx, buf_a);
    deadlock_kilit_birakildi(&izleyici, c4_idx, buf_b);

    deadlock_rapor_yazdir(&izleyici);
    deadlock_temizle(&izleyici);

    return 0;
}
