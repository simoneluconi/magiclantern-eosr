// A line for Magic Lantern's own log.
// How to run it: README.md
// FROM: cine_log.c
#include <gmock/gmock.h>
#include <string>
#include <vector>

extern "C" {
#include "cine_log.h"
}

using testing::ElementsAre;
using testing::IsEmpty;

static int is_enabled = 1;
static std::vector<std::string> lines;

extern "C" {
int debug_log_enabled(void) { return is_enabled; }
int debug_log_line(const char *who, const char *text)
{
    lines.push_back(std::string(who) + ": " + text);
    return 1;
}
}

TEST(Log, LineHasTheNameOfTheModuleAndItsNumbers)
{
    cine_log_write("live view %d: value %x", 3, 0xAB);

    EXPECT_THAT(lines, ElementsAre("cine: live view 3: value ab"));
}

TEST(Log, NothingIsWrittenWhileItIsOff)
{
    is_enabled = 0;

    cine_log_write("a line");

    EXPECT_THAT(lines, IsEmpty());
}

// Canon's vsnprintf() writes one byte more than it is told.
TEST(Log, LongLineIsCutWithOneByteToSpare)
{
    cine_log_write("%s", std::string(1000, 'x').c_str());

    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].size(), std::string("cine: ").size() + 238);
}
