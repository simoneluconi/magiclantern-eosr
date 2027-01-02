/* The interface to Canon's program. No code of Canon is in it, only which of its functions we call, with their addresses from the camera's file. They
 * stand in one table (struct cine_canon in cine_waveform.h). The changes in Canon's program are in cine_hooks_driver.c. */
#include "dryos.h"
#include "cine_ml.h"
#include "cine_waveform.h"
#include "cine_hooks.h"

/* ---- Canon's functions ---- */

/* Reads a word of the camera's memory, for .read. */
static uint32_t canon_read(uint32_t address)
{
    return *(const volatile uint32_t *)address;
}

/* Writes a word of the camera's memory, for .write. */
static void canon_write(uint32_t address, uint32_t value)
{
    *(volatile uint32_t *)address = value;
}

const struct cine_canon cine_canon =
{
    .read    = canon_read,
    .write   = canon_write,
    .core    = cine_core_number,
    .others_wait = (int (*)(void))CINE_FN_OTHERS_WAIT,
    .others_go   = (int (*)(void))CINE_FN_OTHERS_GO,
    .to_core = (void (*)(uint32_t))CINE_FN_TO_CORE,   /* its answer is -1 for a task without a core: never pass it on */
    .on_done = (void (*)(void (*)(uint32_t), uint32_t))CINE_FN_ON_DONE,
    .area    = (void (*)(const uint32_t *))CINE_FN_AREA,
    .levels  = (void (*)(const uint32_t *))CINE_FN_LEVELS,
    .matrix  = (void (*)(uint32_t, const uint32_t *))CINE_FN_MATRIX,
    .spot    = (void (*)(uint32_t, const uint32_t *))CINE_FN_SPOT,
    .line    = (void (*)(uint32_t))CINE_FN_LINE,
    .start   = (void (*)(const uint32_t *))CINE_FN_START,
    .color   = (int (*)(const uint32_t *))CINE_FN_COLOR,
    .opacity = (int (*)(uint32_t, uint32_t))CINE_FN_OPACITY,
    .show    = (int (*)(const uint32_t *))CINE_FN_SHOW,
    .hide    = { (void *)DISP_LayerOffPanel, (void *)DISP_LayerOffEvf },
    .unhide  = { (void *)DISP_LayerOnPanel, (void *)DISP_LayerOnEvf },
};

/* Is Canon's program the one for which this module was written? Everything that calls or changes something in it asks this before. It counts the
 * check sums only at the first call and keeps the answer, because later our own changes are in the program.
 * Returns 1: yes. 0: no, and no waveform is possible. */
uint32_t cine_canon_is_known(void)
{
    static uint32_t answer;
    if (!answer)
        answer = cine_program_is_known() ? 1 : 2;
    return answer == 1;
}
