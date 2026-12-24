# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Hugh Frater
#
# cantr-gui - configure the CAN translator module
#
#   make            build ./cantr-gui
#   make test       build and run the unit tests (ASan + UBSan)
#   make debug      sanitised build of the program itself
#   make run        build and open it
#   make windows        cross-compile cantr-gui.exe with mingw-w64
#   make windows-dist   exe + SDL2.dll + docs, zipped, in dist/
#   make appimage       portable Linux x86_64 AppImage in dist/
#   make release        windows-dist + appimage + dist/SHA256SUMS.txt
#   make clean
#
# Dependencies: SDL2 only. Nuklear is vendored in third_party/.
#   Debian/Ubuntu   sudo apt install libsdl2-dev
#   Arch            sudo pacman -S sdl2
#   macOS           brew install sdl2
#
# Run from this directory, or with make -C gui.

CC      ?= cc
UNAME   := $(shell uname -s)

SRC_DIR  = src
TEST_DIR = tests
OBJ_DIR  = build

.DEFAULT_GOAL := all

# ---------------------------------------------------------------------
# The back end's list: everything that is not drawing. core.mk sets
#   CG_CORE    basenames of sources in src/
#   CG_SHARED  C files outside gui/ to compile in, as paths from gui/
#   CG_TESTS   basenames of test programs in tests/
#   CG_INC     extra -I flags
# Without it only the window shell is built.
# ---------------------------------------------------------------------

CG_CORE   =
CG_SHARED =
CG_TESTS  =
CG_INC    =
-include core.mk

# ---------------------------------------------------------------------
# UI SOURCES - add new cg_ui_*.c pages HERE
# ---------------------------------------------------------------------
UI_SRCS = cg_theme cg_config \
          cg_ui cg_ui_top cg_ui_pages cg_ui_dialogs \
          cg_ui_app cg_ui_file cg_ui_rules cg_ui_monitor cg_ui_sim \
          cg_ui_device cg_ui_help \
          cg_main
# ---------------------------------------------------------------------

WARN    = -Wall -Wextra -Wshadow -Wpointer-arith -Wstrict-prototypes \
          -Wno-unused-parameter

# The Help page's text, made from the language reference with sh, od and sed.
GEN_DIR  = $(OBJ_DIR)/gen
HELP_MD  = ../docs/LANGUAGE.md
HELP_H   = $(GEN_DIR)/cg_help_text.h

CFLAGS  = -std=c99 -O2 $(WARN) -MMD -MP -I$(SRC_DIR) -Ithird_party -I$(GEN_DIR) $(CG_INC)
LDLIBS  = -lm

# Nuklear's single-header implementation trips these in code we do not own.
NK_CFLAGS = -Wno-unused-function -Wno-sign-compare -Wno-implicit-fallthrough

ifeq ($(UNAME),Darwin)
    CFLAGS += -D_DARWIN_C_SOURCE
else
    CFLAGS += -D_DEFAULT_SOURCE
endif

SDL_CFLAGS := $(shell sdl2-config --cflags 2>/dev/null)
SDL_LIBS   := $(shell sdl2-config --libs 2>/dev/null)

ifeq ($(UNAME),Darwin)
    # The sources include <SDL2/SDL.h>, but sdl2-config only names
    # .../include/SDL2, and Apple's compiler does not search Homebrew's prefix
    # by itself.
    SDL_CFLAGS += -I$(shell sdl2-config --prefix 2>/dev/null)/include
endif

# The serial port has its own thread.
ifneq ($(OS),Windows_NT)
    THREADS = -pthread
endif

# ---------------------------------------------------------------------
# Sources
# ---------------------------------------------------------------------

ifeq ($(OS),Windows_NT)
    PLAT = plat_win32
else
    PLAT = plat_posix
endif

# Object for a shared file: ../core/x.c -> <dir>/shared/core/x.o, so that no
# two can collide and none lands outside build/.
shared_obj = $(1)/shared/$(patsubst %.c,%.o,$(subst ../,,$(2)))

LOCAL_OBJS  = $(addprefix $(OBJ_DIR)/,$(addsuffix .o,$(CG_CORE) $(PLAT) $(UI_SRCS)))
SHARED_OBJS = $(foreach s,$(CG_SHARED),$(call shared_obj,$(OBJ_DIR),$(s)))
OBJS        = $(LOCAL_OBJS) $(SHARED_OBJS)
TARGET      = cantr-gui

.PHONY: all clean distclean test debug run windows windows-dist appimage release

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(THREADS) $(OBJS) -o $@ $(SDL_LIBS) $(LDLIBS)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) $(THREADS) $(SDL_CFLAGS) $(NK_CFLAGS) -c $< -o $@

define SHARED_RULE
$(call shared_obj,$(OBJ_DIR),$(1)): $(1)
	@mkdir -p $$(dir $$@)
	$$(CC) $$(CFLAGS) $$(THREADS) $$(SDL_CFLAGS) -c $$< -o $$@
endef
$(foreach s,$(CG_SHARED),$(eval $(call SHARED_RULE,$(s))))

$(OBJ_DIR):
	@mkdir -p $(OBJ_DIR)

$(HELP_H): $(HELP_MD)
	@mkdir -p $(GEN_DIR)
	{ echo 'static const unsigned char cg_help_text[] = {'; \
	  od -An -v -tu1 $< | sed 's/[0-9][0-9]*/&,/g'; echo '0};'; } > $@

$(OBJ_DIR)/cg_ui_help.o $(OBJ_DIR)/win/cg_ui_help.o: $(HELP_H)

-include $(OBJS:.o=.d)

# ---------------------------------------------------------------------
# Tests - always sanitised. A test that only passes without ASan has not
# passed. The programs in CG_TESTS are built and run by tests/Makefile, which
# belongs to the back end. tests/link.sh, if there is one, runs afterwards.
# ---------------------------------------------------------------------

test:
ifeq ($(strip $(CG_TESTS)),)
	@echo "no unit tests defined"
else
	$(MAKE) -C $(TEST_DIR) test
endif
	@if [ -f $(TEST_DIR)/link.sh ]; then sh $(TEST_DIR)/link.sh; fi

# In two steps, so that make -j cannot clean while it builds.
debug:
	$(MAKE) clean
	$(MAKE) all CC="$(CC) -g -O0 -fsanitize=address,undefined" \
	    CFLAGS='$(filter-out -O2,$(CFLAGS))'

run: $(TARGET)
	./$(TARGET)

# ---------------------------------------------------------------------
# Windows cross-build (mingw-w64)
#
#   sudo pacman -S --needed mingw-w64-gcc          (Arch; apt: mingw-w64)
#   tools/win/get-sdl2.sh                          (downloads and unpacks)
#
# Arch has no mingw pkg-config and no mingw SDL2 package, so the SDK is
# pointed at by path rather than discovered. Windows objects go in their own
# directory: sharing build/ with the native build links host .o files into
# the .exe and fails in confusing ways.
# ---------------------------------------------------------------------

SDL2_VER   ?= 2.32.10
SDL2_MINGW ?= tools/win/SDL2-$(SDL2_VER)/x86_64-w64-mingw32

WIN_CC     = x86_64-w64-mingw32-gcc
WIN_RC     = x86_64-w64-mingw32-windres
WIN_OBJ    = $(OBJ_DIR)/win
WIN_TARGET = cantr-gui.exe
WIN_RES    = $(WIN_OBJ)/cantr-gui_res.o
WIN_DIST   = dist/cantr-gui-$(CG_VERSION)-win64

# The version in the file's Properties tab is read from the same header the
# program prints, so the two cannot disagree. Leading zeros are stripped: the
# resource compiler reads 08 as a malformed octal constant.
CG_VERSION := $(shell sed -n 's/.*CANTR_GUI_VERSION "\([^"]*\)".*/\1/p' \
                      $(SRC_DIR)/cg_version.h)
CG_VER_A   := $(shell echo $(CG_VERSION) | cut -d. -f1 | sed 's/^0*//')
CG_VER_B   := $(shell echo $(CG_VERSION) | cut -d. -f2 | sed 's/^0*//')
CG_VER_C   := $(shell echo $(CG_VERSION) | cut -d. -f3 | sed 's/^0*//')
# A second release on one day is YYYY.MM.DD.N; a plain date gives 0.
CG_VER_D   := $(or $(shell echo $(CG_VERSION) | cut -s -d. -f4 | sed 's/^0*//'),0)

WIN_OBJS = $(addprefix $(WIN_OBJ)/,$(addsuffix .o,$(CG_CORE) plat_win32 $(UI_SRCS))) \
           $(foreach s,$(CG_SHARED),$(call shared_obj,$(WIN_OBJ),$(s)))

# _USE_MATH_DEFINES: mingw's math.h hides M_PI in strict C99.
# __USE_MINGW_ANSI_STDIO: mingw's own printf, which has %zu.
# Both SDL include paths: the program says <SDL2/SDL.h>, and the vendored
# nuklear_sdl_renderer.h says <SDL.h>.
WIN_CFLAGS  = -std=c99 -O2 $(WARN) -MMD -MP -I$(SRC_DIR) -Ithird_party -I$(GEN_DIR) $(CG_INC) \
              -D_USE_MATH_DEFINES -D__USE_MINGW_ANSI_STDIO=1 \
              -I$(SDL2_MINGW)/include -I$(SDL2_MINGW)/include/SDL2

# -mwindows: no console window behind the program; the command line
# reattaches to the console it was started from. -static-libgcc so the only
# DLL to ship is SDL2's.
WIN_LDFLAGS = -mwindows -static-libgcc -L$(SDL2_MINGW)/lib
WIN_LIBS    = -lmingw32 -lSDL2main -lSDL2 -lshell32 -lsetupapi -ladvapi32 -luuid -lm

windows: $(WIN_TARGET)

$(WIN_TARGET): $(WIN_OBJS) $(WIN_RES)
	@test -f $(SDL2_MINGW)/lib/libSDL2.a || { \
	    echo "No SDL2 mingw SDK at $(SDL2_MINGW)"; \
	    echo "Run tools/win/get-sdl2.sh, or set SDL2_MINGW=<dir>"; \
	    exit 1; }
	$(WIN_CC) $(WIN_OBJS) $(WIN_RES) -o $@ $(WIN_LDFLAGS) $(WIN_LIBS)

$(WIN_OBJ)/%.o: $(SRC_DIR)/%.c | $(WIN_OBJ)
	$(WIN_CC) $(WIN_CFLAGS) $(NK_CFLAGS) -c $< -o $@

define WIN_SHARED_RULE
$(call shared_obj,$(WIN_OBJ),$(1)): $(1)
	@mkdir -p $$(dir $$@)
	$$(WIN_CC) $$(WIN_CFLAGS) -c $$< -o $$@
endef
$(foreach s,$(CG_SHARED),$(eval $(call WIN_SHARED_RULE,$(s))))

$(WIN_RES): tools/win/cantr-gui.rc tools/win/cantr-gui.manifest tools/win/cantr-gui.ico \
            $(SRC_DIR)/cg_version.h | $(WIN_OBJ)
	$(WIN_RC) -I tools/win -I $(SRC_DIR) \
	    -DCG_VER_A=$(CG_VER_A) -DCG_VER_B=$(CG_VER_B) -DCG_VER_C=$(CG_VER_C) \
	    -DCG_VER_D=$(CG_VER_D) \
	    -o $@ tools/win/cantr-gui.rc

$(WIN_OBJ):
	@mkdir -p $(WIN_OBJ)

-include $(WIN_OBJS:.o=.d)

windows-dist: $(WIN_TARGET)
	@rm -rf $(WIN_DIST) $(WIN_DIST).zip
	@mkdir -p $(WIN_DIST)/examples
	cp $(WIN_TARGET) $(WIN_DIST)/
	cp $(SDL2_MINGW)/bin/SDL2.dll $(WIN_DIST)/
	cp LICENSE $(WIN_DIST)/LICENSE.txt
	cp README.md $(WIN_DIST)/README.md
	cp ../examples/*.ctr $(WIN_DIST)/examples/
	cd dist && zip -qr $(notdir $(WIN_DIST)).zip $(notdir $(WIN_DIST))
	@echo "packaged dist/$(notdir $(WIN_DIST)).zip"

# ---------------------------------------------------------------------
# Portable Linux binary (AppImage) - built against an older glibc inside
# bubblewrap. See tools/linux/make-appimage.sh.
# ---------------------------------------------------------------------

appimage:
	tools/linux/make-appimage.sh

release: windows-dist appimage
	cd dist && sha256sum *.zip *.AppImage > SHA256SUMS.txt
	@ls -1 dist

# clean leaves dist/ alone: the AppImage build runs `make clean` inside its
# build box, and a release assembles both packages into the same dist/.
clean:
	rm -rf $(OBJ_DIR) $(TARGET) $(WIN_TARGET) $(TEST_DIR)/build

distclean: clean
	rm -rf dist
