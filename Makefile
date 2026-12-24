# make        build the PC tool
# make test   build and run every test that needs no hardware
# make fw     build the firmware (needs ch32fun and a RISC-V gcc, see fw/README.md)

all:
	$(MAKE) -C host

test: all
	tests/run.sh
	tests/link.sh
	$(CC) -std=c11 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all \
		-DCTR_PARANOID -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE -o tests/fuzz tests/fuzz.c host/ctr_compile.c core/ctr_engine.c
	tests/fuzz 200000 1

fw:
	$(MAKE) -C fw/ch32 build

clean:
	$(MAKE) -C host clean
	rm -f tests/fuzz

.PHONY: all test fw clean
