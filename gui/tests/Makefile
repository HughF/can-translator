# Back-end tests of cantr-gui:  make test   (run from anywhere: make -C gui/tests test)
CC      ?= cc
G        = ..
include $(G)/core.mk

SAN      = -fsanitize=address,undefined -fno-sanitize-recover=all
CFLAGS   = -std=c99 -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE -O1 -g $(SAN) -Wall -Wextra -Wshadow -Wpointer-arith \
           -Wstrict-prototypes $(patsubst -I%,-I$(G)/%,$(CG_INC)) $(shell sdl2-config --cflags) \
           -I$(shell sdl2-config --prefix)/include
LIBS     = $(shell sdl2-config --libs)

SRC      = $(CG_CORE:%=$(G)/src/%.c) $(CG_SHARED:%=$(G)/%)
HDR      = $(wildcard $(G)/src/cg_*.h $(G)/../host/*.h $(G)/../core/*.h) test.h
BIN      = $(CG_TESTS:%=build/%)

all: $(BIN)

build/%: %.c $(SRC) $(HDR)
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $< $(SRC) $(LIBS)

# cantr is what test_sim compares with, cantr-simdev what test_link talks to
host:
	$(MAKE) -C $(G)/../host

test: all host
	@for t in $(BIN); do ./$$t $(abspath $(G)/..) || exit 1; done

clean:
	rm -rf build

.PHONY: all host test clean
