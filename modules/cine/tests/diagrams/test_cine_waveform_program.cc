// Before anything is changed in Canon's program: is it the known one, and our copy of its lists of memory users, in which the writer of the
// waveform unit gets its place. The program and the lists are made up here.
// How to run it: README.md
// FROM: door_cine_waveform_program.c cine_crc.c
#include <array>

#include "case_name.h"
#include "fake_camera_words.h"

extern "C" {
uint32_t test_lists_crc;
const struct cine_canon cine_canon = canon_that_reads();
}

constexpr uint32_t FIRST_PART = 0xE0400002;  // ten bytes each
constexpr uint32_t SECOND_PART = 0xE0500000;

TEST(Program, IsKnownWhenAllItsBytesAreTheSame)
{
    EXPECT_TRUE(cine_program_is_known());
    EXPECT_EQ(cine_program_difference(), 0u);
}

class PartOfTheProgram : public testing::TestWithParam<uint32_t> {};

INSTANTIATE_TEST_SUITE_P(At, PartOfTheProgram, testing::Values(FIRST_PART, SECOND_PART));

TEST_P(PartOfTheProgram, OneOtherByteMakesItAnotherProgram)
{
    set_byte(GetParam() + 9, 1);

    EXPECT_FALSE(cine_program_is_known());
    EXPECT_EQ(cine_program_difference(), GetParam());
}

TEST(Program, BytesBesideItsPartsDoNotCount)
{
    set_byte(SECOND_PART - 1, 1);
    set_byte(SECOND_PART + 10, 1);

    EXPECT_TRUE(cine_program_is_known());
}

// ---- the lists ----

constexpr uint32_t LISTS = 0xE0600000;  // where Canon has them
constexpr uint16_t BEFORE = 0x8D;       // the two numbers between which the writer belongs
constexpr uint16_t WRITER = 0x46;
constexpr uint16_t AFTER = 0x48;
constexpr uint16_t FREE = 0x17F;

using Entries = std::array<uint16_t, 2 * CINE_LISTS_WORDS>;  // window 2 has the places 100 to 199

class Lists : public testing::Test {
protected:
    Entries canons;

    // Twenty users, two of them the neighbours.
    Lists()
    {
        canons.fill(FREE);
        for (uint16_t i = 0; i < 20; i++)
            canons[100 + i] = 0x200 + i;
        canons[107] = BEFORE;
        canons[108] = AFTER;
        words[CINE_LIST_WORD] = LISTS;
    }

    uint32_t make()
    {
        uint32_t crc = 0xFFFFFFFF;
        for (uint32_t i = 0; i < CINE_LISTS_WORDS; i++) {
            const uint32_t two = canons[2 * i] | uint32_t{canons[2 * i + 1]} << 16;
            words[LISTS + 4 * i] = two;
            crc = cine_crc32_word_add(crc, two);
        }
        test_lists_crc = ~crc ^ other_sum;
        return cine_lists_make();
    }

    static Entries ours()
    {
        Entries entries;
        for (uint32_t i = 0; i < entries.size(); i++)
            entries[i] = cine_lists[i / 2] >> 16 * (i % 2);
        return entries;
    }

    uint32_t other_sum = 0;
};

TEST_F(Lists, WriterStandsBetweenItsNeighbours)
{
    ASSERT_TRUE(make());

    EXPECT_EQ(ours()[107], BEFORE);
    EXPECT_EQ(ours()[108], WRITER);
    EXPECT_EQ(ours()[109], AFTER);
}

TEST_F(Lists, AllOthersStayInTheirOrder)
{
    ASSERT_TRUE(make());

    Entries expected = canons;
    expected[108] = WRITER;
    expected[109] = AFTER;
    for (uint32_t i = 110; i <= 120; i++)
        expected[i] = 0x200 + i - 101;
    EXPECT_EQ(ours(), expected);
}

TEST_F(Lists, FreePlaceBeforeTheWriterStaysFree)
{
    canons[105] = FREE;

    ASSERT_TRUE(make());

    EXPECT_EQ(ours()[105], FREE);
    EXPECT_EQ(ours()[120], 0x213);
}

struct Difference {
    const char *name;
    void (*happens)(Entries &canons);
};

class OtherLists : public Lists, public testing::WithParamInterface<Difference> {};

INSTANTIATE_TEST_SUITE_P(With, OtherLists, testing::Values(
    Difference{"TheWriterInThem", [](Entries &canons) { canons[115] = WRITER; }},
    Difference{"TheNextNeighbourTwice", [](Entries &canons) { canons[115] = AFTER; }},
    Difference{"NoNextNeighbour", [](Entries &canons) { canons[108] = 0x208; }},
    Difference{"AnotherOneBefore", [](Entries &canons) { canons[107] = 0x207; }},
    Difference{"NothingBefore", [](Entries &canons) { canons[108] = 0x208; canons[100] = AFTER; }},
    Difference{"NoFreePlace", [](Entries &canons) { std::fill(&canons[120], &canons[200], 0x100); }}), CaseName{});

TEST_P(OtherLists, GetNoCopy)
{
    GetParam().happens(canons);

    EXPECT_FALSE(make());
}

TEST_F(Lists, OtherSumGetsNoCopy)
{
    other_sum = 1;

    EXPECT_FALSE(make());
}

class ListsElsewhere : public Lists, public testing::WithParamInterface<uint32_t> {};

INSTANTIATE_TEST_SUITE_P(At, ListsElsewhere, testing::Values(0x00001000u, 0xF0000004u, LISTS + 2));

// Only an address in Canon's program is one of its lists.
TEST_P(ListsElsewhere, AreNotRead)
{
    make();
    words[CINE_LIST_WORD] = GetParam();
    after_read = [](uint32_t address) { EXPECT_EQ(address, uint32_t{CINE_LIST_WORD}); };

    EXPECT_FALSE(cine_lists_make());
}