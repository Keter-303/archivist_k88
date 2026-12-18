LIB = src/compressor.c src/extractor.c src/crypto.c src/tempfile.c
HEADER = include/k88_api.h

CC ?= gcc
CFLAGS ?= -O2 -Wall -Wextra
CFLAGS += -std=c99 -Iinclude
LDLIBS = -lz -lcrypto
PREFIX ?= /usr/local

all: k88

k88: $(LIB) src/k88_main.c $(HEADER)
	$(CC) $(CFLAGS) $(LIB) src/k88_main.c -o $@ $(LDLIBS)

k88_test: $(LIB) tests/tests.c $(HEADER)
	$(CC) $(CFLAGS) $(LIB) tests/tests.c -o $@ $(LDLIBS)

test: k88_test
	./k88_test

install: k88
	install -D -m 755 k88 $(DESTDIR)$(PREFIX)/bin/k88

clean:
	rm -f k88 k88_test

.PHONY: all test install clean
