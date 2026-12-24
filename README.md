# grup-static

## Projenin amacı

Bu İşletim Sistemleri dönem projesi, sınırlı kapasiteli tamponları paylaşan üretici ve tüketici iş parçacıklarını inceler. Amaç, tampon kapasitesi, iş parçacığı sayısı ve işlem aralıklarının üretim hattının hızına, bekleme sürelerine ve kilitlenmelere etkisini karşılaştırmaktır.

**Mevcut durum** — Yapılandırma okuma, kilitlenme izleme, loglama ve performans ölçümü modülleri mevcut. Ana program, üretici ve tüketici dosyaları henüz boş. Beş deneyin yapılandırması parser ile doğrulandı. Gerçek performans deneyleri henüz yürütülmedi.

## Kullanılan teknolojiler

- C11, GCC ve GNU Make
- Linux veya Windows üzerinde WSL 2
- POSIX Threads (pthread) ve mutex kilitleri
- Süre ölçümü için `clock_gettime(CLOCK_MONOTONIC)`

## Proje dizin yapısı

```text
grup-static/
├── Makefile
├── README.md
├── configs/             Deney yapılandırmaları
├── common/              Boş utils.c ve utils.h dosyaları
├── src/
│   ├── main.c           Ana program (henüz boş)
│   ├── producer.c       Üretici (henüz boş)
│   ├── consumer.c       Tüketici (henüz boş)
│   └── common/
│       ├── parser.c, parser.h       Yapılandırma okuma
│       ├── deadlock.c, deadlock.h   Kilitlenme izleme
│       ├── logger.c, logger.h       Olay kaydı
│       └── metrics.c, metrics.h     Performans ölçümü
├── test_main.c          Bağımsız kilitlenme simülasyonu
└── build/               Derleme sırasında oluşturulur
```

## Geliştirme ortamı ve kurulum

Ubuntu veya WSL 2 üzerindeki Ubuntu terminalinde derleme araçlarını kurun.

```bash
sudo apt update
sudo apt install build-essential
```

Kurulumu `gcc --version` ve `make --version` komutlarıyla kontrol edebilirsiniz.

## Makefile ile derleme ve temizleme

Proje kökünde derlemeyi başlatmak için `make`, oluşturulan `build/` dizinini temizlemek için `make clean` kullanın. Makefile, başlık dosyalarının bağımlılıklarını izler ve değişikliklerden etkilenen kaynakları yeniden derler.

Derleme hedefi `build/grup-static` dosyasıdır. Şu anda `src/main.c` içinde `main()` bulunmadığı için bağlama aşaması `undefined reference to main` hatasıyla durur. Makefile, bağımsız test programı olan `test_main.c` dosyasını ana uygulamaya katmaz.

## Yapılandırma dosyalarının biçimi

Her satırda bir tanım bulunur. Önce tamponları, ardından bağlantıları ve son olarak iş parçacığı aralıklarını yazın. Parser en az üç iş parçacığı bekler. `//` ile başlayan yorumları ve boş satırları yok sayar.

| Örnek | Anlamı |
|---|---|
| `A[6]` | A tamponunun kapasitesi 6 üründür. |
| `t:60` | Deney 60 saniye sürer. |
| `P1>A` | P1, A tamponuna ürün ekler. |
| `A>C1` | C1, A tamponundan nihai tüketim yapar. |
| `A>C3>B` | C3, A'dan alıp B'ye aktarır. Bu bir zincir işlemidir. |
| `P1:10` | P1'in işlem aralığı 10 milisaniyedir. |

## Beş performans deneyinin parametreleri

Tüm deneyler **60 saniye** sürecek şekilde ayarlanmıştır. Zincir iş parçacıkları dahil tüm tüketicilerin işlem aralığı **10 ms** olarak belirlenmiştir.

| Deney dosyası | Tamponlar | Üreticiler ve aralıkları | Zincir işlemleri | Nihai tüketiciler |
|---|---|---|---|---|
| [1](configs/deney1.conf) | A[6] | 2 → A, 10 ms | Yok | A'dan 2 |
| [2](configs/deney2.conf) | A[20] | 10 → A, 10 ms | Yok | A'dan 10 |
| [3](configs/deney3_deadlock.cfg) | A[5], B[5] | 2 → A ve 2 → B, 10 ms | 1 A → B, 1 B → A | A'dan 2, B'den 1 |
| [4](configs/deney4.conf) | A[5] | 4 → A, 50 ms | Yok | A'dan 10 |
| [5](configs/deney5.conf) | A[5], B[5] | 2 → A, 100 ms | 2 A → B, 6 B → A | A'dan 2 |

Deney 3 için `configs/deney3_deadlock.cfg` kullanılır. Bağımsız simülasyon, C3 ile C4 arasında yapay bir döngüsel bekleme oluşturur.

## Ölçülen performans metrikleri

- **İşlem hacmi (throughput)** — Nihai tüketilen ürün sayısı geçen saniyeye bölünür. Zincir işlemlerindeki ara tüketimler ayrı sayılır.
- **Ortalama bekleme süresi** — Tamamlanan beklemelerin toplam süresi tamamlanan bekleme sayısına bölünür. Hiçbiri tamamlanmadıysa değer 0 ms olur.
- **Bloke kalma süresi** — Mutex, dolu tampon ve boş tampon beklemeleri iş parçacığı başına ve toplam olarak ölçülür. Deney sonunda açık kalan beklemeler bitiş anına kadar hesaba katılır. Normal uyku süreleri hariçtir.
- **Kilitlenme sıklığı** — Tespit sayısı ve benzersiz olay sayısı ayrı ayrı geçen saniyeye bölünür. Aynı kilitlenme birden fazla kez tespit edilebilir. Mevcut izleyici benzersiz olay sayısını sağlamadığı için bu sayı ve ilgili sıklık bilinmediğinde `-1` kullanılır.
