CC := gcc
CPPFLAGS := -Isrc -Isrc/common -Icommon
CFLAGS := -std=c11 -Wall -Wextra -Wpedantic -pthread

# Yalnızca uygulama kaynaklarını al. Kökteki test_main.c ayrı kalır.
KAYNAKLAR := $(wildcard src/*.c src/common/*.c common/*.c)
NESNELER := $(patsubst %.c,build/%.o,$(KAYNAKLAR))

build/grup-static: $(NESNELER)
	$(CC) $(LDFLAGS) -o $@ $^ -pthread $(LDLIBS)

# Dizin yapısını koru ve her nesnenin başlık bağımlılıklarını kaydet.
build/%.o: %.c
	mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

-include $(NESNELER:.o=.d)

.PHONY: clean
clean:
	$(RM) -r build
