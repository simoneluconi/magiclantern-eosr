/* modules/cine/src/diagrams/cine_waveform_program.c for its test. Canon's program is not here, so the test has a made-up one: two parts of ten bytes 0 with
 * their sum, and lists of memory users whose sum the test gives */
#include "cine_waveform.h"
extern uint32_t test_lists_crc;
#undef CINE_REGIONS
#undef CINE_LIST_CRC
#define CINE_REGIONS { { 0xE0400002, 10, 0xE38A6876 }, { 0xE0500000, 10, 0xE38A6876 } }
#define CINE_LIST_CRC test_lists_crc
#include "../../src/diagrams/cine_waveform_program.c"