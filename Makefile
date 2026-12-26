# İşletim Sistemleri Projesi - Üretici/Tüketici simülasyonu
#
#   make             programı derler (pc_sim)
#   make run         ödevdeki örnek yapılandırmayı çalıştırır (20 sn);
#                    loglar ornek.log dosyasına, sonuç ekrana yazılır
#   make kilitlenme  bilerek kilitlenen örneği çalıştırır (5 sn)
#   make deney1      bir deneyi çalıştırır (60 sn; deney1 ... deney5). Ekran
#                    çıktısı sonuclar/deney1.txt, log sonuclar/deney1.log olur
#   make deneyler    beş deneyi sırayla çalıştırır (5 dk)
#   make coffman     kilitlenmenin dört koşulunu tek tek kırar (1 dk)
#   make ekdeney     Deney 3'ü farklı tespit aralıklarıyla tekrarlar (1 dk)
#   make test        otomatik testleri çalıştırır (yaklaşık 5 sn)
#   make kilitsiz    kilitler olmasaydı neyin bozulacağını gösterir (4 sn)
#   make tsan        örneği yarış durumu (race condition) denetimiyle çalıştırır
#   make clean       derleme çıktılarını ve bu klasördeki logları siler

CC       = gcc
CPPFLAGS = -D_POSIX_C_SOURCE=200809L -Isrc
CFLAGS   = -std=c11 -Wall -Wextra -Wpedantic -g -O2 -pthread
LDFLAGS  = -pthread

SRCS = $(wildcard src/*.c src/common/*.c)
OBJS = $(SRCS:src/%.c=build/%.o)

all: pc_sim

pc_sim: $(OBJS)
	$(CC) $(LDFLAGS) $^ -o $@

# -MMD -MP: .h dosyaları değişince ilgili .c dosyaları yeniden derlenir
build/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

# setarch -R bellek adreslerinin rastgele seçilmesini kapatır; yeni Linux
# çekirdeklerinde ThreadSanitizer bu olmadan başlayamayabilir.
tsan: pc_sim_tsan
	setarch -R ./pc_sim_tsan configs/ornek.txt tsan.log

pc_sim_tsan: $(SRCS) $(wildcard src/*.h src/common/*.h)
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsanitize=thread $(SRCS) -o $@

run: pc_sim
	./pc_sim configs/ornek.txt ornek.log

kilitlenme: pc_sim
	./pc_sim configs/kilitlenme.txt kilitlenme.log

DENEYLER = deney1 deney2 deney3 deney4 deney5

deneyler: $(DENEYLER)

# $@ hedefin adıdır; örneğin deney1 için configs/deney1.txt okunur
$(DENEYLER): pc_sim
	@mkdir -p sonuclar
	@echo "$@ çalışıyor (60 sn)..."
	@./pc_sim configs/$@.txt sonuclar/$@.log > sonuclar/$@.txt; \
	  code=$$?; cat sonuclar/$@.txt; exit $$code

coffman: pc_sim pc_sim_kilitsiz
	@sh tests/coffman.sh

ekdeney: pc_sim
	@sh tests/ek_deney.sh

test: pc_sim pc_sim_kilitsiz
	@sh tests/test.sh

# --wrap: bu fonksiyonların yerine tests/kilitsiz.c'dekiler çağrılır
WRAP = -Wl,--wrap=pthread_mutex_trylock,--wrap=pthread_mutex_unlock \
       -Wl,--wrap=pthread_cond_timedwait,--wrap=track_acquired

pc_sim_kilitsiz: $(OBJS) tests/kilitsiz.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WRAP) $^ -o $@

SONUC = sed -n '/SONUÇ/,/Senkronizasyon/p'

kilitsiz: pc_sim pc_sim_kilitsiz
	@echo "Kilitler etkisiz:"
	@./pc_sim_kilitsiz tests/yogun.txt build/kilitsiz.log | $(SONUC)
	@echo; echo "Aynı yapılandırma, kilitler çalışıyor:"
	@./pc_sim tests/yogun.txt build/yogun.log | $(SONUC)

clean:
	rm -rf build pc_sim pc_sim_tsan pc_sim_kilitsiz *.log

.PHONY: all tsan run kilitlenme deneyler $(DENEYLER) coffman ekdeney test \
        kilitsiz clean

-include $(OBJS:.o=.d)
