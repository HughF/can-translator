CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra -Wshadow -Wconversion -Wno-sign-conversion -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE
CORE     = ../core/ctr_engine.c ../core/ctr_proto.c
SRC      = cantr.c sim.c link.c serial.c ctr_compile.c ctr_link.c ctr_simrun.c $(CORE)
HDR      = $(wildcard *.h ../core/*.h)

all: cantr cantr-simdev

cantr: $(SRC) $(HDR)
	$(CC) $(CFLAGS) -o $@ $(SRC)

# A fake module on a pseudo-terminal, running the same core as the firmware.
cantr-simdev: simdev.c $(CORE) $(HDR)
	$(CC) $(CFLAGS) -o $@ simdev.c $(CORE)

clean:
	rm -f cantr cantr-simdev

.PHONY: all clean
