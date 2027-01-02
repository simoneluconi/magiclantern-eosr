# The PC tests of the module Cine (modules/cine). README.md says more.
#
#   make -C modules/cine/tests                              builds and runs all tests, for each camera that the module has a file for
#   make -C modules/cine/tests TESTS="test_cine_scale"      some of the tests
#   make -C modules/cine/tests CAMERA=r6_190                one camera
#
# A camera with a new firmware, or another camera, is a new file modules/cine/src/cine_<camera>_<firmware>.h. It is found by itself, and all tests run once
# more with its addresses and sizes. A new file test_*.cc is found by itself too.
#
# The tests are in C++ and need GoogleTest and GoogleMock: from the system (Ubuntu: libgtest-dev and libgmock-dev), or GTEST=folder with the sources of
# GoogleTest. The files of the module and of Magic Lantern are compiled as C. Nothing here needs a camera.

CC ?= gcc
CXX ?= g++
TOP := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../../..)
HERE := modules/cine/tests
HELPERS := $(HERE)/helpers
OUT ?= $(TOP)/$(HERE)/build
GTEST ?=
export GTEST

# The folders of the module. A name in a line "FROM:" is looked for in all of them, and in helpers/
MODULE_FOLDERS := modules/cine/src modules/cine/src/diagrams
CAMERAS := $(patsubst cine_%.h,%,$(notdir $(wildcard $(TOP)/modules/cine/src/cine_*_[0-9][0-9][0-9].h)))
TEST_FILES := $(patsubst $(TOP)/%,%,$(wildcard $(TOP)/$(HERE)/test_*.cc $(TOP)/$(HERE)/*/test_*.cc))
ALL_TESTS := $(sort $(basename $(notdir $(TEST_FILES))))
TESTS ?= $(ALL_TESTS)

ifndef CAMERA

# Once for each camera
test:
	@[ -n "$(CAMERAS)" ] || { echo "There is no file modules/cine/src/cine_<camera>_<firmware>.h"; exit 1; }
	@failed=; for c in $(CAMERAS); do $(MAKE) --no-print-directory -C $(TOP)/$(HERE) CAMERA=$$c test || failed="$$failed $$c"; done; \
	if [ -n "$$failed" ]; then echo "FAILED for:$$failed"; exit 1; fi

else

ifeq ($(filter $(CAMERA),$(CAMERAS)),)
$(error There is no modules/cine/src/cine_$(CAMERA).h. There is: $(CAMERAS))
endif
ifneq ($(filter-out $(ALL_TESTS),$(TESTS)),)
$(error There is no $(filter-out $(ALL_TESTS),$(TESTS)). There is: $(ALL_TESTS))
endif
B := $(OUT)/$(CAMERA)
# Magic Lantern's headers are compiled for the camera's folder in platform/: R6 and 1.9.0 are platform/R6.190
word_in_file = $(shell sed -nE 's/^\#define $(1) +"([^"]*)".*/\1/p' $(TOP)/modules/cine/src/cine_$(CAMERA).h)
PLATFORM := $(call word_in_file,CINE_CAMERA).$(subst .,,$(call word_in_file,CINE_FIRMWARE))
ifeq ($(wildcard $(TOP)/platform/$(PLATFORM)),)
$(error There is no folder platform/$(PLATFORM) for modules/cine/src/cine_$(CAMERA).h)
endif

# Each test says in its line "FROM:" which sources of the module, and which files of helpers/, belong to it
test_file = $(filter %/$(1).cc,$(TEST_FILES))
from = $(shell sed -n 's/^\/\/ FROM: *//p' $(TOP)/$(call test_file,$(1)))
find_source = $(or $(patsubst $(TOP)/%,%,$(wildcard $(foreach d,$(MODULE_FOLDERS) $(HELPERS),$(TOP)/$(d)/$(1)))),$(error There is no $(1)))
$(foreach t,$(ALL_TESTS),$(eval $(t)_FROM := $(foreach f,$(call from,$(t)),$(call find_source,$(f)))))

# The addresses of our functions have to fit into 32 bits, as on the camera: -no-pie
GMOCK_HEADERS := $(if $(GTEST),-isystem $(GTEST)/googlemock/include -isystem $(GTEST)/googletest/include)
GMOCK_LIBRARY := $(if $(GTEST),$(OUT)/gmock/libgmock.a,-lgmock -lgtest)
FLAGS := -g -O1 -no-pie -ffunction-sections -fdata-sections -Wall -Wextra -Werror -Wno-int-to-pointer-cast -Wno-unused-parameter -Wno-unused-function \
    -DCINE_CAMERA_FILE='"cine_$(CAMERA).h"' -iquote $(TOP)/$(HELPERS) $(addprefix -iquote $(TOP)/,$(MODULE_FOLDERS)) -iquote $(TOP)/src $(EXTRA)
CFLAGS_ALL := -std=gnu99 -Wno-pointer-to-int-cast $(FLAGS)
CXXFLAGS_ALL := -std=gnu++17 $(FLAGS) $(GMOCK_HEADERS) -pthread
# Files that include Magic Lantern's own headers get pc.h in front
CFLAGS_ML := -I $(TOP)/src -I $(B)/angle -include $(TOP)/$(HELPERS)/pc.h -DMODULE -DMODULE_NAME=cine -DCONFIG_MAGICLANTERN
ML_FILES := $(patsubst $(TOP)/%,%,$(shell grep -lE '^#include "dryos\.h"' $(foreach d,$(MODULE_FOLDERS) $(HELPERS),$(wildcard $(TOP)/$(d)/*.c))))

objects = $(patsubst %,$(B)/%.o,$(basename $(call test_file,$(1)) $($(1)_FROM) $(HELPERS)/main.cc))

test: $(TESTS:%=$(B)/%)
	@echo "$(PLATFORM)"; failed=; for t in $(TESTS); do $(B)/$$t || failed="$$failed $$t"; done; \
	if [ -n "$$failed" ]; then echo "FAILED:$$failed"; exit 1; fi

# Before the first file is compiled, for one clear line in place of an error in each of them
gmock:
	@printf '#include <gmock/gmock.h>\n' | $(CXX) $(GMOCK_HEADERS) -E -x c++ - > /dev/null 2>&1 || \
	{ echo "GoogleMock is missing. Ubuntu: apt install libgtest-dev libgmock-dev; or make GTEST=folder with its sources"; exit 1; }

$(B)/%.o: $(TOP)/%.c $(TOP)/$(HERE)/Makefile
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_ALL) $(if $(filter $*.c,$(ML_FILES)),$(CFLAGS_ML)) -MMD -MP -c -o $@ $<
$(B)/%.o: $(TOP)/%.cc $(TOP)/$(HERE)/Makefile | gmock
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS_ALL) -MMD -MP -c -o $@ $<

# Magic Lantern asks for <gui.h> and <consts.h> of the camera. Their folder cannot be searched for that: it has a features.h too, as the PC.
# module.h asks for the words of README.rst, which only the camera's menu needs
$(ML_FILES:%.c=$(B)/%.o): | $(B)/angle/gui.h $(B)/angle/consts.h $(B)/angle/build/module_strings.h
$(B)/angle/build/module_strings.h:
	@mkdir -p $(dir $@)
	@echo '#define MODULE_STRINGS()' > $@
$(B)/angle/%.h:
	@mkdir -p $(dir $@)
	@echo '#include "$(TOP)/platform/$(PLATFORM)/$*.h"' > $@

$(OUT)/gmock/libgmock.a:
	@mkdir -p $(dir $@)
	$(CXX) -std=gnu++17 -O1 -no-pie -w -pthread $(GMOCK_HEADERS) -I $(GTEST)/googletest -c $(GTEST)/googletest/src/gtest-all.cc -o $(OUT)/gmock/gtest.o
	$(CXX) -std=gnu++17 -O1 -no-pie -w -pthread $(GMOCK_HEADERS) -I $(GTEST)/googlemock -c $(GTEST)/googlemock/src/gmock-all.cc -o $(OUT)/gmock/gmock.o
	ar rcs $@ $(OUT)/gmock/gtest.o $(OUT)/gmock/gmock.o

define program
$(B)/$(1): $(call objects,$(1)) $(filter %.a,$(GMOCK_LIBRARY))
	$(CXX) -pthread -no-pie -Wl,--gc-sections -o $$@ $$^ $(filter -l%,$(GMOCK_LIBRARY))
-include $(patsubst %.o,%.d,$(call objects,$(1)))
endef
$(foreach t,$(ALL_TESTS),$(eval $(call program,$(t))))

endif

clean:
	rm -rf $(OUT)

.PHONY: test gmock clean
.DEFAULT_GOAL := test
