#!/bin/sh
# Otomatik testler: make test (yaklaşık 5 saniye)
#
# Program gerçek yapılandırmalarla çalıştırılır ve ekran çıktısı denetlenir.
# Loglar ayrıca check_log.awk ile baştan oynatılır; böylece senkronizasyon,
# programın kendi "DOĞRU" sonucuna güvenmeden doğrulanır.

dir=$(mktemp -d) || exit 1
trap 'rm -rf "$dir"' EXIT
passed=0
failed=0

# check <açıklama> <komut...>: komut başarılıysa test geçer.
check() {
    name=$1
    shift
    if "$@"; then
        echo "GEÇTİ  $name"
        passed=$((passed + 1))
    else
        echo "KALDI  $name"
        failed=$((failed + 1))
    fi
}

# start <ad> [program]: <ad>.txt yapılandırmasını arka planda çalıştırır.
start() {
    {
        timeout 15 "${2:-./pc_sim}" "$dir/$1.txt" "$dir/$1.log" \
            > "$dir/$1.out" 2> "$dir/$1.err"
        echo $? > "$dir/$1.code"
    } &
}

# Denetimler. İlk parametre senaryonun adıdır.
prints()  { grep -q "$2" "$dir/$1.out"; }
exits()   { [ "$(cat "$dir/$1.code")" = "$2" ]; }
log_ok()  { awk -f tests/check_log.awk "$dir/$1.log" > "$dir/$1.check"; }
correct() { exits "$1" 0 && prints "$1" "Senkronizasyon: DOĞRU" && log_ok "$1"; }

# Son log satırının zamanı, verilen milisaniyeden küçük mü?
ended_before() {
    tail -n 1 "$dir/$1.log" | tr -d '[' |
        awk -v limit="$2" '{ exit !($1 < limit) }'
}

no_deadlock()   { correct "$1" && prints "$1" "Kilitlenme: tespit edilmedi"; }
saves_items()   { correct "$1" && prints "$1" "Kilitlenme: .* kaybolan öğe: 0$"; }
drops_items()   { correct "$1" && prints "$1" "kaybolan öğe: [1-9]"; }
reports_cycle() {
    prints "$1" "Döngüsel bekleme: C[1-4] -> C[1-4] -> C[1-4]" &&
        prints "$1" "kilidi tutan: C[1-4], bekleyenler: "
}
# Çözülmeyen kilitlenme bir kez bildirilir, sonrasında hiçbir öğe ilerlemez.
stays_locked()  {
    correct "$1" && prints "$1" "Kurtarma kapalı" &&
        prints "$1" "^Kilitlenme: 1 kez" &&
        ! sed '1,/KİLİTLENME 1 /d' "$dir/$1.log" | grep -q -e üretti -e tüketti
}
stops_on_time() { correct "$1" && ended_before "$1" 1500; }
warns()         { exits "$1" 0 && grep -q "UYARI: B tamponuna yazan yok" "$dir/$1.err"; }
detects_race()  {
    prints "$1" "Senkronizasyon: HATALI" && ! log_ok "$1" &&
        grep -q "oysa kilit" "$dir/$1.check"
}

# rejects <açıklama> <yapılandırma>: hatalı dosya, açıklayıcı bir mesajla
# (ve sıfırdan farklı bir çıkış koduyla) reddedilmelidir.
rejects() {
    printf "$2\n" > "$dir/bad.txt"
    ./pc_sim "$dir/bad.txt" > "$dir/bad.out" 2> "$dir/bad.err"
    code=$?
    refused() { [ $code -eq 1 ] && grep -q "^HATA: .*bad.txt:" "$dir/bad.err"; }
    check "hatalı yapılandırma reddedilir: $1" refused
}

# ---- Senaryolar: hepsi aynı anda çalışır --------------------------------

sed 's/^t:20/t:3/' configs/ornek.txt > "$dir/ornek.txt"
start ornek

sed 's/^t:5/t:3/' configs/kilitlenme.txt > "$dir/kilit.txt"
start kilit

sed 's/^tutbekle:1/tutbekle:0/' "$dir/kilit.txt" > "$dir/onlem.txt"
start onlem

{ cat "$dir/kilit.txt"; echo "sirali:1"; } > "$dir/sirali.txt"
start sirali

{ cat "$dir/kilit.txt"; echo "kurtarma:0"; } > "$dir/kalici.txt"
start kalici

cp tests/yogun.txt "$dir/yogun.txt"
start yogun

cp tests/yogun.txt "$dir/kilitsiz.txt"
start kilitsiz ./pc_sim_kilitsiz

# A ve B birbirini besler ama hiçbir öğe sistemden çıkmaz: ikisi de dolar.
printf 'A[2]\nB[2]\nt:2\nP1>A\nA>C1>B\nB>C2>A\nP1:1\nC1:1\nC2:1\n' > "$dir/halka.txt"
start halka

# P1 altı saniye uyur ama program 1 saniye sonra bitmelidir.
printf 'A[2]\nt:1\nP1>A\nP2>A\nA>C1\nP1:6000\nP2:5\nC1:5\n' > "$dir/uyku.txt"
start uyku

printf 'A[2]\nB[2]\nt:1\nP1>A\nA>C1\nB>C2\nP1:5\nC1:5\nC2:5\n' > "$dir/eksik.txt"
start eksik

# Süre 5 saniye ama yarım saniye sonra durdurulur (Ctrl+C ile aynı sinyal).
sed 's/^t:20/t:5/' configs/ornek.txt > "$dir/ctrlc.txt"
./pc_sim "$dir/ctrlc.txt" "$dir/ctrlc.log" > "$dir/ctrlc.out" 2> "$dir/ctrlc.err" &
ctrlc=$!
sleep 0.5
kill -INT $ctrlc
wait $ctrlc
echo $? > "$dir/ctrlc.code"
wait

# ---- Sonuçlar --------------------------------------------------------------

check "ödevdeki örnek doğru çalışır, kilitlenmez"            no_deadlock ornek
check "yoğun yükte öğe kaybolmaz, kilit paylaşılmaz"         correct yogun
check "kilitler etkisizken aynı denetim hatayı yakalar"      detects_race kilitsiz
check "zıt kilit sırası: kilitlenme çözülür, öğe kaybolmaz"  saves_items kilit
check "kilitlenme raporu döngüyü ve çekişmeyi gösterir"      reports_cycle kilit
check "tut-bekle kapalıyken aynı sistem kilitlenmez"         no_deadlock onlem
check "kilitler hep aynı sırada alınırsa kilitlenmez"        no_deadlock sirali
check "kurtarma kapalıyken kilitlenme kalıcı olur"           stays_locked kalici
check "dolu tampon döngüsü bir öğe feda edilerek çözülür"    drops_items halka
check "uzun uyuyan iş parçacığı bitişi geciktirmez"          stops_on_time uyku
check "Ctrl+C sonuçları yazdırarak durdurur"                 stops_on_time ctrlc
check "yazanı olmayan tampon için uyarı verilir"             warns eksik

rejects "süre yok"              'A[2]\nP1>A\nA>C1\nA>C2\nP1:1\nC1:1\nC2:1'
rejects "iki iş parçacığı"      'A[2]\nt:1\nP1>A\nA>C1\nP1:1\nC1:1'
rejects "tanımsız tampon"       'A[2]\nt:1\nP1>B\nA>C1\nA>C2\nP1:1\nC1:1\nC2:1'
rejects "sıfır boyutlu tampon"  'A[0]\nt:1\nP1>A\nA>C1\nA>C2\nP1:1\nC1:1\nC2:1'
rejects "süresi verilmeyen C2"  'A[2]\nt:1\nP1>A\nA>C1\nA>C2\nP1:1\nC1:1'
rejects "sayı olmayan süre"     'A[2]\nt:1\nP1>A\nA>C1\nA>C2\nP1:hızlı\nC1:1\nC2:1'
rejects "iki kez tanımlı P1"    'A[2]\nt:1\nP1>A\nP1>A\nA>C1\nP1:1\nC1:1'

echo
echo "$((passed + failed)) testin $passed tanesi geçti"
[ $failed -eq 0 ]
