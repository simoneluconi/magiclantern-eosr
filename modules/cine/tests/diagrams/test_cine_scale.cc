// The lines and numbers over the waveform, in Magic Lantern's own layer: where they stand, when they are drawn and erased, and that they leave alone what others
// draw there.
// How to run it: README.md
// FROM: cine_scale.c cine_waveform_plan.c fake_ml_screen.c
#include <gmock/gmock.h>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "case_name.h"

extern "C" {
#include "cine_waveform.h"
#include "fake_ml_screen.h"
static int menu;
int gui_menu_shown(void) { return menu; }
uint32_t cine_picture_counted_width(uint32_t width, uint32_t) { return width; }
}

using testing::ElementsAre;
using testing::SizeIs;

constexpr uint8_t EMPTY = 0, WHITE = 1, BLACK = 2, RED = 8;  // COLOR_... in src/bmp.h
constexpr uint32_t REAR = 0, FINDER = 1;
constexpr uint32_t RIGHT = 0, LEFT = 1;
constexpr uint32_t NO_CURVE = 0;  // a movie without Canon Log
constexpr int A_SECOND = 50;      // ticks
constexpr int SOON = 10;

static uint8_t &at(int x, int y) { return ml_screen.points[y - ML_FIRST_ROW][x - ML_FIRST_COLUMN]; }

static int points_with(uint8_t color)
{
    int many = 0;
    for (const auto &row : ml_screen.points)
        many += std::count(std::begin(row), std::end(row), color);
    return many;
}
static bool is_empty() { return points_with(EMPTY) == ML_ROWS * ML_COLUMNS; }

// A diagram on a display, in points of that display: the plan says where it stands.
struct Diagram {
    uint32_t display, size, left, curve;
    struct cine_plan plan = {};

    Diagram(uint32_t display = REAR, uint32_t size = CINE_SIZE_TWICE, uint32_t left = RIGHT, uint32_t curve = NO_CURVE)
        : display(display), size(size), left(left), curve(curve)
    {
        EXPECT_EQ(cine_plan_make(CINE_CHOICE_MAKE(size, left, 1, CINE_TRACE_GREEN), 1920, 1080, display, &plan), 1u);
    }
    const uint32_t *layer() const { return plan.layer; }
    bool is(uint32_t larger) const { return plan.layer[CINE_LAYER_LARGER] & larger; }
    int high() const { return is(CINE_FOUR_HIGH) ? 4 : is(CINE_TWICE_HIGH) ? 2 : 1; }  // of a line of the map
    int wide() const { return is(CINE_HALF_AS_WIDE) ? 256 : is(CINE_TWICE_WIDE) ? 1024 : 512; }

    // Magic Lantern has 720 x 480 points on the rear screen and 720 x 540 in the viewfinder, there from row -30 on.
    double column(double x) const { return x * 720 / (display ? CINE_FINDER_WIDTH : CINE_REAR_WIDTH); }
    double row(double y) const { return display ? y * 540 / CINE_FINDER_HEIGHT - 30 : y * 480 / CINE_REAR_HEIGHT; }

    // The middle of the line of the map in which the unit counts this brightness: 8 codes of 1024 are a line, the lowest is line 127.
    double row_of_percent(int percent) const
    {
        const bool log = curve == CINE_CURVE_LOG || curve == CINE_CURVE_LOG_3;
        const int code = log ? (6400 + 876 * percent) / 100 : 1023 * percent / 100;
        return row(plan.layer[CINE_LAYER_Y] + (127 - code / 8 + .5) * high());
    }
    bool is_log() const { return curve != NO_CURVE; }

    // The points of Magic Lantern right outside the trace: a point that is partly over it is not outside.
    static int down(double x) { return int(std::floor(x + 1e-6)); }
    static int up(double x) { return int(std::ceil(x - 1e-6)); }
    int top_edge() const { return down(row(plan.layer[CINE_LAYER_Y])) - 1; }
    int bottom_edge() const { return up(row(plan.layer[CINE_LAYER_Y] + 128 * high())); }
    int left_edge() const { return down(column(plan.layer[CINE_LAYER_X])) - 1; }
    int right_edge() const { return up(column(plan.layer[CINE_LAYER_X] + wide())); }
    bool has_sides() const { return left_edge() >= 0 && right_edge() < 720; }

    int first_column() const { return int(column(plan.layer[CINE_LAYER_X])); }
    int end_column() const { return int(column(plan.layer[CINE_LAYER_X] + wide())); }
};

static void ticks(int many, const Diagram &diagram)
{
    while (many--)
        cine_scale_step(diagram.layer(), diagram.curve);
}
static void ticks_without_lines(int many)
{
    while (many--)
        cine_scale_step(nullptr, 0);
}

// ---- where they stand ----

struct Place {
    std::string name;
    uint32_t display, size, left, curve;
};
static std::vector<Place> all_places()
{
    std::vector<Place> all;
    const char *displays[] = {"Rear", "Finder"}, *sizes[] = {"Normal", "Twice", "Full"}, *sides[] = {"Right", "Left"};
    const std::map<uint32_t, const char *> curves = {{NO_CURVE, ""}, {CINE_CURVE_LOG, "CanonLog"}, {CINE_CURVE_LOG_3, "CanonLog3"}};
    for (uint32_t display : {REAR, FINDER})
        for (uint32_t size = 0; size < CINE_SIZES_MANY; size++)
            for (uint32_t left : {RIGHT, LEFT})
                for (const auto &[curve, name] : curves)
                    all.push_back({std::string(displays[display]) + sizes[size] + sides[left] + name, display, size, left, curve});
    return all;
}

class Drawn : public testing::TestWithParam<Place> {
protected:
    Diagram diagram{GetParam().display, GetParam().size, GetParam().left, GetParam().curve};

    void SetUp() override { ticks(1, diagram); }

    // The rows with this color near the right end of the diagram, where no number is.
    std::vector<int> rows_with(uint8_t color) const
    {
        std::vector<int> rows;
        for (int y = ML_FIRST_ROW; y < ML_FIRST_ROW + ML_ROWS; y++)
            if (at(diagram.end_column() - 3, y) == color)
                rows.push_back(y);
        return rows;
    }
    // No row of Magic Lantern is nearer to the line of the map.
    void expect_rows(const std::vector<int> &rows, const std::vector<int> &percents) const
    {
        ASSERT_THAT(rows, SizeIs(percents.size()));
        for (size_t i = 0; i < rows.size(); i++)
            EXPECT_LE(std::abs(rows[i] + .5 - diagram.row_of_percent(percents[i])), .501) << percents[i] << " percent";
    }

    // Without room beside the diagram the numbers stand in it, and the lines begin behind them.
    bool are_inside() const { return first_of_lines() != diagram.left_edge() + 1; }
    // The first column with a point of the number 100: no other one is as wide.
    int first_of_numbers() const
    {
        const bool above = are_inside() && !diagram.is_log();  // the frame
        const int row = diagram.is_log() ? int(diagram.row_of_percent(100)) : diagram.top_edge();
        for (int x = are_inside() ? diagram.left_edge() + 1 : ML_FIRST_COLUMN;; x++)
            for (int y = above ? ML_FIRST_ROW : row - 3; y < (above ? row : row + 4); y++)
                if (at(x, y))
                    return x;
    }
    // The row in the middle of a number: that of its line. In the diagram the numbers of the frame's edges stand outside, a row of black between.
    int row_of_number(int percent) const
    {
        const int high = 7 * large(), away = are_inside() ? 1 : 0;
        if (!diagram.is_log() && percent == 0)
            return diagram.bottom_edge() + away * (2 + high / 2);
        if (!diagram.is_log() && percent == 100)
            return diagram.top_edge() - away * (1 + high - high / 2);
        return int(std::floor(diagram.row_of_percent(percent)));
    }
    int first_of_lines() const
    {
        const int row = rows_with(BLACK)[0];
        int x = diagram.end_column() - 3;
        while (at(x - 1, row) == BLACK)
            x--;
        return x;
    }
    // A point of a digit is one or two points of the layer wide and high.
    int large() const { return (first_of_lines() - first_of_numbers()) / 16; }
    // Where the first of three digits begins: the 1 of 100 has an empty column at its left, and the black edge lies in it.
    int first_digit() const { return first_of_numbers() + 1 - large(); }
    // A digit of 5 x 7 points. Its middle is in the row.
    std::string digit(int place, int row) const
    {
        const int large = this->large(), x0 = first_digit() + 6 * large * place, y0 = row - 7 * large / 2;
        std::string points;
        for (int y = 0; y < 7; y++) {
            for (int x = 0; x < 5; x++)
                points += at(x0 + x * large, y0 + y * large) == WHITE ? '#' : '.';
            points += '/';
        }
        return points;
    }
    std::string number(int row) const
    {
        static const std::map<std::string, char> known = {
            {".###./#...#/#...#/#...#/#...#/#...#/.###./", '0'}, {"..#../.##../..#../..#../..#../..#../.###./", '1'},
            {".###./#...#/....#/..##./.#.../#..../#####/", '2'}, {"...#./..##./.#.#./#..#./#####/...#./...#./", '4'},
            {"..##./.#.../#..../####./#...#/#...#/.###./", '6'}, {".###./#...#/#...#/.###./#...#/#...#/.###./", '8'},
        };
        std::string read;
        for (int place = 0; place < 3; place++) {
            const auto found = known.find(digit(place, row));
            read += found == known.end() ? ' ' : found->second;
        }
        return read;
    }
};

INSTANTIATE_TEST_SUITE_P(On, Drawn, testing::ValuesIn(all_places()), CaseName{});

TEST_P(Drawn, WhiteLinesStandWhereTheUnitCountsTheirLevel)
{
    std::vector<int> rows = rows_with(WHITE);
    ASSERT_GE(rows.size(), 2u);

    EXPECT_EQ(rows.front(), diagram.top_edge());
    EXPECT_EQ(rows.back(), diagram.bottom_edge());
    rows.erase(rows.begin());
    rows.pop_back();
    if (diagram.is_log())
        expect_rows(rows, {100, 80, 60, 40, 20, 0});
    else
        expect_rows(rows, {80, 60, 40, 20});  // 0 and 100 are the edges of the frame
}

TEST_P(Drawn, FrameGoesAroundTheTraceWhereTheScreenHasRoom)
{
    const int left = diagram.left_edge(), right = diagram.right_edge(), top = diagram.top_edge(), bottom = diagram.bottom_edge();
    for (int x = std::max(left, 0); x <= std::min(right, 719); x++)
        for (int y : {top, bottom})
            ASSERT_EQ(at(x, y), WHITE) << x << ", " << y;
    for (int y = top; diagram.has_sides() && y <= bottom; y++)
        for (int x : {left, right})
            ASSERT_EQ(at(x, y), WHITE) << x << ", " << y;
    EXPECT_EQ(at(right + 1, top), EMPTY);
    EXPECT_EQ(at(right + 1, bottom), EMPTY);
}

// Crushed blacks and clipped whites are counted in the lowest and the highest step. In Canon Log its numbers can reach there, but not its lines.
TEST_P(Drawn, DarkestAndBrightestStepsAreNotCovered)
{
    const int from = diagram.is_log() ? first_of_lines() : diagram.left_edge() + 1;
    const int four_steps = int(std::ceil(diagram.row(4 * diagram.high()) - diagram.row(0)));
    for (int i = 1; i <= four_steps; i++)
        for (int x = from; x < diagram.right_edge(); x++) {
            ASSERT_EQ(at(x, diagram.top_edge() + i), EMPTY) << x;
            ASSERT_EQ(at(x, diagram.bottom_edge() - i), EMPTY) << x;
        }
}

// The sides of the frame: in the first and in the last column of the trace nothing is white but the lines.
TEST_P(Drawn, SidesOfTheFrameCoverNoCell)
{
    const std::vector<int> lines = rows_with(WHITE);
    for (int y = diagram.top_edge(); y <= diagram.bottom_edge(); y++) {
        if (std::count(lines.begin(), lines.end(), y))
            continue;
        ASSERT_NE(at(diagram.left_edge() + 1, y), WHITE) << y;
        ASSERT_NE(at(diagram.right_edge() - 1, y), WHITE) << y;
    }
}

TEST_P(Drawn, BlackLinesStandWhereTheUnitCountsTheirLevel) { expect_rows(rows_with(BLACK), {90, 70, 50, 30, 10}); }

TEST_P(Drawn, LinesHaveNoGapAndEndWithTheDiagram)
{
    const int from = first_of_lines();
    for (uint8_t color : {WHITE, BLACK})
        for (int row : rows_with(color)) {
            for (int x = from; x < diagram.right_edge(); x++)
                ASSERT_EQ(at(x, row), color) << x << ", " << row;
            EXPECT_EQ(at(diagram.right_edge(), row), diagram.has_sides() ? WHITE : EMPTY);
        }
}

TEST_P(Drawn, EachWhiteLineHasItsNumber)
{
    std::vector<std::string> numbers;
    for (int percent : {100, 80, 60, 40, 20, 0})
        numbers.push_back(number(row_of_number(percent)));

    EXPECT_THAT(numbers, ElementsAre("100", " 80", " 60", " 40", " 20", "  0"));
}

TEST_P(Drawn, NumbersHaveABlackEdge)
{
    const int from = first_of_numbers(), to = first_of_lines() - 1;
    for (int y = ML_FIRST_ROW + 1; y < ML_FIRST_ROW + ML_ROWS - 1; y++)
        for (int x = from; x < to && y != diagram.top_edge() && y != diagram.bottom_edge(); x++)
            for (int i = 0; i < 9 && at(x, y) == WHITE; i++)
                ASSERT_NE(at(x + i % 3 - 1, y + i / 3 - 1), EMPTY) << x << ", " << y;
}

// Canon's column of symbols at the left ends before 85 on the rear screen and before 46 in the viewfinder, of 720. Only a diagram over the whole screen covers it.
TEST_P(Drawn, NumbersStandRightOfCanonsSymbols) { EXPECT_GE(first_of_numbers(), std::min(GetParam().display ? 46 : 85, diagram.first_column())); }

TEST_P(Drawn, NumbersStandBesideTheDiagramOrRightAtItsEdge)
{
    if (!are_inside())
        EXPECT_LT(first_of_numbers(), diagram.left_edge());
    else
        EXPECT_EQ(first_digit(), diagram.first_column() + 2);
}

TEST_P(Drawn, AllGoesAgain)
{
    ticks_without_lines(1);

    EXPECT_TRUE(is_empty());
}

TEST(Numbers, StandBesideADiagramAtTheRight)
{
    const Diagram diagram(REAR, CINE_SIZE_TWICE, RIGHT);

    ticks(1, diagram);

    EXPECT_EQ(at(diagram.first_column(), int(std::floor(diagram.row_of_percent(50)))), BLACK);
}

// ---- when they are drawn ----

class Lines : public testing::Test {
protected:
    Diagram diagram;
    const int on_a_line = diagram.end_column() - 20, row = int(std::floor(diagram.row_of_percent(50)));

    // How often something was written in this time.
    template <class Each>
    int drawings_in(int many, Each each)
    {
        int drawings = 0;
        while (many--) {
            each();
            const int before = ml_screen.points_written;
            ticks(1, diagram);
            drawings += ml_screen.points_written != before;
        }
        return drawings;
    }
};

TEST_F(Lines, AreNotThereWhenNoneAreWanted)
{
    ticks_without_lines(A_SECOND);

    EXPECT_EQ(ml_screen.points_written, 0);
}

TEST_F(Lines, AreDrawnOnceAndNotForEachMap) { EXPECT_EQ(drawings_in(60 * A_SECOND, [] {}), 1); }

TEST_F(Lines, GoToTheDisplayWhenTheyAreDrawn)
{
    ticks(1, diagram);

    EXPECT_EQ(ml_refresh_display_needed, 1u);
}

TEST_F(Lines, DisplayIsNotCopiedAgainWhileTheyStand)
{
    ticks(1, diagram);
    ml_refresh_display_needed = 0;

    ticks(10 * A_SECOND, diagram);

    EXPECT_EQ(ml_refresh_display_needed, 0u);
}

TEST_F(Lines, GoFromTheDisplayToo)
{
    ticks(1, diagram);
    ml_refresh_display_needed = 0;

    ticks_without_lines(1);

    EXPECT_EQ(ml_refresh_display_needed, 1u);
}

TEST_F(Lines, ComeBackSoonWhenTheLayerWasCleared)
{
    ticks(A_SECOND, diagram);
    ml_screen_clear();

    ticks(SOON, diagram);

    EXPECT_EQ(at(on_a_line, row), BLACK);
}

// What is left on the display after another size has to be the same as without the first one.
TEST_F(Lines, OtherPlaceLeavesNothingOfTheOldOne)
{
    const Diagram other(FINDER, CINE_SIZE_NORMAL, LEFT);
    ticks(1, other);
    const struct ml_screen alone = ml_screen;
    ticks_without_lines(1);

    ticks(1, diagram);
    ticks(1, other);

    EXPECT_EQ(memcmp(alone.points, ml_screen.points, sizeof(alone.points)), 0);
}

TEST_F(Lines, MoveWithTheCurveOfThePicture)
{
    ticks(1, diagram);
    diagram.curve = CINE_CURVE_LOG;
    ticks(1, diagram);

    EXPECT_EQ(at(on_a_line, int(std::floor(diagram.row_of_percent(20)))), WHITE);
    EXPECT_EQ(at(on_a_line, int(std::floor(Diagram().row_of_percent(20)))), EMPTY);
}

// ---- others who draw there ----

TEST_F(Lines, DrawingThatWasThereBeforeStays)
{
    at(on_a_line, row) = RED;

    ticks(A_SECOND, diagram);

    EXPECT_EQ(at(on_a_line, row), RED);
}

TEST_F(Lines, DrawingOverALineStaysWhenTheLinesGo)
{
    ticks(1, diagram);
    at(on_a_line, row) = RED;

    ticks_without_lines(1);

    EXPECT_EQ(at(on_a_line, row), RED);
    EXPECT_EQ(points_with(EMPTY), ML_ROWS * ML_COLUMNS - 1);
}

// The same color does not make it ours.
TEST_F(Lines, WhitePointThatWasThereBeforeStaysWhenTheLinesGo)
{
    const int white_row = int(std::floor(diagram.row_of_percent(40)));
    at(on_a_line, white_row) = WHITE;
    ticks(1, diagram);

    ticks_without_lines(1);

    EXPECT_EQ(at(on_a_line, white_row), WHITE);
}

// A frame marker that was drawn over our line in the same color loses these points with it: Magic Lantern has to draw its markers again.
TEST_F(Lines, FrameMarkersAreDrawnAgainWhenTheLinesGo)
{
    ticks(1, diagram);
    EXPECT_EQ(ml_screen.new_markers, 0);

    ticks_without_lines(1);

    EXPECT_EQ(ml_screen.new_markers, 1);
}

// Another drawing can take its own points away again. Each of ours is looked at now and then.
TEST_F(Lines, HoleOfOnePointIsFilled)
{
    ticks(1, diagram);
    for (int i = 0; i < 5; i++) {
        at(on_a_line + i, row) = EMPTY;

        ticks(3 * A_SECOND, diagram);

        EXPECT_EQ(at(on_a_line + i, row), BLACK) << i;
    }
}

TEST_F(Lines, HoleInANumberIsFilled)
{
    ticks(1, diagram);
    const struct ml_screen before = ml_screen;
    int x = 0, y = int(std::floor(diagram.row_of_percent(40)));
    while (at(x, y) != WHITE)
        x++;
    at(x, y) = EMPTY;

    ticks(3 * A_SECOND, diagram);

    EXPECT_EQ(memcmp(before.points, ml_screen.points, sizeof(before.points)), 0);
}

TEST_F(Lines, DrawingOverALineIsNoReasonToDrawAgain)
{
    ticks(1, diagram);
    for (int x = on_a_line - 50; x < on_a_line; x++)
        at(x, row) = RED;

    EXPECT_EQ(drawings_in(10 * A_SECOND, [] {}), 0);
}

// Something that erases them all the time: a drawing each two seconds at the end, not one for each tick.
TEST_F(Lines, AreNoEndlessGameWithAnotherDrawing)
{
    drawings_in(30 * A_SECOND, ml_screen_clear);

    EXPECT_LE(drawings_in(60 * A_SECOND, ml_screen_clear), 31);
}

TEST_F(Lines, ComeBackSoonAgainWhenTheGameIsOver)
{
    drawings_in(30 * A_SECOND, ml_screen_clear);
    ticks(4 * A_SECOND, diagram);
    ml_screen_clear();

    ticks(SOON, diagram);

    EXPECT_EQ(at(on_a_line, row), BLACK);
}

// The menu of Magic Lantern clears the layer when it opens, and has white and black points of its own.
TEST_F(Lines, MenuIsLeftAlone)
{
    ticks(1, diagram);
    menu = 1;
    ml_screen_clear();
    at(on_a_line, row) = BLACK;

    ticks_without_lines(A_SECOND);

    EXPECT_EQ(at(on_a_line, row), BLACK);
}

// It opens after our look at it, while the lock is waited for.
TEST_F(Lines, MenuThatHasJustOpenedIsLeftAlone)
{
    ticks(1, diagram);
    ml_screen.at_the_lock = [] {
        menu = 1;
        ml_screen_clear();
        at(0, 0) = WHITE;
    };
    const int before = ml_screen.points_written;

    ticks_without_lines(1);

    EXPECT_EQ(ml_screen.points_written, before);
}

TEST_F(Lines, ComeBackAfterTheMenu)
{
    ticks(1, diagram);
    menu = 1;
    ml_screen_clear();
    ticks_without_lines(A_SECOND);
    menu = 0;

    ticks(1, diagram);

    EXPECT_EQ(at(on_a_line, row), BLACK);
}

// ---- the lock and the layer ----

TEST_F(Lines, PointsAreOnlyWrittenUnderTheLock)
{
    ticks(1, diagram);
    ticks_without_lines(1);

    EXPECT_GT(ml_screen.points_written, 0);
    EXPECT_EQ(ml_screen.written_without_lock, 0);
    EXPECT_EQ(ml_screen.is_locked, 0);
}

TEST_F(Lines, LockIsNotWaitedForLongerThanHalfATick)
{
    ticks(1, diagram);

    EXPECT_LE(ml_screen.longest_wait, CINE_TICK_MS / 2);
}

TEST_F(Lines, ComeWhenTheLockIsFree)
{
    ml_screen.is_busy = 1;
    ticks(5, diagram);
    EXPECT_TRUE(is_empty());
    ml_screen.is_busy = 0;

    ticks(1, diagram);

    EXPECT_EQ(at(on_a_line, row), BLACK);
}

TEST_F(Lines, GoWhenTheLockIsFree)
{
    ticks(1, diagram);
    ml_screen.is_busy = 1;
    ticks_without_lines(5);
    ml_screen.is_busy = 0;

    ticks_without_lines(1);

    EXPECT_TRUE(is_empty());
}

// Magic Lantern takes the memory behind its layer some time after the start.
TEST_F(Lines, AreLeftOutWithoutTheMemoryOfTheLayer)
{
    ml_screen.is_missing = 1;

    ticks(A_SECOND, diagram);

    EXPECT_EQ(ml_screen.points_written, 0);
}

TEST_F(Lines, ComeWhenTheMemoryOfTheLayerIsThere)
{
    ml_screen.is_missing = 1;
    ticks(A_SECOND, diagram);
    ml_screen.is_missing = 0;

    ticks(1, diagram);

    EXPECT_EQ(at(on_a_line, row), BLACK);
}
