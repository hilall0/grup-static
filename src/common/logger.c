#define _POSIX_C_SOURCE 200809L
#include "logger.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

struct Logger {
    FILE *dosya;
    pthread_mutex_t kilit;
    struct timespec baslangic;
};

static const char *const olaylar[] = {
    [LOG_URETIM] = "URETIM",
    [LOG_TUKETIM] = "TUKETIM",
    [LOG_KILIT_ALMA] = "KILIT_ALMA",
    [LOG_KILIT_BIRAKMA] = "KILIT_BIRAKMA",
    [LOG_BEKLEME] = "BEKLEME",
    [LOG_DEADLOCK] = "DEADLOCK",
    [LOG_BILGI] = "BILGI",
    [LOG_HATA] = "HATA"
};

/* Dosyayı sıfırlamadan önce belleği ve kilidi hazırlar.
 * Zamanın başlangıcını dosya açıldıktan sonra alır. Her hata
 * yolunda o ana kadar edinilmiş kaynakları bırakıp NULL döner. */
Logger *logger_baslat(const char *dosya_yolu)
{
    if (!dosya_yolu) return NULL;

    Logger *logger = malloc(sizeof *logger);
    if (!logger) return NULL;
    if (pthread_mutex_init(&logger->kilit, NULL) != 0) {
        free(logger);
        return NULL;
    }
    logger->dosya = fopen(dosya_yolu, "w");
    if (!logger->dosya ||
        clock_gettime(CLOCK_MONOTONIC, &logger->baslangic) != 0) {
        if (logger->dosya) fclose(logger->dosya);
        pthread_mutex_destroy(&logger->kilit);
        free(logger);
        return NULL;
    }
    return logger;
}

/* Kilit altında tek bir alan yazar. Eksik adları tireyle gösterir.
 * Satır sonlarını boşluğa çevirerek bir olayın birden fazla kayıt
 * gibi görünmesini önler. İlk yazma hatasında -1 döner. */
static int alan_yaz(FILE *dosya, const char *metin)
{
    if (!metin) metin = "-";
    for (; *metin; ++metin) {
        int c = (*metin == '\n' || *metin == '\r') ? ' ' : *metin;
        if (fputc(c, dosya) == EOF) return -1;
    }
    return 0;
}

/* Zaman damgasını ve tüm alanları aynı kilit altında işler.
 * Böylece dosyadaki sıra monoton zaman sırasını izler. Her satırı
 * diske yazmak üzere akıştan aktarır ve yazma hatasını çağırana
 * bildirir. Saat veya dosya hatasında da kilidi bırakır. */
int logger_yaz(Logger *logger, LogOlay olay, const char *thread_adi,
               const char *tampon_adi, const char *mesaj)
{
    if (!logger || !mesaj || (unsigned)olay >= sizeof olaylar / sizeof *olaylar)
        return -1;
    if (pthread_mutex_lock(&logger->kilit) != 0) return -1;

    int sonuc = -1;
    struct timespec simdi;
    FILE *f = logger->dosya;
    if (clock_gettime(CLOCK_MONOTONIC, &simdi) == 0 && !ferror(f)) {
        double ms = (simdi.tv_sec - logger->baslangic.tv_sec) * 1000.0
                  + (simdi.tv_nsec - logger->baslangic.tv_nsec) / 1e6;
        if (fprintf(f, "[%.3f ms] [%s] [", ms, olaylar[olay]) >= 0 &&
            alan_yaz(f, thread_adi) == 0 && fputs("] [", f) >= 0 &&
            alan_yaz(f, tampon_adi) == 0 && fputs("] ", f) >= 0 &&
            alan_yaz(f, mesaj) == 0 && fputc('\n', f) != EOF && fflush(f) == 0)
            sonuc = 0;
    }
    return pthread_mutex_unlock(&logger->kilit) == 0 ? sonuc : -1;
}

/* Yazıcılar sonlandıktan sonra çağrılır. Önceki akış hatalarını ve
 * fclose sırasında oluşan hataları korur. Kapatma başarısız olsa
 * bile kilidi ve belleği bırakır. Nesne yeniden kullanılamaz. */
int logger_kapat(Logger *logger)
{
    if (!logger) return -1;
    int hata = ferror(logger->dosya);
    if (fclose(logger->dosya) != 0) hata = 1;
    if (pthread_mutex_destroy(&logger->kilit) != 0) hata = 1;
    free(logger);
    return hata ? -1 : 0;
}
