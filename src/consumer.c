#include "utils.h"
#include <stdio.h>

void *tuketici_calistir(void *arg) {
    ThreadArg *targ = (ThreadArg *)arg;
    OrtakBaglam *baglam = targ->baglam;
    int idx = targ->thread_idx;
    const IsParcacigiAyar *ayar = &baglam->config->threadler[idx];

    while (atomic_load(baglam->calisiyor)) {
        int veri = 0;
        if (ayar->girdi_tampon_idx < 0) break;

        if (tampon_al(&baglam->tamponlar[ayar->girdi_tampon_idx],
                      &veri, idx, baglam) != 0) {
            break;
        }

        if (baglam->metrik) {
            metrics_tuketim_kaydet(baglam->metrik, idx);
        }
        if (baglam->logger) {
            char msg[64];
            snprintf(msg, sizeof(msg), "Nihai tuketim deger=%d", veri);
            logger_yaz(baglam->logger, LOG_TUKETIM, ayar->isim,
                       baglam->config->tamponlar[ayar->girdi_tampon_idx].isim,
                       msg);
        }

        if (ayar->sure_ms > 0) {
            if (ms_bekle_kontrollu(ayar->sure_ms, baglam->calisiyor) != 0) {
                break;
            }
        }
    }
    return NULL;
}
