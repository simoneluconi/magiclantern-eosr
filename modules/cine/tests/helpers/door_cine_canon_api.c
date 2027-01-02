/* cine_canon_api.c and cine_hooks_driver.c as they are, for their tests, with a way in to the hook, which is static there */
#include "fake_ml_headers.h"
#include "cine_waveform.h"
#include "../../src/cine_canon_api.c"
#include "../../src/cine_hooks_driver.c"

uint32_t door_hook(void) { return (uint32_t)hook_display_path; }
uint32_t door_hook_make(uint32_t address) { struct patch two[2]; return make_hook(address, hook_display_path, "", two); }
