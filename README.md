# grup-static — Üretici ve tüketici senkronizasyonu

## Projenin amacı

Bu İşletim Sistemleri dönem projesi, sınırlı kapasiteli tamponları paylaşan iş parçacıklarının çalışma biçimini inceler. Beş deneyde tampon kapasitesi, üretici ve tüketici sayısı, işlem aralıkları ve kilit edinme sırasının nihai tüketim hızına ve bekleme sürelerine etkileri karşılaştırılır.

Deney 3 aynı yapılandırmayla iki modda çalıştırılmıştır. Normal modda saniyede **208,894 ürün** tüketilirken kontrollü modda C3 ve C4 arasındaki döngüsel bekleme nedeniyle **nihai tüketim gerçekleşmemiştir**.

## Kullanılan teknolojiler

- Linux veya WSL 2 üzerinde C11, GCC ve GNU Make
- İş parçacıkları ve karşılıklı dışlama için POSIX Threads (`pthread`) ve mutex kilitleri
- Dairesel tamponlardaki boş ve dolu yerleri izlemek için POSIX semaforları
- İş parçacıklarını koordine etmek için C11 atomik değişkenleri
- Geçen süreyi ölçmek için `clock_gettime(CLOCK_MONOTONIC)`

## Proje dizin yapısı

```text
grup-static/
├── README.md
├── Makefile
├── configs/                  Beş deneyin yapılandırma dosyaları
├── src/
│   ├── main.c                Başlatma, deney süresi, izleme ve sonlandırma
│   ├── producer.c            Üreticiler ve normal zincir işlemleri
│   ├── consumer.c            Nihai tüketiciler
│   └── common/
│       ├── parser.c, parser.h       Yapılandırma okuma
│       ├── utils.c, utils.h         Tampon ve senkronizasyon işlemleri
│       ├── deadlock.c, deadlock.h   Kilitlenme tespiti
│       ├── logger.c, logger.h       Olay kaydı
│       └── metrics.c, metrics.h     Performans ölçümü
├── test_main.c               Bağımsız kilitlenme simülasyonu
├── build/                    Derleme sırasında oluşturulan dosyalar
└── logs_final/               Altı koşunun logları, raporları ve karşılaştırması
```

## Linux ve WSL ortamında derleme

Ubuntu veya WSL 2 üzerinde çalışan Ubuntu terminalinde gerekli araçları kurun.

```bash
sudo apt update
sudo apt install build-essential
```

Proje kökünde temiz bir derleme yapın.

```bash
make clean
make
```

`make clean` yalnızca `build/` dizinini temizler. `make`, başlık bağımlılıklarını izleyerek `build/grup-static` uygulamasını oluşturur. Bağımsız `test_main.c` dosyası ana uygulamaya bağlanmaz.

## Deneylerin çalıştırılması

İlk argüman yapılandırma dosyasını, ikinci argüman olay kaydının yolunu belirtir. Aşağıdaki komutlar yeni çıktıları ayrı bir geçici dizine yazar ve `logs_final/` içindeki nihai verileri korur. Altı koşunun sırayla tamamlanması yaklaşık altı dakika sürer.

```bash
sonuc=$(mktemp -d) || exit 1
echo "$sonuc"

./build/grup-static configs/deney1.conf "$sonuc/deney1.log" > "$sonuc/deney1.txt" 2>&1
./build/grup-static configs/deney2.conf "$sonuc/deney2.log" > "$sonuc/deney2.txt" 2>&1
./build/grup-static configs/deney3_deadlock.cfg "$sonuc/deney3_deadlock.log" --deadlock-test > "$sonuc/deney3_deadlock.txt" 2>&1
./build/grup-static configs/deney3_deadlock.cfg "$sonuc/deney3_normal.log" > "$sonuc/deney3_normal.txt" 2>&1
./build/grup-static configs/deney4.conf "$sonuc/deney4.log" > "$sonuc/deney4.txt" 2>&1
./build/grup-static configs/deney5.conf "$sonuc/deney5.log" > "$sonuc/deney5.txt" 2>&1
```

Tek bir deneyi çalıştırmak için önce `sonuc` değişkenini tanımlayın ve ilgili komutu seçin. Örneğin normal Deney 3 raporunu `cat "$sonuc/deney3_normal.txt"` ile okuyabilirsiniz.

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

### Deney 3'ün iki çalışma modu

**Normal modda** C3, A'dan B'ye, C4 ise B'den A'ya ürün aktarır. Her biri giriş tamponunun kilidini bıraktıktan sonra çıkış tamponuna erişir.

**Kontrollü kilitlenme modunda** (`--deadlock-test`) dokuz iş parçacığı da başlatılır. Dört üretici ve üç nihai tüketici normal görevlerini sürdürür. C3 ve C4 zincir aktarımı yerine gerçek tampon kilitlerini ters sırada edinmeye çalışır. C3, A'yı ve C4, B'yi kilitledikten sonra her biri ilk kilidini tutarak diğerini bekler.

İzleyici, bekleme grafiğinde derinlik öncelikli arama (DFS) ile döngü arar. C3 ve C4 ikinci kilidi `pthread_mutex_trylock()` ile yeniden dener. Böylece süre dolduğunda durdurma sinyalini görüp tuttukları kilitleri bırakabilirler. Nihai koşuda izleyici `C3 ← C4 ← C3` döngüsünü 59 kontrolde gözlemlemiş ve tek bir kilitlenme olayı kaydetmiştir.

## Logger ve metrics modülleri

[Logger](src/common/logger.c), üretim, tüketim, kilit alma ve bırakma, bekleme ve kilitlenme olaylarını kaydeder. Her kayıtta başlangıçtan itibaren geçen süre, olay türü, iş parçacığı, tampon ve mesaj bulunur. Ortak dosyaya yazma işlemleri bir mutex ile sıralanır.

[Metrics](src/common/metrics.c), eşzamanlı çalışan iş parçacıklarının sayaçlarını ve bekleme sürelerini tutar. Ölçüm, durdurma sinyali gönderilmeden önce sonlandırılır.

- **Nihai tüketim hızı (throughput)**, nihai tüketim sayısının ölçülen süreye bölümüdür. Zincir işlemlerindeki ara tüketimler ayrı tutulur.
- **Ortalama bekleme**, tamamlanan beklemelerin toplam süresinin tamamlanan bekleme sayısına bölümüdür. Planlı üretim ve tüketim gecikmeleri bu ölçüme girmez.
- **Bloke süresi**, mutex çekişmesi ile dolu veya boş tampon beklemelerini kapsar. Açık beklemeler deney sonuna kadar ölçülür. Eşzamanlı beklemeler nedeniyle iş parçacıklarının toplam bloke süresi deney süresini aşabilir.
- **Kilitlenme sıklığı**, toplam tespit ve benzersiz olay sayıları için ayrı ayrı hesaplanır. Her sayaç ölçülen saniye sayısına bölünür.

## Nihai performans sonuçları

Ölçümler `919544fac9802b24e079c6ff471b0d4deddb4f8a` kod sürümünde alınmış; `README.md` ve `logs_final/` dosyaları `8a447a4` commit'iyle repoya eklenmiştir. Her koşul bir kez çalıştırılmıştır. Sonuçlar bu çalıştırmalara aittir.

| Ölçüm | D1 | D2 | D3 kontrollü | D3 normal | D4 | D5 |
|---|---:|---:|---:|---:|---:|---:|
| Deney süresi (sn) | 60,001 | 60,007 | 60,002 | 60,002 | 60,002 | 60,003 |
| Ara tüketim | 0 | 0 | 0 | 5633 | 0 | 1416 |
| Nihai tüketim | 6903 | 6743 | 0 | 12534 | 4515 | 1144 |
| Throughput (ürün/sn) | 115,049 | 112,370 | 0,000 | 208,894 | 75,247 | 19,066 |
| Ortalama bekleme süresi (ms) | 9,252 | 73,389 | 12,081 | 7,200 | 120,770 | 221,259 |
| Tamamlanan bekleme sayısı | 262 | 2333 | 3 | 13763 | 4505 | 2556 |
| Açık bekleme sayısı | 0 | 3 | 9 | 1 | 10 | 10 |
| Toplam bloke süresi (ms) | 2423,929 | 171467,285 | 539888,607 | 99108,077 | 544742,129 | 566914,209 |
| Toplam deadlock tespiti | 0 | 0 | 59 | 0 | 0 | 0 |
| Deadlock tespit sıklığı (tespit/sn) | 0,000000 | 0,000000 | 0,983296 | 0,000000 | 0,000000 | 0,000000 |
| Benzersiz deadlock sayısı | 0 | 0 | 1 | 0 | 0 | 0 |
| Deadlock olay sıklığı (olay/sn) | 0,000000 | 0,000000 | 0,016666 | 0,000000 | 0,000000 | 0,000000 |

Kontrollü D3'te dokuz iş parçacığının da deney sonunda açık beklemesi vardı. Bu koşuldaki 12,081 ms ortalama yalnızca tamamlanan üç beklemeyi kapsar. D4'te üreticiler için bloke süresi kaydedilmezken tüketicilerin her biri yaklaşık 54 saniye beklemiştir. D5'teki 1.416 ara tüketim, 1.144 nihai tüketimden ayrı sayılmıştır.

## Nihai loglar ve terminal çıktıları

[Karşılaştırma raporu](logs_final/karsilastirma.md) iş parçacığı başına bloke sürelerini ve log kontrollerini içerir. Altı koşudaki 256.960 log satırında ara ve nihai tüketim, bekleme ve kilitlenme tespit sayıları terminal raporlarıyla eşleşmiştir. Kilit alma ve bırakma sayıları her iş parçacığı ve tampon çifti için dengelidir.

| Koşul | Olay kaydı | Terminal çıktısı |
|---|---|---|
| D1 | [deney1.log](logs_final/deney1.log) | [deney1.txt](logs_final/deney1.txt) |
| D2 | [deney2.log](logs_final/deney2.log) | [deney2.txt](logs_final/deney2.txt) |
| D3 kontrollü | [deney3_deadlock.log](logs_final/deney3_deadlock.log) | [deney3_deadlock.txt](logs_final/deney3_deadlock.txt) |
| D3 normal | [deney3_normal.log](logs_final/deney3_normal.log) | [deney3_normal.txt](logs_final/deney3_normal.txt) |
| D4 | [deney4.log](logs_final/deney4.log) | [deney4.txt](logs_final/deney4.txt) |
| D5 | [deney5.log](logs_final/deney5.log) | [deney5.txt](logs_final/deney5.txt) |

## b. Tasarım Yaklaşımı

Çekirdek veri akışı, paylaşılan `OrtakBaglam` yapısı üzerinden birbirinden ayrılmış modüllerle kurgulanmıştır; doğrulama tablosundaki sayılar `8a447a4` sürümündeki `logs_final/` koşumlarına aittir.

- **Sınırlı dairesel tampon (`src/common/utils.h`, `src/common/utils.c`):** Her tampon `veri` dizisi, `kapasite`, `bas`, `son`, `eleman_sayisi`, `kilit` (`pthread_mutex_t`), `bos_slot` (`sem_t`), `dolu_slot` (`sem_t`) ve `durdur` (`atomic_int`) alanlarını taşır. `tampon_baslat()` bellek ve senkronizasyon nesnelerini hazırlar; `tampon_temizle()` kapanışta geri toplar.
- **Üretici ve zincir iş parçacıkları (`src/producer.c`):** `uretici_calistir()` önce argüman, bağlam ve indeks sınırlarını doğrular. Standart üreticiler artan tamsayıları çıktı tamponuna ekler. `THREAD_ZINCIR` (örneğin `A>C3>B` veya `B>C3>A` hattı) önce girdi tamponundan `tampon_al()` ile okur, `metrics_tuketim_kaydet()` ile ara tüketimi işler, `LOG_TUKETIM` kaydı düşer ve `veri + 1` değerini `tampon_ekle()` ile sonraki tampona aktarır.
- **Nihai tüketiciler (`src/consumer.c`):** `tuketici_calistir()` girdi tamponundan veri alır, `metrics_tuketim_kaydet()` dönüşünü kontrol eder (`0` dışı durumda kapanış yarışını önlemek için döngüden `break` ile çıkar) ve `LOG_TUKETIM` kaydı yazar.
- **Kontrollü bekleme ve kapanış:** `ms_bekle_kontrollu()` planlı aralıkları 20 ms'lik adımlarla bölerek `calisiyor` bayrağını yoklar; böylece 60 saniyelik deneylerde süre dolduğunda thread'ler takılmadan kapanır.

## c. Senkronizasyon Tasarımı

- **İki katmanlı senkronizasyon (Semafor + Mutex):** Kapasite yönetimi için semaforlar (`bos_slot`, `dolu_slot`), dairesel indis ve `eleman_sayisi` mutasyonları için `pthread_mutex_t` kullanılır. Semafor beklemesi kilit dışında tutularak gereksiz kilit tutma süresi azaltılır.
- **Sonlandırılabilir bekleme ve yarış daraltma:** Tampon dolu/boş olduğunda `sem_trywait()` `EAGAIN` dönerse `sem_bekle_sonlandirilabilir()` 25 ms zaman aşımlı `sem_timedwait()` döngüsüyle `durdur` ve `calisiyor` durumlarını kontrol eder. `pthread_mutex_trylock()` sonucunda `EBUSY` ile gerçek hatalar ayrılır; bekleme öncesi ve `pthread_mutex_lock()` sonrası kapanış bayrakları yeniden sınanır.
- **Kilitlenme izleyiciyle entegrasyon:** Mutex çekişmesinde `deadlock_bekleme_bildir()`, kilit alındığında `deadlock_kilit_alindi()`, normal bırakmada `deadlock_kilit_birakildi()`, kapanış veya hata çıkışında ise `deadlock_bekleme_iptal()` çağrılır.
- **Kilit dışı loglama sırası:** `tampon_ekle()` ve `tampon_al()` içinde `LOG_KILIT_ALMA`, `LOG_KILIT_BIRAKMA` ve `LOG_URETIM` çağrıları `pthread_mutex_unlock()` sonrasına alınmıştır. Böylece mutex tutulurken `fflush()` kaynaklı gecikme önlenir ve loglarda `TUKETIM` kaydının `URETIM` önüne geçmesi engellenir.
- **Deney sonuçlarıyla doğrulama:** Nihai koşularda `KILIT_ALMA` ve `KILIT_BIRAKMA` sayıları her koşulda dengelidir. Normal Deney 3'te kilitler ayrı ayrı alınıp bırakıldığı için kilitlenme oluşmaz (`208,894 ürün/sn`), kontrollü `--deadlock-test` modunda ise ters sıralı mutex beklemesi `C3 ← C4 ← C3` döngüsünü üretir (`0,000 ürün/sn`). D4 (`10` açık bekleme) ve D5 (`10` açık bekleme) ise üretim/tüketim hız farkı ve kapanış sayımının beklenen sonucudur.

| Koşul | KILIT_ALMA | KILIT_BIRAKMA | Açık bekleme | Deadlock |
| :--- | :---: | :---: | :---: | :---: |
| D1 (`logs_final/deney1.log`) | 13812 | 13812 | 0 | 0 |
| D3 normal (`logs_final/deney3_normal.log`) | 36344 | 36344 | 11 | 0 |
| D5 (`logs_final/deney5.log`) | 5120 | 5120 | 10 | 0 |

```text
[0.318 ms] [KILIT_ALMA] [P1] [A] Mutex alindi
[2.002 ms] [KILIT_BIRAKMA] [P1] [A] Mutex birakildi
[3.472 ms] [URETIM] [P1] [A] Uretilen deger=1 eklendi
[5.738 ms] [KILIT_ALMA] [C2] [A] Mutex alindi
[7.066 ms] [KILIT_BIRAKMA] [C2] [A] Mutex birakildi
[7.930 ms] [TUKETIM] [C2] [A] Nihai tuketim deger=1
```
