// Around the waveform of the camera: may the diagram be over the picture now, the sentence that says why not, and Canon's words about the picture.
// How to run it: README.md
// FROM: cine_waveform.c cine_waveform_open_driver.c
#include <cstring>

#include "case_name.h"
#include "fake_camera_words.h"

extern "C" {
struct cine_waveform_state cine_waveform_state;
const struct cine_canon cine_canon = canon_that_reads();
}

using testing::Range;
using testing::Values;
using testing::WithParamInterface;

constexpr uint32_t RECORDER = 0x00700000, CLIP = 0x00710000, USED = CLIP + CINE_CLIP_BUFFER;
constexpr uint32_t DISPLAYS = 0x00720000;

// ---- the sentence for the user ----

class Reason : public testing::TestWithParam<uint32_t> {};

INSTANTIATE_TEST_SUITE_P(Number, Reason, Range(uint32_t{CINE_FINE} + 1, uint32_t{CINE_WHYS}));

TEST_P(Reason, HasASentenceThatFitsIntoALineOfTheMenu)
{
    const size_t letters = std::strlen(cine_reason_text(GetParam()));

    EXPECT_GT(letters, 0u);
    EXPECT_LT(letters, 62u);
}

TEST(ReasonText, IsEmptyWhenNothingIsInTheWay) { EXPECT_STREQ(cine_reason_text(CINE_FINE), ""); }

TEST(ReasonText, IsEmptyForAnUnknownNumber) { EXPECT_STREQ(cine_reason_text(CINE_WHYS), ""); }

// ---- may the diagram be over the live picture? ----

class View : public testing::Test {
protected:
    struct cine_camera camera = {1, 1, 1};

    void SetUp() override { words[CINE_MAGNIFY] = 1; }

    uint32_t check() const { return cine_view_check(&camera); }
};

TEST_F(View, IsFreeInAMovie) { EXPECT_EQ(check(), uint32_t{CINE_FINE}); }

TEST_F(View, IsFreeInAClip)
{
    words[CINE_CLIP] = 3;

    EXPECT_EQ(check(), uint32_t{CINE_FINE});
}

TEST_F(View, PhotosHaveNoDiagram)
{
    camera.movie = 0;

    EXPECT_EQ(check(), uint32_t{CINE_PHOTO});
}

TEST_F(View, ClosedLiveViewHasNoDiagram)
{
    camera.live = 0;

    EXPECT_EQ(check(), uint32_t{CINE_COVERED});
}

TEST_F(View, MenuIsInTheWay)
{
    camera.idle = 0;

    EXPECT_EQ(check(), uint32_t{CINE_COVERED});
}

struct Obstacle {
    const char *name;
    uint32_t address;
    uint32_t value;
    uint32_t good;
    uint32_t why;
};

class InTheWay : public View, public WithParamInterface<Obstacle> {};

INSTANTIATE_TEST_SUITE_P(Is, InTheWay, Values(
    Obstacle{"ACable", CINE_OUTPUT, 2, 0, CINE_CABLE}, Obstacle{"ACableIn4K", CINE_OUTPUT_4K, 4, 0, CINE_CABLE}, Obstacle{"Heat", CINE_HEAT, 1, 0, CINE_HOT},
    Obstacle{"AnError", CINE_ERROR, 70, 0, CINE_CANON_ERROR}, Obstacle{"NoWordAboutMagnify", CINE_MAGNIFY, 0, 1, CINE_MAGNIFIED},
    Obstacle{"MagnifiedPicture", CINE_MAGNIFY, 5, 1, CINE_MAGNIFIED}, Obstacle{"TheQuickControl", CINE_OVER, 3, 0, CINE_COVERED},
    Obstacle{"AMessage", CINE_OVER, 61, 0, CINE_COVERED}), CaseName{});

TEST_P(InTheWay, SaysWhatItIs)
{
    words[GetParam().address] = GetParam().value;

    EXPECT_EQ(check(), GetParam().why);
}

TEST_P(InTheWay, EndsByItself)
{
    words[GetParam().address] = GetParam().value;
    check();
    words[GetParam().address] = GetParam().good;

    EXPECT_EQ(check(), uint32_t{CINE_FINE});
}

// ---- the memory of the clip ----

class MemoryOfTheClip : public View {
protected:
    void SetUp() override
    {
        View::SetUp();
        words[CINE_RECORDER] = RECORDER;
        words[RECORDER + CINE_RECORDER_CLIP] = CLIP;
        words[CINE_CLIP] = 3;
    }
    // A look when so many percent are in use.
    uint32_t check_with(uint32_t percent) const
    {
        words[USED] = percent;
        return check();
    }
};

TEST_F(MemoryOfTheClip, DiagramStaysUpTo75Percent) { EXPECT_EQ(check_with(75), uint32_t{CINE_FINE}); }

TEST_F(MemoryOfTheClip, ClipGoesFirstAbove75Percent) { EXPECT_EQ(check_with(76), uint32_t{CINE_CLIP_FIRST}); }

TEST_F(MemoryOfTheClip, DiagramStaysAwayUntilTheClipIsOver)
{
    check_with(76);

    EXPECT_EQ(check_with(0), uint32_t{CINE_CLIP_FIRST});
}

TEST_F(MemoryOfTheClip, DiagramComesBackAfterTheClip)
{
    check_with(76);
    words[CINE_CLIP] = 0;

    EXPECT_EQ(check(), uint32_t{CINE_FINE});
}

TEST_F(MemoryOfTheClip, NextClipBeginsAnew)
{
    check_with(76);
    words[CINE_CLIP] = 0;
    check();
    words[CINE_CLIP] = 3;

    EXPECT_EQ(check_with(10), uint32_t{CINE_FINE});
}

TEST_F(MemoryOfTheClip, WhatTheLastClipHasLeftDoesNotCount)
{
    words[CINE_CLIP] = 0;

    EXPECT_EQ(check_with(100), uint32_t{CINE_FINE});
}

class WrongPointer : public MemoryOfTheClip, public WithParamInterface<Obstacle> {};

INSTANTIATE_TEST_SUITE_P(Of, WrongPointer, Values(
    Obstacle{"TheRecorder", CINE_RECORDER, 0xFFFFFFFC, RECORDER, CINE_FINE}, Obstacle{"NoClip", RECORDER + CINE_RECORDER_CLIP, 0, CLIP, CINE_FINE},
    Obstacle{"AClipBetweenWords", RECORDER + CINE_RECORDER_CLIP, CLIP + 2, CLIP, CINE_FINE}), CaseName{});

TEST_P(WrongPointer, IsNotFollowed)
{
    words[GetParam().address] = GetParam().value;

    EXPECT_EQ(check_with(100), GetParam().why);
}

TEST_P(WrongPointer, CountsAgainWhenItIsRight)
{
    words[GetParam().address] = GetParam().value;
    check_with(100);
    words[GetParam().address] = GetParam().good;

    EXPECT_EQ(check_with(100), uint32_t{CINE_CLIP_FIRST});
}

// ---- is the camera at work? ----

TEST(Camera, IsNotBusyWithoutAJob) { EXPECT_EQ(cine_camera_is_busy(), 0u); }

class Job : public testing::TestWithParam<uint32_t> {};

INSTANTIATE_TEST_SUITE_P(Word, Job, Values(CINE_CLIP, CINE_PHOTO_JOB, CINE_PHOTO_JOB + 4));

TEST_P(Job, KeepsTheCameraBusy)
{
    words[GetParam()] = 1;

    EXPECT_NE(cine_camera_is_busy(), 0u);
}

// ---- the curve of the picture, for the scale ----

class Curve : public testing::Test {
protected:
    void SetUp() override
    {
        words[CINE_DISPLAY_RECORD] = DISPLAYS;
        words[DISPLAYS + CINE_RECORD_LIVE + 12] = 6;
        words[DISPLAYS + CINE_RECORD_LIVE + CINE_RECORD_BYTES + 12] = CINE_CURVE_LOG_3;
    }
};

TEST_F(Curve, OfTheRearScreenIsRead) { EXPECT_EQ(cine_picture_curve(0), 6u); }

TEST_F(Curve, OfTheViewfinderStandsBehindIt) { EXPECT_EQ(cine_picture_curve(1), uint32_t{CINE_CURVE_LOG_3}); }

TEST_F(Curve, IsNotKnownWithAWrongPointer)
{
    words[CINE_DISPLAY_RECORD] = 0xE0000000;
    after_read = [](uint32_t address) { EXPECT_EQ(address, uint32_t{CINE_DISPLAY_RECORD}); };

    EXPECT_EQ(cine_picture_curve(0), 0u);
}
