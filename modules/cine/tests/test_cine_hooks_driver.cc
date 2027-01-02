// The changes in Canon's program: the words that are written and their order, how they go out again, and what is left when one step is refused. They are made
// only while a menu holds the live view off. When that is, test_cine_waveform_task.cc looks at.
// How to run it: README.md
// FROM: door_cine_canon_api.c
#include "case_name.h"
#include "fake_patches.h"
#include "mock_canon_program.h"

using testing::ElementsAre;
using testing::IsEmpty;
using testing::Values;
using testing::WithParamInterface;

typedef std::vector<std::string> Steps;

static void live_view_opens() { lv = 1, CURRENT_GUI_MODE = 0; }
static void live_view_is_held_off() { lv = 0, CURRENT_GUI_MODE = 1; }

class Hooks : public CanonsProgramTest {
protected:
    void SetUp() override
    {
        CanonsProgramTest::SetUp();
        live_view_is_held_off();
    }
};

// ---- when the live view is held off ----

struct Moment {
    const char *name;
    int live_view, mode, playback, clip;
    int held;
};
class LiveView : public Hooks, public WithParamInterface<Moment> {};

INSTANTIATE_TEST_SUITE_P(In, LiveView, Values(
    Moment{"AMenu", 0, 1, 0, 0, 1}, Moment{"AMovie", 1, 0, 0, 0, 0}, Moment{"NoMode", 0, 0, 0, 0, 0}, Moment{"Playback", 0, 1, 1, 0, 0},
    Moment{"AClip", 0, 1, 0, 1, 0}), CaseName{});

TEST_P(LiveView, IsHeldOffOnlyByAMenu)
{
    lv = GetParam().live_view;
    CURRENT_GUI_MODE = GetParam().mode;
    PLAY_OR_QR_MODE = GetParam().playback;
    RECORDING = GetParam().clip;

    EXPECT_EQ(cine_hooks_live_view_is_held(), GetParam().held);
}

// ---- the changes go in ----

TEST_F(Hooks, WaveformHasItsListsAndItsHook)
{
    EXPECT_EQ(cine_hooks_waveform_apply(), uint32_t{CINE_FINE});

    EXPECT_EQ(word_at(CINE_LIST_WORD), number_of(cine_lists));
    EXPECT_TRUE(hook_is_in());
    EXPECT_EQ(word_at(CINE_HOOK + 8), 0x22222222u) << "behind the hook";
}

TEST_F(Hooks, WaveformIsChangedInTheseSteps)
{
    cine_hooks_waveform_apply();

    EXPECT_THAT(patches.steps, ElementsAre("lists", "convert", "reserve", "remap", "remap", "remap", "interrupts off", "apply", "interrupts on"));
}

// Without the lists the unit has no right to write, and the jump may stand there only when the address behind it does.
TEST_F(Hooks, ListsComeFirstAndTheJumpLast)
{
    cine_hooks_waveform_apply();

    ASSERT_EQ(patches.last.size(), 3u);
    EXPECT_EQ(number_of(patches.last[0].addr), CINE_LIST_WORD);
    EXPECT_EQ(number_of(patches.last[1].addr), CINE_HOOK + 4u);
    EXPECT_EQ(number_of(patches.last[2].addr), CINE_HOOK);
}

TEST_F(Hooks, OnlyTheHookIsMarkedAsInstructions)
{
    cine_hooks_waveform_apply();

    ASSERT_EQ(patches.last.size(), 3u);
    EXPECT_FALSE(patches.last[0].is_instruction);
    EXPECT_TRUE(patches.last[1].is_instruction);
    EXPECT_TRUE(patches.last[2].is_instruction);
}

TEST_F(Hooks, HookStandsOnAWholeWord)
{
    EXPECT_EQ(door_hook_make(CINE_HOOK), 0u);
    EXPECT_EQ(door_hook_make(CINE_HOOK + 2), 1u);
}

// ---- a step is refused ----

// The number of the step, the place and the error are for the log.
struct Refused {
    const char *name;
    Refusal refusal;
    uint32_t why;
    uint32_t noted;  // 0: nothing
    Steps steps;     // and none behind the refused one
};

class RefusedStep : public Hooks, public WithParamInterface<Refused> {
protected:
    void SetUp() override
    {
        Hooks::SetUp();
        patches.refusal = GetParam().refusal;
    }
};

// The other core that did not come in time can come at the next try.
INSTANTIATE_TEST_SUITE_P(Is, RefusedStep, Values(
    Refused{"Lists", {"lists", 1}, CINE_OTHER_PROGRAM, 0, {"lists"}},
    Refused{"Convert", {"convert", 1}, CINE_NO_PATCH, 0, {"lists", "convert"}},
    Refused{"Reserve", {"reserve", 1}, CINE_NO_PATCH, 1, {"lists", "convert", "reserve"}},
    Refused{"FirstPage", {"remap", 1}, CINE_NO_PATCH, 2, {"lists", "convert", "reserve", "remap"}},
    Refused{"SecondPage", {"remap", 1, 2}, CINE_NO_PATCH, 2, {"lists", "convert", "reserve", "remap", "remap"}},
    Refused{"PageByTheOtherCore", {"remap", E_PATCH_CPU1_SUSPEND_FAIL}, CINE_NEXT_LIVE_VIEW, 2, {"lists", "convert", "reserve", "remap"}},
    Refused{"Apply", {"apply", 1}, CINE_NO_PATCH, 3,
        {"lists", "convert", "reserve", "remap", "remap", "remap", "interrupts off", "apply", "interrupts on"}},
    Refused{"ApplyWithoutRoom", {"apply", E_PATCH_TOO_MANY_PATCHES}, CINE_NO_ROOM, 3,
        {"lists", "convert", "reserve", "remap", "remap", "remap", "interrupts off", "apply", "interrupts on"}},
    Refused{"ApplyByTheOtherCore", {"apply", E_PATCH_CPU1_SUSPEND_FAIL}, CINE_NEXT_LIVE_VIEW, 3,
        {"lists", "convert", "reserve", "remap", "remap", "remap", "interrupts off", "apply", "interrupts on"}}), CaseName{});

TEST_P(RefusedStep, LeavesCanonsProgramAsItIs)
{
    EXPECT_EQ(cine_hooks_waveform_apply(), GetParam().why);

    expect_canons_program();
}

TEST_P(RefusedStep, IsTheLastOne)
{
    cine_hooks_waveform_apply();

    EXPECT_THAT(patches.steps, testing::ElementsAreArray(GetParam().steps));
}

TEST_P(RefusedStep, IsNotedForTheLog)
{
    cine_hooks_waveform_apply();

    EXPECT_EQ(cine_refused.step, GetParam().noted);
    EXPECT_EQ(cine_refused.error, GetParam().noted ? GetParam().refusal.error : 0);
    EXPECT_EQ(cine_refused.address != 0, GetParam().noted != 0);
}

TEST_F(Hooks, LiveViewThatIsBackEarlyMeansNotNow)
{
    patches.view_is_back_early = true;

    EXPECT_EQ(cine_hooks_waveform_apply(), uint32_t{CINE_NEXT_LIVE_VIEW});

    EXPECT_THAT(patches.steps, ElementsAre("lists", "convert", "reserve", "remap", "remap", "remap", "interrupts off", "interrupts on"));
    expect_canons_program();
}

struct NoChange {
    const char *name;
    void (*comes)();
    uint32_t why;
};
class NoChangeAtAll : public Hooks, public WithParamInterface<NoChange> {};

INSTANTIATE_TEST_SUITE_P(With, NoChangeAtAll, Values(
    NoChange{"TheTaskOnTheOtherCore", [] { patches.core = 1; }, CINE_NO_PATCH}, NoChange{"TheOtherCoreOff", [] { is_cpu1_ready = 0; }, CINE_NO_PATCH},
    NoChange{"AnotherProgram", [] { patches.program_known = false; }, CINE_OTHER_PROGRAM}), CaseName{});

TEST_P(NoChangeAtAll, NoStepIsMade)
{
    GetParam().comes();

    EXPECT_EQ(cine_hooks_waveform_apply(), GetParam().why);

    EXPECT_THAT(patches.steps, IsEmpty());
}

// ---- the changes go out ----

class HooksThatAreIn : public Hooks {
protected:
    void SetUp() override
    {
        Hooks::SetUp();
        ASSERT_EQ(cine_hooks_waveform_apply(), uint32_t{CINE_FINE});
        patches.steps.clear();
    }
};

TEST_F(HooksThatAreIn, GoOutAltogether)
{
    EXPECT_EQ(cine_hooks_waveform_remove(), uint32_t{CINE_FINE});

    expect_canons_program();
}

TEST_F(HooksThatAreIn, GoOutInTheseSteps)
{
    cine_hooks_waveform_remove();

    EXPECT_THAT(patches.steps, ElementsAre("interrupts off", "stop core 1", "unpatch", "unpatch", "unpatch", "core 1 goes on", "interrupts on"));
}

TEST_F(HooksThatAreIn, GoInAgain)
{
    cine_hooks_waveform_remove();

    EXPECT_EQ(cine_hooks_waveform_apply(), uint32_t{CINE_FINE});

    EXPECT_TRUE(hook_is_in());
}

TEST_F(HooksThatAreIn, StayWhileTheLiveViewRuns)
{
    live_view_opens();

    EXPECT_EQ(cine_hooks_waveform_remove(), uint32_t{CINE_NEXT_LIVE_VIEW});

    EXPECT_TRUE(hook_is_in());
}

TEST_F(HooksThatAreIn, StayWhenTheOtherCoreDoesNotStop)
{
    patches.refusal = {"stop core 1", E_PATCH_CPU1_SUSPEND_FAIL};

    EXPECT_EQ(cine_hooks_waveform_remove(), uint32_t{CINE_NEXT_LIVE_VIEW});

    EXPECT_TRUE(hook_is_in());
    EXPECT_EQ(cine_refused.step, 4u);
}

// Core 1 would wait for itself, with its interrupts off.
TEST_F(HooksThatAreIn, StayWhileOurTaskIsOnTheOtherCore)
{
    patches.core = 1;

    EXPECT_EQ(cine_hooks_waveform_remove(), uint32_t{CINE_NEXT_LIVE_VIEW});

    EXPECT_TRUE(hook_is_in());
    EXPECT_THAT(patches.steps, ElementsAre("interrupts off", "interrupts on"));
}

TEST_F(HooksThatAreIn, StayWhileTheOtherCoreIsOff)
{
    is_cpu1_ready = 0;

    EXPECT_EQ(cine_hooks_waveform_remove(), uint32_t{CINE_NEXT_LIVE_VIEW});

    EXPECT_TRUE(hook_is_in());
}

// The jump is out first, so what is left of the hook does nothing. The next try takes the rest out.
TEST_F(HooksThatAreIn, RestGoesOutAtTheNextTry)
{
    patches.refusal = {"unpatch", 1, 2};
    EXPECT_EQ(cine_hooks_waveform_remove(), uint32_t{CINE_NEXT_LIVE_VIEW});
    EXPECT_EQ(word_at(CINE_HOOK), 0u);
    EXPECT_FALSE(patches.other_core_stands_still);
    patches.refusal = {};

    EXPECT_EQ(cine_hooks_waveform_remove(), uint32_t{CINE_FINE});

    expect_canons_program();
}

TEST_F(HooksThatAreIn, WordsOfAnotherFeatureStay)
{
    word_at(CINE_HOOK) = 0x12345678;

    EXPECT_EQ(cine_hooks_waveform_remove(), uint32_t{CINE_NO_PATCH});

    EXPECT_EQ(word_at(CINE_HOOK), 0x12345678u);
    EXPECT_THAT(patches.steps, ElementsAre("interrupts off", "interrupts on"));
}
