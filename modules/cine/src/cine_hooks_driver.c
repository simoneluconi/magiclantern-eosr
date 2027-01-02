/* The changes in Canon's program for the camera's own waveform: how they are put in and taken out. When: cine_waveform_task.c. */
#include "dryos.h"
#include "property.h"
#include "patch.h"
#include "patch_mmu.h"
#include "tasks.h"
#include "timer.h"
#include "cine_ml.h"
#include "cine_waveform.h"
#include "cine_hooks.h"

#define CORE_0 0
#define STOP_US 20000       /* so long core 0 waits for core 1, with the interrupts off */

#define TEXT_OF(x) TEXT_OF_(x)
#define TEXT_OF_(x) #x
extern uint32_t cine_opening_decide(uint32_t parameters, uint32_t zero, uint32_t one) __attribute__((used));

/* Lets the waveform unit open together with the live view, when cine_opening_decide() says yes. Canon prepares the display path of a live view here
 * and clears four words of its parameters: r0 parameters, r4 0, r5 1. The last of the four switches the waveform unit on, so it gets our answer. */
static void __attribute__((noreturn,noinline,naked,aligned(4))) hook_display_path(void)
{
    asm(
        "push.w {r0-r5, r12, lr}\n"
        "mov    r1, r4\n"
        "mov    r2, r5\n"
        "mrs    r4, apsr\n"
        "bl     cine_opening_decide\n"
        "msr    apsr_nzcvq, r4\n"
        "mov    lr, r0\n"
        "ldr    r0, [sp]\n"
        "ldr    r4, [sp, #16]\n"

        // overwritten instructions, the last one with our answer
        "str    r4, [r0, #0x44]\n"
        "str    r4, [r0, #0x4c]\n"
        "str    r4, [r0, #0x58]\n"
        "str.w  lr, [r0, #0x5c]\n"

        "pop.w  {r0-r5, r12, lr}\n"
        "ldr.w  pc, =" TEXT_OF(CINE_HOOK_BACK) "\n"
        ".ltorg\n"
    );
}

/* Does a menu hold the live view off just now? Only then a hook may go into Canon's program. Playback and a clip do not count. 1: yes. */
int cine_hooks_live_view_is_held(void)
{
    return !lv && CURRENT_GUI_MODE && !PLAY_OR_QR_MODE && !RECORDING;
}

/* A hook in two words, where it goes to and then the jump: for a patch of 8 bytes apply_patches() takes memory, and may wait for it.
 * The program is the known one, so what stands there now is what has to stand there */
static uint32_t make_hook(uint32_t address, void (*target)(void), const char *description, struct patch patches[2])
{
    struct function_hook_patch hook =
    {
        .patch_addr = address,
        .target_function_addr = (uint32_t)target,
        .description = description,
    };
    union { uint8_t bytes[8]; uint32_t words[2]; } code;
    struct patch whole;
    memcpy(hook.orig_content, (const void *)address, sizeof(hook.orig_content));
    if (address % 4 || convert_f_patch_to_patch(&hook, &whole, code.bytes))
        return 1;
    for (uint32_t i = 0; i < 2; i++)
        patches[i] = (struct patch)
        {
            .addr = (uint8_t *)address + 4 * (1 - i),
            .old_value = cine_canon.read(address + 4 * (1 - i)),
            .new_value = code.words[1 - i],
            .size = 4,
            .is_instruction = 1,
            .description = description,
        };
    return 0;
}

struct cine_refused cine_refused;

/* Keeps where and why Magic Lantern has refused a change, for the log. step: 1 to 4, which part of the work. Returns the error as it came, 0:
 * none. */
static int note_refusal(uint32_t step, const struct patch *patch, int error)
{
    if (error)
    {
        cine_refused.step = step;
        cine_refused.address = (uint32_t)patch->addr;
        cine_refused.error = error;
    }
    return error;
}

/* Core 1 did not come in time: nothing is changed, and the next try can be good */
static uint32_t why_refused(int error)
{
    return !error ? CINE_FINE : error == E_PATCH_CPU1_SUSPEND_FAIL ? CINE_NEXT_LIVE_VIEW : error & E_PATCH_TOO_MANY_PATCHES ? CINE_NO_ROOM : CINE_NO_PATCH;
}

/* On core 0, while the live view is stopped. All or none. CINE_NEXT_LIVE_VIEW: the live view comes back, or core 1 is busy, so not now.
 *
 * Nobody runs half of a hook: core 1 waits until all words are in, and no other task of core 0 runs meanwhile. Nor was a task held up in the
 * middle of these 8 bytes before: Canon opens its display path only for a live view, and that has been off for half a
 * second (cine_waveform_task.c), which is long enough for a few instructions */
static uint32_t apply_changes(struct patch *patches, uint32_t count)
{
    if (note_refusal(1, patches, mmu_reserve_pages_for_patches(patches, count)))
        return CINE_NO_PATCH;
    /* The slow part, 64 KB for each page, changes no byte that Canon's program sees */
    for (uint32_t i = 0; i < count; i++)
    {
        const int error = note_refusal(2, &patches[i], mmu_try_remap_rom_page((uint32_t)patches[i].addr));
        if (error)
            return why_refused(error);
    }
    /* Nothing here waits, so no other task of this core can start the live view between the look and the last word */
    const uint32_t before = cli();
    const uint32_t why = !cine_hooks_live_view_is_held() ? CINE_NEXT_LIVE_VIEW : why_refused(note_refusal(3, patches, apply_patches_together(patches, count)));
    sei(before);
    return why;
}

/* The words that are in Canon's program now, and what stood there before */
static struct patch changes[3];

/* Makes the two changes for the waveform unit: the hook that opens it with the live view, and the lists that give it the right to write. Our task
 * calls it when the live view has been off for a moment.
 * Returns CINE_FINE: they are in. CINE_NEXT_LIVE_VIEW: not now, ask again. Any other: refused. */
uint32_t cine_hooks_waveform_apply(void)
{
    /* The hook runs on core 1. Before that core takes part, only core 0 would see the changes */
    if (cine_core_number() != CORE_0 || !is_cpu1_ready)
        return CINE_NO_PATCH;
    const uint32_t lists = cine_canon.read(CINE_LIST_WORD);
    if (!cine_canon_is_known() || !cine_lists_make())
        return CINE_OTHER_PROGRAM;
    /* The lists first: without them the unit has no right to write, and gets no address */
    changes[0] = (struct patch)
    {
        .addr = (uint8_t *)CINE_LIST_WORD,
        .old_value = lists,
        .new_value = (uint32_t)cine_lists,
        .size = 4,
        .description = "Waveform: the unit may write into memory",
    };
    if (make_hook(CINE_HOOK, hook_display_path, "Waveform: unit opens with the live view", changes + 1))
        return CINE_NO_PATCH;
    return apply_changes(changes, COUNT(changes));
}

/* Takes the changes out again, all in one go: core 1 stands still meanwhile, so nobody runs half of the hook. Magic Lantern gives their memory back by
 * itself, when nothing has changed for a while. Our task calls it when the live view has been off for a moment, and the unit is closed.
 * Returns CINE_FINE: they are out. CINE_NEXT_LIVE_VIEW: not now, ask again. CINE_NO_PATCH: somebody else has changed these words, they stay. */
uint32_t cine_hooks_waveform_remove(void)
{
    int error = 0, stopped = 0;
    uint32_t why = CINE_FINE;
    const uint32_t before = cli();
    /* Core 1 cannot wait for itself. Our task is there only when Canon did not let it come home: cine_waveform_tick() tries that again */
    if (!cine_hooks_live_view_is_held() || cine_core_number() != CORE_0 || !is_cpu1_ready)
        why = CINE_NEXT_LIVE_VIEW;
    for (uint32_t i = 0; i < COUNT(changes); i++)       /* Canon's word: it went out at the last try */
    {
        const uint32_t now = cine_canon.read((uint32_t)changes[i].addr);
        if (now != changes[i].new_value && now != changes[i].old_value)
            why = CINE_NO_PATCH;
    }
    if (!why)
    {
        error = stop_cpu1_for_patches(changes, COUNT(changes), STOP_US, &stopped);
        for (uint32_t i = COUNT(changes); i-- && !error;)      /* the jump first, the lists last */
            if (cine_canon.read((uint32_t)changes[i].addr) == changes[i].new_value)
                error = unpatch_memory((uintptr_t)changes[i].addr);
        if (stopped)
            let_cpu1_go_on_after_patches();
        why = note_refusal(4, changes, error) ? CINE_NEXT_LIVE_VIEW : CINE_FINE;
    }
    sei(before);
    return why;
}
