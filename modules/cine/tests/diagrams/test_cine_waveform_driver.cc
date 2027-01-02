// The unit of the chip that counts a waveform, from the live view that opens to the diagram on the display and back: which call comes after
// which, what is not called after a refusal, and that each fault ends by itself. mock_waveform_unit.h is the camera.
// How to run it: README.md
// FROM: cine_waveform_driver.c cine_waveform_layer_driver.c cine_waveform_open_driver.c cine_waveform_plan.c cine_waveform_program.c
// FROM: cine_waveform.c cine_crc.c
#include <optional>

#include "case_name.h"
#include "mock_waveform_unit.h"

extern "C" {
const struct cine_canon cine_canon = canon_with_the_unit();
}

using testing::_;
using testing::AllOf;
using testing::AnyNumber;
using testing::AtLeast;
using testing::ByRef;
using testing::ElementsAre;
using testing::Eq;
using testing::Ge;
using testing::InSequence;
using testing::IsNull;
using testing::Le;
using testing::Mock;
using testing::NiceMock;
using testing::NotNull;
using testing::Pointee;
using testing::StrictMock;
using testing::Values;
using testing::WithParamInterface;

constexpr uint32_t LINE = CINE_CHOICE_MAKE(CINE_SIZE_NORMAL, 0, 0, CINE_TRACE_GREEN);
constexpr uint32_t OTHER_COLOR = CINE_CHOICE_MAKE(CINE_SIZE_NORMAL, 0, 0, CINE_TRACE_AMBER);
constexpr uint32_t REAR = 0, FINDER = 1;
constexpr int SECOND = 50;  // ticks

MATCHER(IsMap, "is the address of a map") { return arg[2] >= CINE_MAPS && arg[3] == 2; }
MATCHER(IsStop, "is no address") { return arg[2] == 0 && arg[3] == 0; }
MATCHER_P(IsOnDisplay, display, "") { return arg[CINE_LAYER_DISPLAY] == display; }

// A camera in movie mode, and the task of ours that works every 20 ms. A picture comes at each second tick.
template <class Unit>
class DriverTest : public testing::Test {
protected:
    Unit unit;
    bool pictures_come = true;

    void SetUp() override
    {
        canon_prepares_a_live_view();
        cine_opening.wanted = 1;
    }

    void ticks(int many, uint32_t show, uint32_t choice)
    {
        while (many--) {
            if (++tick % 2 && pictures_come)
                unit.picture();
            cine_waveform_tick(show, choice);
        }
    }
    void wanted(uint32_t choice, int many = 60) { ticks(many, 1, choice); }
    void off(int many) { ticks(many, 0, LINE); }

    // For ten seconds at most.
    template <class Condition>
    void until(Condition condition, uint32_t show = 1, uint32_t choice = LINE)
    {
        for (int i = 0; i < 10 * SECOND && !condition(); i++)
            ticks(1, show, choice);
        ASSERT_TRUE(condition());
    }
    void until_shown(uint32_t choice = LINE)
    {
        until([] { return cine_waveform_state.shown; }, 1, choice);
    }
    void until_state(uint32_t state, uint32_t show)
    {
        until([state] { return cine_waveform_state.state == state; }, show);
    }

private:
    int tick = 0;
};

// ---- the order of the calls ----

// Each call that is not expected fails here, but for the lock and the way to the core of the unit: the mock itself looks at those.
class Order : public DriverTest<StrictMock<WaveformUnit>> {
protected:
    void SetUp() override
    {
        DriverTest::SetUp();
        only_what_is_expected();
    }

    // From here on, and in the order in which it is expected.
    void only_what_is_expected()
    {
        order.reset();
        Mock::VerifyAndClearExpectations(&unit);
        EXPECT_CALL(unit, others_wait).Times(AnyNumber());
        EXPECT_CALL(unit, others_go).Times(AnyNumber());
        EXPECT_CALL(unit, to_core).Times(AnyNumber());
        order.emplace();
    }

    void expect_take_over()
    {
        EXPECT_CALL(unit, write(ENABLED, 0));
        EXPECT_CALL(unit, on_done(NotNull(), 0));
    }
    // The levels load a matrix of Canon's, so ours comes after them.
    void expect_set_up()
    {
        EXPECT_CALL(unit, area(_));
        EXPECT_CALL(unit, levels(_));
        EXPECT_CALL(unit, matrix(0x0B000000, _));
        EXPECT_CALL(unit, spot(0, IsNull()));
        EXPECT_CALL(unit, line(0));
    }
    // The first map goes to the display only when the unit has the address of the next one.
    void expect_first_map(uint32_t display = REAR, uint32_t opacity = 255)
    {
        EXPECT_CALL(unit, start(IsMap())).Times(2);
        EXPECT_CALL(unit, color(Pointee(display)));
        EXPECT_CALL(unit, opacity(display, opacity));
        EXPECT_CALL(unit, show(IsOnDisplay(display)));
    }

    void ready()
    {
        expect_take_over();
        unit.live_view_opens();
        until_state(CINE_READY, 0);
        only_what_is_expected();
    }
    void shown()
    {
        ready();
        expect_set_up();
        expect_first_map();
        until_shown();
        only_what_is_expected();
    }

private:
    std::optional<InSequence> order;
};

TEST_F(Order, ClosedUnitIsLeftAlone)
{
    wanted(LINE, 100);

    EXPECT_EQ(cine_waveform_state.state, uint32_t{CINE_CLOSED});
}

TEST_F(Order, LiveViewStopsWaitingBeforeTheUnitGetsItsReceiver)
{
    unit.live_view_opens();
    expect_take_over();

    off(200);

    EXPECT_EQ(cine_waveform_state.state, uint32_t{CINE_READY});
}

TEST_F(Order, UnitIsSetUpBeforeItsFirstMap)
{
    ready();
    expect_set_up();
    expect_first_map();

    until_shown();
}

TEST_F(Order, OffStopsTheUnitBeforeTheLayerGoes)
{
    shown();
    EXPECT_CALL(unit, start(IsStop()));
    EXPECT_CALL(unit, hide(REAR, _, _));

    off(40);

    EXPECT_EQ(cine_waveform_state.state, uint32_t{CINE_READY});
}

TEST_F(Order, OtherChoiceIsSetUpAnew)
{
    shown();
    EXPECT_CALL(unit, start(IsStop()));
    EXPECT_CALL(unit, hide(REAR, _, _));
    expect_set_up();
    expect_first_map();
    EXPECT_CALL(unit, unhide(REAR, _, _));

    wanted(OTHER_COLOR, 1);
    until_shown(OTHER_COLOR);
}

TEST_F(Order, OtherOpacityReachesTheDisplay)
{
    constexpr uint32_t THIN = LINE | CINE_OPACITY(CINE_OPACITY_20);
    shown();
    EXPECT_CALL(unit, start(IsStop()));
    EXPECT_CALL(unit, hide(REAR, _, _));
    expect_set_up();
    expect_first_map(REAR, 51);
    EXPECT_CALL(unit, unhide(REAR, _, _));

    wanted(THIN, 1);
    until_shown(THIN);
}

TEST_F(Order, OtherDisplayGetsItsOwnColors)
{
    shown();
    EXPECT_CALL(unit, start(IsStop()));
    EXPECT_CALL(unit, hide(REAR, _, _));
    expect_set_up();
    expect_first_map(FINDER);

    words[CINE_DISPLAY] = FINDER;
    wanted(LINE, 1);
    until_shown();
}

TEST_F(Order, ClosedLiveViewTakesOnlyTheLayerOff)
{
    shown();
    EXPECT_CALL(unit, hide(REAR, _, _));

    unit.live_view_closes();
    wanted(LINE);

    EXPECT_EQ(cine_waveform_state.state, uint32_t{CINE_CLOSED});
}

TEST_F(Order, LiveViewThatIsOpenedAgainBetweenTwoTicksBeginsAnew)
{
    shown();
    EXPECT_CALL(unit, hide(REAR, _, _));
    expect_take_over();
    expect_set_up();
    expect_first_map();
    EXPECT_CALL(unit, unhide(REAR, _, _));

    unit.live_view_closes();
    unit.live_view_opens();
    wanted(LINE, 1);
    until_shown();
}

// ---- the diagram is there ----

class Driver : public DriverTest<NiceMock<WaveformUnit>> {
protected:
    void ready()
    {
        unit.live_view_opens();
        until_state(CINE_READY, 0);
    }
};

class Shown : public Driver {
protected:
    void SetUp() override
    {
        Driver::SetUp();
        unit.live_view_opens();
        until_shown();
    }
};

TEST_F(Driver, UnitIsOursOnlyAfterOurTaskHasSeenTheOpening)
{
    unit.live_view_opens();
    EXPECT_FALSE(cine_unit_is_open());

    off(1);

    EXPECT_TRUE(cine_unit_is_open());
}

TEST_F(Shown, UnitIsNoLongerOursWhenTheLiveViewCloses)
{
    unit.live_view_closes();

    EXPECT_FALSE(cine_unit_is_open());
}

// That the unit never writes into the map that is seen, the mock looks at.
TEST_F(Shown, NewMapsComeAllTheTime)
{
    unit.maps_shown = 0;

    wanted(LINE, 4 * SECOND);

    EXPECT_GE(unit.maps_shown, 40);
    EXPECT_EQ(cine_waveform_state.why, uint32_t{CINE_FINE});
}

struct Resize {
    const char *name;
    uint32_t width;
    uint32_t height;
};

class PictureChanges : public Shown, public WithParamInterface<Resize> {};

INSTANTIATE_TEST_SUITE_P(Its, PictureChanges, Values(Resize{"Width", WIDTH - 16, HEIGHT}, Resize{"Height", WIDTH, HEIGHT - 16}), CaseName{});

TEST_P(PictureChanges, StopsTheUnit)
{
    live_picture_is(GetParam().width, GetParam().height);

    wanted(LINE, 1);

    EXPECT_EQ(unit.next_map, 0u);
    EXPECT_EQ(unit.on_display, 0u);
}

// Canon goes to the other display, begins another live view or closes the unit between our look and the layer.
struct Moment {
    const char *name;
    void (*happens)(WaveformUnit &unit);
};

class LastMoment : public Driver, public WithParamInterface<Moment> {};

INSTANTIATE_TEST_SUITE_P(With, LastMoment, Values(
    Moment{"OtherDisplay", [](WaveformUnit &) { words[CINE_DISPLAY] = FINDER; }},
    Moment{"OtherWidth", [](WaveformUnit &) { live_picture_is(WIDTH - 16, HEIGHT); }},
    Moment{"OtherHeight", [](WaveformUnit &) { live_picture_is(WIDTH, HEIGHT - 16); }},
    Moment{"ClosedUnit", [](WaveformUnit &unit) { unit.live_view_closes(); }}), CaseName{});

TEST_P(LastMoment, ShowsNoMap)
{
    ready();
    bool prepared = false;
    ON_CALL(unit, opacity).WillByDefault([&](uint32_t, uint32_t) {
        GetParam().happens(unit);
        prepared = true;
        return 0;
    });

    until([&] { return prepared; });

    EXPECT_EQ(unit.on_display, 0u);
}

// ---- a map ----

// No limit for the levels: the driver tells the unit so each time, because Canon's words from an earlier use could still be there.
TEST_F(Driver, UnitCountsAllLevelsWithTheMatrixOfBt709)
{
    ready();
    EXPECT_CALL(unit, levels(Pointee(0u)));
    EXPECT_CALL(unit, matrix(0x0B000000, testing::Truly([](const uint32_t *factors) { return factors[4] == 0x1000 && factors[6] == 0x1932; })));

    until_shown();
}

// Canon can take the right to the memory back at any moment. The mock fails a map that is counted after that.
class RightGoesAtRead : public Driver, public WithParamInterface<int> {};

// More reads than from one map to the next.
INSTANTIATE_TEST_SUITE_P(Number, RightGoesAtRead, testing::Range(1, 120));

TEST_P(RightGoesAtRead, EndsTheDiagram)
{
    unit.live_view_opens();
    until_shown();
    change = [] { set_byte(CINE_MEMORY_RIGHT, 0); };
    reads_to_the_change = GetParam();

    wanted(LINE, 20);

    EXPECT_EQ(reads_to_the_change, 0);
    EXPECT_EQ(unit.on_display, 0u);
    EXPECT_EQ(cine_waveform_state.why, uint32_t{CINE_NO_RIGHT});
}

// The size of the live picture can change between our look and a call, but not under the lock: Canon's task that does it runs on the core of the unit. The
// mock fails an area or a map for another picture than the one that is there.
class SizeChangesAtRead : public Driver, public WithParamInterface<int> {
protected:
    void other_size_comes_soon()
    {
        change = [this] {
            if (unit.alone)
                reads_to_the_change = 1;  // at the next one
            else
                live_picture_is(SIZES[1][0], SIZES[1][1]);
        };
        reads_to_the_change = GetParam();
    }
    static void expect_plan_for_the_other_size()
    {
        EXPECT_EQ(reads_to_the_change, 0);
        EXPECT_TRUE(cine_waveform_state.shown);
        EXPECT_EQ(cine_waveform_state.plan.area[2], SIZES[1][0]);
        EXPECT_EQ(cine_waveform_state.plan.area[3], SIZES[1][1]);
    }
};

INSTANTIATE_TEST_SUITE_P(Number, SizeChangesAtRead, testing::Range(1, 160));

TEST_P(SizeChangesAtRead, SetUpIsForTheNewPicture)
{
    unit.live_view_opens();
    until_state(CINE_READY, 0);
    other_size_comes_soon();

    wanted(LINE, 3 * SECOND);

    expect_plan_for_the_other_size();
}

TEST_P(SizeChangesAtRead, NextMapIsForTheNewPicture)
{
    unit.live_view_opens();
    until_shown();
    other_size_comes_soon();

    wanted(LINE, 3 * SECOND);

    expect_plan_for_the_other_size();
}

// ---- faults: each has its reason, and ends by itself ----

struct Fault {
    const char *name;
    uint32_t why;
    void (*begins)(WaveformUnit &unit);
    void (*ends)(WaveformUnit &unit);
};

class FaultOfTheCamera : public Driver, public WithParamInterface<Fault> {
protected:
    void SetUp() override
    {
        Driver::SetUp();
        unit.live_view_opens();
        GetParam().begins(unit);
    }
};

INSTANTIATE_TEST_SUITE_P(As, FaultOfTheCamera, Values(
    Fault{"NoRightToWrite", CINE_NO_RIGHT, [](WaveformUnit &) { set_byte(CINE_MEMORY_RIGHT, 0); }, [](WaveformUnit &) { set_byte(CINE_MEMORY_RIGHT, 1); }},
    Fault{"MemoryNotSet", CINE_NO_RIGHT, [](WaveformUnit &) { words[CINE_MEMORY_SET] = 0; }, [](WaveformUnit &) { words[CINE_MEMORY_SET] = 1; }},
    Fault{"UnitCountsNothing", CINE_NO_MAP, [](WaveformUnit &unit) { unit.counts = false; }, [](WaveformUnit &unit) { unit.counts = true; }},
    Fault{"UnitStaysInUse", CINE_NO_START, [](WaveformUnit &) { words[CINE_UNIT] = 1; }, [](WaveformUnit &) { words[CINE_UNIT] = 0; }},
    Fault{"OtherParameters", CINE_NO_START, [](WaveformUnit &) { words[CINE_PARAMETERS] = PARAMETERS + 0x100; },
        [](WaveformUnit &) { words[CINE_PARAMETERS] = PARAMETERS; }},
    Fault{"OtherSize", CINE_OTHER_SIZE, [](WaveformUnit &) { live_picture_is(4096, 2736); }, [](WaveformUnit &) { live_picture_is(WIDTH, HEIGHT); }},
    Fault{"NoLock", CINE_NO_START, [](WaveformUnit &unit) { unit.refuses_lock = true; }, [](WaveformUnit &unit) { unit.refuses_lock = false; }},
    Fault{"NoWayToTheCore", CINE_NO_START, [](WaveformUnit &unit) { unit.stays_on_its_core = true; },
        [](WaveformUnit &unit) { unit.stays_on_its_core = false; }},
    Fault{"NoColors", CINE_NO_LAYER, [](WaveformUnit &unit) { unit.refuses_color = true; }, [](WaveformUnit &unit) { unit.refuses_color = false; }},
    Fault{"NoLayer", CINE_NO_LAYER, [](WaveformUnit &unit) { unit.refuses_show = true; }, [](WaveformUnit &unit) { unit.refuses_show = false; }}),
    CaseName{});

TEST_P(FaultOfTheCamera, IsSaidAndNothingIsShown)
{
    wanted(LINE, 6 * SECOND);

    EXPECT_EQ(cine_waveform_state.why, GetParam().why);
    EXPECT_EQ(unit.on_display, 0u);
    EXPECT_EQ(unit.next_map, 0u);
}

TEST_P(FaultOfTheCamera, EndsByItself)
{
    wanted(LINE, 6 * SECOND);
    GetParam().ends(unit);

    wanted(LINE, 16 * SECOND);

    EXPECT_NE(unit.on_display, 0u);
    EXPECT_EQ(cine_waveform_state.why, uint32_t{CINE_FINE});
}

TEST_F(Driver, UnitIsNotSetUpForAnotherSize)
{
    unit.live_view_opens();
    live_picture_is(4096, 2736);
    EXPECT_CALL(unit, area(_)).Times(0);
    EXPECT_CALL(unit, start(_)).Times(0);

    wanted(LINE, 6 * SECOND);
}

TEST_F(Driver, UnitInUseGetsNoCall)
{
    unit.live_view_opens();
    words[CINE_UNIT] = 1;
    EXPECT_CALL(unit, write(_, _)).Times(0);
    EXPECT_CALL(unit, on_done(_, _)).Times(0);
    EXPECT_CALL(unit, area(_)).Times(0);

    wanted(LINE, 6 * SECOND);
}

TEST_F(Driver, UnitOfALiveViewWithoutPicturesGetsNoCall)
{
    unit.live_view_opens();
    pictures_come = false;
    EXPECT_CALL(unit, write(_, _)).Times(0);
    EXPECT_CALL(unit, on_done(_, _)).Times(0);
    EXPECT_CALL(unit, area(_)).Times(0);

    wanted(LINE, 6 * SECOND);
}

TEST_F(Driver, LiveViewWithoutPicturesIsAFault)
{
    unit.live_view_opens();
    pictures_come = false;

    wanted(LINE, 2 * SECOND);

    EXPECT_EQ(cine_waveform_state.why, uint32_t{CINE_NO_START});
}

TEST_F(Shown, PicturesThatEndAfterTheStopAreAFault)
{
    off(1);
    pictures_come = false;

    off(2 * SECOND);

    EXPECT_EQ(cine_waveform_state.why, uint32_t{CINE_NO_START});
}

TEST_F(Driver, ReasonGoesWithTheFaultAlsoWhenNoDiagramIsWanted)
{
    unit.live_view_opens();
    words[CINE_UNIT] = 1;
    off(6 * SECOND);
    ASSERT_EQ(cine_waveform_state.why, uint32_t{CINE_NO_START});

    words[CINE_UNIT] = 0;
    off(16 * SECOND);

    EXPECT_EQ(cine_waveform_state.why, uint32_t{CINE_FINE});
}

TEST_F(Shown, RightThatIsLostStopsTheUnitAtOnce)
{
    words[CINE_MEMORY_SET] = 0;

    wanted(LINE, 1);

    EXPECT_EQ(unit.next_map, 0u);
    EXPECT_EQ(unit.on_display, 0u);
    EXPECT_EQ(cine_waveform_state.why, uint32_t{CINE_NO_RIGHT});
}

class Pauses : public Driver {
protected:
    int ticks_to_the_next_try()
    {
        const uint32_t tries = cine_waveform_state.tries;
        int many = 0;
        for (; cine_waveform_state.tries == tries && many < 100 * SECOND; many++)
            wanted(LINE, 1);
        return many;
    }
};

static auto a_little_more_than(int seconds) { return AllOf(Ge(seconds * SECOND), Le(seconds * SECOND + SECOND / 2)); }

TEST_F(Pauses, GrowToTenSeconds)
{
    unit.live_view_opens();
    set_byte(CINE_MEMORY_RIGHT, 0);
    ticks_to_the_next_try();

    const std::array<int, 4> pauses = {ticks_to_the_next_try(), ticks_to_the_next_try(), ticks_to_the_next_try(), ticks_to_the_next_try()};

    EXPECT_THAT(pauses, ElementsAre(a_little_more_than(2), a_little_more_than(5), a_little_more_than(10), a_little_more_than(10)));
}

TEST_F(Pauses, FaultsAreForgottenAfterAHundredGoodMaps)
{
    unit.live_view_opens();
    set_byte(CINE_MEMORY_RIGHT, 0);
    ticks_to_the_next_try();
    set_byte(CINE_MEMORY_RIGHT, 1);
    until_shown();
    ASSERT_EQ(cine_waveform_state.tries, 1u);

    until([this] { return unit.maps_shown == 100; });

    EXPECT_EQ(cine_waveform_state.tries, 0u);
}

// ---- Canon uses the unit again, step by step ----

TEST_F(Driver, UnitThatIsUsedAgainBeforeItGetsItsReceiverIsAFault)
{
    unit.live_view_opens();
    until_state(CINE_LEAVING, 0);
    words[CINE_UNIT] = 1;

    off(1);

    EXPECT_EQ(cine_waveform_state.why, uint32_t{CINE_NO_START});
}

TEST_F(Driver, PicturesThatEndBeforeTheUnitGetsItsReceiverAreAFault)
{
    unit.live_view_opens();
    until_state(CINE_LEAVING, 0);
    pictures_come = false;

    off(2 * SECOND);

    EXPECT_EQ(cine_waveform_state.why, uint32_t{CINE_NO_START});
}

TEST_F(Driver, DiagramWaitsWhileCanonUsesTheUnitAgain)
{
    ready();
    words[CINE_UNIT] = 1;
    EXPECT_CALL(unit, area(_)).Times(0);

    wanted(LINE, SECOND / 2);

    EXPECT_EQ(cine_waveform_state.state, uint32_t{CINE_SETTLING});
}

// The 1 in Canon's parameters is taken back only when it is still ours, asked once more under the lock.
class NotOurs : public Driver, public WithParamInterface<Moment> {};

INSTANTIATE_TEST_SUITE_P(With, NotOurs, Values(
    Moment{"ANewerOpening", [](WaveformUnit &) { cine_opening.asked = 7; }},
    Moment{"OtherParameters", [](WaveformUnit &) { words[CINE_PARAMETERS] = PARAMETERS + 0x100; }},
    Moment{"ALiveViewThatDoesNotWait", [](WaveformUnit &) { words[ENABLED] = 0; }}), CaseName{});

TEST_P(NotOurs, WordOfCanonsIsNotWritten)
{
    unit.live_view_opens();
    EXPECT_CALL(unit, write(_, _)).Times(0);
    EXPECT_CALL(unit, others_wait).WillOnce([this] {
        GetParam().happens(unit);
        unit.alone = true;
        return 0;
    });

    off(20);

    EXPECT_EQ(cine_waveform_state.why, uint32_t{CINE_NO_START});
}

TEST_F(Driver, OtherNumberInCanonsParametersIsNotOurs)
{
    unit.live_view_opens();
    words[ENABLED] = 2;
    EXPECT_CALL(unit, write(_, _)).Times(0);

    off(20);

    EXPECT_EQ(cine_waveform_state.why, uint32_t{CINE_NO_START});
}

// Canon's task is a moment faster than ours, at each question once. The mock fails a call for the closed unit.
class ClosesAtQuestion : public Driver, public WithParamInterface<int> {};

INSTANTIATE_TEST_SUITE_P(Number, ClosesAtQuestion, testing::Range(1, 40));

TEST_P(ClosesAtQuestion, NothingIsLeftOnTheDisplay)
{
    unit.live_view_opens();
    unit.closes_at_question = GetParam();

    wanted(LINE, 80);

    EXPECT_EQ(unit.closes_at_question, 0);
    EXPECT_EQ(unit.on_display, 0u);
    EXPECT_EQ(cine_waveform_state.state, uint32_t{CINE_CLOSED});
}

TEST_P(ClosesAtQuestion, NextLiveViewHasTheDiagram)
{
    unit.live_view_opens();
    unit.closes_at_question = GetParam();
    wanted(LINE, 80);

    unit.live_view_opens();
    wanted(LINE, 80);

    EXPECT_NE(unit.on_display, 0u);
    EXPECT_EQ(cine_waveform_state.why, uint32_t{CINE_FINE});
}

// ---- a stop that does not reach the unit ----

TEST_F(Shown, StopIsRepeatedUntilItReachesTheUnit)
{
    unit.stays_on_its_core = true;
    off(10);
    unit.stays_on_its_core = false;

    off(20);

    EXPECT_EQ(unit.next_map, 0u);
}

TEST_F(Shown, StopIsRepeatedWhenItDidNotGetTheLock)
{
    unit.refuses_lock = true;
    off(10);
    EXPECT_NE(unit.next_map, 0u);
    unit.refuses_lock = false;

    off(20);

    EXPECT_EQ(unit.next_map, 0u);
}

TEST_F(Driver, TaskThatStayedOnTheOtherCoreIsBroughtHome)
{
    unit.core = 1;
    cine_waveform_state.away = 1;

    wanted(LINE, 1);

    EXPECT_EQ(unit.core, 0u);
    EXPECT_EQ(cine_waveform_state.away, 0u);
}

// ---- how many pictures have passed? ----

class Counts : public Shown {
protected:
    uint32_t pictures = 0;

    void begin() { pictures = cine_waveform_state.pictures; }
    void pictures_between_two_looks(int many)
    {
        while (many--)
            unit.picture();
        cine_waveform_tick(1, LINE);
    }
    uint32_t counted() const { return cine_waveform_state.pictures - pictures; }
};

TEST_F(Counts, TwoPicturesBetweenTwoLooksAreOne)
{
    begin();

    pictures_between_two_looks(2);

    EXPECT_EQ(counted(), 1u);
}

TEST_F(Counts, EachFinishedMapCounts)
{
    pictures_between_two_looks(2);
    const uint32_t before = cine_waveform_state.done;

    pictures_between_two_looks(2);

    EXPECT_EQ(cine_waveform_state.done, before + 2);
}

TEST_F(Counts, LookWithoutANewPictureCountsNone)
{
    pictures_between_two_looks(1);
    begin();

    pictures_between_two_looks(0);

    EXPECT_EQ(counted(), 0u);
}

struct RingPlace {
    const char *name;
    uint32_t from;
    uint32_t to;
};

class PlaceInTheRing : public Counts, public WithParamInterface<RingPlace> {};

// Canon's ring has the places 0, 1 and 2. Another number says nothing about how many pictures passed.
INSTANTIATE_TEST_SUITE_P(Goes, PlaceInTheRing, Values(
    RingPlace{"BackToItsBegin", 2, 0}, RingPlace{"BackByOne", 1, 0}, RingPlace{"ToANumberThatIsNone", 0, 7},
    RingPlace{"FromANumberThatIsNone", 0xFFFFFFFF, 1}), CaseName{});

TEST_P(PlaceInTheRing, CountsOnePicture)
{
    words[CINE_PATH] = GetParam().from;
    pictures_between_two_looks(0);
    begin();

    words[CINE_PATH] = GetParam().to;
    pictures_between_two_looks(0);

    EXPECT_EQ(counted(), 1u);
}
