// Canon's program, and Magic Lantern's functions that change it: each step is noted, and each can be refused.
#ifndef CINE_FAKE_PATCHES_H
#define CINE_FAKE_PATCHES_H
#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "fake_ml_headers.h"
#include "mock_by_address.h"

extern "C" {
#include "cine_waveform.h"
#include "cine_hooks.h"
uint32_t door_hook(void), door_hook_make(uint32_t address);
}

constexpr uint32_t JUMP = 0xF8DFF000;  // the first word of a hook, the second one says where to
constexpr uint32_t CANONS_LISTS = 0x5157;
constexpr uint32_t INTERRUPTS_BEFORE = 0x55;

// One of the steps of a change does not work.
struct Refusal {
    std::string step;  // as in Patches::steps
    int error = 0;
    int first = 1;  // from this call on
};

struct Patches {
    uint32_t core = 0;  // of our task
    bool program_known = true;
    bool view_is_back_early = false;  // just before the last step of the next change
    Refusal refusal;

    std::vector<std::string> steps;
    std::vector<struct patch> last;  // of the last change
    bool interrupts_are_off = false, other_core_stands_still = false;

    int step(const char *name)
    {
        steps.push_back(name);
        return ++calls_of[name] >= refusal.first && refusal.step == name ? refusal.error : 0;
    }

private:
    std::map<std::string, int> calls_of;
};
static Patches patches;

inline uint32_t number_of(const void *address) { return uint32_t(uintptr_t(address)); }

extern "C" {
#undef CURRENT_GUI_MODE
int CURRENT_GUI_MODE, PLAY_OR_QR_MODE, RECORDING, lv;
uint32_t is_cpu1_ready = 1, cine_lists[CINE_LISTS_WORDS];

uint32_t cli(void)
{
    patches.step("interrupts off");
    patches.interrupts_are_off = true;
    if (std::exchange(patches.view_is_back_early, false))
        lv = 1;
    return INTERRUPTS_BEFORE;
}
void sei(uint32_t before)
{
    EXPECT_EQ(before, INTERRUPTS_BEFORE) << "not what cli() has answered";
    patches.step("interrupts on");
    patches.interrupts_are_off = false;
}
int convert_f_patch_to_patch(struct function_hook_patch *hook, struct patch *, uint8_t *code)
{
    EXPECT_EQ(memcmp(hook->orig_content, &word_at(hook->patch_addr), 8), 0) << "not what stands there now";
    const uint32_t words[2] = {JUMP, hook->target_function_addr};
    memcpy(code, words, sizeof(words));
    return patches.step("convert");
}
int mmu_reserve_pages_for_patches(const struct patch *, uint32_t)
{
    EXPECT_FALSE(patches.interrupts_are_off) << "asks for memory with the interrupts off";
    return patches.step("reserve");
}
int mmu_try_remap_rom_page(uint32_t address)
{
    EXPECT_GE(address, PROGRAM);
    return patches.step("remap");
}
int apply_patches_together(struct patch *all, uint32_t count)
{
    if (const int error = patches.step("apply"))
        return error;
    EXPECT_FALSE(lv) << "a change while the live view runs";
    EXPECT_EQ(patches.core, 0u);
    patches.last.assign(all, all + count);
    for (const struct patch &one : patches.last) {
        uint32_t &at = word_at(number_of(one.addr));
        EXPECT_EQ(one.size, 4u);
        EXPECT_EQ(at, one.old_value);
        EXPECT_NE(one.description, nullptr);
        at = one.new_value;
    }
    return 0;
}
int stop_cpu1_for_patches(const struct patch *, uint32_t count, uint32_t, int *stopped)
{
    EXPECT_EQ(count, 3u);
    const int error = patches.step("stop core 1");
    *stopped = patches.other_core_stands_still = !error;
    return error;
}
void let_cpu1_go_on_after_patches(void)
{
    patches.step("core 1 goes on");
    patches.other_core_stands_still = false;
}
int unpatch_memory(uintptr_t address)
{
    if (const int error = patches.step("unpatch"))
        return error;
    EXPECT_FALSE(lv) << "a change while the live view runs";
    EXPECT_TRUE(patches.other_core_stands_still) << "the other core can run half of the hook";
    EXPECT_TRUE(patches.interrupts_are_off);
    const auto one = std::find_if(patches.last.begin(), patches.last.end(), [=](const struct patch &p) { return number_of(p.addr) == address; });
    EXPECT_NE(one, patches.last.end()) << "not a patch of ours";
    if (one != patches.last.end())
        word_at(address) = one->old_value;
    return 0;
}

// ---- the other files of the module ----

uint32_t cine_core_number(void) { return patches.core; }
uint32_t cine_program_is_known(void) { return patches.program_known; }
uint32_t cine_lists_make(void) { return !patches.step("lists"); }
}

// Canon's program, as it is before our changes.
class CanonsProgramTest : public testing::Test {
protected:
    void SetUp() override
    {
        program_place();
        for (uint32_t i = 0; i < 4; i++)
            word_at(CINE_HOOK + 4 * i) = 0x11111111 * i;
        word_at(CINE_LIST_WORD) = CANONS_LISTS;
    }

    static void expect_canons_program()
    {
        for (uint32_t i = 0; i < 4; i++)
            EXPECT_EQ(word_at(CINE_HOOK + 4 * i), 0x11111111 * i);
        EXPECT_EQ(word_at(CINE_LIST_WORD), CANONS_LISTS);
    }
    static bool hook_is_in() { return word_at(CINE_HOOK) == JUMP && word_at(CINE_HOOK + 4) == door_hook(); }
};

#endif
