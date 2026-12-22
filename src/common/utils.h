#ifndef UTILS_H
#define UTILS_H

#include "parser.h"
#include "logger.h"
#include "metrics.h"
#include "deadlock.h"
#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stdint.h>

/* Paylaşılan sınırlı tampon (bounded buffer) yapısı */
typedef struct {
    char isim[MAX_ISIM_UZUNLUK]; /* Tampon adı (ör: "A", "B") */
    int kapasite;                /* Maksimum eleman sayısı */
    int *veri;                   /* Dinamik dairesel dizi */
    int bas;                     /* Okuma (pop) indeksi */
    int son;                     /* Yazma (push) indeksi */
    int eleman_sayisi;           /* Anlık eleman sayısı */
    pthread_mutex_t kilit;       /* Tampon kritik bölge mutex'i */
    sem_t bos_slot;              /* Boş slot sayacı */
    sem_t dolu_slot;             /* Dolu slot sayacı */
    atomic_int durdur;           /* 1 ise bekleyen işlemleri sonlandır */
} SinirliTampon;

/* İş parçacıklarına geçirilen ortak bağlam */
typedef struct {
    const SistemConfig *config;
    SinirliTampon *tamponlar;
    Logger *logger;
    PerformansMetrik *metrik;
    DeadlockIzleyici *deadlock;
    atomic_int *calisiyor;
} OrtakBaglam;

/* Tek bir iş parçacığının argümanları */
typedef struct {
    int thread_idx;
    OrtakBaglam *baglam;
} ThreadArg;

/* Tamponu başlatır; başarılıysa 0, hatada -1 döndürür. */
int tampon_baslat(SinirliTampon *tampon, const char *isim, int kapasite);

/* Tampona veri ekler (gerekirse bekler). Başarıda 0, iptal/hatada -1. */
int tampon_ekle(SinirliTampon *tampon, int deger, int thread_idx,
                OrtakBaglam *baglam);

/* Tampondan veri alır (gerekirse bekler). Başarıda 0, iptal/hatada -1. */
int tampon_al(SinirliTampon *tampon, int *deger, int thread_idx,
              OrtakBaglam *baglam);

/* Bekleyen semaforları uyandırır. */
void tampon_durdur(SinirliTampon *tampon);

/* Tampon kaynaklarını serbest bırakır. */
void tampon_temizle(SinirliTampon *tampon);

/* Milisaniye cinsinden kesintiye uğrayabilen bekleme (durdurma kontrollü). */
int ms_bekle_kontrollu(int sure_ms, const atomic_int *calisiyor);

/* Üretici ve zincir (THREAD_URETICI / THREAD_ZINCIR) iş parçacığı girişi */
void *uretici_calistir(void *arg);

/* Tüketici (THREAD_TUKETICI) iş parçacığı girişi */
void *tuketici_calistir(void *arg);

#endif /* UTILS_H */
