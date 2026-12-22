#include "utils.h"
#include <stdio.h>

void *uretici_calistir(void *arg) {
    ThreadArg *targ = (ThreadArg *)arg;
    OrtakBaglam *baglam = targ->baglam;
    int idx = targ->thread_idx;
    const IsParcacigiAyar *ayar = &baglam->config->threadler[idx];
    int sayac = 1;

    while (atomic_load(baglam->calisiyor)) {
        int veri = sayac++;

        /* Zincir iş parçacığı (ör: B>C3>A) önce girdi tamponundan alır */
        if (ayar->tur == THREAD_ZINCIR) {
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
                snprintf(msg, sizeof(msg), "Ara tuketim deger=%d", veri);
                logger_yaz(baglam->logger, LOG_TUKETIM, ayar->isim,
                           baglam->config->tamponlar[ayar->girdi_tampon_idx].isim,
                           msg);
            }
        }

        if (ayar->cikti_tampon_idx >= 0) {
            int islenen = (ayar->tur == THREAD_ZINCIR) ? (veri + 1) : veri;
            if (tampon_ekle(&baglam->tamponlar[ayar->cikti_tampon_idx],
                            islenen, idx, baglam) != 0) {
                break;
            }
        }

        if (ayar->sure_ms > 0) {
            if (ms_bekle_kontrollu(ayar->sure_ms, baglam->calisiyor) != 0) {
                break;
            }
        }
    }
    return NULL;
}
