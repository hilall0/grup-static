#include "utils.h"
#include <stdio.h>

void *uretici_calistir(void *arg) {
    /* İş parçacığı argüman ve bağlam doğrulaması */
    if (!arg) return NULL;
    ThreadArg *targ = (ThreadArg *)arg;
    OrtakBaglam *baglam = targ->baglam;
    int idx = targ->thread_idx;
    if (!baglam || !baglam->config || !baglam->tamponlar || !baglam->calisiyor) {
        return NULL;
    }
    if (idx < 0 || idx >= baglam->config->thread_sayisi) {
        return NULL;
    }

    const IsParcacigiAyar *ayar = &baglam->config->threadler[idx];
    int sayac = 1;

    while (atomic_load(baglam->calisiyor)) {
        int veri = sayac++;

        /* Zincir iş parçacığı (ör: B>C3>A) önce girdi tamponundan alır */
        if (ayar->tur == THREAD_ZINCIR) {
            if (ayar->girdi_tampon_idx < 0 ||
                ayar->girdi_tampon_idx >= baglam->config->tampon_sayisi) {
                break;
            }
            if (tampon_al(&baglam->tamponlar[ayar->girdi_tampon_idx],
                          &veri, idx, baglam) != 0) {
                break;
            }
            if (baglam->metrik) {
                if (metrics_tuketim_kaydet(baglam->metrik, idx) != 0) {
                    /* Metrik kaydı başarısız olsa da akışı kesmeyelim */
                }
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
            if (ayar->cikti_tampon_idx >= baglam->config->tampon_sayisi) {
                break;
            }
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