// The layer of the display on which the diagram stands: its colors, a new map, and off. Canon can refuse the first two. Then the diagram
// must not count as shown.
// How to run it: README.md
// FROM: cine_waveform_layer_driver.c cine_waveform_plan.c cine_waveform_open_driver.c cine_waveform_program.c cine_waveform.c cine_crc.c
#include "mock_waveform_unit.h"

extern "C" {
const struct cine_canon cine_canon = canon_with_the_unit();
struct cine_waveform_state cine_waveform_state;
}

using testing::_;
using testing::InSequence;
using testing::Return;
using testing::StrictMock;

constexpr uint32_t REAR = 0, FINDER = 1;
constexpr uint32_t LAYER = 0x20;
constexpr uint32_t US = 0x3E6;  // our number among those who hide a layer

class Layer : public testing::Test {
protected:
    StrictMock<WaveformUnit> unit;
    struct cine_plan plan = {};

    void SetUp() override { ASSERT_EQ(cine_plan_make(CINE_CHOICE_MAKE(0, 0, 0, CINE_TRACE_GREEN) | CINE_OPACITY(CINE_OPACITY_40), WIDTH, HEIGHT, FINDER, &plan), 1u); }
};

TEST_F(Layer, IsPreparedWithTheColorsAndTheOpacityOfThePlan)
{
    EXPECT_CALL(unit, color(plan.color)).WillOnce(Return(0));
    EXPECT_CALL(unit, opacity(FINDER, 102)).WillOnce(Return(0));

    EXPECT_EQ(cine_layer_prepare(FINDER, &plan), 0u);
}

TEST_F(Layer, RefusedColorsAreSaid)
{
    EXPECT_CALL(unit, color(_)).WillOnce(Return(1));

    EXPECT_NE(cine_layer_prepare(FINDER, &plan), 0u);
}

TEST_F(Layer, RefusedOpacityIsSaid)
{
    EXPECT_CALL(unit, color(_)).WillOnce(Return(0));
    EXPECT_CALL(unit, opacity(_, _)).WillOnce(Return(1));

    EXPECT_NE(cine_layer_prepare(FINDER, &plan), 0u);
}

TEST_F(Layer, GetsTheAddressOfTheMap)
{
    EXPECT_CALL(unit, show(plan.layer)).WillOnce(Return(0));

    EXPECT_EQ(cine_layer_show(&plan, 2), 0u);

    EXPECT_EQ(plan.layer[CINE_LAYER_LOW], CINE_MAPS + 2u * 0x1E000);
    EXPECT_EQ(plan.layer[CINE_LAYER_HIGH], 2u);
    EXPECT_EQ(cine_waveform_state.last[FINDER], 2u);
}

// The other way round the old map is seen for a moment.
TEST_F(Layer, IsSeenAgainOnlyAfterItsNewMap)
{
    cine_waveform_state.hidden[FINDER] = 1;
    InSequence order;
    EXPECT_CALL(unit, show(_)).WillOnce(Return(0));
    EXPECT_CALL(unit, unhide(FINDER, US, LAYER));

    cine_layer_show(&plan, 1);

    EXPECT_EQ(cine_waveform_state.hidden[FINDER], 0u);
}

TEST_F(Layer, StaysHiddenWhenCanonRefusesTheMap)
{
    cine_waveform_state.hidden[FINDER] = 1;
    cine_waveform_state.last[FINDER] = 3;
    EXPECT_CALL(unit, show(_)).WillOnce(Return(1));

    EXPECT_EQ(cine_layer_show(&plan, 1), 1u);

    EXPECT_EQ(cine_waveform_state.hidden[FINDER], 1u);
    EXPECT_EQ(cine_waveform_state.last[FINDER], 3u);
}

TEST_F(Layer, IsHiddenOnItsDisplayOnly)
{
    EXPECT_CALL(unit, hide(REAR, US, LAYER));

    cine_layer_hide(REAR);

    EXPECT_EQ(cine_waveform_state.hidden[REAR], 1u);
    EXPECT_EQ(cine_waveform_state.hidden[FINDER], 0u);
}
