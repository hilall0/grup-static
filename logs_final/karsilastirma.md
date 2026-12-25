# Altı performans deneyi

Git main `919544fac9802b24e079c6ff471b0d4deddb4f8a`  
Uygulama SHA-256 `a27b2b886166f3ab4ccf0e817cac30dc74603f8c3155afa7ab754bf862c72471`

Her koşul bir kez, 60 saniye, aynı derleme ile sırayla çalıştırıldı. D3 iki modda da aynı deney3_deadlock.cfg dosyasını kullandı. Kontrollü modda --deadlock-test seçeneği etkinleştirildi.

| Ölçüm | D1 | D2 | D3 kontrollü | D3 normal | D4 | D5 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Deney süresi (sn) | 60.001 | 60.007 | 60.002 | 60.002 | 60.002 | 60.003 |
| Ara tüketim | 0 | 0 | 0 | 5633 | 0 | 1416 |
| Nihai tüketim | 6903 | 6743 | 0 | 12534 | 4515 | 1144 |
| Throughput (ürün/sn) | 115.049 | 112.370 | 0.000 | 208.894 | 75.247 | 19.066 |
| Ortalama bekleme süresi (ms) | 9.252 | 73.389 | 12.081 | 7.200 | 120.770 | 221.259 |
| Tamamlanan bekleme sayısı | 262 | 2333 | 3 | 13763 | 4505 | 2556 |
| Açık bekleme sayısı | 0 | 3 | 9 | 1 | 10 | 10 |
| Toplam bloke süresi (ms) | 2423.929 | 171467.285 | 539888.607 | 99108.077 | 544742.129 | 566914.209 |
| Toplam deadlock tespiti | 0 | 0 | 59 | 0 | 0 | 0 |
| Deadlock tespit sıklığı (tespit/sn) | 0.000000 | 0.000000 | 0.983296 | 0.000000 | 0.000000 | 0.000000 |
| Benzersiz deadlock sayısı | 0 | 0 | 1 | 0 | 0 | 0 |
| Deadlock olay sıklığı (olay/sn) | 0.000000 | 0.000000 | 0.016666 | 0.000000 | 0.000000 | 0.000000 |

Ortalama yalnızca tamamlanan beklemeleri kapsar. Toplam bloke süresi deney sonunda açık olan beklemeleri de içerir. İş parçacıkları eşzamanlı bekleyebildiğinden toplam süre deney süresini aşabilir.

## İş parçacıklarının bloke süreleri

| İş parçacığı (ms) | D1 | D2 | D3 kontrollü | D3 normal | D4 | D5 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| P1 | 724.982 | 10088.275 | 59981.353 | 11254.990 | 0.000 | 0.000 |
| P2 | 787.846 | 8657.221 | 59973.902 | 11058.845 | 0.000 | 0.000 |
| P3 | — | 8156.025 | 59986.422 | 26346.140 | 0.000 | — |
| P4 | — | 9462.624 | 59977.696 | 26811.181 | 0.000 | — |
| P5 | — | 8950.022 | — | — | — | — |
| P6 | — | 9350.783 | — | — | — | — |
| P7 | — | 9144.245 | — | — | — | — |
| P8 | — | 9494.744 | — | — | — | — |
| P9 | — | 9720.021 | — | — | — | — |
| P10 | — | 10979.990 | — | — | — | — |
| C1 | 456.451 | 8622.625 | 60001.605 | 31.749 | 54335.511 | 55332.840 |
| C2 | 454.650 | 6954.773 | 60001.576 | 28.343 | 54636.027 | 55076.028 |
| C3 | — | 7352.175 | 59982.861 | 18130.309 | 54755.869 | 58452.386 |
| C4 | — | 8750.406 | 59982.567 | 5409.376 | 54573.069 | 58364.334 |
| C5 | — | 7542.551 | 60000.625 | 37.144 | 54677.347 | 58679.468 |
| C6 | — | 7539.616 | — | — | 53930.939 | 58355.647 |
| C7 | — | 7945.062 | — | — | 54357.480 | 58445.246 |
| C8 | — | 7168.562 | — | — | 54426.166 | 58144.643 |
| C9 | — | 7582.556 | — | — | 54408.277 | 53014.192 |
| C10 | — | 8005.008 | — | — | 54641.444 | 53049.426 |

## Logların doğrulanması

Bekleme kayıtları tamamlanan ve açık beklemelerin toplamıyla, tüketimler ara ve nihai sayaçlarla, deadlock kayıtları toplam tespitle karşılaştırıldı. Kilit sayıları iş parçacığı ve tampon bazında kontrol edildi. Üretim değeri logdan alınmıştır.

| Deney | Satır | Üretim | Ara | Nihai | Bekleme | Kilit alma | Bırakma | Tespit | Kontrol |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| D1 | 41697 | 6908 | 0 | 6903 | 262 | 13812 | 13812 | 0 | Uyumlu |
| D2 | 42849 | 6758 | 0 | 6743 | 2336 | 13506 | 13506 | 0 | Uyumlu |
| D3 kontrollü | 87 | 4 | 0 | 0 | 12 | 6 | 6 | 59 | Uyumlu |
| D3 normal | 122796 | 18177 | 5633 | 12534 | 13764 | 36344 | 36344 | 0 | Uyumlu |
| D4 | 31605 | 4515 | 0 | 4515 | 4515 | 9030 | 9030 | 0 | Uyumlu |
| D5 | 17926 | 2560 | 1416 | 1144 | 2566 | 5120 | 5120 | 0 | Uyumlu |

## Önceki çalıştırmayla karşılaştırma

İki sürümde de her koşul için tek ölçüm vardır. Farklar yalnızca bu çalıştırmaları gösterir.

| Deney | da9c139 (ürün/sn) | 919544f (ürün/sn) | Fark (%) |
| --- | ---: | ---: | ---: |
| D1 | 118.499 | 115.049 | -2.91 |
| D2 | 105.805 | 112.370 | 6.2 |
| D3 kontrollü | 0.033 | 0.000 | -100.0 |
| D4 | 72.505 | 75.247 | 3.78 |
| D5 | 18.695 | 19.066 | 1.98 |

## Ham veriler

- D1 · [Terminal](deney1.txt) · [Log](deney1.log)
- D2 · [Terminal](deney2.txt) · [Log](deney2.log)
- D3 kontrollü · [Terminal](deney3_deadlock.txt) · [Log](deney3_deadlock.log)
- D3 normal · [Terminal](deney3_normal.txt) · [Log](deney3_normal.log)
- D4 · [Terminal](deney4.txt) · [Log](deney4.log)
- D5 · [Terminal](deney5.txt) · [Log](deney5.log)
