#!/bin/sh
# Coffman deneyi: make coffman (yaklaşık 1 dakika)
#
# Kilitlenme için dört koşul AYNI ANDA gerekir (Coffman koşulları): karşılıklı
# dışlama, tut ve bekle, zorla geri alınamama ve döngüsel bekleme. Biri bile
# kırılsa kilitlenme kalıcı olamaz; ama her birinin bedeli farklıdır.
#
# Bu betik Deney 3'ü beş kez çalıştırır: önce dört koşul da sağlanırken, sonra
# her seferinde yalnızca BİR koşulu kırarak. Çalıştırmalar işlemciyi neredeyse
# hiç kullanmadığı için aynı anda yapılır.

out=sonuclar/coffman.txt
dir=$(mktemp -d) || exit 1
trap 'rm -rf "$dir"' EXIT

# start <ad> <program> <ayar...>: Deney 3'ü verilen ayarlarla arka planda başlatır.
start() {
    name=$1
    program=$2
    shift 2
    { grep -v '^tutbekle:' configs/deney3.txt; printf '%s\n' "$@"; } \
        > "$dir/$name.txt"
    "$program" "$dir/$name.txt" "$dir/$name.log" > "$dir/$name.out" &
}

# row <ad> <koşul> <nasıl kırıldı>: tablonun bir satırını yazar. Hataları
# program değil, logu baştan oynatan check_log.awk sayar.
row() {
    errors=$(awk -f tests/check_log.awk "$dir/$1.log" |
                 awk '/sorun bulundu$/ { print $1 }')
    awk -v condition="$2" -v how="$3" -v errors="${errors:-0}" '
        /^Verim:/            { finished = $5 }
        /^Kilitlenme: [0-9]/ { found = $2 }
        /^Senkronizasyon:/   { data = $2 == "DOĞRU" ? "doğru" : "BOZUK" }
        END { printf "%s%s%10d %14s %13d   %s\n", condition, how, found,
                     finished, errors, data }' "$dir/$1.out"
}

echo "Coffman deneyi çalışıyor (60 sn)..."
start hicbiri  ./pc_sim          tutbekle:1 kurtarma:0
start dislama  ./pc_sim_kilitsiz tutbekle:1 kurtarma:0
start tutbekle ./pc_sim          tutbekle:0 kurtarma:0
start gerialma ./pc_sim          tutbekle:1 kurtarma:1
start dongu    ./pc_sim          tutbekle:1 kurtarma:0 sirali:1
wait

mkdir -p sonuclar
{
    echo "Deney 3'te Coffman koşulları tek tek kırılırsa ne olur? (her biri 60 sn)"
    echo
    echo "Kırılan koşul             Nasıl kırıldı?                  Kilitlenme  Tamamlanan/sn    Log hatası   Veri"
    row hicbiri  "hiçbiri                   " "-                               "
    row dislama  "1. karşılıklı dışlama     " "kilitler etkisiz                "
    row tutbekle "2. tut ve bekle           " "aynı anda tek kilit tutulur     "
    row gerialma "3. zorla geri alınamama   " "kurbanın kilidi geri alınır     "
    row dongu    "4. döngüsel bekleme       " "kilitler hep aynı sırada alınır "
    echo
    echo "Hiçbiri kırılmazsa ilk kilitlenme kalıcı olur ve sistem durur. Birini kırmak"
    echo "yeter ama bedeli değişir: 1'de veri bozulur, 3'te kilitlenme fark edilene"
    echo "kadar beklenir, 4'te kilitler işleme boyunca tutulduğu için sıra oluşur."
    echo "Log hatası: tests/check_log.awk'ın logu baştan oynatırken bulduğu ihlaller."
} | tee "$out"
