// The row "HW Waveform" in the menu, its settings, and the task that hands them on every 20 ms.
// How to run it: README.md
// FROM: cine.c
#include <gmock/gmock.h>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

#include "case_name.h"

extern "C" {
#include "module.h"
#include "config.h"
#include "menu.h"
#include "cine_waveform.h"

extern module_info_t __module_info_cine;
extern module_config_t __module_config_cine[];
}

using testing::Each;
using testing::ElementsAre;
using testing::IsEmpty;
using testing::SizeIs;
using testing::StrEq;
using testing::Values;
using testing::WithParamInterface;

// Magic Lantern and the waveform, as far as cine.c sees them.
struct Around {
    bool right_camera = true;
    uint32_t task = 0x24;                     // what task_create_with_stack() answers, odd: an error
    uint32_t why = CINE_FINE;                 // what is in the way
    uint32_t checked = 1;
    int steps_to_go = 1;                      // then the camera is switched off

    std::string tab;
    struct menu_entry *row = nullptr;
    void (*entry)(void *) = nullptr;
    uintptr_t stack = 0;
    uint32_t stack_bytes = 0;
    struct Step { uint32_t on, choice; };
    std::vector<Step> steps;
};
static Around around;

extern "C" {
int ml_shutdown_requested;
struct cine_opening cine_opening;

int is_camera(const char *model, const char *firmware)
{
    return around.right_camera && !strcmp(model, CINE_CAMERA) && !strcmp(firmware, CINE_FIRMWARE);
}
void menu_add(const char *name, struct menu_entry *entry, int count)
{
    EXPECT_EQ(count, 1);
    around.tab = name;
    around.row = entry;
}
uint32_t task_create_with_stack(const char *, uint32_t, void *stack, uint32_t bytes, void *entry, void *)
{
    around.stack = reinterpret_cast<uintptr_t>(stack);
    around.stack_bytes = bytes;
    around.entry = reinterpret_cast<void (*)(void *)>(entry);
    return around.task;
}
void msleep(int) {}
void cine_log_write(const char *, ...) {}
const char *cine_reason_text(uint32_t why) { return why == CINE_RAW ? "the reason" : ""; }
uint32_t cine_waveform_status(uint32_t on) { return on ? around.why : uint32_t{CINE_FINE}; }
uint32_t cine_waveform_is_checked(void) { return around.checked; }
void cine_waveform_step(uint32_t on, uint32_t choice)
{
    around.steps.push_back({on, choice});
    if (around.steps.size() >= size_t(around.steps_to_go))
        ml_shutdown_requested = 1;
}
}

static unsigned start() { return __module_info_cine.init(); }

class Row : public testing::Test {
protected:
    void SetUp() override { ASSERT_EQ(start(), 0u); }

    static struct menu_entry &row(const std::string &name = "HW Waveform")
    {
        if (name == around.row->name)
            return *around.row;
        struct menu_entry *child = around.row->children;
        while (!MENU_IS_EOL(child) && name != child->name)
            child++;
        EXPECT_FALSE(MENU_IS_EOL(child)) << "there is no row " << name;
        return *child;
    }
    static void choose(const std::string &name, int value) { *static_cast<int *>(row(name).priv) = value; }
    static std::string text_below(const std::string &name = "HW Waveform")
    {
        char text[MENU_MAX_WARNING_LEN] = "";
        struct menu_display_info info = {};
        info.warning = text;
        struct menu_entry &entry = row(name);
        entry.selected = 1;
        entry.update(&entry, &info);
        return text;
    }
    static Around::Step step_of_the_task()
    {
        around.entry(nullptr);
        return around.steps.at(0);
    }
};

// ---- the start ----

TEST(Start, RowStandsOnThePageOverlay)
{
    ASSERT_EQ(start(), 0u);

    EXPECT_EQ(around.tab, "Overlay");
    EXPECT_STREQ(around.row->name, "HW Waveform");
}

TEST(Start, OnAnotherCameraNothingIsAdded)
{
    around.right_camera = false;

    EXPECT_EQ(start(), unsigned{CBR_RET_ERROR});

    EXPECT_EQ(around.row, nullptr);
    EXPECT_EQ(around.entry, nullptr);
}

// The camera's processor wants the stack of a task at a multiple of 8.
TEST(Start, TaskHasAStackOfTheModule)
{
    ASSERT_EQ(start(), 0u);

    EXPECT_EQ(around.stack % 8, 0u);
    EXPECT_EQ(around.stack_bytes, 0x1000u);
}

class NoTask : public testing::TestWithParam<uint32_t> {};

INSTANTIATE_TEST_SUITE_P(With, NoTask, Values(0u, 0x17u));

TEST_P(NoTask, IsAnErrorOfTheModule)
{
    around.task = GetParam();

    EXPECT_EQ(start(), unsigned{CBR_RET_ERROR});
}

// ---- the settings ----

TEST_F(Row, AllSettingsAreKept)
{
    std::vector<std::string> names;
    std::vector<const int *> kept;
    for (const module_config_t *c = __module_config_cine; c->name; c++) {
        names.push_back(c->ref->name);
        kept.push_back(c->ref->value);
    }

    EXPECT_THAT(names, ElementsAre("cine.wave.on", "cine.wave.size", "cine.wave.left", "cine.wave.scale", "cine.wave.color", "cine.wave.opacity"));
    for (const char *name : {"HW Waveform", "Size", "Position", "Trace Color", "Opacity", "Lines and Numbers"})
        EXPECT_THAT(kept, testing::Contains(static_cast<const int *>(row(name).priv))) << name;
}

TEST_F(Row, IsOffAtTheFirstStart) { EXPECT_EQ(step_of_the_task().on, 0u); }

TEST_F(Row, FirstChoiceIsTwiceAsLargeAtTheLeftWithLinesAGreenTraceAndSixtyPercent)
{
    EXPECT_EQ(step_of_the_task().choice, CINE_CHOICE_MAKE(CINE_SIZE_TWICE, 1u, 1u, CINE_TRACE_GREEN) | CINE_OPACITY(CINE_OPACITY_60));
}

TEST_F(Row, OnReachesTheWaveform)
{
    choose("HW Waveform", 1);

    EXPECT_EQ(step_of_the_task().on, 1u);
}

struct Chosen {
    const char *name;  // of the case
    const char *row, *text;
    int value;
    uint32_t choice;
};
class Choice : public Row, public WithParamInterface<Chosen> {
protected:
    void SetUp() override
    {
        Row::SetUp();
        choose("Size", CINE_SIZE_NORMAL);
        choose("Position", 0);
        choose("Trace Color", CINE_TRACE_WHITE);
        choose("Opacity", CINE_OPACITY_100);
        choose("Lines and Numbers", 0);
    }
};

INSTANTIATE_TEST_SUITE_P(Of, Choice, Values(
    Chosen{"SizeNormal", "Size", "Normal", 0, CINE_CHOICE_MAKE(CINE_SIZE_NORMAL, 0, 0, 0)},
    Chosen{"SizeTwice", "Size", "2x", 1, CINE_CHOICE_MAKE(CINE_SIZE_TWICE, 0, 0, 0)},
    Chosen{"SizeFullscreen", "Size", "Fullscreen", 2, CINE_CHOICE_MAKE(CINE_SIZE_FULL, 0, 0, 0)},
    Chosen{"Right", "Position", "Right", 0, CINE_CHOICE_MAKE(0, 0, 0, 0)}, Chosen{"Left", "Position", "Left", 1, CINE_CHOICE_MAKE(0, 1, 0, 0)},
    Chosen{"White", "Trace Color", "White", 0, CINE_CHOICE_MAKE(0, 0, 0, CINE_TRACE_WHITE)},
    Chosen{"Green", "Trace Color", "Green", 1, CINE_CHOICE_MAKE(0, 0, 0, CINE_TRACE_GREEN)},
    Chosen{"Amber", "Trace Color", "Amber", 2, CINE_CHOICE_MAKE(0, 0, 0, CINE_TRACE_AMBER)},
    Chosen{"Opaque", "Opacity", "100%", 0, CINE_OPACITY(CINE_OPACITY_100)}, Chosen{"EightyPercent", "Opacity", "80%", 1, CINE_OPACITY(CINE_OPACITY_80)},
    Chosen{"SixtyPercent", "Opacity", "60%", 2, CINE_OPACITY(CINE_OPACITY_60)}, Chosen{"FortyPercent", "Opacity", "40%", 3, CINE_OPACITY(CINE_OPACITY_40)},
    Chosen{"TwentyPercent", "Opacity", "20%", 4, CINE_OPACITY(CINE_OPACITY_20)}), CaseName{});

TEST_P(Choice, ReachesTheWaveform)
{
    EXPECT_STREQ(row(GetParam().row).choices[GetParam().value], GetParam().text);

    choose(GetParam().row, GetParam().value);

    EXPECT_EQ(step_of_the_task().choice, GetParam().choice);
}

TEST_P(Choice, IsInTheRangeOfItsRow) { EXPECT_LE(GetParam().value, row(GetParam().row).max); }

TEST_F(Choice, LinesAndNumbersReachTheWaveform)
{
    choose("Lines and Numbers", 1);

    EXPECT_EQ(step_of_the_task().choice, CINE_CHOICE_MAKE(0u, 0u, 1u, 0u));
}

// Magic Lantern does not look at the numbers in a settings file.
class DamagedSetting : public Row, public WithParamInterface<int> {};

INSTANTIATE_TEST_SUITE_P(Is, DamagedSetting, Values(-1, 5, 1000));

TEST_P(DamagedSetting, CountsAsTheNormalSize)
{
    choose("Size", GetParam());

    EXPECT_EQ(CINE_CHOICE_SIZE(step_of_the_task().choice), uint32_t{CINE_SIZE_TWICE});
}

TEST_P(DamagedSetting, CountsAsGreen)
{
    choose("Trace Color", GetParam());

    EXPECT_EQ(CINE_CHOICE_TRACE(step_of_the_task().choice), uint32_t{CINE_TRACE_GREEN});
}

TEST_P(DamagedSetting, CountsAsSixtyPercent)
{
    choose("Opacity", GetParam());

    EXPECT_EQ(CINE_CHOICE_OPACITY(step_of_the_task().choice), uint32_t{CINE_OPACITY_60});
}

// ---- the text below the row ----

TEST_F(Row, SaysWhatIsInTheWay)
{
    choose("HW Waveform", 1);
    around.why = CINE_RAW;

    EXPECT_EQ(text_below(), "the reason");
}

TEST_F(Row, SaysThatTheFirstTimeTakesLonger)
{
    choose("HW Waveform", 1);
    around.checked = 0;

    EXPECT_THAT(text_below(), testing::HasSubstr("5 s"));
}

TEST_F(Row, SaysNothingWhenAllIsWell)
{
    choose("HW Waveform", 1);

    EXPECT_THAT(text_below(), IsEmpty());
}

TEST_F(Row, PositionSaysThatFullscreenHasNone)
{
    choose("Size", CINE_SIZE_FULL);

    EXPECT_THAT(text_below("Position"), testing::HasSubstr("middle"));
}

// ---- the task ----

TEST_F(Row, TaskWorksUntilTheCameraIsSwitchedOff)
{
    around.steps_to_go = 5;

    around.entry(nullptr);

    EXPECT_THAT(around.steps, SizeIs(5));
}

// The hook can still be in Canon's program then.
TEST_F(Row, NoUnitOpensAfterTheEndOfTheTask)
{
    cine_opening.wanted = 1;

    around.entry(nullptr);

    EXPECT_EQ(cine_opening.wanted, 0u);
}

TEST_F(Row, SwitchIsReadAsItIsNow)
{
    EXPECT_EQ(cine_row_is_on(), 0u);

    choose("HW Waveform", 1);

    EXPECT_EQ(cine_row_is_on(), 1u);
}
