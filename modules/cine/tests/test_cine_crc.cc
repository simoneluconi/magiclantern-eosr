// The sum over a part of Canon's program, of the memory or of names. It has to notice each change.
// How to run it: README.md
// FROM: cine_crc.c
#include <gtest/gtest.h>
#include <array>
#include <numeric>
#include <string>
#include <tuple>

extern "C" {
#include "cine_waveform.h"
}

using testing::Combine;
using testing::Range;
using testing::TestParamInfo;
using testing::Values;

TEST(Crc, SumOfTheDigitsOneToEightIsTheUsualCrc32)
{
    const uint32_t first = cine_crc32_word_add(0xFFFFFFFFu, 0x34333231u);  // "1234"

    const uint32_t crc = ~cine_crc32_word_add(first, 0x38373635u);         // "5678"

    EXPECT_EQ(crc, 0x9AE0DAAFu);
}

// A simple sum stays the same when two words close together change in the same way.
struct SecondWord {
    const char *name;
    uint32_t distance;
    uint32_t bits;
};

using WordPair = std::tuple<uint32_t, SecondWord>;
class NearbyChanges : public testing::TestWithParam<WordPair> {
protected:
    std::array<uint32_t, 2048> block{};

    NearbyChanges() { std::iota(block.begin(), block.end(), 0u); }

    uint32_t crc() const
    {
        return std::accumulate(block.begin(), block.end(), 0xFFFFFFFFu, cine_crc32_word_add);
    }

    void flip_pair()
    {
        const auto &[first, second] = GetParam();
        block[first] ^= 0x80000000u;
        block[first + second.distance] ^= second.bits;
    }
};

static std::string word_pair(const TestParamInfo<WordPair> &info)
{
    const auto &[first, second] = info.param;
    return "Word" + std::to_string(first) + second.name;
}

INSTANTIATE_TEST_SUITE_P(WithinOneBlock, NearbyChanges,
    Combine(Range(100u, 2000u, 100u),
            Values(SecondWord{"NextTopBit", 1, 0x80000000u}, SecondWord{"NextTwoBits", 1, 0x80010000u},
                   SecondWord{"TwoAwayTopBit", 2, 0x80000000u}, SecondWord{"TwoAwayTwoBits", 2, 0x80010000u})),
    word_pair);

TEST_P(NearbyChanges, SumFindsTwoChangesCloseTogether)
{
    const uint32_t before = crc();

    flip_pair();

    EXPECT_NE(crc(), before);
}