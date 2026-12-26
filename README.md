# DeadlockWatch

Sakarya Üniversitesi · Bilgisayar Mühendisliği · İşletim Sistemleri · 2026–2027 Güz

DeadlockWatch, sınırlı tamponlar üzerinden veri aktaran üretici ve tüketicileri C ve POSIX iş parçacıklarıyla simüle eder. Bir tüketici, aldığı öğeyi işledikten sonra başka bir tampona aktarabilir. Program, bu aktarım sırasında hangi iş parçacıklarının birbirini beklediğini izler ve kilitlenmenin verime etkisini ölçer.

## Derleme ve çalıştırma

Linux veya WSL üzerinde GCC, GNU Make ve POSIX iş parçacığı desteği gerekir. Ubuntu'da gerekli araçlar `sudo apt install build-essential` ile kurulabilir. Depo kökünde şu komutları çalıştırın.

```sh
make
make run
make kilitlenme
```

`make run` örnek yapılandırmayı 20 saniye çalıştırır. `make kilitlenme` ters kilit sırasını 5 saniye boyunca gösterir. Özet terminale, ayrıntılı olaylar sırasıyla `ornek.log` ve `kilitlenme.log` dosyalarına yazılır.

Kendi yapılandırmanızla çalıştırmak için ilk argümanda girdi dosyasını, ikinci argümanda isteğe bağlı olay günlüğünü belirtin.

```sh
./pc_sim configs/ornek.txt ornek.log
```

## Yapılandırma

Aşağıdaki örnekte P1, A tamponuna veri ekler. C1, A'dan aldığı öğeyi B'ye aktarır. C2 ise öğeyi B'den alarak akışı tamamlar.

```text
A[6]
B[4]
t:20

P1>A
A>C1>B
B>C2

P1:10
C1:15
C2:10
```

- Köşeli parantez içindeki sayı tampon kapasitesidir. En az üç iş parçacığı tanımlanmalıdır.
- `t` saniye, üretim aralıkları ve tüketici işlem süreleri milisaniye cinsindendir. Milisaniyelik beklemeler için `nanosleep` kullanılır.
- `tutbekle:1` aktarım yapan tüketicinin çıktı kilidini isterken girdi kilidini tutmasını sağlar. Varsayılan davranış girdi kilidini önce bırakmaktır.

## Eşzamanlılık ve kilitlenme

Her tamponu ayrı bir mutex korur. Tampon doluyken üretici yer açılmasını, boşken tüketici öğe gelmesini koşul değişkeni üzerinden bekler. Bekleme sırasında ilgili tamponun kilidi serbest bırakılır.

Denetleyici yaklaşık 100 ms aralıklarla kilit sahiplerini, tampon doluluklarını ve bekleme nedenlerini inceler. Önce ilerleyebilecek iş parçacıklarını ve onların uyandırabileceği bekleyenleri eler. Kalan bağımlılıkları izleyerek bir döngü bulursa döngüyü, bloke olanları ve kaynak çekişmesini raporlar.

Kurtarma mümkünse seçilen iş parçacığı elindeki öğeden vazgeçer ve tuttuğu kilidi bırakır. Bu nedenle sonuçlarda feda edilen öğe sayısı da yer alır. Döngüye veri sağlayabilecek üretici yoksa program çözülemeyen durumu bildirir.

## Deneyler

`make deney3` yalnızca üçüncü deneyi, `make deneyler` ise beş deneyi sırayla çalıştırır. Her deney 60 saniye sürer. Terminal özetlerini kaydetmek için `make deneyler > sonuclar.txt` komutunu kullanabilirsiniz.

| Deney | Üretici × aralık | Tüketici × süre | Kapasite | İncelenen durum |
|---|---:|---:|---|---|
| [1](configs/deney1.txt) | 2 × 10 ms | 2 × 10 ms | A=6 | Düşük yük |
| [2](configs/deney2.txt) | 10 × 10 ms | 10 × 10 ms | A=20 | Yüksek yük |
| [3](configs/deney3.txt) | 4 × 10 ms | 5 × 10 ms | A=5, B=5 | A ve B kilitlerini ters sırada alma |
| [4](configs/deney4.txt) | 4 × 50 ms | 10 × 10 ms | A=5 | Yavaş üretimden kaynaklanan darboğaz |
| [5](configs/deney5.txt) | 2 × 100 ms | 10 × 10 ms | A=5, B=5 | Döngüsel veri akışı |

Beşinci deneyde iki tüketici A'dan B'ye, altı tüketici B'den A'ya aktarım yapar. İki tüketici de A'dan aldığı öğeleri sistemden çıkarır. Veri akışındaki döngü tek başına kilitlenme anlamına gelmez.

## Çıktıları yorumlama

- **Tampon tutarlılığı** için hem öğe sayılarında hem de değerlerin toplamında giren miktarın çıkan ve kalan miktarların toplamına eşitliği denetlenir.
- **Verim** üretim, tüm tampon okumaları ve sistemden çıkan öğeler için ayrı hesaplanır. Bir öğe birden çok tampondan okunabildiği için tüketim hızı çıkış hızını aşabilir.
- **Bekleme** tablosu her iş parçacığının kilit ve tampon bekleme sürelerini ayırır. Ortalama bekleme tek bir bekleme olayına, bloke olma süresi ise iş parçacığı başına toplam beklemeye karşılık gelir.
- **Kilitlenme** özetinde olay sayısı ve varsa dakikadaki sıklık gösterilir. İlk üç olay terminale, tüm olaylar belirtilen günlük dosyasına yazılır.
- **CPU kullanımı** süreçte harcanan işlemci süresinin geçen süreye oranıdır. Çok çekirdekli çalışmada %100'ü aşabilir.

## Kaynak dosyaları

| Dosya | Görev |
|---|---|
| `src/main.c` | Başlatma, durdurma ve tampon tutarlılığı kontrolü |
| `src/config.c` | Yapılandırma dosyasını okuma ve doğrulama |
| `src/producer.c`, `src/consumer.c` | Üretim, tüketim ve tamponlar arası aktarım |
| `src/buffer.c` | Tampon işlemleri, mutex ve koşul değişkenleri |
| `src/deadlock.c` | Bekleme ilişkilerini izleme, döngü tespiti ve kurtarma |
| `src/stats.c`, `src/common/utils.c` | Performans ölçümleri, zamanlama ve günlük kaydı |

`make clean` derleme çıktılarını siler. Deney günlükleri korunur.

[Deney sonuçları ve terminal çıktıları](docs/sonuclar.md)
