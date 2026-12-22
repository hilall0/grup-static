#ifndef GRUP_LOGGER_H
#define GRUP_LOGGER_H

typedef struct Logger Logger;

typedef enum {
    LOG_URETIM, LOG_TUKETIM, LOG_KILIT_ALMA, LOG_KILIT_BIRAKMA,
    LOG_BEKLEME, LOG_DEADLOCK, LOG_BILGI, LOG_HATA
} LogOlay;

/* Deney dosyasını yazma modunda açar (eski içeriği siler).
 * İç mutex'i ve CLOCK_MONOTONIC başlangıcını hazırlar.
 * Başarıda yeni nesneyi, hata durumunda NULL döndürür. */
Logger *logger_baslat(const char *dosya_yolu);

/* Başlangıçtan geçen ms, olay, adlar ve mesajı tek satıra yazar.
 * Eş zamanlı çağrıları iç mutex ile sıralar. Adlar NULL olabilir.
 * Mesaj çağrı boyunca geçerli olmalıdır. Başarıda 0, hatada -1 döner.
 * Dosya erişimi bekletebilir. Tampon kilidi dışında çağırın. */
int logger_yaz(Logger *logger, LogOlay olay, const char *thread_adi,
               const char *tampon_adi, const char *mesaj);

/* Tüm yazıcılar durduktan sonra bir kez çağırın. Yazma tamponunu dosyaya aktarıp dosyayı
 * kapatır ve nesneyi serbest bırakır. Başarıda 0, yazma veya kapatma
 * hatasında -1 döner. Her iki durumda da işaretçi geçersizleşir. */
int logger_kapat(Logger *logger);

#endif
