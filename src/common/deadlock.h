#ifndef DEADLOCK_H
#define DEADLOCK_H

#include "parser.h"
#include <pthread.h>
#include <time.h>

/* Bir kaynağa (tampon/kilit) ait izleme bilgisi */
typedef struct {
    int sahip_thread_idx;      /* Kilidi şu an tutan thread indeksi (-1 ise boşta) */
    int cekisme_sayisi;        /* Bu kaynak için yaşanan bekleme/çekişme adedi */
} KaynakDurum;

/* Bir iş parçacığına ait izleme bilgisi */
typedef struct {
    char isim[MAX_ISIM_UZUNLUK]; /* Thread adı (ör: P1, C3) */
    int beklenen_kaynak_idx;     /* Beklediği kaynağın indeksi (-1 ise beklemiyor) */
    struct timespec bekleme_bas; /* Beklemeye başladığı monoton zaman */
    double toplam_bloke_ms;      /* Toplam bloke kalma süresi (ms) */
    int bloke_mi;                /* 1 ise geçerli bir bekleme süresi ölçülüyor */
} ThreadIzleme;

/* Deadlock tespit modülünün ana yapısı */
typedef struct {
    pthread_mutex_t ic_kilit;                /* İzleme verilerini koruyan mutex */
    int kilit_hazir;                         /* 1 ise ic_kilit başlatılmıştır */
    int kaynak_sayisi;                       /* Toplam kaynak (tampon) sayısı */
    int thread_sayisi;                       /* Toplam iş parçacığı sayısı */
    KaynakDurum kaynaklar[MAX_TAMPON];       /* Kaynak durumları */
    ThreadIzleme threadler[MAX_THREAD];      /* Thread durumları */
    int tespit_edilen_deadlock;              /* Toplam deadlock kontrol tespit sayısı */
    int benzersiz_deadlock_sayisi;           /* Tekil (benzersiz) deadlock olay sayısı */
    int deadlock_aktif_mi;                   /* 1: aynı deadlock sürüyor, 0: aktif değil */
} DeadlockIzleyici;

/* İzleyiciyi başlangıç durumuna getirir. Başarıda 0, hatada -1 döndürür. */
int deadlock_baslat(DeadlockIzleyici *izleyici, const SistemConfig *config);

/* Bir thread'in kaynağa erişmek için beklemeye başladığını bildirir. */
void deadlock_bekleme_bildir(DeadlockIzleyici *izleyici, int thread_idx, int kaynak_idx);

/* Kilit alınamadan sonlanan (ör. kapanış) bir beklemeyi grafikten temizler. */
void deadlock_bekleme_iptal(DeadlockIzleyici *izleyici, int thread_idx, int kaynak_idx);

/* Bir thread'in kaynak kilidini başarıyla aldığını bildirir. */
void deadlock_kilit_alindi(DeadlockIzleyici *izleyici, int thread_idx, int kaynak_idx);

/* Bir thread'in kaynak kilidini bıraktığını bildirir. */
void deadlock_kilit_birakildi(DeadlockIzleyici *izleyici, int thread_idx, int kaynak_idx);

/*
 * Wait-for Graph üzerinde DFS ile döngüsel bekleme arar.
 * Deadlock varsa 1 döndürür ve döngüyü ekrana yazdırır; yoksa 0 döndürür.
 */
int deadlock_kontrol_et(DeadlockIzleyici *izleyici, int esik_ms);

/* Toplam deadlock tespit sayısını kilit korumalı döndürür. Hatada -1. */
int deadlock_tespit_sayisi_getir(DeadlockIzleyici *izleyici);

/* Benzersiz (unique) deadlock olay sayısını kilit korumalı döndürür. Hatada -1. */
int deadlock_benzersiz_sayisi_getir(DeadlockIzleyici *izleyici);

/* Belirli bir kaynağın çekişme sayısını kilit korumalı döndürür. Hatada -1. */
int deadlock_cekisme_getir(DeadlockIzleyici *izleyici, int kaynak_idx);

/* Tüm bloke sürelerini, kaynak çekişmelerini ve deadlock sayılarını özetler. */
void deadlock_rapor_yazdir(DeadlockIzleyici *izleyici);

/* İzleyiciye ait iç kaynakları (mutex) temizler. */
void deadlock_temizle(DeadlockIzleyici *izleyici);

#endif /* DEADLOCK_H */
