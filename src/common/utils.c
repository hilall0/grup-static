#define _POSIX_C_SOURCE 200809L
#include <semaphore.h>
#include "utils.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* sem_timedwait() POSIX gereği CLOCK_REALTIME bekler. */
static struct timespec gelecek_zaman_ms(int ek_ms) {
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        ts.tv_sec = 0;
        ts.tv_nsec = 0;
        return ts;
    }
    ts.tv_sec += ek_ms / 1000;
    ts.tv_nsec += (long)(ek_ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec += 1;
        ts.tv_nsec -= 1000000000L;
    }
    return ts;
}

int tampon_baslat(SinirliTampon *tampon, const char *isim, int kapasite) {
    if (!tampon || kapasite <= 0) return -1;

    memset(tampon, 0, sizeof(*tampon));
    snprintf(tampon->isim, sizeof(tampon->isim), "%s", isim ? isim : "T");
    tampon->kapasite = kapasite;
    tampon->veri = (int *)calloc((size_t)kapasite, sizeof(int));
    if (!tampon->veri) return -1;

    if (pthread_mutex_init(&tampon->kilit, NULL) != 0) {
        free(tampon->veri);
        tampon->veri = NULL;
        return -1;
    }
    if (sem_init(&tampon->bos_slot, 0, (unsigned int)kapasite) != 0) {
        pthread_mutex_destroy(&tampon->kilit);
        free(tampon->veri);
        tampon->veri = NULL;
        return -1;
    }
    if (sem_init(&tampon->dolu_slot, 0, 0) != 0) {
        sem_destroy(&tampon->bos_slot);
        pthread_mutex_destroy(&tampon->kilit);
        free(tampon->veri);
        tampon->veri = NULL;
        return -1;
    }
    atomic_init(&tampon->durdur, 0);
    return 0;
}

static int sem_bekle_sonlandirilabilir(sem_t *sem, atomic_int *durdur,
                                       const atomic_int *calisiyor) {
    while (!atomic_load(durdur) && atomic_load(calisiyor)) {
        struct timespec ts = gelecek_zaman_ms(25);
        int rc = sem_timedwait(sem, &ts);
        if (rc == 0) return 0;
        if (errno == EINTR) continue;
        if (errno == ETIMEDOUT) continue;
        return -1;
    }
    return -1;
}

int tampon_ekle(SinirliTampon *tampon, int deger, int thread_idx,
                OrtakBaglam *baglam) {
    if (!tampon || !baglam || !baglam->config || !baglam->calisiyor) return -1;
    if (atomic_load(&tampon->durdur) || !atomic_load(baglam->calisiyor)) return -1;

    const char *t_adi = baglam->config->threadler[thread_idx].isim;
    int t_idx_tampon = tampon_indeks_bul(baglam->config, tampon->isim);

    /* 1) Boş slot bekle (tampon kilidi dışında, deadlock grafiğine eklenmez) */
    if (sem_trywait(&tampon->bos_slot) != 0) {
        if (errno == EAGAIN) {
            if (atomic_load(&tampon->durdur) || !atomic_load(baglam->calisiyor)) {
                return -1;
            }
            if (baglam->metrik) {
                metrics_bekleme_baslat(baglam->metrik, thread_idx,
                                       BEKLEME_TAMPON_DOLU);
            }
            if (baglam->logger) {
                logger_yaz(baglam->logger, LOG_BEKLEME, t_adi, tampon->isim,
                           "Tampon dolu, bos slot bekleniyor");
            }
            if (sem_bekle_sonlandirilabilir(&tampon->bos_slot,
                                            &tampon->durdur,
                                            baglam->calisiyor) != 0) {
                return -1;
            }
            if (atomic_load(&tampon->durdur) || !atomic_load(baglam->calisiyor)) {
                sem_post(&tampon->bos_slot);
                return -1;
            }
            if (baglam->metrik) {
                metrics_bekleme_tamamla(baglam->metrik, thread_idx);
            }
        } else {
            return -1;
        }
    }

    if (atomic_load(&tampon->durdur) || !atomic_load(baglam->calisiyor)) {
        sem_post(&tampon->bos_slot);
        return -1;
    }

    /* 2) Mutex al (EBUSY ile gerçek hatayı ayır) */
    int trylock_rc = pthread_mutex_trylock(&tampon->kilit);
    if (trylock_rc != 0) {
        if (trylock_rc != EBUSY) {
            sem_post(&tampon->bos_slot);
            return -1;
        }
        if (atomic_load(&tampon->durdur) || !atomic_load(baglam->calisiyor)) {
            sem_post(&tampon->bos_slot);
            return -1;
        }
        if (baglam->metrik) {
            metrics_bekleme_baslat(baglam->metrik, thread_idx, BEKLEME_MUTEX);
        }
        if (baglam->deadlock && t_idx_tampon >= 0) {
            deadlock_bekleme_bildir(baglam->deadlock, thread_idx, t_idx_tampon);
        }
        if (baglam->logger) {
            logger_yaz(baglam->logger, LOG_BEKLEME, t_adi, tampon->isim,
                       "Mutex bekleniyor");
        }
        if (pthread_mutex_lock(&tampon->kilit) != 0) {
            if (baglam->deadlock && t_idx_tampon >= 0) {
                deadlock_bekleme_iptal(baglam->deadlock, thread_idx, t_idx_tampon);
            }
            sem_post(&tampon->bos_slot);
            return -1;
        }
        if (atomic_load(&tampon->durdur) || !atomic_load(baglam->calisiyor)) {
            if (baglam->deadlock && t_idx_tampon >= 0) {
                deadlock_bekleme_iptal(baglam->deadlock, thread_idx, t_idx_tampon);
            }
            pthread_mutex_unlock(&tampon->kilit);
            sem_post(&tampon->bos_slot);
            return -1;
        }
        if (baglam->metrik) {
            metrics_bekleme_tamamla(baglam->metrik, thread_idx);
        }
    }

    if (baglam->deadlock && t_idx_tampon >= 0) {
        deadlock_kilit_alindi(baglam->deadlock, thread_idx, t_idx_tampon);
    }

    if (atomic_load(&tampon->durdur) || !atomic_load(baglam->calisiyor)) {
        if (baglam->deadlock && t_idx_tampon >= 0) {
            deadlock_kilit_birakildi(baglam->deadlock, thread_idx, t_idx_tampon);
        }
        pthread_mutex_unlock(&tampon->kilit);
        if (baglam->logger) {
            logger_yaz(baglam->logger, LOG_KILIT_ALMA, t_adi, tampon->isim,
                       "Mutex alindi");
            logger_yaz(baglam->logger, LOG_KILIT_BIRAKMA, t_adi, tampon->isim,
                       "Mutex birakildi");
        }
        sem_post(&tampon->bos_slot);
        return -1;
    }

    /* Kritik bölge: sadece bellek yazımı */
    tampon->veri[tampon->son] = deger;
    tampon->son = (tampon->son + 1) % tampon->kapasite;
    tampon->eleman_sayisi++;

    if (baglam->deadlock && t_idx_tampon >= 0) {
        deadlock_kilit_birakildi(baglam->deadlock, thread_idx, t_idx_tampon);
    }
    pthread_mutex_unlock(&tampon->kilit);

    /* Kilit bırakıldıktan sonra loglama */
    if (baglam->logger) {
        char msg[64];
        logger_yaz(baglam->logger, LOG_KILIT_ALMA, t_adi, tampon->isim,
                   "Mutex alindi");
        logger_yaz(baglam->logger, LOG_KILIT_BIRAKMA, t_adi, tampon->isim,
                   "Mutex birakildi");
        snprintf(msg, sizeof(msg), "Uretilen deger=%d eklendi", deger);
        logger_yaz(baglam->logger, LOG_URETIM, t_adi, tampon->isim, msg);
    }

    /* 3) Dolu slot sayacını artır */
    sem_post(&tampon->dolu_slot);
    return 0;
}

int tampon_al(SinirliTampon *tampon, int *deger, int thread_idx,
              OrtakBaglam *baglam) {
    if (!tampon || !deger || !baglam || !baglam->config || !baglam->calisiyor) return -1;
    if (atomic_load(&tampon->durdur) || !atomic_load(baglam->calisiyor)) return -1;

    const char *t_adi = baglam->config->threadler[thread_idx].isim;
    int t_idx_tampon = tampon_indeks_bul(baglam->config, tampon->isim);

    /* 1) Dolu slot bekle (deadlock grafiğine eklenmez) */
    if (sem_trywait(&tampon->dolu_slot) != 0) {
        if (errno == EAGAIN) {
            if (atomic_load(&tampon->durdur) || !atomic_load(baglam->calisiyor)) {
                return -1;
            }
            if (baglam->metrik) {
                metrics_bekleme_baslat(baglam->metrik, thread_idx,
                                       BEKLEME_TAMPON_BOS);
            }
            if (baglam->logger) {
                logger_yaz(baglam->logger, LOG_BEKLEME, t_adi, tampon->isim,
                           "Tampon bos, veri bekleniyor");
            }
            if (sem_bekle_sonlandirilabilir(&tampon->dolu_slot,
                                            &tampon->durdur,
                                            baglam->calisiyor) != 0) {
                return -1;
            }
            if (atomic_load(&tampon->durdur) || !atomic_load(baglam->calisiyor)) {
                sem_post(&tampon->dolu_slot);
                return -1;
            }
            if (baglam->metrik) {
                metrics_bekleme_tamamla(baglam->metrik, thread_idx);
            }
        } else {
            return -1;
        }
    }

    if (atomic_load(&tampon->durdur) || !atomic_load(baglam->calisiyor)) {
        sem_post(&tampon->dolu_slot);
        return -1;
    }

    /* 2) Mutex al (EBUSY ile gerçek hatayı ayır) */
    int trylock_rc = pthread_mutex_trylock(&tampon->kilit);
    if (trylock_rc != 0) {
        if (trylock_rc != EBUSY) {
            sem_post(&tampon->dolu_slot);
            return -1;
        }
        if (atomic_load(&tampon->durdur) || !atomic_load(baglam->calisiyor)) {
            sem_post(&tampon->dolu_slot);
            return -1;
        }
        if (baglam->metrik) {
            metrics_bekleme_baslat(baglam->metrik, thread_idx, BEKLEME_MUTEX);
        }
        if (baglam->deadlock && t_idx_tampon >= 0) {
            deadlock_bekleme_bildir(baglam->deadlock, thread_idx, t_idx_tampon);
        }
        if (baglam->logger) {
            logger_yaz(baglam->logger, LOG_BEKLEME, t_adi, tampon->isim,
                       "Mutex bekleniyor");
        }
        if (pthread_mutex_lock(&tampon->kilit) != 0) {
            if (baglam->deadlock && t_idx_tampon >= 0) {
                deadlock_bekleme_iptal(baglam->deadlock, thread_idx, t_idx_tampon);
            }
            sem_post(&tampon->dolu_slot);
            return -1;
        }
        if (atomic_load(&tampon->durdur) || !atomic_load(baglam->calisiyor)) {
            if (baglam->deadlock && t_idx_tampon >= 0) {
                deadlock_bekleme_iptal(baglam->deadlock, thread_idx, t_idx_tampon);
            }
            pthread_mutex_unlock(&tampon->kilit);
            sem_post(&tampon->dolu_slot);
            return -1;
        }
        if (baglam->metrik) {
            metrics_bekleme_tamamla(baglam->metrik, thread_idx);
        }
    }

    if (baglam->deadlock && t_idx_tampon >= 0) {
        deadlock_kilit_alindi(baglam->deadlock, thread_idx, t_idx_tampon);
    }

    if (atomic_load(&tampon->durdur) || !atomic_load(baglam->calisiyor)) {
        if (baglam->deadlock && t_idx_tampon >= 0) {
            deadlock_kilit_birakildi(baglam->deadlock, thread_idx, t_idx_tampon);
        }
        pthread_mutex_unlock(&tampon->kilit);
        if (baglam->logger) {
            logger_yaz(baglam->logger, LOG_KILIT_ALMA, t_adi, tampon->isim,
                       "Mutex alindi");
            logger_yaz(baglam->logger, LOG_KILIT_BIRAKMA, t_adi, tampon->isim,
                       "Mutex birakildi");
        }
        sem_post(&tampon->dolu_slot);
        return -1;
    }

    *deger = tampon->veri[tampon->bas];
    tampon->bas = (tampon->bas + 1) % tampon->kapasite;
    tampon->eleman_sayisi--;

    if (baglam->deadlock && t_idx_tampon >= 0) {
        deadlock_kilit_birakildi(baglam->deadlock, thread_idx, t_idx_tampon);
    }
    pthread_mutex_unlock(&tampon->kilit);

    /* Kilit bırakıldıktan sonra loglama */
    if (baglam->logger) {
        logger_yaz(baglam->logger, LOG_KILIT_ALMA, t_adi, tampon->isim,
                   "Mutex alindi");
        logger_yaz(baglam->logger, LOG_KILIT_BIRAKMA, t_adi, tampon->isim,
                   "Mutex birakildi");
    }

    sem_post(&tampon->bos_slot);
    return 0;
}

void tampon_durdur(SinirliTampon *tampon) {
    if (!tampon) return;
    atomic_store(&tampon->durdur, 1);
    sem_post(&tampon->bos_slot);
    sem_post(&tampon->dolu_slot);
}

void tampon_temizle(SinirliTampon *tampon) {
    if (!tampon || !tampon->veri) return;
    sem_destroy(&tampon->bos_slot);
    sem_destroy(&tampon->dolu_slot);
    pthread_mutex_destroy(&tampon->kilit);
    free(tampon->veri);
    tampon->veri = NULL;
}

int ms_bekle_kontrollu(int sure_ms, const atomic_int *calisiyor) {
    int kalan = sure_ms;
    while (kalan > 0 && atomic_load(calisiyor)) {
        int adim = kalan > 20 ? 20 : kalan;
        struct timespec ts = {
            .tv_sec = adim / 1000,
            .tv_nsec = (long)(adim % 1000) * 1000000L
        };
        nanosleep(&ts, NULL);
        kalan -= adim;
    }
    return atomic_load(calisiyor) ? 0 : -1;
}
