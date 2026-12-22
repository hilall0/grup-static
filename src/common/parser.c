#include "parser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* Satır sonu/başı boşlukları ve '//' ile başlayan yorumları temizler */
static void satiri_temizle(char *satir) {
    /* Yorum başlangıcı varsa oradan kes */
    char *yorum = strstr(satir, "//");
    if (yorum != NULL) {
        *yorum = '\0';
    }

    /* Sondaki boşluk ve yeni satır karakterlerini sil */
    size_t len = strlen(satir);
    while (len > 0 && isspace((unsigned char)satir[len - 1])) {
        satir[len - 1] = '\0';
        len--;
    }

    /* Baştaki boşlukları sola kaydırarak temizle */
    char *bas = satir;
    while (*bas != '\0' && isspace((unsigned char)*bas)) {
        bas++;
    }
    if (bas != satir) {
        memmove(satir, bas, strlen(bas) + 1);
    }
}

/* İsimlere göre thread indeksini bulur; yoksa -1 döndürür */
static int thread_indeks_bul(const SistemConfig *config, const char *isim) {
    for (int i = 0; i < config->thread_sayisi; i++) {
        if (strcmp(config->threadler[i].isim, isim) == 0) {
            return i;
        }
    }
    return -1;
}

/* Yeni thread ekler veya mevcut olanın indeksini döndürür */
static int thread_getir_veya_ekle(SistemConfig *config, const char *isim) {
    int idx = thread_indeks_bul(config, isim);
    if (idx != -1) {
        return idx;
    }
    if (config->thread_sayisi >= MAX_THREAD) {
        fprintf(stderr, "[PARSER HATA] Maksimum thread sayisi (%d) asildi!\n", MAX_THREAD);
        return -1;
    }
    idx = config->thread_sayisi++;
    strncpy(config->threadler[idx].isim, isim, MAX_ISIM_UZUNLUK - 1);
    config->threadler[idx].isim[MAX_ISIM_UZUNLUK - 1] = '\0';
    config->threadler[idx].girdi_tampon_idx = -1;
    config->threadler[idx].cikti_tampon_idx = -1;
    config->threadler[idx].sure_ms = 0;
    config->threadler[idx].tur = THREAD_URETICI;
    return idx;
}

int tampon_indeks_bul(const SistemConfig *config, const char *isim) {
    for (int i = 0; i < config->tampon_sayisi; i++) {
        if (strcmp(config->tamponlar[i].isim, isim) == 0) {
            return i;
        }
    }
    return -1;
}

int config_yukle(const char *dosya_yolu, SistemConfig *config) {
    FILE *fp = fopen(dosya_yolu, "r");
    if (fp == NULL) {
        fprintf(stderr, "[PARSER HATA] Dosya acilamadi: %s\n", dosya_yolu);
        return -1;
    }

    /* Config yapısını sıfırla */
    memset(config, 0, sizeof(SistemConfig));

    char satir[256];
    int satir_no = 0;

    while (fgets(satir, sizeof(satir), fp) != NULL) {
        satir_no++;
        satiri_temizle(satir);

        /* Boş veya sadece yorum içeren satırları atla */
        if (satir[0] == '\0') {
            continue;
        }

        /* 1) Tampon tanımı: ornek A[22] */
        if (strchr(satir, '[') != NULL && strchr(satir, ']') != NULL) {
            char isim[MAX_ISIM_UZUNLUK];
            int boyut = 0;
            if (sscanf(satir, " %15[^[][%d]", isim, &boyut) == 2 && boyut > 0) {
                if (config->tampon_sayisi >= MAX_TAMPON) {
                    fprintf(stderr, "[PARSER HATA] Maksimum tampon sayisi asildi (satir %d)\n", satir_no);
                    fclose(fp);
                    return -1;
                }
                strncpy(config->tamponlar[config->tampon_sayisi].isim, isim, MAX_ISIM_UZUNLUK - 1);
                config->tamponlar[config->tampon_sayisi].boyut = boyut;
                config->tampon_sayisi++;
            } else {
                fprintf(stderr, "[PARSER HATA] Gecersiz tampon tanimi (satir %d): %s\n", satir_no, satir);
                fclose(fp);
                return -1;
            }
            continue;
        }

        /* 2) Baglanti tanimi: P1>A, A>C1 veya B>C3>A */
        if (strchr(satir, '>') != NULL) {
            char p1[MAX_ISIM_UZUNLUK], p2[MAX_ISIM_UZUNLUK], p3[MAX_ISIM_UZUNLUK];
            int parca_sayisi = sscanf(satir, " %15[^>] > %15[^>] > %15s", p1, p2, p3);

            if (parca_sayisi == 3) {
                /* Zincir tuketici-uretici: B>C3>A */
                satiri_temizle(p1); satiri_temizle(p2); satiri_temizle(p3);
                int g_idx = tampon_indeks_bul(config, p1);
                int c_idx = tampon_indeks_bul(config, p3);
                int t_idx = thread_getir_veya_ekle(config, p2);
                if (g_idx == -1 || c_idx == -1 || t_idx == -1) {
                    fprintf(stderr, "[PARSER HATA] Tanimsiz tampon veya thread (satir %d): %s\n", satir_no, satir);
                    fclose(fp);
                    return -1;
                }
                config->threadler[t_idx].tur = THREAD_ZINCIR;
                config->threadler[t_idx].girdi_tampon_idx = g_idx;
                config->threadler[t_idx].cikti_tampon_idx = c_idx;
            } else if (parca_sayisi == 2) {
                satiri_temizle(p1); satiri_temizle(p2);
                int p1_tampon = tampon_indeks_bul(config, p1);
                int p2_tampon = tampon_indeks_bul(config, p2);

                if (p1_tampon == -1 && p2_tampon != -1) {
                    /* Uretici: P1>A */
                    int t_idx = thread_getir_veya_ekle(config, p1);
                    if (t_idx == -1) { fclose(fp); return -1; }
                    config->threadler[t_idx].tur = THREAD_URETICI;
                    config->threadler[t_idx].cikti_tampon_idx = p2_tampon;
                } else if (p1_tampon != -1 && p2_tampon == -1) {
                    /* Tuketici: A>C1 */
                    int t_idx = thread_getir_veya_ekle(config, p2);
                    if (t_idx == -1) { fclose(fp); return -1; }
                    config->threadler[t_idx].tur = THREAD_TUKETICI;
                    config->threadler[t_idx].girdi_tampon_idx = p1_tampon;
                } else {
                    fprintf(stderr, "[PARSER HATA] Gecersiz baglanti (satir %d): %s\n", satir_no, satir);
                    fclose(fp);
                    return -1;
                }
            }
            continue;
        }

        /* 3) Calisma suresi (t:20) veya thread zamanlamasi (P1:2, C1:2) */
        if (strchr(satir, ':') != NULL) {
            char anahtar[MAX_ISIM_UZUNLUK];
            int deger = 0;
            if (sscanf(satir, " %15[^:]:%d", anahtar, &deger) == 2 && deger >= 0) {
                satiri_temizle(anahtar);
                if (strcmp(anahtar, "t") == 0) {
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
            } else {
                fprintf(stderr, "[PARSER HATA] Gecersiz ':' satiri (satir %d): %s\n", satir_no, satir);
                fclose(fp);
                return -1;
            }
            continue;
        }

        fprintf(stderr, "[PARSER UYARI] Taninmayan satir atlandi (satir %d): %s\n", satir_no, satir);
    }

    fclose(fp);

    /* Odev gereksinimi: en az 3 is parcacigi olmali */
    if (config->thread_sayisi < 3) {
        fprintf(stderr, "[PARSER HATA] Yapilandirmada en az 3 is parcacigi olmali (bulunan: %d)\n",
                config->thread_sayisi);
        return -1;
    }

    return 0;
}

void config_yazdir(const SistemConfig *config) {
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
