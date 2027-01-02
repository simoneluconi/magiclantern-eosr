// What a choice of the user means for the waveform unit and for the layer of the display: which numbers the unit gets, how large the diagram is, where
// it stands, and its colors. Only calculation.
// How to run it: README.md
// FROM: cine_waveform_plan.c cine_waveform_open_driver.c cine_waveform_program.c cine_crc.c
#include <string>
#include <vector>

#include "case_name.h"
#include "fake_live_view.h"

extern "C" {
const struct cine_canon cine_canon = canon_that_reads();
}

using testing::ElementsAre;
using testing::Values;

constexpr uint32_t REAR = 0, FINDER = 1;
constexpr uint32_t RIGHT = 0, LEFT = 1;

static constexpr uint32_t choice(uint32_t size = CINE_SIZE_NORMAL, uint32_t left = RIGHT, uint32_t trace = CINE_TRACE_GREEN)
{
    return CINE_CHOICE_MAKE(size, left, 1, trace);
}

static uint32_t is_possible(uint32_t what, uint32_t width = WIDTH, uint32_t height = HEIGHT, uint32_t display = REAR)
{
    struct cine_plan plan;
    return cine_plan_make(what, width, height, display, &plan);
}

static struct cine_plan plan_of(uint32_t what, uint32_t display = REAR)
{
    struct cine_plan plan;
    memset(&plan, 0xFF, sizeof(plan));  // nothing of an older plan may stay
    EXPECT_EQ(cine_plan_make(what, WIDTH, HEIGHT, display, &plan), 1u);
    return plan;
}

// ---- what the unit gets ----

class PictureOfTheCamera : public testing::TestWithParam<size_t> {};

INSTANTIATE_TEST_SUITE_P(Number, PictureOfTheCamera, testing::Range(size_t{0}, std::size(SIZES)));

TEST_P(PictureOfTheCamera, IsCountedAsAWhole)
{
    const auto &[width, height, counted] = SIZES[GetParam()];
    struct cine_plan plan;

    ASSERT_EQ(cine_plan_make(choice(), width, height, REAR, &plan), 1u);

    EXPECT_THAT(plan.area, ElementsAre(0, 0, width, height, counted, height, 0, 512));
}

// ---- what there is no plan for ----

struct Impossible {
    const char *name;
    uint32_t choice;
};

class ImpossibleChoice : public testing::TestWithParam<Impossible> {};

INSTANTIATE_TEST_SUITE_P(Of, ImpossibleChoice, Values(
    Impossible{"Size", choice(CINE_SIZES_MANY)}, Impossible{"TraceColor", choice(CINE_SIZE_NORMAL, RIGHT, CINE_TRACES)},
    Impossible{"Opacity", choice() | CINE_OPACITY(CINE_OPACITIES)}), CaseName{});

TEST_P(ImpossibleChoice, HasNoPlan) { EXPECT_EQ(is_possible(GetParam().choice), 0u); }

TEST(NoPlan, ForAPictureThatTheUnitDoesNotKnow) { EXPECT_EQ(is_possible(choice(), WIDTH, HEIGHT + 1), 0u); }

TEST(NoPlan, ForAThirdDisplay) { EXPECT_EQ(is_possible(choice(), WIDTH, HEIGHT, 2), 0u); }

// ---- size and place on the display ----

struct Place {
    const char *name;
    uint32_t display, size, left;
    uint32_t x, y;
    uint32_t larger;  // what the display makes of the 512 x 128 cells
};

// The numbers are those of the EOS R6. What holds for each camera stands below them.
static const Place PLACES[] = {
    {"SmallLeftOnTheRear", REAR, CINE_SIZE_NORMAL, LEFT, 116, 236, CINE_HALF_AS_WIDE},
    {"SmallRightOnTheRear", REAR, CINE_SIZE_NORMAL, RIGHT, 532, 236, CINE_HALF_AS_WIDE},
    {"TwiceLeftOnTheRear", REAR, CINE_SIZE_TWICE, LEFT, 116, 236, CINE_TWICE_HIGH},
    {"TwiceRightOnTheRear", REAR, CINE_SIZE_TWICE, RIGHT, 276, 236, CINE_TWICE_HIGH},
    {"FullOnTheRear", REAR, CINE_SIZE_FULL, LEFT, 196, 44, CINE_FOUR_HIGH},
    {"SmallLeftInTheFinder", FINDER, CINE_SIZE_NORMAL, LEFT, 144, 432, CINE_HALF_AS_WIDE},
    {"SmallRightInTheFinder", FINDER, CINE_SIZE_NORMAL, RIGHT, 928, 432, CINE_HALF_AS_WIDE},
    {"TwiceLeftInTheFinder", FINDER, CINE_SIZE_TWICE, LEFT, 144, 432, CINE_TWICE_HIGH},
    {"TwiceRightInTheFinder", FINDER, CINE_SIZE_TWICE, RIGHT, 672, 432, CINE_TWICE_HIGH},
    {"FullInTheFinder", FINDER, CINE_SIZE_FULL, RIGHT, 128, 224, CINE_TWICE_WIDE | CINE_FOUR_HIGH},
};

class PlaceOfTheDiagram : public testing::TestWithParam<Place> {
protected:
    const struct cine_plan plan = plan_of(choice(GetParam().size, GetParam().left), GetParam().display);
};

INSTANTIATE_TEST_SUITE_P(Is, PlaceOfTheDiagram, testing::ValuesIn(PLACES), CaseName{});

static bool is_another_camera() { return std::string(CINE_CAMERA) != "R6"; }

TEST_P(PlaceOfTheDiagram, HasItsCorner)
{
    if (is_another_camera())
        GTEST_SKIP();
    EXPECT_EQ(plan.layer[CINE_LAYER_X], GetParam().x);
    EXPECT_EQ(plan.layer[CINE_LAYER_Y], GetParam().y);
}

TEST_P(PlaceOfTheDiagram, HasItsSize)
{
    if (is_another_camera())
        GTEST_SKIP();
    EXPECT_EQ(plan.layer[CINE_LAYER_LARGER], GetParam().larger);
}

TEST_P(PlaceOfTheDiagram, EndsOnTheDisplay)
{
    const uint32_t larger = plan.layer[CINE_LAYER_LARGER];
    const uint32_t wide = larger & CINE_HALF_AS_WIDE ? 256 : larger & CINE_TWICE_WIDE ? 1024 : 512;
    const uint32_t high = larger & CINE_FOUR_HIGH ? 512 : larger & CINE_TWICE_HIGH ? 256 : 128;

    EXPECT_LE(plan.layer[CINE_LAYER_X] + wide, GetParam().display == REAR ? uint32_t{CINE_REAR_WIDTH} : uint32_t{CINE_FINDER_WIDTH});
    EXPECT_LE(plan.layer[CINE_LAYER_Y] + high, GetParam().display == REAR ? uint32_t{CINE_REAR_HEIGHT} : uint32_t{CINE_FINDER_HEIGHT});
}

TEST_P(PlaceOfTheDiagram, IsBelowCanonsHistogram)
{
    if (GetParam().size == CINE_SIZE_FULL)
        GTEST_SKIP();  // it covers the whole picture

    const uint32_t free = GetParam().display == REAR ? CINE_REAR_FREE : CINE_FINDER_FREE;
    EXPECT_GE(plan.layer[CINE_LAYER_Y], free);
}

TEST(Layer, IsOnTheDisplayInUse)
{
    const struct cine_plan plan = plan_of(choice(), FINDER);

    EXPECT_EQ(plan.layer[CINE_LAYER_DISPLAY], FINDER);
    EXPECT_EQ(plan.color[0], FINDER);
}

TEST(Layer, ShowsTheWholeMap)
{
    const struct cine_plan plan = plan_of(choice());

    EXPECT_EQ(plan.layer[4], 512u);
    EXPECT_EQ(plan.layer[5], 128u);
    EXPECT_EQ(plan.layer[6], 0u);
    EXPECT_EQ(plan.layer[7], 0u);
    EXPECT_EQ(plan.layer[CINE_LAYER_COLUMNS], 512u);
    EXPECT_EQ(plan.layer[CINE_LAYER_LINES], 128u);
    EXPECT_EQ(plan.layer[13], 0u);  // nothing else is known to work
}

// ---- colors ----

// Red, green, blue and opacity.
static std::vector<uint32_t> color(const struct cine_plan &plan, uint32_t first) { return {plan.color + first, plan.color + first + 4}; }

constexpr uint32_t BACKGROUND = 1, HIGHEST_COUNT = 5, QUARTERS[] = {9, 13, 17, 21};

struct Trace {
    const char *name;
    uint32_t number;
    uint32_t red, green, blue;
};

class ColorOfTheTrace : public testing::TestWithParam<Trace> {};

INSTANTIATE_TEST_SUITE_P(Is, ColorOfTheTrace, Values(
    Trace{"White", CINE_TRACE_WHITE, 255, 255, 255}, Trace{"Green", CINE_TRACE_GREEN, 0, 255, 0}, Trace{"Amber", CINE_TRACE_AMBER, 255, 179, 25}), CaseName{});

TEST_P(ColorOfTheTrace, IsTheSameInAllQuarters)
{
    const struct cine_plan plan = plan_of(choice(CINE_SIZE_NORMAL, RIGHT, GetParam().number));

    for (const uint32_t quarter : QUARTERS)
        EXPECT_THAT(color(plan, quarter), ElementsAre(GetParam().red, GetParam().green, GetParam().blue, 255));
}

struct Opacity {
    const char *name;
    uint32_t number, of_255;
};

class OpacityOfTheDiagram : public testing::TestWithParam<Opacity> {};

INSTANTIATE_TEST_SUITE_P(Is, OpacityOfTheDiagram, Values(
    Opacity{"All", CINE_OPACITY_100, 255}, Opacity{"EightyPercent", CINE_OPACITY_80, 204}, Opacity{"SixtyPercent", CINE_OPACITY_60, 153},
    Opacity{"FortyPercent", CINE_OPACITY_40, 102}, Opacity{"TwentyPercent", CINE_OPACITY_20, 51}), CaseName{});

TEST_P(OpacityOfTheDiagram, IsInThePlan) { EXPECT_EQ(plan_of(choice() | CINE_OPACITY(GetParam().number)).opacity, GetParam().of_255); }

TEST(Colors, PictureIsDarkerBehindTheDiagram) { EXPECT_THAT(color(plan_of(choice()), BACKGROUND), ElementsAre(0, 0, 0, 153)); }

// No trace has the count 255. If one had it, it would not stand out.
TEST(Colors, HighestCountHasTheColorOfTheTrace) { EXPECT_EQ(color(plan_of(choice()), HIGHEST_COUNT), color(plan_of(choice()), QUARTERS[0])); }
