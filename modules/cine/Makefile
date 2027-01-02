MODULE_NAME = cine
FOLDERS = src src/diagrams
MODULE_OBJS = $(addprefix $(BUILD_DIR)/src/, cine.o cine_canon_api.o cine_core.o cine_crc.o cine_hooks_driver.o cine_log.o)
MODULE_OBJS += $(addprefix $(BUILD_DIR)/src/diagrams/, \
    cine_scale.o cine_waveform.o cine_waveform_driver.o cine_waveform_layer_driver.o cine_waveform_open_driver.o \
    cine_waveform_plan.o cine_waveform_program.o cine_waveform_task.o)
TOP_DIR = ../..

# include modules environment
include $(TOP_DIR)/modules/Makefile
.DEFAULT_GOAL := $(BUILD_DIR)/module_complete

# modules/Makefile makes no folder below build, as in modules/lua/Makefile
$(shell mkdir -p $(addprefix $(BUILD_DIR)/,$(FOLDERS)))
CFLAGS += $(addprefix -I,$(FOLDERS))
# Thumb code: Canon's program jumps into it
CFLAGS += -march=armv7-a -mthumb
# another camera, see src/cine_camera.h
CFLAGS += $(CFLAGS_CAMERA)

# one section instead of three, for the memory: see the file
$(BUILD_DIR)/$(MODULE_NAME).mo: LD += -T one_block.ld
$(BUILD_DIR)/$(MODULE_NAME).mo: one_block.ld
