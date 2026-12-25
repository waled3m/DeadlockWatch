# İşletim Sistemleri Projesi - Üretici/Tüketici
# make        : programı derler (pc_sim)
# make run    : ödevdeki örnek yapılandırmayla çalıştırır (20 sn);
#               loglar ornek.log dosyasına, sonuç ekrana yazılır
# make kilitlenme : bilerek kilitlenen örneği çalıştırır (5 sn)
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

clean:
	rm -rf build pc_sim pc_sim_tsan

.PHONY: all tsan run kilitlenme clean

-include $(OBJS:.o=.d)
