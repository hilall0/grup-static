#ifndef PARSER_H
#define PARSER_H

#define MAX_TAMPON 16        /* Desteklenen maksimum tampon sayısı */
#define MAX_THREAD 64        /* Desteklenen maksimum iş parçacığı sayısı */
#define MAX_ISIM_UZUNLUK 16  /* Tampon ve thread isim uzunluğu */

/* İş parçacığı türlerini belirten enum */
typedef enum {
    THREAD_URETICI = 0,       /* Sadece veri üreten (ör: P1>A) */
    THREAD_TUKETICI = 1,      /* Sadece veri tüketen (ör: A>C1) */
    THREAD_ZINCIR = 2         /* Hem tüketip hem üreten (ör: B>C3>A) */
} ThreadTuru;

/* Tek bir paylaşılan tamponun yapılandırma bilgisi */
typedef struct {
    char isim[MAX_ISIM_UZUNLUK]; /* Tampon adı (ör: "A", "B") */
    int boyut;                   /* Tampon kapasitesi */
} TamponAyar;

/* Tek bir üretici veya tüketici iş parçacığının yapılandırma bilgisi */
typedef struct {
    char isim[MAX_ISIM_UZUNLUK]; /* Thread kimliği (ör: "P1", "C3") */
    ThreadTuru tur;              /* Üretici / Tüketici / Zincir */
    int girdi_tampon_idx;        /* Tükettiği tamponun indeksi (yoksa -1) */
    int cikti_tampon_idx;        /* Ürettiği tamponun indeksi (yoksa -1) */
    int sure_ms;                 /* Üretim veya tüketim aralığı (ms) */
} IsParcacigiAyar;

/* Tüm sistemin yapılandırma dosyası özeti */
typedef struct {
    int calisma_suresi_sn;                  /* t:XX değeri (saniye) */
    int tampon_sayisi;                      /* Tanımlı tampon adedi */
    TamponAyar tamponlar[MAX_TAMPON];       /* Tampon listesi */
    int thread_sayisi;                      /* Tanımlı thread adedi */
    IsParcacigiAyar threadler[MAX_THREAD];  /* Thread listesi */
} SistemConfig;

/*
 * Verilen yapılandırma dosyasını okuyup config yapısını doldurur.
 * Başarılı olursa 0, hata durumunda -1 döndürür.
 */
int config_yukle(const char *dosya_yolu, SistemConfig *config);

/*
 * Tampon adına göre dizideki indeksini döndürür.
 * Bulunamazsa -1 döndürür.
 */
int tampon_indeks_bul(const SistemConfig *config, const char *isim);

/*
 * Yüklenen yapılandırmayı okunaklı biçimde terminale yazdırır.
 */
void config_yazdir(const SistemConfig *config);

#endif /* PARSER_H */
