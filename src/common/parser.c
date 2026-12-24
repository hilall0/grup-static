#include "parser.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Satır sonu/başı boşlukları ve '//' ile başlayan yorumları temizler. */
static void satiri_temizle(char *satir) {
    char *yorum = strstr(satir, "//");
    if (yorum != NULL) {
        *yorum = '\0';
    }

    size_t len = strlen(satir);
    while (len > 0 && isspace((unsigned char)satir[len - 1])) {
        satir[len - 1] = '\0';
        len--;
    }

    char *bas = satir;
    while (*bas != '\0' && isspace((unsigned char)*bas)) {
        bas++;
    }
    if (bas != satir) {
        memmove(satir, bas, strlen(bas) + 1);
    }
}

/* [bas, son) aralığındaki tanımlayıcıyı kırpar; boşluk veya taşma varsa -1 döner. */
static int parca_kopyala(const char *bas, const char *son,
                         char hedef[MAX_ISIM_UZUNLUK]) {
    while (bas < son && isspace((unsigned char)*bas)) bas++;
    while (son > bas && isspace((unsigned char)son[-1])) son--;

    size_t uz = (size_t)(son - bas);
    if (uz == 0 || uz >= MAX_ISIM_UZUNLUK) return -1;

    memcpy(hedef, bas, uz);
    hedef[uz] = '\0';
    for (size_t i = 0; i < uz; i++) {
        if (isspace((unsigned char)hedef[i])) return -1;
    }
    return 0;
}

/* Yalnızca tam ve taşmasız bir tamsayı değerini ayrıştırır. */
static int tam_sayi_coz(const char *bas, const char *son, int *cikti) {
    char tampon[32];
    while (bas < son && isspace((unsigned char)*bas)) bas++;
    while (son > bas && isspace((unsigned char)son[-1])) son--;

    size_t uz = (size_t)(son - bas);
    if (uz == 0 || uz >= sizeof(tampon)) return -1;
    memcpy(tampon, bas, uz);
    tampon[uz] = '\0';

    if (!isdigit((unsigned char)tampon[0]) && tampon[0] != '+' && tampon[0] != '-') {
        return -1;
    }

    errno = 0;
    char *bitis = NULL;
    long deger = strtol(tampon, &bitis, 10);
    if (errno != 0 || bitis == tampon || *bitis != '\0' ||
        deger < INT_MIN || deger > INT_MAX) {
        return -1;
    }
    *cikti = (int)deger;
    return 0;
}

/* İsimlere göre thread indeksini bulur; yoksa -1 döndürür. */
static int thread_indeks_bul(const SistemConfig *config, const char *isim) {
    for (int i = 0; i < config->thread_sayisi; i++) {
        if (strcmp(config->threadler[i].isim, isim) == 0) {
            return i;
        }
    }
    return -1;
}

/* Yeni thread ekler; aynı isim zaten tanımlıysa çift tanım hatası için -1 döner. */
static int yeni_thread_ekle(SistemConfig *config, const char *isim, int satir_no) {
    if (tampon_indeks_bul(config, isim) != -1) {
        fprintf(stderr, "[PARSER HATA] Thread adi tampon adiyla cakisti (satir %d): %s\n",
                satir_no, isim);
        return -1;
    }
    if (thread_indeks_bul(config, isim) != -1) {
        fprintf(stderr, "[PARSER HATA] Ayni thread birden fazla kez tanimlandi (satir %d): %s\n",
                satir_no, isim);
        return -1;
    }
    if (config->thread_sayisi >= MAX_THREAD) {
        fprintf(stderr, "[PARSER HATA] Maksimum thread sayisi (%d) asildi!\n", MAX_THREAD);
        return -1;
    }

    int idx = config->thread_sayisi++;
    snprintf(config->threadler[idx].isim, sizeof(config->threadler[idx].isim), "%s", isim);
    config->threadler[idx].girdi_tampon_idx = -1;
    config->threadler[idx].cikti_tampon_idx = -1;
    config->threadler[idx].sure_ms = 0;
    config->threadler[idx].tur = THREAD_URETICI;
    return idx;
}

int tampon_indeks_bul(const SistemConfig *config, const char *isim) {
    if (!config || !isim) return -1;
    for (int i = 0; i < config->tampon_sayisi; i++) {
        if (strcmp(config->tamponlar[i].isim, isim) == 0) {
            return i;
        }
    }
    return -1;
}

int config_yukle(const char *dosya_yolu, SistemConfig *config) {
    if (!dosya_yolu || !config) return -1;

    FILE *fp = fopen(dosya_yolu, "r");
    if (fp == NULL) {
        fprintf(stderr, "[PARSER HATA] Dosya acilamadi: %s\n", dosya_yolu);
        return -1;
    }

    memset(config, 0, sizeof(*config));

    char satir[256];
    int satir_no = 0;

    while (fgets(satir, sizeof(satir), fp) != NULL) {
        satir_no++;
        if (strchr(satir, '\n') == NULL && !feof(fp)) {
            fprintf(stderr, "[PARSER HATA] Satir cok uzun (satir %d)\n", satir_no);
            fclose(fp);
            return -1;
        }

        satiri_temizle(satir);
        if (satir[0] == '\0') continue;

        /* 1) Tampon tanımı: örnek A[22] */
        if (strchr(satir, '[') != NULL || strchr(satir, ']') != NULL) {
            char *ac = strchr(satir, '[');
            char *kapa = strchr(satir, ']');
            char isim[MAX_ISIM_UZUNLUK];
            int boyut = 0;

            if (!ac || !kapa || kapa <= ac || kapa[1] != '\0' ||
                strchr(ac + 1, '[') != NULL || strchr(ac + 1, ']') != kapa ||
                parca_kopyala(satir, ac, isim) != 0 ||
                tam_sayi_coz(ac + 1, kapa, &boyut) != 0 || boyut <= 0) {
                fprintf(stderr, "[PARSER HATA] Gecersiz tampon tanimi (satir %d): %s\n",
                        satir_no, satir);
                fclose(fp);
                return -1;
            }
            if (tampon_indeks_bul(config, isim) != -1) {
                fprintf(stderr, "[PARSER HATA] Ayni tampon birden fazla kez tanimlandi (satir %d): %s\n",
                        satir_no, isim);
                fclose(fp);
                return -1;
            }
            if (config->tampon_sayisi >= MAX_TAMPON) {
                fprintf(stderr, "[PARSER HATA] Maksimum tampon sayisi asildi (satir %d)\n", satir_no);
                fclose(fp);
                return -1;
            }
            snprintf(config->tamponlar[config->tampon_sayisi].isim,
                     sizeof(config->tamponlar[config->tampon_sayisi].isim), "%s", isim);
            config->tamponlar[config->tampon_sayisi].boyut = boyut;
            config->tampon_sayisi++;
            continue;
        }

        /* 2) Bağlantı tanımı: P1>A, A>C1 veya B>C3>A */
        if (strchr(satir, '>') != NULL) {
            char *ok1 = strchr(satir, '>');
            char *ok2 = strchr(ok1 + 1, '>');
            const char *son = satir + strlen(satir);
            char p1[MAX_ISIM_UZUNLUK], p2[MAX_ISIM_UZUNLUK], p3[MAX_ISIM_UZUNLUK];

            if (ok2 != NULL) {
                if (strchr(ok2 + 1, '>') != NULL ||
                    parca_kopyala(satir, ok1, p1) != 0 ||
                    parca_kopyala(ok1 + 1, ok2, p2) != 0 ||
                    parca_kopyala(ok2 + 1, son, p3) != 0) {
                    fprintf(stderr, "[PARSER HATA] Gecersiz zincir baglantisi (satir %d): %s\n",
                            satir_no, satir);
                    fclose(fp);
                    return -1;
                }
                int g_idx = tampon_indeks_bul(config, p1);
                int c_idx = tampon_indeks_bul(config, p3);
                if (g_idx == -1 || c_idx == -1) {
                    fprintf(stderr, "[PARSER HATA] Tanimsiz tampon (satir %d): %s\n",
                            satir_no, satir);
                    fclose(fp);
                    return -1;
                }
                int t_idx = yeni_thread_ekle(config, p2, satir_no);
                if (t_idx == -1) {
                    fclose(fp);
                    return -1;
                }
                config->threadler[t_idx].tur = THREAD_ZINCIR;
                config->threadler[t_idx].girdi_tampon_idx = g_idx;
                config->threadler[t_idx].cikti_tampon_idx = c_idx;
            } else {
                if (parca_kopyala(satir, ok1, p1) != 0 ||
                    parca_kopyala(ok1 + 1, son, p2) != 0) {
                    fprintf(stderr, "[PARSER HATA] Gecersiz baglanti (satir %d): %s\n",
                            satir_no, satir);
                    fclose(fp);
                    return -1;
                }
                int p1_tampon = tampon_indeks_bul(config, p1);
                int p2_tampon = tampon_indeks_bul(config, p2);

                if (p1_tampon == -1 && p2_tampon != -1) {
                    int t_idx = yeni_thread_ekle(config, p1, satir_no);
                    if (t_idx == -1) {
                        fclose(fp);
                        return -1;
                    }
                    config->threadler[t_idx].tur = THREAD_URETICI;
                    config->threadler[t_idx].cikti_tampon_idx = p2_tampon;
                } else if (p1_tampon != -1 && p2_tampon == -1) {
                    int t_idx = yeni_thread_ekle(config, p2, satir_no);
                    if (t_idx == -1) {
                        fclose(fp);
                        return -1;
                    }
                    config->threadler[t_idx].tur = THREAD_TUKETICI;
                    config->threadler[t_idx].girdi_tampon_idx = p1_tampon;
                } else {
                    fprintf(stderr, "[PARSER HATA] Gecersiz baglanti (satir %d): %s\n",
                            satir_no, satir);
                    fclose(fp);
                    return -1;
                }
            }
            continue;
        }

        /* 3) Çalışma süresi (t:60) veya thread zamanlaması (P1:10, C1:10) */
        if (strchr(satir, ':') != NULL) {
            char *iki_nokta = strchr(satir, ':');
            char anahtar[MAX_ISIM_UZUNLUK];
            int deger = 0;

            if (strchr(iki_nokta + 1, ':') != NULL ||
                parca_kopyala(satir, iki_nokta, anahtar) != 0 ||
                tam_sayi_coz(iki_nokta + 1, satir + strlen(satir), &deger) != 0 ||
                deger < 0) {
                fprintf(stderr, "[PARSER HATA] Gecersiz ':' satiri (satir %d): %s\n",
                        satir_no, satir);
                fclose(fp);
                return -1;
            }
            if (strcmp(anahtar, "t") == 0) {
                if (deger <= 0) {
                    fprintf(stderr, "[PARSER HATA] Calisma suresi pozitif olmali (satir %d): %s\n",
                            satir_no, satir);
                    fclose(fp);
                    return -1;
                }
                config->calisma_suresi_sn = deger;
            } else {
                int t_idx = thread_indeks_bul(config, anahtar);
                if (t_idx == -1) {
                    fprintf(stderr, "[PARSER HATA] Zamanlamasi verilen thread bulunamadi (satir %d): %s\n",
                            satir_no, anahtar);
                    fclose(fp);
                    return -1;
                }
                config->threadler[t_idx].sure_ms = deger;
            }
            continue;
        }

        fprintf(stderr, "[PARSER HATA] Taninmayan satir (satir %d): %s\n", satir_no, satir);
        fclose(fp);
        return -1;
    }

    int okuma_hatasi = ferror(fp);
    fclose(fp);
    if (okuma_hatasi) {
        fprintf(stderr, "[PARSER HATA] Dosya okuma hatasi: %s\n", dosya_yolu);
        return -1;
    }

    if (config->tampon_sayisi < 1) {
        fprintf(stderr, "[PARSER HATA] Yapilandirmada en az 1 tampon olmali.\n");
        return -1;
    }
    if (config->thread_sayisi < 3) {
        fprintf(stderr, "[PARSER HATA] Yapilandirmada en az 3 is parcacigi olmali (bulunan: %d)\n",
                config->thread_sayisi);
        return -1;
    }
    if (config->calisma_suresi_sn <= 0) {
        fprintf(stderr, "[PARSER UYARI] Calisma suresi (t) belirtilmedi; varsayilan 60 sn kullanilacak.\n");
    }
    return 0;
}

void config_yazdir(const SistemConfig *config) {
    if (!config) return;
    printf("=== SISTEM YAPILANDIRMASI ===\n");
    printf("Calisma Suresi: %d saniye\n", config->calisma_suresi_sn);
    printf("Tamponlar (%d):\n", config->tampon_sayisi);
    for (int i = 0; i < config->tampon_sayisi; i++) {
        printf("  - %s[%d]\n", config->tamponlar[i].isim, config->tamponlar[i].boyut);
    }
    printf("Is Parcaciklari (%d):\n", config->thread_sayisi);
    for (int i = 0; i < config->thread_sayisi; i++) {
        const IsParcacigiAyar *t = &config->threadler[i];
        const char *tur_str = (t->tur == THREAD_URETICI) ? "URETICI" :
                              (t->tur == THREAD_TUKETICI) ? "TUKETICI" : "ZINCIR";
        printf("  - %s (%s) | sure: %d ms | girdi: %s | cikti: %s\n",
               t->isim, tur_str, t->sure_ms,
               (t->girdi_tampon_idx >= 0) ? config->tamponlar[t->girdi_tampon_idx].isim : "-",
               (t->cikti_tampon_idx >= 0) ? config->tamponlar[t->cikti_tampon_idx].isim : "-");
    }
    printf("=============================\n");
}
