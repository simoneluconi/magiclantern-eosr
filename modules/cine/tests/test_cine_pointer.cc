// The one check of a pointer of Canon's, before anything is read there. Canon sees the same memory twice: from 0 on through the cache,
// and from 0x40000000 on without it. The first 4 KB of both belong to nobody.
// How to run it: README.md
#include "case_name.h"

extern "C" {
#include "cine_pointer.h"
}

struct Pointer {
    const char *name;
    uint32_t address;
    uint32_t bytes;
};

class ValidPointer : public testing::TestWithParam<Pointer> {};

INSTANTIATE_TEST_SUITE_P(To, ValidPointer, testing::Values(
    Pointer{"TheFirstWord", 0x00001000, 4},
    Pointer{"TheLastBytesOfTheFirstView", 0x3FFFFFF8, 8},
    Pointer{"TheFirstWordOfTheSecondView", 0x40001000, 4},
    Pointer{"ALongTable", 0x41698820, 0x2000},
    Pointer{"TheLastBytes", 0x7FFFFFF8, 8}), CaseName{});

TEST_P(ValidPointer, IsFollowed) { EXPECT_TRUE(cine_pointer_is_valid(GetParam().address, GetParam().bytes)); }

class WrongPointer : public testing::TestWithParam<Pointer> {};

INSTANTIATE_TEST_SUITE_P(To, WrongPointer, testing::Values(
    Pointer{"Nothing", 0, 4},
    Pointer{"TheFirst4Kilobytes", 0x00000FFC, 4},
    Pointer{"TheMiddleOfAWord", 0x45193339, 4},
    Pointer{"TheEndOfTheFirstView", 0x3FFFFFFC, 8},
    Pointer{"ATableAcrossBothViews", 0x3FFFF000, 0x2000},
    Pointer{"TheStartOfTheSecondView", 0x40000000, 4},
    Pointer{"TheFirst4KilobytesOfTheSecondView", 0x40000FFC, 4},
    Pointer{"TheEndOfTheMemory", 0x7FFFFFFC, 8},
    Pointer{"BehindTheMemory", 0x80000000, 4},
    Pointer{"ARegister", 0xC0001000, 4}), CaseName{});

TEST_P(WrongPointer, IsNotFollowed) { EXPECT_FALSE(cine_pointer_is_valid(GetParam().address, GetParam().bytes)); }