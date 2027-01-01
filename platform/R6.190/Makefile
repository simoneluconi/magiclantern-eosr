MODEL = R6
FW_VERSION = 190

TOP_DIR = ../..

AUTOEXEC_BASE = 0x800000
FIR_BASE = 0x800120

FIRMWARE_ID = 0x80000453
MAIN_FIRMWARE_ADDR = 0xE0100000

# user_mem_start from cstart struct. Align to 0x10 up
RESTARTSTART = 0x1900A0 # 0x190098 in ROM (cstart 0xE0100146: r5 + 0x800)

# Cortex A9, binaries loaded as Thumb
CFLAGS_PLATFORM = -mthumb -mlong-calls
PLATFORM_ARCH = armv7-a

ML_BOOT_OBJ = boot-d678.o
# on another firmware than 1.9.0 the camera starts without Magic Lantern: src/canon_start.c
START_CANON_ON_OTHER_FIRMWARE = y
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/function_overrides.o
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/faceyuv.o
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/af_frames.o
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/compositor-r6.o

# short in-camera help for this camera, made from doc/r6cam
ML_HELP_DIR = $(TOP_DIR)/platform/R6.190/doc

include ../Makefile
.DEFAULT_GOAL := $(BUILD_DIR)/cam_complete
