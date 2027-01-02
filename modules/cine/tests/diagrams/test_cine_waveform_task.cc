// From the switch in the menu to the waveform on the display and back: when the changes go into Canon's program and out of it, what speaks against the waveform,
// what the user is told, and that it comes back by itself. All sources of the waveform together, only the changes themselves are a stand-in.
// How to run it: README.md
// FROM: cine_waveform_task.c cine_waveform.c cine_waveform_driver.c cine_waveform_layer_driver.c cine_waveform_open_driver.c cine_waveform_plan.c cine_waveform_program.c cine_scale.c cine_crc.c cine_log.c fake_magic_lantern.c fake_ml_screen.c
#include "case_name.h"
#include "fake_camera.h"

using testing::Contains;
using testing::ElementsAre;
using testing::HasSubstr;
using testing::IsEmpty;
using testing::SizeIs;
using testing::Values;
using testing::WithParamInterface;

constexpr int TO_LOOK = 8000;    // ms: the camera is looked at once after the start
constexpr int TO_COME = 1500;    // from the closed menu to the waveform
constexpr int A_MINUTE = 60000;

class Task : public testing::Test {
protected:
    Camera camera;

    static std::string named(uint32_t why) { return std::string("HW Waveform:\n") + cine_reason_text(why); }
};

class CheckedCamera : public Task {
protected:
    void SetUp() override
    {
        camera.pass(TO_LOOK);
        ASSERT_TRUE(cine_waveform_is_checked());
    }
};

class Shown : public CheckedCamera {
protected:
    void SetUp() override
    {
        CheckedCamera::SetUp();
        camera.switch_on();
        camera.pass(TO_COME);
        ASSERT_TRUE(camera.shown());
    }
};

// ---- the row is off ----

TEST_F(CheckedCamera, NothingIsChangedWhileTheRowIsOff)
{
    camera.in_the_menu([] {});
    camera.pass(A_MINUTE);

    EXPECT_EQ(camera.changes_in, 0);
    EXPECT_EQ(camera.stops, 0);
    EXPECT_THAT(camera.texts, IsEmpty());
}

TEST_F(Shown, WaveformGoesAtOnceWithTheRow)
{
    camera.on = false;
    camera.pass(500);

    EXPECT_FALSE(camera.shown());
    EXPECT_EQ(camera.stops, 0);
}

TEST_F(Shown, ChangesGoOutInTheMenuInWhichTheRowGoesOff)
{
    camera.in_the_menu([this] { camera.on = false; });

    EXPECT_FALSE(camera.changed);
}

// ---- it comes ----

TEST_F(CheckedCamera, MenuIsEnoughWithoutAStopOfTheLiveView)
{
    camera.switch_on();
    camera.pass(TO_COME);

    EXPECT_TRUE(camera.shown());
    EXPECT_EQ(camera.stops, 0);
}

// The setting is kept after power off, so the row can be on at the start.
TEST_F(Task, RowThatIsOnAtTheStartNeedsOneShortStop)
{
    camera.on = true;
    camera.pass(TO_LOOK + 3000);

    EXPECT_TRUE(camera.shown());
    EXPECT_EQ(camera.stops, 1);
}

TEST_F(CheckedCamera, MenuThatWasTooShortNeedsOneShortStop)
{
    camera.switch_on(100);
    camera.pass(3000);

    EXPECT_TRUE(camera.shown());
    EXPECT_EQ(camera.stops, 1);
}

TEST_F(Shown, NoTextStandsOverThePictureWhenAllIsWell)
{
    camera.pass(A_MINUTE);

    EXPECT_THAT(camera.texts, IsEmpty());
    EXPECT_EQ(cine_waveform_status(1), uint32_t{CINE_FINE});
}

class MovieSize : public CheckedCamera, public WithParamInterface<size_t> {};

INSTANTIATE_TEST_SUITE_P(Number, MovieSize, testing::Range(size_t{0}, std::size(SIZES)));

TEST_P(MovieSize, HasItsWaveform)
{
    next_picture_is(SIZES[GetParam()][0], SIZES[GetParam()][1]);
    live_picture_is(SIZES[GetParam()][0], SIZES[GetParam()][1]);

    camera.switch_on();
    camera.pass(TO_COME);

    EXPECT_TRUE(camera.shown());
}

// ---- it stays, and comes back ----

TEST_F(Shown, WaveformStaysDuringAClip)
{
    camera.clip_begins();
    camera.pass(5000);

    EXPECT_TRUE(camera.shown());
}

TEST_F(Shown, WaveformComesBackAfterAMenu)
{
    camera.in_the_menu([] {});
    camera.pass(TO_COME);

    EXPECT_TRUE(camera.shown());
    EXPECT_EQ(camera.changes_in, 1);
}

TEST_F(Shown, WaveformComesBackAfterPhotoMode)
{
    camera.in_the_menu([] { magic_lantern.movie = 0; });
    camera.pass(5000);
    EXPECT_FALSE(camera.shown());

    camera.in_the_menu([] { magic_lantern.movie = 1; });
    camera.pass(TO_COME);

    EXPECT_TRUE(camera.shown());
    EXPECT_EQ(camera.stops, 0);
}

// ---- its lines and numbers, in Magic Lantern's own layer ----

TEST_F(Shown, WaveformHasLines) { EXPECT_TRUE(camera.lines_are_there()); }

TEST_F(CheckedCamera, NoLinesComeWithoutAWaveform)
{
    magic_lantern.raw_video = 1;
    camera.switch_on();
    camera.pass(5000);

    EXPECT_FALSE(camera.lines_are_there());
}

TEST_F(Shown, LinesGoAtOnceWithTheRow)
{
    camera.on = false;
    camera.pass(100);

    EXPECT_FALSE(camera.lines_are_there());
}

TEST_F(Shown, LinesCanBeSwitchedOff)
{
    camera.in_the_menu([this] { camera.choice = CINE_CHOICE_MAKE(CINE_SIZE_TWICE, 1, 0, CINE_TRACE_GREEN); });
    camera.pass(TO_COME);

    EXPECT_TRUE(camera.shown());
    EXPECT_FALSE(camera.lines_are_there());
}

TEST_F(Shown, LinesComeBackAfterAMenu)
{
    camera.in_the_menu([] {});
    camera.pass(TO_COME);

    EXPECT_TRUE(camera.lines_are_there());
}

// A screen of Canon's over the live view does not clear Magic Lantern's layer.
TEST_F(Shown, LinesGoWhenCanonShowsSomethingElse)
{
    pc_gui_mode = 2;
    camera.pass(100);

    EXPECT_FALSE(camera.lines_are_there());
}

// The step of the task takes as long as the stop.
TEST_F(Shown, LinesGoWhileTheLiveViewStops)
{
    bool lines = true;
    magic_lantern.raw_video = 1;
    camera.at_a_removal = [&] { lines = camera.lines_are_there(); };

    camera.pass(3000);

    EXPECT_FALSE(camera.changed);
    EXPECT_FALSE(lines);
}

// ---- another feature of Magic Lantern needs the memory, or has a picture that the unit does not know ----

struct Feature {
    const char *name;
    int magic_lantern::*is_on;
    uint32_t why;
};
class OtherFeature : public Shown, public WithParamInterface<Feature> {
protected:
    void feature_goes(int on)
    {
        camera.in_the_menu([=] { magic_lantern.*GetParam().is_on = on; });
    }
};

INSTANTIATE_TEST_SUITE_P(Is, OtherFeature, Values(
    Feature{"RawVideo", &magic_lantern::raw_video, CINE_RAW}, Feature{"OpenGate", &magic_lantern::open_gate, CINE_OPEN_GATE},
    Feature{"FourKDci", &magic_lantern::dci, CINE_DCI}), CaseName{});

TEST_P(OtherFeature, GetsTheMemoryBeforeItsLiveViewOpens)
{
    feature_goes(1);

    EXPECT_FALSE(camera.changed);
    EXPECT_FALSE(cine_unit_is_open());
}

TEST_P(OtherFeature, GetsNoWaveform)
{
    feature_goes(1);
    camera.pass(A_MINUTE);

    EXPECT_FALSE(camera.shown());
    EXPECT_EQ(camera.changes_in, 1);
    EXPECT_EQ(camera.stops, 0);
}

TEST_P(OtherFeature, IsNamedInTheMenu)
{
    feature_goes(1);

    EXPECT_EQ(cine_waveform_status(1), GetParam().why);
}

TEST_P(OtherFeature, IsToldOnce)
{
    feature_goes(1);
    camera.pass(A_MINUTE);

    EXPECT_THAT(camera.texts, ElementsAre(named(GetParam().why)));
}

TEST_P(OtherFeature, WaveformComesBackByItselfAfterIt)
{
    feature_goes(1);
    camera.pass(5000);

    feature_goes(0);
    camera.pass(TO_COME);

    EXPECT_TRUE(camera.shown());
    EXPECT_EQ(camera.stops, 0);
}

// Each time Magic Lantern takes its memory back, the next On gets it again: no count ends that.
TEST_P(OtherFeature, CanComeAndGoManyTimes)
{
    for (int i = 0; i < 5; i++) {
        feature_goes(1);
        camera.pass(1000);
        feature_goes(0);
        camera.pass(TO_COME);
    }

    EXPECT_TRUE(camera.shown());
}

// Without a menu, or with one that was closed too early, nothing held the live view off. The feature gets the memory all the same.
TEST_P(OtherFeature, GetsTheMemoryWithoutAMenuToo)
{
    magic_lantern.*GetParam().is_on = 1;
    camera.pass(3000);

    EXPECT_FALSE(camera.changed);
    EXPECT_EQ(camera.stops, 1);
}

TEST_P(OtherFeature, GetsTheMemoryOfARowThatWasJustSwitchedOff)
{
    camera.on = false;
    camera.pass(1000);
    ASSERT_TRUE(camera.changed);

    magic_lantern.*GetParam().is_on = 1;
    camera.pass(3000);

    EXPECT_FALSE(camera.changed);
}

TEST_P(OtherFeature, LiveViewThatDoesNotStopForItIsAskedThreeTimes)
{
    camera.live_view_stops = false;

    magic_lantern.*GetParam().is_on = 1;
    camera.pass(2 * A_MINUTE);

    EXPECT_EQ(camera.stops, 3);
}

TEST_P(OtherFeature, GetsNewTriesWhenItIsSwitchedOnAgain)
{
    camera.live_view_stops = false;
    magic_lantern.*GetParam().is_on = 1;
    camera.pass(A_MINUTE);
    magic_lantern.*GetParam().is_on = 0;
    camera.pass(200);
    camera.live_view_stops = true;

    magic_lantern.*GetParam().is_on = 1;
    camera.pass(3000);

    EXPECT_FALSE(camera.changed);
}

TEST_F(Shown, TakeOfRawVideoIsNotStoppedForTheMemory)
{
    magic_lantern.raw_video = magic_lantern.raw_take = 1;
    camera.pass(5000);
    EXPECT_EQ(camera.stops, 0);

    magic_lantern.raw_take = 0;
    camera.pass(3000);

    EXPECT_FALSE(camera.changed);
}

// dci4k says that it is at work only when its own patches are in, in the same stop of the live view.
TEST_F(CheckedCamera, FourKDciGoesFirstBeforeItIsAtWork)
{
    video_mode_size_code = 5;
    video_mode_fps = 50;
    video_mode_fps_x100 = 5000;
    magic_lantern.dci_switch = 1;

    camera.switch_on();
    camera.pass(5000);

    EXPECT_EQ(camera.changes_in, 0);
    EXPECT_EQ(cine_waveform_status(1), uint32_t{CINE_DCI});
}

TEST_F(CheckedCamera, SwitchOf4KDciIsNotInTheWayInFullHd)
{
    magic_lantern.dci_switch = 1;

    camera.switch_on();
    camera.pass(TO_COME);

    EXPECT_TRUE(camera.shown());
}

// ---- something comes while the live view stops for the changes ----

class DuringTheStop : public CheckedCamera, public WithParamInterface<Feature> {
protected:
    // From the stop that is asked for: the live view closes after 200 ms, the changes go in after 700 ms, and then it opens again.
    void comes_after(int ms, std::function<void()> happens)
    {
        camera.on = true;
        while (!magic_stop_is_near())
            camera.pass(CINE_TICK_MS);
        camera.later(ms, happens);
        camera.pass(3000);
    }

private:
    int passed = 0;
    bool magic_stop_is_near() { return (passed += CINE_TICK_MS) > 460; }  // it is asked for after 500 ms
};

INSTANTIATE_TEST_SUITE_P(Is, DuringTheStop, Values(
    Feature{"RawVideo", &magic_lantern::raw_video, CINE_RAW}, Feature{"OpenGate", &magic_lantern::open_gate, CINE_OPEN_GATE},
    Feature{"FourKDci", &magic_lantern::dci, CINE_DCI}), CaseName{});

TEST_P(DuringTheStop, FeatureKeepsTheChangesOut)
{
    comes_after(300, [] { magic_lantern.*GetParam().is_on = 1; });

    EXPECT_EQ(camera.stops, 1);
    EXPECT_EQ(camera.changes_in, 0);
}

// The last look at the memory, right before the changes, takes 100 ms.
TEST_P(DuringTheStop, FeatureThatComesDuringTheLastLookKeepsTheChangesOut)
{
    camera.on = true;
    camera.menu_opens();
    camera.later(550, [] { magic_lantern.*GetParam().is_on = 1; });  // the look begins after 500 ms

    camera.pass(1500);

    EXPECT_EQ(camera.changes_in, 0);
}

// With the changes in, the next live view would open the unit.
TEST_P(DuringTheStop, FeatureGetsALiveViewWithoutTheUnit)
{
    camera.opens_after = 400;
    camera.at_a_change = [this] { camera.later(100, [] { magic_lantern.*GetParam().is_on = 1; }); };

    comes_after(0, [] {});

    EXPECT_EQ(camera.changes_in, 1);
    EXPECT_EQ(cine_opening.given, 0u);
    EXPECT_FALSE(camera.changed);
}

TEST_F(DuringTheStop, RowThatGoesOffOpensNothing)
{
    comes_after(300, [this] { camera.on = false; });

    EXPECT_EQ(camera.stops, 1);
    EXPECT_EQ(camera.changes_in, 0);
    EXPECT_EQ(cine_opening.given, 0u);
}

TEST_F(DuringTheStop, CameraThatIsSwitchedOffIsNotChanged)
{
    comes_after(300, [] { ml_shutdown_requested = 1; });

    EXPECT_EQ(camera.stops, 1);
    EXPECT_EQ(camera.changes_in, 0);
    EXPECT_EQ(cine_opening.wanted, 0u);
}

// The user has changed his mind, so this is no failure.
TEST_F(DuringTheStop, StopThatIsCalledOffIsNoTry)
{
    for (int i = 0; i < 4; i++) {
        camera.on = true;
        camera.later(700, [] { magic_lantern.raw_video = 1; });
        camera.pass(3000);
        magic_lantern.raw_video = 0;
    }
    camera.pass(5000);

    EXPECT_TRUE(camera.shown());
}

// ---- a key ends the stop of the live view before the changes are in ----

TEST_F(CheckedCamera, AfterAKeyTheLiveViewStopsAgainSoon)
{
    camera.keys = 1;

    camera.on = true;
    camera.pass(4000);

    EXPECT_EQ(camera.stops, 2);
    EXPECT_TRUE(camera.shown());
}

TEST_F(CheckedCamera, KeysEndTheStopsAtMostThreeTimesAndTheUserIsTold)
{
    camera.keys = 100;

    camera.on = true;
    camera.pass(A_MINUTE);

    EXPECT_EQ(camera.stops, 3);
    EXPECT_THAT(camera.texts, ElementsAre(named(CINE_NOT_STOPPED)));
}

TEST_F(CheckedCamera, AfterKeysAMenuIsEnough)
{
    camera.keys = 3;
    camera.on = true;
    camera.pass(A_MINUTE);
    ASSERT_FALSE(camera.changed);

    camera.in_the_menu([] {});
    camera.pass(TO_COME);

    EXPECT_TRUE(camera.shown());
}

TEST_P(OtherFeature, GetsTheMemorySoonAfterAKeyToo)
{
    camera.keys = 1;

    magic_lantern.*GetParam().is_on = 1;
    camera.pass(4000);

    EXPECT_FALSE(camera.changed);
}

// The keys that kept the changes in have nothing to do with the next opening.
TEST_P(OtherFeature, KeysDuringItDoNotKeepTheWaveformAway)
{
    camera.keys = 3;
    magic_lantern.*GetParam().is_on = 1;
    camera.pass(A_MINUTE);
    ASSERT_EQ(camera.stops, 3);

    magic_lantern.*GetParam().is_on = 0;
    camera.pass(5000);

    EXPECT_TRUE(camera.shown());
}

// ---- a setting of the camera is in the way ----

struct Setting {
    const char *name;
    void (*comes)();
    uint32_t why;
};
class SettingInTheWay : public CheckedCamera, public WithParamInterface<Setting> {};

INSTANTIATE_TEST_SUITE_P(Is, SettingInTheWay, Values(
    Setting{"PhotoMode", [] { magic_lantern.movie = 0; }, CINE_PHOTO}, Setting{"100p", [] { video_mode_fps = 100; }, CINE_OTHER_RATE},
    Setting{"AnHdmiCable", [] { words[CINE_OUTPUT] = 2; }, CINE_CABLE},
    Setting{"AnUnknownSize", [] { next_picture_is(WIDTH, HEIGHT + 8); }, CINE_OTHER_SIZE}), CaseName{});

TEST_P(SettingInTheWay, NothingIsChanged)
{
    GetParam().comes();

    camera.switch_on();
    camera.pass(A_MINUTE);

    EXPECT_EQ(camera.changes_in, 0);
    EXPECT_EQ(camera.stops, 0);
}

TEST_P(SettingInTheWay, MenuSaysWhich)
{
    GetParam().comes();

    EXPECT_EQ(cine_waveform_status(0), GetParam().why);
}

TEST_F(CheckedCamera, SettingInTheWayIsToldOnce)
{
    video_mode_fps = 100;

    camera.switch_on();
    camera.pass(A_MINUTE);

    EXPECT_THAT(camera.texts, ElementsAre(named(CINE_OTHER_RATE)));
}

TEST_F(CheckedCamera, NothingIsToldWhileTheRowIsOff)
{
    video_mode_fps = 100;

    camera.pass(A_MINUTE);

    EXPECT_THAT(camera.texts, IsEmpty());
}

TEST_F(CheckedCamera, TextGoesWhenAClipBegins)
{
    video_mode_fps = 100;
    camera.switch_on();
    camera.pass(2000);
    ASSERT_TRUE(camera.text_is_there);

    camera.clip_begins();
    camera.pass(100);

    EXPECT_FALSE(camera.text_is_there);
}

// The unit cannot open in an HDR movie. Only the hook sees that, and a stop of the live view would not help.
TEST_F(CheckedCamera, RefusalOfTheHookIsToldWithoutAStop)
{
    static constexpr uint8_t hdr_modes[] = CINE_HDR_MOVIE;
    words[CINE_LIVE_MODE] = hdr_modes[0];

    camera.switch_on();
    camera.pass(A_MINUTE);

    EXPECT_THAT(camera.texts, ElementsAre(named(CINE_HDR)));
    EXPECT_EQ(camera.stops, 0);
    EXPECT_EQ(cine_waveform_status(1), uint32_t{CINE_HDR});
}

// What has kept the unit closed goes away by itself, and the waveform comes back without a menu.
struct Passing {
    const char *name;
    uint32_t word, bad, good;
};
class PassingObstacle : public Shown, public WithParamInterface<Passing> {};

INSTANTIATE_TEST_SUITE_P(Is, PassingObstacle, Values(
    Passing{"Heat", CINE_HEAT, 1, 0}, Passing{"AnError", CINE_ERROR, 70, 0}, Passing{"AMagnifiedPicture", PARAMETERS + 0x14, 12, 13}), CaseName{});

TEST_P(PassingObstacle, WaveformComesBackAfterIt)
{
    camera.in_the_menu([] { words[GetParam().word] = GetParam().bad; });
    camera.pass(1000);
    ASSERT_FALSE(camera.shown());

    words[GetParam().word] = GetParam().good;
    camera.pass(5000);

    EXPECT_TRUE(camera.shown());
}

// ---- the camera is not as we know it ----

TEST_F(Task, AnotherProgramIsNeverChanged)
{
    camera.program_known = false;
    camera.on = true;

    camera.pass(A_MINUTE);

    EXPECT_EQ(camera.changes_in, 0);
    EXPECT_THAT(camera.texts, ElementsAre(named(CINE_OTHER_PROGRAM)));
}

TEST_F(Task, MemoryThatCanonUsesIsLeftAlone)
{
    camera.canon_uses_the_maps = true;
    camera.on = true;

    camera.pass(A_MINUTE);

    EXPECT_EQ(camera.changes_in, 0);
    EXPECT_THAT(camera.texts, ElementsAre(named(CINE_MEMORY_TAKEN)));
}

// The time since the last look before the refusal does not count.
TEST_F(Task, NextOnWatchesTheMemoryForTheWholeTimeAgain)
{
    camera.on = true;
    camera.pass(2000);
    camera.memory_holds = 1;
    camera.pass(10000);
    ASSERT_EQ(cine_waveform_status(1), uint32_t{CINE_MEMORY_TAKEN});

    camera.on = false;
    camera.pass(100);
    camera.on = true;
    camera.pass(3000);

    EXPECT_FALSE(cine_waveform_is_checked());
}

// The look at the camera can be long ago, so there is a last one right before the change.
TEST_F(CheckedCamera, MemoryThatCanonUsesLaterIsLeftAlone)
{
    camera.canon_uses_the_maps = true;

    camera.switch_on();
    camera.pass(TO_COME);

    EXPECT_EQ(camera.changes_in, 0);
    EXPECT_EQ(cine_waveform_status(1), uint32_t{CINE_MEMORY_TAKEN});
}

// What was written there may belong to somebody and only stand still now.
TEST_F(CheckedCamera, MemoryThatCanonHasUsedIsWatchedAgainForTheNextOn)
{
    camera.memory_holds = 1;
    camera.switch_on();
    ASSERT_EQ(cine_waveform_status(1), uint32_t{CINE_MEMORY_TAKEN});

    camera.in_the_menu([this] { camera.on = false; });
    camera.switch_on();
    EXPECT_EQ(camera.changes_in, 0);
    camera.pass(TO_LOOK + 3000);

    EXPECT_TRUE(camera.shown());
}

TEST_F(CheckedCamera, TooLittleFreeMemoryIsLeftToMagicLantern)
{
    magic_lantern.free_memory = 2304 * 1024 - 1;

    camera.switch_on();
    camera.pass(TO_COME);

    EXPECT_EQ(camera.changes_in, 0);
    EXPECT_EQ(cine_waveform_status(1), uint32_t{CINE_NO_MEMORY});
}

// ---- a change is refused ----

class RefusedChange : public CheckedCamera, public WithParamInterface<uint32_t> {};

INSTANTIATE_TEST_SUITE_P(With, RefusedChange, Values(CINE_NO_ROOM, CINE_NO_PATCH, CINE_OTHER_PROGRAM));

TEST_P(RefusedChange, IsAskedForOnceAndTold)
{
    camera.change_is_refused = GetParam();

    camera.switch_on();
    camera.pass(A_MINUTE);

    EXPECT_EQ(camera.changes_in, 1);
    EXPECT_THAT(camera.texts, ElementsAre(named(GetParam())));
}

TEST_P(RefusedChange, IsAskedForAgainWithTheNextOn)
{
    camera.change_is_refused = GetParam();
    camera.switch_on();
    camera.pass(TO_COME);
    camera.change_is_refused = CINE_FINE;

    camera.in_the_menu([this] { camera.on = false; });
    camera.switch_on();
    camera.pass(TO_COME);

    EXPECT_TRUE(camera.shown());
}

// ---- it gives up after three tries, until the row is switched on again ----

// The other core that does not come in time is asked again in the same menu.
TEST_F(CheckedCamera, ChangeThatIsNotPossibleNowIsTriedThreeTimes)
{
    camera.change_is_refused = CINE_NEXT_LIVE_VIEW;

    camera.switch_on(A_MINUTE);

    EXPECT_EQ(camera.changes_in, 3);
    EXPECT_EQ(cine_waveform_status(1), uint32_t{CINE_NOT_STOPPED});
}

TEST_F(CheckedCamera, LiveViewThatDoesNotStopIsAskedThreeTimes)
{
    camera.live_view_stops = false;

    camera.on = true;
    camera.pass(2 * A_MINUTE);

    EXPECT_EQ(camera.stops, 3);
    EXPECT_EQ(camera.changes_in, 0);
    EXPECT_THAT(camera.texts, ElementsAre(named(CINE_NOT_STOPPED)));
}

TEST_F(CheckedCamera, UnitThatCountsNothingIsOpenedThreeTimes)
{
    camera.unit.counts = false;

    camera.switch_on();
    camera.pass(3 * A_MINUTE);

    EXPECT_EQ(camera.stops, 2);  // the first opening came with the menu
    EXPECT_EQ(cine_waveform_status(1), uint32_t{CINE_NO_MAP});
}

TEST_F(CheckedCamera, ChangesGoOutInTheNextMenuAfterItHasGivenUp)
{
    camera.unit.counts = false;
    camera.switch_on();
    camera.pass(3 * A_MINUTE);

    camera.in_the_menu([] {});

    EXPECT_FALSE(camera.changed);
}

// ---- a unit that stays open though the live view is closed: its memory must not go back ----

TEST_F(Shown, ChangesStayInAsLongAsTheUnitDoesNotClose)
{
    camera.unit_closes = false;

    camera.in_the_menu([this] { camera.on = false; }, 10000);

    EXPECT_EQ(camera.changes_out, 0);
    EXPECT_TRUE(camera.changed);
}

TEST_F(Shown, MenuSaysThatTheUnitDidNotClose)
{
    camera.unit_closes = false;

    camera.in_the_menu([] {});

    EXPECT_EQ(cine_waveform_status(1), uint32_t{CINE_NOT_CLOSED});
}

// ---- the log ----

TEST_F(CheckedCamera, LogHasTheChangesAndTheOpening)
{
    camera.switch_on();
    camera.pass(TO_COME);

    EXPECT_THAT(camera.log, Contains("3 patches in: done"));
    EXPECT_THAT(camera.log, Contains(HasSubstr("live view 1: the unit opens")));
    EXPECT_THAT(camera.log, Contains("the waveform is on the rear screen"));
}

TEST_F(Shown, LogGetsAtMostTwentyLinesInAMinute)
{
    camera.pass(A_MINUTE - magic_lantern.now % A_MINUTE);
    camera.log.clear();

    for (int i = 0; i < 100; i++) {
        words[CINE_HEAT] = i % 2;
        camera.pass(500);
    }

    EXPECT_THAT(camera.log, SizeIs(testing::AllOf(testing::Ge(10u), testing::Le(20u))));
}
