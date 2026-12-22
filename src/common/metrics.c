#define _POSIX_C_SOURCE 200809L
#include "metrics.h"

#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <time.h>

typedef struct {
    ThreadTuru tur;
    bool bekliyor;
    BeklemeTuru bekleme_turu;
    struct timespec baslangic;
} ThreadDurumu;

struct PerformansMetrik {
    pthread_mutex_t kilit;
    struct timespec baslangic;
    bool bitti;
    ThreadDurumu threadler[MAX_THREAD];
    PerformansRaporu veriler;
};

/* Monoton saatten alınan iki anın farkını saniye olarak verir.
 * Önce tam sayı farklarını alarak uzun çalışma sürelerinde de
 * kısa beklemelerin hassasiyetini korur. */
static double sure_sn(struct timespec bas, struct timespec son)
{
    return (son.tv_sec - bas.tv_sec) + (son.tv_nsec - bas.tv_nsec) / 1e9;
}

/* Yapılandırmadan yalnızca işçi sayısını ve türlerini kopyalar.
 * Sıfırlanmış sayaçlarla başlar. Kilit veya saat hazırlanamazsa
 * edinilen kaynakları geri verir ve NULL döner. */
PerformansMetrik *metrics_baslat(const SistemConfig *config)
{
    if (!config || config->thread_sayisi < 0 || config->thread_sayisi > MAX_THREAD)
        return NULL;

    PerformansMetrik *m = calloc(1, sizeof *m);
    if (!m) return NULL;
    m->veriler.thread_sayisi = config->thread_sayisi;
    for (int i = 0; i < config->thread_sayisi; ++i)
        m->threadler[i].tur = config->threadler[i].tur;

    if (pthread_mutex_init(&m->kilit, NULL) != 0) {
        free(m);
        return NULL;
    }
    if (clock_gettime(CLOCK_MONOTONIC, &m->baslangic) != 0) {
        metrics_temizle(m);
        return NULL;
    }
    return m;
}

/* Kayıt ile deney bitişinin yarışmasını önler. Başarıda kilidi
 * çağırana devreder. Geçersiz indeks veya kapalı deney için
 * kilit tutulmadan NULL döner. */
static ThreadDurumu *kayit_ac(PerformansMetrik *m, int i)
{
    if (!m || pthread_mutex_lock(&m->kilit) != 0) return NULL;
    if (m->bitti || i < 0 || i >= m->veriler.thread_sayisi) {
        pthread_mutex_unlock(&m->kilit);
        return NULL;
    }
    return &m->threadler[i];
}

/* Başarılı tüketimleri işçinin türüne göre tek bir sayaca ekler.
 * Zincirdeki ara işlemler nihai ürün sayısını artırmaz. Üretici
 * ve tanımsız türler sayaçları değiştirmeden hata döndürür. */
int metrics_tuketim_kaydet(PerformansMetrik *m, int i)
{
    ThreadDurumu *t = kayit_ac(m, i);
    if (!t) return -1;
    int sonuc = 0;
    if (t->tur == THREAD_ZINCIR) ++m->veriler.ara_tuketim;
    else if (t->tur == THREAD_TUKETICI) ++m->veriler.nihai_tuketim;
    else sonuc = -1;
    pthread_mutex_unlock(&m->kilit);
    return sonuc;
}

/* Yalnızca bildirilen mutex veya tampon beklemesini başlatır.
 * İşçi başına tek aralık tutulur. Tekrar bildirimde başlangıç
 * korunur. Normal uyku için bu işlev çağrılmamalıdır. */
int metrics_bekleme_baslat(PerformansMetrik *m, int i, BeklemeTuru tur)
{
    if (tur != BEKLEME_MUTEX && tur != BEKLEME_TAMPON_DOLU &&
        tur != BEKLEME_TAMPON_BOS) return -1;
    ThreadDurumu *t = kayit_ac(m, i);
    if (!t) return -1;
    int sonuc = -1;
    if (!t->bekliyor && clock_gettime(CLOCK_MONOTONIC, &t->baslangic) == 0) {
        t->bekleme_turu = tur;
        t->bekliyor = true;
        sonuc = 0;
    }
    pthread_mutex_unlock(&m->kilit);
    return sonuc;
}

/* Açık aralığı bir kez kapatır. Süreyi hem işçinin bloke süresine
 * hem de ortalamanın payına ekler. Saat okunamazsa bekleme açık
 * kalır. Eşleşmeyen bitiş çağrısı sayaçları değiştirmez. */
int metrics_bekleme_tamamla(PerformansMetrik *m, int i)
{
    ThreadDurumu *t = kayit_ac(m, i);
    if (!t) return -1;
    int sonuc = -1;
    struct timespec son;
    if (t->bekliyor && clock_gettime(CLOCK_MONOTONIC, &son) == 0) {
        double ms = sure_sn(t->baslangic, son) * 1000.0;
        m->veriler.bloke_ms[i] += ms;
        m->veriler.tamamlanan_bekleme_ms += ms;
        ++m->veriler.tamamlanan_bekleme;
        t->bekliyor = false;
        sonuc = 0;
    }
    pthread_mutex_unlock(&m->kilit);
    return sonuc;
}

/* Tek bir bitiş zamanı alarak bütün açık aralıkları o anda keser.
 * Bu süreler yalnızca bloke toplamlarına girer. Deadlock özetinden
 * süre alınmaz. Bilinmeyen olay sayısı ve sıklığı -1 kalır.
 * Geçersiz girdi veya saat hatasında rapora dokunmaz. Başarılı
 * bitişten sonra yeni kayıt ve ikinci bitiş kabul edilmez. */
int metrics_bitir(PerformansMetrik *m, const DeadlockOzeti *ozet,
                  PerformansRaporu *rapor)
{
    if (!m || !ozet || !rapor || ozet->tespit_sayisi < 0 ||
        ozet->benzersiz_olay_sayisi < -1) return -1;
    if (pthread_mutex_lock(&m->kilit) != 0) return -1;

    struct timespec son;
    if (m->bitti || clock_gettime(CLOCK_MONOTONIC, &son) != 0 ||
        sure_sn(m->baslangic, son) <= 0) {
        pthread_mutex_unlock(&m->kilit);
        return -1;
    }
    m->bitti = true;
    PerformansRaporu r = m->veriler;
    r.sure_sn = sure_sn(m->baslangic, son);
    for (int i = 0; i < r.thread_sayisi; ++i) {
        const ThreadDurumu *t = &m->threadler[i];
        if (t->bekliyor) {
            ++r.acik_bekleme;
            r.bloke_ms[i] += sure_sn(t->baslangic, son) * 1000.0;
        }
        r.toplam_bloke_ms += r.bloke_ms[i];
    }
    if (r.tamamlanan_bekleme)
        r.ortalama_bekleme_ms = r.tamamlanan_bekleme_ms / r.tamamlanan_bekleme;
    r.throughput_urun_sn = r.nihai_tuketim / r.sure_sn;
    r.deadlock_tespiti = ozet->tespit_sayisi;
    r.deadlock_tespit_sn = r.deadlock_tespiti / r.sure_sn;
    r.benzersiz_deadlock = ozet->benzersiz_olay_sayisi;
    r.deadlock_olay_sn = r.benzersiz_deadlock < 0 ? -1.0 :
                         r.benzersiz_deadlock / r.sure_sn;
    *rapor = r;
    pthread_mutex_unlock(&m->kilit);
    return 0;
}

/* Tüm işçiler ayrıldıktan sonra kilidi ve ölçüm belleğini bırakır.
 * NULL için işlem yapmaz. Dışarıya kopyalanan rapor geçerlidir. */
void metrics_temizle(PerformansMetrik *m)
{
    if (!m) return;
    pthread_mutex_destroy(&m->kilit);
    free(m);
}
