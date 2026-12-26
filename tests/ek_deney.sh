#!/bin/sh
# Ek deney: Deney 3 (kilitlenme) farklı ayarlarla tekrarlanır (make ekdeney).
#
# 1. tespit:N   - kilitlenme denetimi N ms'de bir yapılırsa ne değişir?
# 2. tutbekle:0 - kilit tutarken başka kilit beklenmezse (önleme) ne olur?
#
# Çalıştırmalar işlemciyi neredeyse hiç kullanmadığı için aynı anda yapılır.

out=sonuclar/ek_deney.txt
dir=$(mktemp -d) || exit 1
trap 'rm -rf "$dir"' EXIT
settings="tespit:10 tespit:25 tespit:50 tespit:100 tespit:250 tespit:500
          tespit:1000 tutbekle:0"

echo "Ek deney çalışıyor (60 sn)..."
for s in $settings; do
    # Ayarın varsa eski değeri silinir, yenisi sona eklenir.
    { grep -v "^${s%:*}:" configs/deney3.txt; echo "$s"; } > "$dir/$s.txt"
    ./pc_sim "$dir/$s.txt" /dev/null > "$dir/$s.out" &
done
wait

mkdir -p sonuclar
{
    echo "Deney 3'ün farklı ayarlarla tekrarı (her biri 60 sn)"
    echo
    echo "Ayar          Tamamlanan/sn  Kilitlenme/dk  Fark edilme (ms)  Kaybolan öğe"
    for s in $settings; do
        awk -v name="$s" '
            /^Verim:/              { finished = $5 }
            /^Kilitlenme: [0-9]/   { rate = $5 + 0; lost = $NF }
            /^Fark edilme süresi:/ { delay = $5 }
            END { printf "%-12s %14s %14d %17d %13d\n", name, finished, rate,
                         delay, lost }' "$dir/$s.out"
    done
} | tee "$out"
