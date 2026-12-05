CC = x86_64-w64-mingw32-gcc
CFLAGS ?= -O2 -Wall -Wextra
LDLIBS = -luser32

all: winex11-popup-repro.exe

winex11-popup-repro.exe: winex11-popup-repro.c
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< $(LDLIBS)

clean:
	rm -f winex11-popup-repro.exe

.PHONY: all clean
