# Beş deneyin sonuçları

Ubuntu 24.04 (WSL 2) üzerinde GCC 13.3.0 ile derlenen 9a496ff sürümü kullanıldı. `make deneyler` her yapılandırmayı sırayla 60 saniye çalıştırdı. Sonuçlar tek koşuma aittir. İş parçacıklarının kapanması ölçülen süreye dahildir.

[Beş deneyin terminal çıktısı](deneyler.txt) · [Ayrı 5 saniyelik kilitlenme gösterimi](kilitlenme.txt)

| Deney | Üretim (öğe/sn) | Okuma (öğe/sn) | Çıkış (öğe/sn) | Ortalama bekleme (ms) | İş parçacığı başına bloke süre (ms) | CPU | Kilitlenme |
|---|---:|---:|---:|---:|---:|---:|---:|
| 1 · Düşük yük | 197,6 | 197,6 | 197,6 | 0,07 | 9,9 | %0,8 | 0 |
| 2 · Yüksek yük | 987,7 | 987,4 | 987,4 | 0,08 | 32,1 | %3,8 | 0 |
| 3 · Kilitlenme | 12,3 | 17,4 | 2,2 | 188,97 | 57320,8 | %0,9 | 599 |
| 4 · Darboğaz | 79,7 | 79,7 | 79,7 | 113,41 | 39408,4 | %1,2 | 0 |
| 5 · Döngüsel bağımlılık | 19,9 | 144,5 | 19,9 | 58,52 | 42681,8 | %1,4 | 0 |

## Bulgular

- İlk iki deneyde üretici ve tüketici sayıları beş katına çıkarken tampon kapasitesi de 6'dan 20'ye yükseldi. Çıkış hızı yaklaşık beş katına ulaştı. İki ayar birlikte değiştiği için artışı tek bir etkene bağlayamayız.
- Üçüncü deneyde iş parçacıkları sürenin ortalama %95,5'ini bloke geçirdi. Denetleyici 599 kilitlenme bildirdi ve kurtarma için 599 öğeden vazgeçildi. Sayıyı yorumlarken denetleyicinin yaklaşık 100 ms aralıklarla çalıştığını dikkate almak gerekir.
- Dördüncü deneyde dört üreticinin toplam nominal hızı saniyede 80 öğeydi. Ölçülen 79,7 öğe/sn bu sınıra yakındı. Tüketiciler zamanlarının %89,5–94,2'sini bekleyerek geçirdi.
- Beşinci deneyde aynı öğe A ve B arasında tekrar aktarılabildiği için saniyede 144,5 okuma yapılırken yalnızca 19,9 öğe sistemden çıktı. Bu koşumda kilitlenme tespit edilmedi.

Beş deneyde de tamponların giriş, çıkış ve kalan öğe sayıları ile değer toplamları tutarlıydı. Bu kontrol her tamponu ayrı değerlendirir. Üçüncü deneyde görüldüğü gibi, tampondan alınan bir öğe kurtarma sırasında bırakılabilir.
