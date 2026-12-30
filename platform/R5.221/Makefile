MODEL = R5
FW_VERSION = 221

TOP_DIR = ../..

AUTOEXEC_BASE = 0x800000
FIR_BASE = 0x800120

FIRMWARE_ID = 0x80000421
MAIN_FIRMWARE_ADDR = 0xE0100000

# user_mem_start from cstart, aligned up to 16
RESTARTSTART = 0x1994b0 # 0x1994A8 in ROM (cstart 0xE0100146)

# Cortex A9, binaries loaded as Thumb
CFLAGS_PLATFORM = -mthumb -mlong-calls
PLATFORM_ARCH = armv7-a

ML_BOOT_OBJ = boot-d678.o
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/function_overrides.o
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/start.o
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/ml.o
ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/faceyuv.o

# "make CONFIG_PTP=y": USB for development, docs/r5/USB-PTP.md
ifeq ($(CONFIG_PTP),y)
    ML_SRC_EXTRA_OBJS += $(BUILD_DIR)/usb.o
endif
ifneq ($(filter y,$(CONFIG_PTP_CHDK) $(CONFIG_PTP_ML)),)
    $(error the R5 has a USB operation of its own: only CONFIG_PTP=y)
endif

include ../Makefile
.DEFAULT_GOAL := $(BUILD_DIR)/size_ok

# Canon asserts at the start when less than 0x80010 bytes of its user memory are left;
# 16 KB more are kept free
$(BUILD_DIR)/size_ok: $(BUILD_DIR)/cam_complete
	@$(CROSS_COMPILE)nm $(BUILD_DIR)/magiclantern | awk '$$3 == "_bss_end" { print $$1 }' | \
	  { read end; used=$$((0x$$end - $(strip $(RESTARTSTART)))); max=$$((0x112D70 - 0x80010 - 16384)); \
	    echo "memory: $$used of $$max bytes"; [ $$used -le $$max ]; }
	@touch $@
