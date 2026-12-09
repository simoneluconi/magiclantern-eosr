MODULE_NAME = crmraw
MODULE_OBJS = $(BUILD_DIR)/crmraw.o $(BUILD_DIR)/crm_mem.o $(BUILD_DIR)/crm_source.o $(BUILD_DIR)/crm_encoder.o $(BUILD_DIR)/crm_take.o $(BUILD_DIR)/crm_play.o
TOP_DIR = ../..

# include modules environment
include $(TOP_DIR)/modules/Makefile

# ldrex/strex/dmb and __atomic builtins; Canon calls the callbacks as Thumb code
CFLAGS += -march=armv7-a -mthumb
# test builds only, e.g. make CRM_TEST_FLAGS=-DCRM_PLAY_DECODE=1 (in-camera CRM playback trial)
CFLAGS += $(CRM_TEST_FLAGS)

.DEFAULT_GOAL := $(BUILD_DIR)/module_complete
