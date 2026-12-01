# Makefile – trzy programy do bin/. `make nolock` = wersja bez blokady parkingu (demo data race).
CC      = gcc
CFLAGS  = -std=gnu11 -Wall -Wextra -pthread -Iinclude $(EXTRA)
LDLIBS  = -pthread -lrt
HDR     = include/common.h

all: bin/parking bin/klient bin/admin

bin/parking: src/parking.c src/gate.c src/controller.c src/shm.c $(HDR)
	@mkdir -p bin
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^) $(LDLIBS)

bin/klient: src/klient.c src/shm.c $(HDR)
	@mkdir -p bin
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^) $(LDLIBS)

bin/admin: src/admin.c src/shm.c $(HDR)
	@mkdir -p bin
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^) $(LDLIBS)

nolock:
	$(MAKE) clean
	$(MAKE) all EXTRA=-DNO_LOCK

clean:
	rm -rf bin

.PHONY: all nolock clean
