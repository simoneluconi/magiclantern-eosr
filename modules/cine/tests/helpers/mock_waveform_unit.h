// The table cine_canon, through which the diagrams reach the camera, as a mock: WaveformUnit. Behind it stands a small camera, so a call
// that nobody expects still does what the camera does: the unit needs one picture for a map, and the display shows the map that it got.
// What would stop a real camera fails the test: a call for a closed unit or on the wrong core, or a map that is still written.
//
// A test sets what it wants to be refused (refuses_...), lets pictures come, and lets Canon open and close the live view.
// mock_canon_program.h is one step further down: Canon's own functions at their addresses.
#ifndef CINE_MOCK_WAVEFORM_UNIT_H
#define CINE_MOCK_WAVEFORM_UNIT_H
#include <array>
#include <set>
#include <vector>

#include "fake_live_view.h"
#include "mock_by_address.h"

typedef void (*Done)(uint32_t);

class WaveformUnit {
public:
    MOCK_METHOD(void, write, (uint32_t address, uint32_t value));
    MOCK_METHOD(int, others_wait, ());
    MOCK_METHOD(int, others_go, ());
    MOCK_METHOD(void, to_core, (uint32_t core));
    MOCK_METHOD(void, on_done, (Done done, uint32_t argument));
    MOCK_METHOD(void, area, (const uint32_t *words));
    MOCK_METHOD(void, levels, (const uint32_t *words));
    MOCK_METHOD(void, matrix, (uint32_t unit, const uint32_t *words));
    MOCK_METHOD(void, spot, (uint32_t on, const uint32_t *edges));
    MOCK_METHOD(void, line, (uint32_t line));
    MOCK_METHOD(void, start, (const uint32_t *words));
    MOCK_METHOD(int, color, (const uint32_t *words));
    MOCK_METHOD(int, opacity, (uint32_t display, uint32_t opacity));
    MOCK_METHOD(int, show, (const uint32_t *words));
    MOCK_METHOD(uint32_t, hide, (uint32_t display, uint32_t who, uint32_t layer));
    MOCK_METHOD(uint32_t, unhide, (uint32_t display, uint32_t who, uint32_t layer));

    inline static WaveformUnit *now;

    // What the camera refuses, or does not do.
    bool refuses_lock = false;
    bool refuses_color = false;
    bool refuses_opacity = false;
    bool refuses_show = false;
    bool stays_on_its_core = false;
    bool counts = true;              // false: no map is ever finished
    int closes_at_question = 0;      // Canon closes the unit just before this task switch is stopped for the n-th time

    // What the camera does now.
    uint32_t core = 0;
    bool alone = false;              // no other task runs on this core
    uint32_t next_map = 0;           // the unit writes the next picture into it
    uint32_t map_at_work = 0;        // and this picture into that one
    uint32_t on_display = 0;         // the map that is seen, 0: none
    int maps_shown = 0;

    WaveformUnit()
    {
        now = this;
        behave_like_the_camera();
    }
    ~WaveformUnit() { now = nullptr; }

    // ---- Canon and the picture ----

    // Canon prepares a live view and asks our hook. It opens the unit with it when the hook says yes.
    bool asks_the_hook()
    {
        words[ENABLED] = 0;
        core = 1;
        words[ENABLED] = cine_opening_decide(PARAMETERS, 0, 1);
        core = 0;
        if (!word(ENABLED))
            return false;
        words[UNIT_FLAGS] = 1u << 25;
        words[WAITS] = 1u << 4;
        return true;
    }
    void live_view_opens() { ASSERT_TRUE(asks_the_hook()) << "the opening was refused: " << cine_reason_text(cine_opening.why); }

    void live_view_closes()
    {
        words[UNIT_FLAGS] = 0;
        words[CINE_UNIT] = 0;
        next_map = map_at_work = 0;
        done = nullptr;
    }

    // One live picture ends, and with it the map that the unit had when it began.
    void picture()
    {
        words[CINE_PATH] = (word(CINE_PATH) + 1) % 3;
        words[WAITS] = 0;
        const uint32_t ended = map_at_work;
        map_at_work = next_map;
        if (ended && done && counts)
            done(0);
    }

private:
    Done done = nullptr;
    uint32_t cells_in_a_line = 0;
    std::array<uint32_t, 2> area_is{};

    void at_the_unit()
    {
        EXPECT_EQ(core, 1u) << "a call for the unit on the wrong core";
        EXPECT_TRUE(alone) << "a call for the unit while other tasks run";
        EXPECT_EQ(word(UNIT_FLAGS) >> 25 & 1, 1u) << "a call for a closed unit";
    }

    int lock()
    {
        if (closes_at_question && !--closes_at_question)
            live_view_closes();
        if (refuses_lock)
            return -1;
        alone = true;
        return 0;
    }

    void unlock()
    {
        EXPECT_TRUE(alone) << "the end of a lock that was not given";
        alone = false;
    }

    void go_to(uint32_t to)
    {
        EXPECT_FALSE(alone) << "a change of the core under the lock";
        if (!stays_on_its_core)
            core = to;
    }

    void write_enabled(uint32_t address, uint32_t value)
    {
        EXPECT_EQ(address, ENABLED);
        EXPECT_EQ(value, 0u);
        at_the_unit();
        words[address] = value;
    }

    void count_this(const uint32_t *area)
    {
        at_the_unit();
        EXPECT_TRUE(is_a_size_of_this_camera(area[2], area[3])) << "a size that the unit does not know";
        area_is = {area[2], area[3]};
        expect_area_of_the_picture();
        EXPECT_EQ(area[6], 0u) << "not the kind for a waveform";
        cells_in_a_line = 512;
    }

    void write_into(const uint32_t *block)
    {
        at_the_unit();
        next_map = block[2];
        words[CINE_UNIT] = next_map != 0;
        if (!next_map)
            return;
        expect_right_to_write();
        expect_area_of_the_picture();
        EXPECT_EQ(block[3], 2u) << "not in memory window 2";
        EXPECT_EQ(block[0], cells_in_a_line);
        EXPECT_NE(next_map, on_display) << "the unit writes into the map that is seen";
    }

    static void expect_right_to_write()
    {
        EXPECT_EQ(word(CINE_MEMORY_SET), 1u) << "the memory does not belong to us";
        EXPECT_EQ(word(CINE_MEMORY_RIGHT & ~3u) >> 8 * (CINE_MEMORY_RIGHT & 3) & 0xFF, 1u) << "the memory does not belong to us";
    }

    void expect_area_of_the_picture() const
    {
        EXPECT_EQ(area_is, (std::array<uint32_t, 2>{word(CINE_PICTURE_NOW + 8), word(CINE_PICTURE_NOW + 24) + 32})) << "the area is for another picture";
    }

    void expect_finished(uint32_t low) const
    {
        EXPECT_NE(low, next_map) << "the unit still writes into this map";
        EXPECT_NE(low, map_at_work) << "the unit still writes into this map";
    }

    int show_map(const uint32_t *layer)
    {
        EXPECT_EQ(core, 0u);
        if (refuses_show)
            return 1;
        expect_finished(layer[CINE_LAYER_LOW]);
        on_display = layer[CINE_LAYER_LOW];
        ++maps_shown;
        return 0;
    }

    void behave_like_the_camera()
    {
        ON_CALL(*this, write).WillByDefault([this](uint32_t address, uint32_t value) { write_enabled(address, value); });
        ON_CALL(*this, others_wait).WillByDefault([this] { return lock(); });
        ON_CALL(*this, others_go).WillByDefault([this] { unlock(); return 0; });
        ON_CALL(*this, to_core).WillByDefault([this](uint32_t to) { go_to(to); });
        ON_CALL(*this, on_done).WillByDefault([this](Done receiver, uint32_t) { at_the_unit(); done = receiver; });
        ON_CALL(*this, area).WillByDefault([this](const uint32_t *area) { count_this(area); });
        ON_CALL(*this, levels).WillByDefault([this](const uint32_t *) { at_the_unit(); });
        ON_CALL(*this, matrix).WillByDefault([this](uint32_t, const uint32_t *) { at_the_unit(); });
        ON_CALL(*this, spot).WillByDefault([this](uint32_t, const uint32_t *) { at_the_unit(); });
        ON_CALL(*this, line).WillByDefault([this](uint32_t) { at_the_unit(); });
        ON_CALL(*this, start).WillByDefault([this](const uint32_t *block) { write_into(block); });
        ON_CALL(*this, color).WillByDefault([this](const uint32_t *) { return refuses_color; });
        ON_CALL(*this, opacity).WillByDefault([this](uint32_t, uint32_t) { return refuses_opacity; });
        ON_CALL(*this, show).WillByDefault([this](const uint32_t *layer) { return show_map(layer); });
        ON_CALL(*this, hide).WillByDefault([this](uint32_t, uint32_t, uint32_t) { on_display = 0; return 0; });
    }
};

template <uint32_t Display>
uint32_t hide_on(uint32_t who, uint32_t layer, uint32_t, uint32_t) { return WaveformUnit::now->hide(Display, who, layer); }

template <uint32_t Display>
uint32_t unhide_on(uint32_t who, uint32_t layer, uint32_t, uint32_t) { return WaveformUnit::now->unhide(Display, who, layer); }

inline struct cine_canon canon_with_the_unit()
{
    struct cine_canon table = {};
    table.read = read_word;
    table.write = Hand<&WaveformUnit::write>::over;
    table.core = [] { return WaveformUnit::now->core; };
    table.others_wait = Hand<&WaveformUnit::others_wait>::over;
    table.others_go = Hand<&WaveformUnit::others_go>::over;
    table.to_core = Hand<&WaveformUnit::to_core>::over;
    table.on_done = Hand<&WaveformUnit::on_done>::over;
    table.area = Hand<&WaveformUnit::area>::over;
    table.levels = Hand<&WaveformUnit::levels>::over;
    table.matrix = Hand<&WaveformUnit::matrix>::over;
    table.spot = Hand<&WaveformUnit::spot>::over;
    table.line = Hand<&WaveformUnit::line>::over;
    table.start = Hand<&WaveformUnit::start>::over;
    table.color = Hand<&WaveformUnit::color>::over;
    table.opacity = Hand<&WaveformUnit::opacity>::over;
    table.show = Hand<&WaveformUnit::show>::over;
    table.hide[0] = hide_on<0>;
    table.hide[1] = hide_on<1>;
    table.unhide[0] = unhide_on<0>;
    table.unhide[1] = unhide_on<1>;
    return table;
}

#endif