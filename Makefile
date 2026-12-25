# İşletim Sistemleri Projesi - Üretici/Tüketici
# make        : programı derler (pc_sim)
# make run    : ödevdeki örnek yapılandırmayla çalıştırır (20 sn);
#               loglar ornek.log dosyasına, sonuç ekrana yazılır
# make kilitlenme : bilerek kilitlenen örneği çalıştırır (5 sn)
# make deney1  : ödevdeki 1. deneyi çalıştırır (60 sn); deney2 ... deney5 de
#               aynı biçimdedir, loglar deney1.log gibi dosyalara yazılır
# make deneyler : beş deneyi sırayla çalıştırır (yaklaşık 5 dakika)
# make tsan   : örneği yarış durumu (race condition) denetimiyle çalıştırır
# make clean  : derleme çıktılarını siler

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

# Deneyler aynı anda değil sırayla çalışır; yoksa birbirinin ölçümünü bozarlar.
deney1 deney2 deney3 deney4 deney5: pc_sim
	./pc_sim configs/$@.txt $@.log

deneyler: pc_sim
	@for i in 1 2 3 4 5; do \
		echo "##### DENEY $$i #####"; \
		./pc_sim configs/deney$$i.txt deney$$i.log || exit 1; \
		echo; \
	done

clean:
	rm -rf build pc_sim pc_sim_tsan

.PHONY: all tsan run kilitlenme deneyler deney1 deney2 deney3 deney4 deney5 clean

-include $(OBJS:.o=.d)
