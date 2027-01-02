// May the waveform unit open with the live view that Canon prepares just now? The hook asks this on core 1, in Canon's own task. One word
// that is not as it has to be would stop the camera, so each of them is asked, twice, and the answer is no while one is wrong.
// How to run it: README.md
// FROM: cine_waveform_open_driver.c cine_waveform_program.c cine_waveform.c cine_crc.c
#include "case_name.h"
#include "fake_live_view.h"

using testing::Combine;
using testing::ValuesIn;

static uint32_t core = 1;

static struct cine_canon canon_on_a_core()
{
    struct cine_canon table = canon_that_reads();
    table.core = [] { return core; };
    return table;
}

extern "C" {
const struct cine_canon cine_canon = canon_on_a_core();
struct cine_waveform_state cine_waveform_state;
}

class Opening : public testing::Test {
protected:
    void SetUp() override
    {
        canon_prepares_a_live_view();
        cine_opening.wanted = 1;
    }

    static uint32_t ask() { return cine_opening_decide(PARAMETERS, 0, 1); }

    // Canon works on: right after the first look at all the words, the second one still to come.
    static void between_the_looks(std::function<void()> happens)
    {
        after_read = [happens](uint32_t address) {
            if (address == CINE_LIST_WORD) {
                after_read = nullptr;
                happens();
            }
        };
    }
};

TEST_F(Opening, IsGivenWhenAllIsWell)
{
    EXPECT_EQ(ask(), 1u);

    EXPECT_EQ(cine_opening.why, uint32_t{CINE_FINE});
    EXPECT_EQ(cine_opening.given, cine_opening.asked);
    EXPECT_EQ(cine_opening.parameters, PARAMETERS);
}

TEST_F(Opening, NoIsAnAnswerToo)
{
    words[CINE_HEAT] = 1;

    ask();

    EXPECT_EQ(cine_opening.answered, cine_opening.asked);
    EXPECT_NE(cine_opening.given, cine_opening.asked);
}

struct Word {
    const char *name;
    uint32_t address;
    uint32_t wrong;
    uint32_t why;
    uint32_t condition;  // for the log: its number in the table of the driver, or behind it
    uint32_t found;      // and what stood there
};

static constexpr uint8_t HDR_MODES[] = CINE_HDR_MOVIE;

static const Word conditions[] = {
    {"Photo", PARAMETERS + 0x10, 0x56, CINE_PHOTO, 1, 0x56},
    {"Magnified", PARAMETERS + 0x14, 14, CINE_MAGNIFIED, 2, 14},
    {"MagnifiedToo", PARAMETERS + 0x3C, 14, CINE_MAGNIFIED, 3, 14},
    {"OtherLiveView", PARAMETERS + 0x18, 1, CINE_OTHER_PICTURE, 4, 1},
    {"OtherKind", PARAMETERS + 0x1C, 2, CINE_OTHER_PICTURE, 5, 2},
    {"NoKind", PARAMETERS + 0x1C, 0, CINE_OTHER_PICTURE, 5, 0},
    {"UnitInUse", ENABLED, 1, CINE_BUSY, 6, 1},
    {"NoPowerForUnit8", users(8), 0, CINE_NO_POWER, 7, 0},
    {"NoPowerForUnit3", users(3), 0, CINE_NO_POWER, 8, 0},
    {"NoPowerForUnit9", users(9), 0, CINE_NO_POWER, 9, 0},
    {"NoPowerForUnit4", users(4), 0, CINE_NO_POWER, 10, 0},
    {"PictureAtWork", CINE_PICTURE_WAITS, 1, CINE_BUSY, 11, 1},
    {"OtherTrigger", CINE_TRIGGER, 0, CINE_BUSY, 12, 0},
    {"FirstInterruptTaken", handler(CLEARED), 0xE0000001, CINE_BUSY, 13, 0xE0000001},
    {"FirstInterruptHasAnArgument", handler(CLEARED) + 4, 1, CINE_BUSY, 14, 1},
    {"FirstInterruptOnACore", cores(CLEARED), 1u << 10, CINE_BUSY, 15, 1},
    {"SecondInterruptTaken", handler(FINISHED), 0xE0000001, CINE_BUSY, 16, 0xE0000001},
    {"SecondInterruptHasAnArgument", handler(FINISHED) + 4, 1, CINE_BUSY, 17, 1},
    {"SecondInterruptOnACore", cores(FINISHED), 1u << 10, CINE_BUSY, 18, 1},
    {"MapsGoToAnother", CINE_MAP_RECEIVER, 0xE0000001, CINE_BUSY, 19, 0xE0000001},
    {"FirstInterruptGoesToAnother", CINE_CLEARED_RECEIVER, 0xE0000001, CINE_BUSY, 20, 0xE0000001},
    {"UnitIsOpen", UNIT_FLAGS, 1u << 25, CINE_BUSY, 21, 1u << 25},
    {"UnitAtWork", CINE_UNIT + 0x20, 1, CINE_BUSY, 22, 1},
    {"PhotoIsTaken", CINE_PHOTO_JOB, 1, CINE_BUSY, 23, 1},
    {"PhotoIsWritten", CINE_PHOTO_JOB + 4, 1, CINE_BUSY, 24, 1},
    {"Error", CINE_ERROR, 70, CINE_CANON_ERROR, 25, 70},
    {"Heat", CINE_HEAT, 1, CINE_HOT, 26, 1},
    {"OtherSize", PICTURE + 0xE0, 1280, CINE_OTHER_SIZE, 28, 1280u << 16 | HEIGHT},
    {"NoPicture", CINE_PICTURE, 0, CINE_OTHER_SIZE, 28, 0},
    {"FirstHdrMovie", CINE_LIVE_MODE, HDR_MODES[0], CINE_HDR, 29, HDR_MODES[0]},
    {"SecondHdrMovie", CINE_LIVE_MODE, HDR_MODES[1], CINE_HDR, 29, HDR_MODES[1]},
    {"Cable", CINE_OUTPUT, 2, CINE_CABLE, 30, 2},
    {"CableFor4K", CINE_OUTPUT_4K, 4, CINE_CABLE, 30, 0},  // the log has the word of the other output
    {"ListsAreCanons", CINE_LIST_WORD, 0xE0500000, CINE_NO_PATCH, 31, 0xE0500000},
};

class WrongWord : public Opening, public testing::WithParamInterface<Word> {};

INSTANTIATE_TEST_SUITE_P(Of, WrongWord, ValuesIn(conditions), CaseName{});

TEST_P(WrongWord, IsRefusedWithItsReason)
{
    words[GetParam().address] = GetParam().wrong;

    EXPECT_EQ(ask(), 0u);

    EXPECT_EQ(cine_opening.why, GetParam().why);
    EXPECT_STRNE(cine_reason_text(cine_opening.why), "");
}

TEST_P(WrongWord, IsInTheLogWithItsCondition)
{
    words[GetParam().address] = GetParam().wrong;

    ask();

    EXPECT_EQ(cine_opening.condition, GetParam().condition);
    EXPECT_EQ(cine_opening.value, GetParam().found);
}

TEST_P(WrongWord, IsForgottenWhenItIsRightAgain)
{
    const uint32_t right = word(GetParam().address);
    words[GetParam().address] = GetParam().wrong;
    ask();
    words[GetParam().address] = right;

    EXPECT_EQ(ask(), 1u);

    EXPECT_EQ(cine_opening.why, uint32_t{CINE_FINE});
}

TEST_P(WrongWord, IsRefusedWhenItComesBetweenTheTwoLooks)
{
    between_the_looks([] { words[GetParam().address] = GetParam().wrong; });

    EXPECT_EQ(ask(), 0u);
}

TEST_F(Opening, NumberOfUsersMayNotChangeBetweenTheTwoLooks)
{
    between_the_looks([] { ++words[users(8)]; });

    EXPECT_EQ(ask(), 0u);

    EXPECT_EQ(cine_opening.why, uint32_t{CINE_BUSY});
}

// Each of the two sizes alone would be good.
TEST_F(Opening, SizeMayNotChangeBetweenTheTwoLooks)
{
    between_the_looks([] { next_picture_is(SIZES[1][0], SIZES[1][1]); });

    EXPECT_EQ(ask(), 0u);

    EXPECT_EQ(cine_opening.why, uint32_t{CINE_BUSY});
}

// A record there could be anything, also one with a good size.
TEST_F(Opening, PictureOutsideOfTheMemoryIsNotRead)
{
    words[CINE_PICTURE] = 0xE0000000;
    words[0xE00000E0] = WIDTH;
    words[0xE00000E4] = HEIGHT;

    EXPECT_EQ(ask(), 0u);

    EXPECT_EQ(cine_opening.why, uint32_t{CINE_OTHER_SIZE});
}

struct Output {
    const char *name;
    uint32_t address;
    uint32_t value;
};

class OwnDisplay : public Opening, public testing::WithParamInterface<Output> {};

INSTANTIATE_TEST_SUITE_P(With, OwnDisplay, testing::Values(
    Output{"TheViewfinder", CINE_OUTPUT, 1}, Output{"AnotherBitOfTheOutputFor4K", CINE_OUTPUT_4K, 1}), CaseName{});

TEST_P(OwnDisplay, IsNoCable)
{
    words[GetParam().address] = GetParam().value;

    EXPECT_EQ(ask(), 1u);
}

TEST_F(Opening, CanonLogAndHdrPqAreGoodToo)
{
    words[PARAMETERS + 0x1C] = 1;

    EXPECT_EQ(ask(), 1u);
}

TEST_F(Opening, ClipMayRun)
{
    words[CINE_CLIP] = 1;

    EXPECT_EQ(ask(), 1u);
}

// ---- the interrupts after the first opening ----

TEST_F(Opening, IsGivenOnceMore)
{
    unit_was_open_before();

    EXPECT_EQ(ask(), 1u);
}

struct InterruptWord {
    const char *name;
    uint32_t address;
};

class HalfAnInterrupt : public Opening, public testing::WithParamInterface<InterruptWord> {};

INSTANTIATE_TEST_SUITE_P(Without, HalfAnInterrupt, testing::Values(
    InterruptWord{"FirstHandler", handler(CLEARED)},
    InterruptWord{"FirstCore", cores(CLEARED)},
    InterruptWord{"FirstReceiver", CINE_CLEARED_RECEIVER},
    InterruptWord{"SecondHandler", handler(FINISHED)},
    InterruptWord{"SecondCore", cores(FINISHED)}), CaseName{});

TEST_P(HalfAnInterrupt, IsRefused)
{
    unit_was_open_before();
    words[GetParam().address] = 0;

    EXPECT_EQ(ask(), 0u);

    EXPECT_EQ(cine_opening.why, uint32_t{CINE_BUSY});
}

TEST_F(Opening, SecondInterruptAloneIsRefused)
{
    words[handler(FINISHED)] = CINE_FINISHED_HANDLER;
    words[cores(FINISHED)] = 2u << 10;

    EXPECT_EQ(ask(), 0u);

    EXPECT_EQ(cine_opening.why, uint32_t{CINE_BUSY});
    EXPECT_EQ(cine_opening.condition, 32u);
}

// ---- who asks ----

TEST_F(Opening, IsRefusedWhileNobodyWantsTheUnit)
{
    cine_opening.wanted = 0;

    EXPECT_EQ(ask(), 0u);

    EXPECT_EQ(cine_opening.why, uint32_t{CINE_NOT_WANTED});
}

TEST_F(Opening, IsRefusedWhenItIsSwitchedOffAtTheLastMoment)
{
    between_the_looks([] {
        after_read = [](uint32_t address) {
            if (address == CINE_LIST_WORD)
                cine_opening.wanted = 0;
        };
    });

    EXPECT_EQ(ask(), 0u);

    EXPECT_EQ(cine_opening.why, uint32_t{CINE_NOT_WANTED});
}

TEST_F(Opening, IsRefusedOnTheOtherCore)
{
    core = 0;

    EXPECT_EQ(ask(), 0u);

    EXPECT_EQ(cine_opening.why, uint32_t{CINE_BUSY});
}

struct Call {
    const char *name;
    uint32_t parameters;
    uint32_t zero;
    uint32_t one;
};

class OtherCaller : public Opening, public testing::WithParamInterface<Call> {};

INSTANTIATE_TEST_SUITE_P(With, OtherCaller, testing::Values(
    Call{"OtherParameters", PARAMETERS + 4, 0, 1},
    Call{"AnotherFirstNumber", PARAMETERS, 1, 1},
    Call{"AnotherSecondNumber", PARAMETERS, 0, 0}), CaseName{});

TEST_P(OtherCaller, IsRefused)
{
    EXPECT_EQ(cine_opening_decide(GetParam().parameters, GetParam().zero, GetParam().one), 0u);

    EXPECT_EQ(cine_opening.why, uint32_t{CINE_BUSY});
}

TEST_F(Opening, ParametersOutsideOfTheMemoryAreNotRead)
{
    words[CINE_PARAMETERS] = 0xC0000000;
    after_read = [](uint32_t address) { EXPECT_LT(address, 0xC0000000u); };

    EXPECT_EQ(cine_opening_decide(0xC0000000, 0, 1), 0u);
}

// ---- the picture ----

struct Size {
    uint32_t width;
    uint32_t height;
};

static std::string size_name(const testing::TestParamInfo<Size> &info)
{
    return std::to_string(info.param.width) + "x" + std::to_string(info.param.height);
}

class PictureOfTheCamera : public Opening, public testing::WithParamInterface<size_t> {};

INSTANTIATE_TEST_SUITE_P(Number, PictureOfTheCamera, testing::Range(size_t{0}, std::size(SIZES)));

TEST_P(PictureOfTheCamera, IsGiven)
{
    next_picture_is(SIZES[GetParam()][0], SIZES[GetParam()][1]);

    EXPECT_EQ(ask(), 1u);
}

// The unit counts 2048 or 4096 columns, and 2160 lines at most.
TEST_P(PictureOfTheCamera, FitsIntoTheUnit)
{
    const auto &[width, height, counted] = SIZES[GetParam()];

    EXPECT_THAT(counted, testing::AnyOf(2048, 4096));
    EXPECT_LE(width, counted);
    EXPECT_LE(height, 2160);
}

// Open gate, photo, a video call, a word that means nothing, and good numbers that do not belong together.
class OtherPicture : public Opening, public testing::WithParamInterface<Size> {};

INSTANTIATE_TEST_SUITE_P(Of, OtherPicture, testing::Values(
    Size{4096, 2736}, Size{4096, 2880}, Size{3840, 2880}, Size{2048, 1362}, Size{1824, 1214}, Size{1280, 720}, Size{640, 480}, Size{0, 0},
    Size{3840, 2161}, Size{3841, 2160}, Size{3840, 1080}, Size{1920, 2160}, Size{1920, 1081}, Size{1920, 1088}, Size{1440, 1080},
    Size{4096, 2161}, Size{4097, 2160}, Size{0xFFFFFFFF, 0xFFFFFFFF}, Size{2160, 4096}, Size{65536 + 4096, 2160}, Size{8192, 4320}), size_name);

TEST_P(OtherPicture, IsRefused)
{
    next_picture_is(GetParam().width, GetParam().height);

    EXPECT_EQ(ask(), 0u);

    EXPECT_EQ(cine_opening.why, uint32_t{CINE_OTHER_SIZE});
}

// ---- the log ----

TEST_F(Opening, LogHasTheWordsOfThisLiveView)
{
    ask();

    EXPECT_EQ(cine_opening.log[CINE_LOG_MODE], 3u);
    EXPECT_EQ(cine_opening.log[CINE_LOG_WIDTH], WIDTH);
    EXPECT_EQ(cine_opening.log[CINE_LOG_HEIGHT], HEIGHT);
    EXPECT_EQ(cine_opening.log[CINE_LOG_P10], 0x57u);
    EXPECT_EQ(cine_opening.log[CINE_LOG_P1C], 3u);
    EXPECT_EQ(cine_opening.log[CINE_LOG_POWER + 2], 4u);
    EXPECT_EQ(cine_opening.log[CINE_LOG_SET], 1u);
    EXPECT_EQ(cine_opening.log[CINE_LOG_RIGHT], 1u);
}