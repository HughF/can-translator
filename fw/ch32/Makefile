# Firmware for the CH32V307RCT6. Needs ch32fun and a RISC-V gcc:
#   make CH32FUN_ROOT=~/tools/ch32fun PATH=~/tools/xpack-riscv-none-elf-gcc/bin:$PATH
all : build

CH32FUN_ROOT ?= $(HOME)/tools/ch32fun
TARGET := translator
TARGET_MCU := CH32V307
TARGET_MCU_PACKAGE := CH32V307RCT6
ADDITIONAL_C_FILES := $(CH32FUN_ROOT)/extralibs/fsusb.c ../../core/ctr_engine.c ../../core/ctr_proto.c
EXTRA_CFLAGS += -I. -I$(CH32FUN_ROOT)/extralibs

include $(CH32FUN_ROOT)/ch32fun/ch32fun.mk

board.h : ../../hw/pinmap.json gen_board.py
	python3 gen_board.py ../../hw/pinmap.json > $@

$(TARGET).elf : board.h
build : $(TARGET).bin
flash : cv_flash
clean : cv_clean
.PHONY : all build flash clean
