# DeadlockWatch

C ve POSIX iş parçacıklarıyla (pthreads) yazılmış bir üretici–tüketici sistemi
ve onu çalışırken izleyen bir kilitlenme (deadlock) tespit modülü.

Sakarya Üniversitesi, İşletim Sistemleri dersi dönem projesi, 2026–2027 Güz.

- Tamponlar, iş parçacıkları ve süreler bir yapılandırma dosyasından okunur.
- Sınırlı tamponlar mutex ve koşul değişkenleriyle korunur.
- Kilitlenme oluşunca döngüsel bekleme, bloke olan iş parçacıkları ve kaynak
  çekişmesi raporlanır; sistem yeniden başlatılmadan kurtarılır.
- Kilitlenmenin dört koşulu tek tek kırılıp sonuçları karşılaştırılır
  ([Coffman deneyi](#coffman-deneyi)).
- Her olay loglanır; sonunda verim, bekleme ve bloke süreleri, çekişme, CPU
  kullanımı ve kilitlenme sıklığı yazdırılır.

Tasarımın ve deney sonuçlarının ayrıntıları [docs/REPORT.pdf](docs/REPORT.pdf)
dosyasındadır.

## Çalıştırma

Linux (Windows'ta WSL), `gcc` ve `make` yeterlidir.

```sh
make                                      # derler, pc_sim oluşur
make run                                  # ödevdeki örneği çalıştırır (20 sn)
./pc_sim configs/kilitlenme.txt olay.log  # istenen dosya; log isteğe bağlıdır
```

Süre dolmadan durdurmak için Ctrl+C yeterlidir; o ana kadarki sonuçlar yine
yazdırılır. Program sayımda hata bulursa ya da logu yazamazsa sıfırdan farklı
bir çıkış kodu döndürür.

| Komut | Ne yapar? | Süre |
|---|---|---|
| `make run` | Ödevdeki örnek yapılandırma; loglar `ornek.log` | 20 sn |
| `make kilitlenme` | Bilerek kilitlenen örnek; loglar `kilitlenme.log` | 5 sn |
| `make deney1` … `make deney5` | Tek bir deney; çıktılar `sonuclar/` | 60 sn |
| `make deneyler` | Beş deney, sırayla | 5 dk |
| `make coffman` | Kilitlenmenin dört koşulunu tek tek kırar, sonuçları karşılaştırır | 1 dk |
| `make ekdeney` | Deney 3, farklı tespit aralıklarıyla | 1 dk |
| `make test` | 19 otomatik test | 5 sn |
| `make kilitsiz` | Kilitler olmasaydı neyin bozulacağını gösterir | 4 sn |
| `make tsan` | Örneği ThreadSanitizer ile çalıştırır (yarış durumu denetimi) | 20 sn |
| `make clean` | Derleme çıktılarını ve bu klasördeki logları siler | |

## Yapılandırma dosyası

```text
A[22]       // A tamponu en fazla 22 öğe tutar
B[12]
t:20        // çalışma süresi (saniye)

P1>A        // P1 üreticisi A'ya yazar
P2>B
A>C1        // C1 tüketicisi A'dan okur
B>C2>A      // C2, B'den okur ve işlediği öğeyi A'ya yazar

P1:2        // P1'in süresi (milisaniye)
P2:2
C1:2
C2:3
```

`//` sonrası açıklamadır; satırların sırası önemli değildir. En az 3 iş
parçacığı gerekir. Ödevdeki biçime dört isteğe bağlı ayar eklenmiştir:

| Ayar | Anlamı | Yazılmazsa |
|---|---|---|
| `tutbekle:1` | `B>C2>A` gibi öğe aktaranlar, girdi kilidini bırakmadan çıktı kilidini ister (kilitlenme deneyi) | `0` |
| `sirali:1` | `tutbekle:1` iken herkes iki kilidi hep aynı sırada alır | `0` |
| `kurtarma:0` | Kilitlenme yalnızca bildirilir, çözülmez | `1` |
| `tespit:50` | Kilitlenme denetimi 50 ms'de bir yapılır | `100` |

Hatalı bir dosyada program çalışmaya başlamaz ve sorunu bildirir, örneğin
`HATA: ayar.txt:4: ne P2 ne de B tanımlı bir tampon`.

## Çıktılar

Log satırları zaman, iş parçacığı ve olaydan oluşur. Köşeli parantezde
tamponun yeni doluluğu yazar:

```text
[     2.272 ms] P3   | B kilidini aldı
[     2.274 ms] P3   | 3000001 üretti -> B [1/12]
[     2.285 ms] P3   | B kilidini bıraktı
```

Öğe numarası üreticisini de gösterir: `3000001`, P3'ün ilk öğesidir. Bir öğenin
tampondan tampona yolu, logda bu sayı aranarak izlenebilir.

Kilitlenme raporu hem ekrana (ilk üçü) hem loga yazılır:

```text
*** KİLİTLENME 1 (100 ms) ***
  Döngüsel bekleme: C1 -> C4 -> C1
    C1: A kilidini tutuyor, B kilidini bekliyor (80 ms)
    C4: B kilidini tutuyor, A kilidini bekliyor (80 ms)
  Bloke olan diğer iş parçacıkları ve bekledikleri:
    P1 -> C1, P2 -> C1, P3 -> C4, P4 -> C4, C2 -> C1, C3 -> C4, C5 -> C1
  Kaynak çekişmesi:
    A [0/5] kilidi tutan: C1, bekleyenler: P1 P2 C2 C4 C5
    B [1/5] kilidi tutan: C4, bekleyenler: P3 P4 C1 C3
  Kurtarma: C1 tuttuğu kilidi bırakacak
```

## Nasıl çalışır?

- **Senkronizasyon.** Her tamponun bir mutex kilidi ve iki koşul değişkeni
  ("yer açıldı", "öğe geldi") vardır. Dolu ya da boş tamponda bekleyen iş
  parçacığı kilidi bırakıp uyur. Üretme ve işleme süreleri kilidin dışında
  geçer.
- **Tespit.** Ayrı bir iş parçacığı düzenli aralıklarla ilerleyebilecek olanları
  eler. Geriye kalanlar kilitlenmiştir; bekleme grafiği (wait-for graph)
  izlenerek döngü bulunur.
- **Kurtarma.** Döngüden bir kurban seçilir. Kurban yalnızca kilidini bırakır,
  öğesi elinde kalır ve işlemi yeniden dener; böylece hiçbir öğe kaybolmaz.

## Klasör yapısı

```text
├── Makefile
├── configs/            ödevdeki örnek, kilitlenme örneği ve beş deney
├── docs/               REPORT.pdf, örnek terminal çıktısı, ilk sürümün ölçümleri
├── sonuclar/           deneylerin ekran çıktıları
├── src/
│   ├── main.c          başlatma, durdurma, sonuçların doğrulanması
│   ├── config.c/.h     yapılandırma ayrıştırıcısı
│   ├── buffer.c/.h     sınırlı tampon ve senkronizasyon
│   ├── producer.c      üretici iş parçacığı
│   ├── consumer.c      tüketici iş parçacığı
│   ├── worker.c/.h     iki türün ortak bilgileri
│   ├── deadlock.c/.h   kilitlenme tespiti ve kurtarma
│   ├── stats.c/.h      performans ölçümleri
│   └── common/         utils.c/.h: saat, uyku, loglama
└── tests/              otomatik testler ve ek deneyler
```

## Deney sonuçları

Her deney 60 saniye sürmüştür (Intel Core i7-13700HX, WSL2 Ubuntu 24.04).

| Deney | Tamamlanan (öğe/sn) | Kuramsal üst sınır | Bloke süre, üretici / tüketici (%) | Kilitlenme (kez/dk) |
|---|---:|---:|---:|---:|
| 1. Düşük yük | 196,9 | 200 | 0,0 / 0,0 | 0 |
| 2. Yüksek yük | 976,1 | 1000 | 0,1 / 0,1 | 0 |
| 3. Kilitlenme | 32,1 | 100 | 91,8 / 89,2 | 460 |
| 4. Darboğaz | 79,7 | 80 | 0,0 / 91,9 | 0 |
| 5. Döngüsel bağımlılık | 19,9 | 20 | 0,0 / 93,9 | 0 |

Deney 3 bilerek kilitlenir: iki tüketici grubu A ve B kilitlerini zıt sırada
alır. Kilitlenmelerin hepsi çözülmüş, hiçbir öğe kaybolmamıştır. Tespit aralığı
100 ms'den 10 ms'ye indirildiğinde verim iki katına, kilitlenme baştan
önlendiğinde (`tutbekle:0`) 98,6 öğe/sn'ye çıkar.

## Coffman deneyi

Kilitlenme için dört koşul aynı anda gerekir (Coffman koşulları). `make coffman`,
Deney 3'ü önce dördü de sağlanırken, sonra her seferinde yalnızca birini kırarak
çalıştırır:

| Kırılan koşul | Nasıl kırıldı? | Kilitlenme (60 sn) | Tamamlanan (öğe/sn) | Veri |
|---|---|---:|---:|---|
| Hiçbiri | – | 1 (kalıcı) | 0,0 | doğru |
| 1. Karşılıklı dışlama | Kilitler etkisiz | 0 | 98,9 | **bozuk** (148.849 ihlal) |
| 2. Tut ve bekle | Aynı anda tek kilit tutulur | 0 | 98,6 | doğru |
| 3. Zorla geri alınamama | Kurbanın kilidi geri alınır | 465 | 31,8 | doğru |
| 4. Döngüsel bekleme | Kilitler hep aynı sırada alınır | 0 | 65,4 | doğru |

Biri bile kırılsa kilitlenme kalıcı olamaz, ama bedelleri farklıdır:

- **1** kırılınca veri bozulur; kilitlerin neden gerekli olduğunu gösterir.
- **2** en ucuz çözümdür. Program normalde böyle çalışır.
- **3** kırılınca kilitlenme yine oluşur ama çözülür; bedeli, fark edilene kadar
  geçen süredir.
- **4** kırılınca kilitlenme hiç oluşmaz, ancak iki kilit de öğe işlenirken
  tutulduğu için iş parçacıkları birbirini bekler.

## Testler

`make test`, programı gerçek yapılandırmalarla çalıştırır ve şunları denetler:

- Tampona giren her öğe tam bir kez çıkar.
- Bir kilit aynı anda tek bir iş parçacığındadır. Bunun için
  `tests/check_log.awk` logu baştan oynatır ve programın kendi sonucuna
  güvenmez.
- Kilitler etkisiz bırakıldığında aynı denetim hatayı yakalar.
- Kilitlenmeler raporlanır ve öğe kaybetmeden çözülür.
- Süre dolunca ve Ctrl+C'de program hemen durur; hatalı yapılandırma dosyaları
  reddedilir.
