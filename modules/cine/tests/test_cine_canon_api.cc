// The table cine_canon, through which the module reaches Canon's functions: each entry has to lead to the function of its name, with the values as they
// are. And the few entries that are our own functions.
// How to run it: README.md
// FROM: door_cine_canon_api.c
#include "case_name.h"
#include "fake_patches.h"
#include "mock_canon_program.h"

using testing::Return;
using testing::StrictMock;
using testing::Values;
using testing::WithParamInterface;

class CanonsTable : public CanonsProgramTest {
protected:
    StrictMock<CanonProgram> canon;

    void SetUp() override
    {
        CanonsProgramTest::SetUp();
        canon_program_stands();
    }
};

static const uint32_t WORDS[4] = {};
static void done(uint32_t) {}

// ---- entries that only tell Canon something ----

struct Order {
    const char *name;
    void (*expect)(CanonProgram &canon);
    void (*use)();
};
class CanonsOrder : public CanonsTable, public WithParamInterface<Order> {};

INSTANTIATE_TEST_SUITE_P(Of, CanonsOrder, Values(
    Order{"ToCore", [](CanonProgram &canon) { EXPECT_CALL(canon, to_core(1)); }, [] { cine_canon.to_core(1); }},
    Order{"OnDone", [](CanonProgram &canon) { EXPECT_CALL(canon, on_done(done, 5)); }, [] { cine_canon.on_done(done, 5); }},
    Order{"Area", [](CanonProgram &canon) { EXPECT_CALL(canon, area(WORDS)); }, [] { cine_canon.area(WORDS); }},
    Order{"Levels", [](CanonProgram &canon) { EXPECT_CALL(canon, levels(WORDS)); }, [] { cine_canon.levels(WORDS); }},
    Order{"Matrix", [](CanonProgram &canon) { EXPECT_CALL(canon, matrix(2, WORDS)); }, [] { cine_canon.matrix(2, WORDS); }},
    Order{"Spot", [](CanonProgram &canon) { EXPECT_CALL(canon, spot(0x100, WORDS)); }, [] { cine_canon.spot(0x100, WORDS); }},
    Order{"Line", [](CanonProgram &canon) { EXPECT_CALL(canon, line(540)); }, [] { cine_canon.line(540); }},
    Order{"Start", [](CanonProgram &canon) { EXPECT_CALL(canon, start(WORDS)); }, [] { cine_canon.start(WORDS); }}), CaseName{});

TEST_P(CanonsOrder, ReachesItsFunction)
{
    GetParam().expect(canon);

    GetParam().use();
}

// ---- entries that give back what Canon answers ----

constexpr int ANSWER = 7;

struct Question {
    const char *name;
    void (*expect)(CanonProgram &canon);
    uint32_t (*use)();
};
class CanonsAnswer : public CanonsTable, public WithParamInterface<Question> {};

INSTANTIATE_TEST_SUITE_P(Of, CanonsAnswer, Values(
    Question{"OthersWait", [](CanonProgram &canon) { EXPECT_CALL(canon, others_wait).WillOnce(Return(ANSWER)); },
        [] { return uint32_t(cine_canon.others_wait()); }},
    Question{"OthersGo", [](CanonProgram &canon) { EXPECT_CALL(canon, others_go).WillOnce(Return(ANSWER)); },
        [] { return uint32_t(cine_canon.others_go()); }},
    Question{"Color", [](CanonProgram &canon) { EXPECT_CALL(canon, color(WORDS)).WillOnce(Return(ANSWER)); },
        [] { return uint32_t(cine_canon.color(WORDS)); }},
    Question{"Opacity", [](CanonProgram &canon) { EXPECT_CALL(canon, opacity(1, 200)).WillOnce(Return(ANSWER)); },
        [] { return uint32_t(cine_canon.opacity(1, 200)); }},
    Question{"Show", [](CanonProgram &canon) { EXPECT_CALL(canon, show(WORDS)).WillOnce(Return(ANSWER)); },
        [] { return uint32_t(cine_canon.show(WORDS)); }},
    Question{"HideOnRear", [](CanonProgram &canon) { EXPECT_CALL(canon, rear_off(1, 2, 0, 0)).WillOnce(Return(ANSWER)); },
        [] { return cine_canon.hide[0](1, 2, 0, 0); }},
    Question{"HideOnFinder", [](CanonProgram &canon) { EXPECT_CALL(canon, finder_off(1, 2, 0, 0)).WillOnce(Return(ANSWER)); },
        [] { return cine_canon.hide[1](1, 2, 0, 0); }},
    Question{"UnhideOnRear", [](CanonProgram &canon) { EXPECT_CALL(canon, rear_on(1, 2, 0, 0)).WillOnce(Return(ANSWER)); },
        [] { return cine_canon.unhide[0](1, 2, 0, 0); }},
    Question{"UnhideOnFinder", [](CanonProgram &canon) { EXPECT_CALL(canon, finder_on(1, 2, 0, 0)).WillOnce(Return(ANSWER)); },
        [] { return cine_canon.unhide[1](1, 2, 0, 0); }}), CaseName{});

TEST_P(CanonsAnswer, ComesBack)
{
    GetParam().expect(canon);

    EXPECT_EQ(GetParam().use(), uint32_t{ANSWER});
}

// ---- our own entries ----

class OwnEntry : public CanonsProgramTest {};

TEST_F(OwnEntry, WriteAndReadReachTheSameWord)
{
    cine_canon.write(PROGRAM, 6);

    EXPECT_EQ(word_at(PROGRAM), 6u);
    EXPECT_EQ(cine_canon.read(PROGRAM), 6u);
}

TEST_F(OwnEntry, CoreIsThatOfTheTask)
{
    patches.core = 1;

    EXPECT_EQ(cine_canon.core(), 1u);
}

// ---- is it the known program? ----

// Later our own changes are in it.
TEST_F(OwnEntry, KnownProgramIsAskedForOnlyOnce)
{
    cine_canon_is_known();
    patches.program_known = false;

    EXPECT_EQ(cine_canon_is_known(), 1u);
}

TEST_F(OwnEntry, AnotherProgramStaysUnknown)
{
    patches.program_known = false;
    EXPECT_EQ(cine_canon_is_known(), 0u);
    patches.program_known = true;

    EXPECT_EQ(cine_canon_is_known(), 0u);
}
