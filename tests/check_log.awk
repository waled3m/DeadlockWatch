# check_log.awk - Bir log dosyasını baştan oynatarak senkronizasyonu doğrular.
#
# Kullanım: awk -f tests/check_log.awk ornek.log
#
# Programın kendi sayaçlarına güvenmez; yalnızca log satırlarından yola çıkar:
#   - Bir kilidi aynı anda tek bir iş parçacığı tutar (karşılıklı dışlama).
#   - Tampona yalnızca kilidini tutan dokunur (kritik bölge koruması).
#   - Öğeler girdikleri sırayla, tam bir kez çıkar (FIFO, kayıp/kopya yok).
#   - Öğe sayısı 0 ile kapasite arasında kalır.
#   - Yalnızca tampon gerçekten doluysa ya da boşsa beklenir.

# Her hata türünün yalnızca ilk örneği yazılır, hepsi sayılır.
function problem(kind, text) {
    problems++
    if (!seen[kind]++)
        print "HATA: satır " NR ": " text
}

function take(b) {
    if (b in owner)
        problem("lock", who " " b " kilidini aldı, oysa kilit " owner[b] \
                        " üzerinde")
    owner[b] = who
    taken++
}

function release(b) {
    if (owner[b] != who)
        problem("unlock", who " tutmadığı " b " kilidini bıraktı")
    delete owner[b]
}

# Öğeler queue[b, first] ... queue[b, last - 1] konumlarında sıralarını bekler.
function put(b, item) {
    queue[b, last[b] + 0] = item
    last[b]++
    items++
}

function get(b, item) {
    if (queue[b, first[b] + 0] != item)
        problem("order", item " sırası gelmeden ya da ikinci kez tüketildi")
    delete queue[b, first[b] + 0]
    first[b]++
}

# level: logdaki "[3/5]" biçimindeki doluluk
function check_access(b, level,    parts) {
    if (owner[b] != who)
        problem("access", who " " b " tamponuna kilitsiz erişti")
    gsub(/[^0-9\/]/, "", level)
    split(level, parts, "/")
    capacity[b] = parts[2]
    if (parts[1] != last[b] - first[b] || parts[1] + 0 > parts[2] + 0)
        problem("level", b " tamponunun doluluğu yanlış: " level)
}

# Yalnızca "[zaman] kimlik | mesaj" satırları olaydır; kilitlenme raporlarının
# satırları atlanır.
/^\[.* \| / {
    bar = index($0, " | ")
    split(substr($0, 1, bar - 1), head, /\] +/)
    who = head[2]
    sub(/ +$/, "", who)
    split(substr($0, bar + 3), m, " ")

    if (m[1] == "uyandı,") {
        take(m[2])
    } else if (m[2] == "kilidini" && m[3] == "aldı") {
        take(m[1])
    } else if (m[2] == "kilidini" && m[3] == "bıraktı") {
        release(m[1])
    } else if (m[2] == "dolu," || m[2] == "boş,") {
        size = last[m[1]] - first[m[1]]
        if (m[2] == "boş," ? size != 0 : size != capacity[m[1]])
            problem("wait", who " boşuna bekliyor: " m[1] " tamponunda " \
                            size " öğe var")
        release(m[1])
    } else if (m[2] == "üretti") {
        put(m[4], m[1])
        check_access(m[4], m[5])
    } else if (m[2] == "tüketti") {
        get(m[4], m[1])
        check_access(m[4], m[5])
    }
}

END {
    for (b in owner)
        problem("end", b " kilidi sonunda bırakılmamış")
    if (taken == 0)
        problem("empty", "logda hiç kilit olayı yok")
    if (problems > 0) {
        print problems " sorun bulundu"
        exit 1
    }
    print taken " kilit alma ve " items " öğe denetlendi, sorun yok"
}
