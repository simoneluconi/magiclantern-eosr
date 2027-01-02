/* For cine_canon_api.c and cine_hooks_driver.c, which call Canon's program and change it: small stand-ins for the headers of Magic Lantern that they include,
 * whose own are left out. The sources are compiled as C, as for the camera, behind this file (door_cine_canon_api.c); the tests in C++ include this file too.
 * The assembler of the hook is left out: it is for the camera's processor. */
#ifndef CINE_FAKE_ML_HEADERS_H
#define CINE_FAKE_ML_HEADERS_H

#include <stdint.h>
#include <string.h>

#define _dryos_h_
#define _big_gui_h_
#define _menu_h_
#define _property_h_
#define _tasks_h_
#define _patch_h_
#define _patch_mmu_h_
#define _timer_h

#ifdef __cplusplus
extern "C" {
#endif
struct patch
{
    uint8_t *addr;
    union { uint8_t *old_values; uint32_t old_value; };
    union { uint8_t *new_values; uint32_t new_value; };
    uint32_t size;
    const char *description;
    uint8_t is_instruction;
};
/* as in src/patch.h */
#define E_PATCH_TOO_MANY_PATCHES  0x4
#define E_PATCH_CPU1_SUSPEND_FAIL 0x200
struct function_hook_patch { uint32_t patch_addr; uint8_t orig_content[8]; uint32_t target_function_addr; const char *description; };
extern int CURRENT_GUI_MODE, PLAY_OR_QR_MODE, RECORDING, lv;
#define CURRENT_GUI_MODE CURRENT_GUI_MODE       /* cine_ml.h asks whether there is one */
uint32_t cine_core_number(void), cli(void);
void sei(uint32_t before);
int convert_f_patch_to_patch(struct function_hook_patch *in, struct patch *out, uint8_t *code);
int mmu_reserve_pages_for_patches(const struct patch *patches, uint32_t count);
int mmu_try_remap_rom_page(uint32_t address);
int apply_patches_together(struct patch *patches, uint32_t count);
int stop_cpu1_for_patches(const struct patch *patches, uint32_t count, uint32_t timeout_us, int *stopped);
void let_cpu1_go_on_after_patches(void);
int unpatch_memory(uintptr_t address);
#ifdef __cplusplus
}
#else
#define asm(...)
#define COUNT(x) ((int)(sizeof(x) / sizeof((x)[0])))
#endif

#endif
