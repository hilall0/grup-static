#ifndef GRUP_METRICS_H
#define GRUP_METRICS_H

#include "parser.h"
#include <stdint.h>

typedef struct PerformansMetrik PerformansMetrik;

typedef enum {
    BEKLEME_MUTEX,
    BEKLEME_TAMPON_DOLU,
    BEKLEME_TAMPON_BOS
} BeklemeTuru;

/* İzleyicinin deney sonundaki tutarlı sayaç kopyası.
 * Aynı döngü tekrar tespit edilebilir. Olay sayısı bilinmiyorsa -1. */
typedef struct {
    int tespit_sayisi;
    int benzersiz_olay_sayisi;
} DeadlockOzeti;

typedef struct {
    double sure_sn;
    uint64_t ara_tuketim, nihai_tuketim;
    double throughput_urun_sn;
    uint64_t tamamlanan_bekleme, acik_bekleme;
    double tamamlanan_bekleme_ms; /* Tamamlanan sürelerin toplamı */
    double ortalama_bekleme_ms;
    int thread_sayisi;
    double bloke_ms[MAX_THREAD]; /* Thread başına, açık süreler dahil */
    double toplam_bloke_ms;
    int deadlock_tespiti;
    double deadlock_tespit_sn;
    int benzersiz_deadlock;
    double deadlock_olay_sn; /* Olay sayısı bilinmiyorsa -1.0 */
} PerformansRaporu;

/* İşçiler başlamadan thread türlerini kopyalar, sayaçları sıfırlar
 * ve CLOCK_MONOTONIC ile ölçümü başlatır. Hatada NULL döner.
 * Kayıtlar ve bitiş aynı iç mutex ile sıralanır. Kayıt çağrıları
 * başarıda 0, geçersiz indeks, kapanmış deney veya hatada -1 döner. */
PerformansMetrik *metrics_baslat(const SistemConfig *config);

/* Başarıyla alınan her ürün için bir kez çağırın. THREAD_ZINCIR
 * ara, THREAD_TUKETICI nihai tüketimi artırır. Üretici reddedilir. */
int metrics_tuketim_kaydet(PerformansMetrik *metrik, int thread_idx);

/* Yalnızca çekişmeli mutex veya dolu/boş tampon yüzünden işçi
 * beklemeye girdiğinde monoton başlangıcı ve türü kaydeder.
 * Normal uyku ve hemen başarılı işlemler hariçtir. Geçersiz tür
 * veya ikinci başlangıç ilk kaydı değiştirmeden -1 döndürür.
 * Deadlock grafiğine kaynak bağımlılığı eklemez. */
int metrics_bekleme_baslat(PerformansMetrik *metrik, int thread_idx,
                           BeklemeTuru tur);

/* Kilit alındığında veya tampon koşulu sağlandığında açık aralığı
 * bir kez kapatır, süreyi ve tamamlanan adedi günceller. Koşul
 * değişmeden uyanmak beklemeyi bitirmez. Açık kayıt yoksa -1 döner.
 * Deneyi durdurmak için uyandırılan işçi bu işlevi çağırmaz. */
int metrics_bekleme_tamamla(PerformansMetrik *metrik, int thread_idx);

/* Durdurma uyarılarından önce bir kez çağırın. Ölçümü tek bir
 * monoton bitiş anında dondurur. Açık aralıkları o ana kadar
 * bloke sürelerine ekler. İzleyicinin sürelerini ayrıca eklemez.
 * Ortalama yalnız tamamlanan sürelerin toplamının adede bölümüdür
 * (adet sıfırsa 0). Nihai tüketim, tespit ve bilinen olay sayılarını
 * ayrı ayrı geçen saniyeye böler. Özet aynı deneyden gelmelidir.
 * Başarıda raporu doldurup 0, geçersiz süre veya hatada -1 döner. */
int metrics_bitir(PerformansMetrik *metrik, const DeadlockOzeti *ozet,
                  PerformansRaporu *rapor);

/* Tüm kullanıcılar durduktan sonra bir kez çağırın. İç mutex'i
 * ve nesneyi serbest bırakır. Çağırana ait rapor geçerli kalır. */
void metrics_temizle(PerformansMetrik *metrik);

#endif
