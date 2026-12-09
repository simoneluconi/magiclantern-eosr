# PC tests of the module's pure parts: make -C modules/crmraw/tests
# ORACLE_DIR: platform/R6.190 of the original recorder (Lucian Paraian's r6raw branch), for
# the byte comparison of the CRM header writer.
CC ?= gcc
CFLAGS = -O2 -std=gnu11 -Wall -Wextra -Werror -Wno-unused-function
ORACLE_DIR ?= $(HOME)/ml/r6raw/platform/R6.190

TESTS = test_mmu test_names test_store test_writer test_boxes

all: $(TESTS)
	@for t in $(TESTS); do ./$$t || exit 1; done

test_mmu: test_mmu.c ../crm_mmu.h
	$(CC) $(CFLAGS) -o $@ test_mmu.c

test_names: test_names.c ../crm_names.h
	$(CC) $(CFLAGS) -o $@ test_names.c

test_store: test_store.c ../crm_store.h
	$(CC) $(CFLAGS) -o $@ test_store.c

oracle_writer.o:oracle_writer.c $(ORACLE_DIR)/r6_crm_writer.h
	$(CC) $(CFLAGS) -w -iquote $(ORACLE_DIR) -c -o $@ oracle_writer.c

# byte comparison with the original: without the playback boxes it does not write
test_writer: test_writer.c oracle_writer.o ../crm_writer.h ../crm_util.h ../crm_template.h
	$(CC) $(CFLAGS) -DCRM_NO_PLAYBACK_BOXES -o $@ test_writer.c oracle_writer.o

test_boxes: test_boxes.c ../crm_writer.h ../crm_util.h ../crm_template.h ../crm_preview.h
	$(CC) $(CFLAGS) -DCRM_PLAY_DECODE=1 -o $@ test_boxes.c

clean:
	rm -f $(TESTS) *.o

.PHONY: all clean
