// A whole camera for the task of the module: Magic Lantern's clock and menu, a live view that Canon opens and closes, the waveform unit with its pictures, and the
// memory of the maps. A test turns it on, lets time pass and looks at what is on the display.
// What a real camera could stop from fails the test: a change in Canon's program while the live view runs, or what WaveformUnit looks at.
#ifndef CINE_FAKE_CAMERA_H
#define CINE_FAKE_CAMERA_H
#include <string>
#include <vector>

#include "mock_waveform_unit.h"

extern "C" {
#include "cine_hooks.h"
#include "fake_magic_lantern.h"
#include "fake_ml_screen.h"
extern int lv, video_mode_fps, video_mode_fps_x100, video_mode_size_code, __recording, ml_shutdown_requested;
}

constexpr uint32_t CANONS_LISTS = 0x5157;
constexpr int A_MENU = 1;

class Camera {
public:
    inline static Camera *now;
    testing::NiceMock<WaveformUnit> unit;

    // The row in the menu.
    bool on = false;
    uint32_t choice = CINE_CHOICE_MAKE(CINE_SIZE_TWICE, 1, 1, CINE_TRACE_GREEN);

    // What the camera refuses, or does not do.
    bool program_known = true;
    uint32_t change_is_refused = CINE_FINE;  // the answer to each change
    bool live_view_stops = true;
    int opens_after = 0;                     // ms from the end of a stop to the live view
    int keys = 0;                            // so many stops are ended by a key after 200 ms
    std::function<void()> at_a_change, at_a_removal;
    bool unit_closes = true;
    bool canon_uses_the_maps = false;  // all the time
    uint32_t memory_holds = 0;         // another number: Canon has written there once

    // What has happened.
    bool changed = false;  // Canon's program has our changes now
    int changes_in = 0, changes_out = 0, stops = 0;
    std::vector<std::string> texts, log;
    bool text_is_there = false;

    Camera()
    {
        now = this;
        canon_prepares_a_live_view();
        words[CINE_LIST_WORD] = CANONS_LISTS;
    }
    ~Camera() { now = nullptr; }

    bool shown() const { return lv && unit.on_display; }
    static bool lines_are_there()
    {
        return std::any_of(std::begin(ml_screen.points), std::end(ml_screen.points), [](const auto &row) { return std::count(std::begin(row), std::end(row), 0) < ML_COLUMNS; });
    }

    void pass(int ms)
    {
        for (const int end = magic_lantern.now + ms; magic_lantern.now - end < 0; time_goes_on(CINE_TICK_MS))
            if (!ml_shutdown_requested)  // our task ends then: test_cine.cc
                cine_waveform_step(on, choice);
    }

    // ---- what the user does ----

    void menu_opens()
    {
        magic_lantern.menu = 1;
        ml_screen_clear();
        live_view_closes();
    }
    void menu_closes()
    {
        magic_lantern.menu = 0;
        ml_screen_clear();
        live_view_opens();
    }
    void in_the_menu(std::function<void()> setting, int ms = 1500)
    {
        menu_opens();
        pass(200);
        setting();
        pass(ms);
        menu_closes();
    }
    void switch_on(int ms_in_the_menu = 1500)
    {
        in_the_menu([this] { on = true; }, ms_in_the_menu);
    }
    void clip_begins()
    {
        __recording = 2;
        words[CINE_CLIP] = 1;
    }
    void clip_ends()
    {
        __recording = 0;
        words[CINE_CLIP] = 0;
    }

    // In the middle of a step too, when that waits.
    void later(int ms, std::function<void()> happens)
    {
        event_at = magic_lantern.now + ms;
        event = happens;
    }

    // ---- time, for msleep() too ----

    void time_goes_on(int ms)
    {
        for (; ms > 0; ms -= 10) {
            magic_lantern.now += 10;
            if (lv && magic_lantern.now % 40 == 0)
                unit.picture();
            a_stop_goes_on();
            if (event && magic_lantern.now - event_at >= 0)
                std::exchange(event, nullptr)();
        }
    }

    // ---- Magic Lantern's short stop of the live view: it comes 200 ms after it was asked for ----

    int stop_is_asked(int (*done)(void), int most_ms)
    {
        EXPECT_FALSE(magic_lantern.menu) << "a stop while a menu is open";
        EXPECT_FALSE(__recording) << "a stop during a clip";
        stops++;
        stop_done = done;
        stop_at = magic_lantern.now;
        stop_ends = magic_lantern.now + most_ms;
        return 1;
    }

    uint32_t read(uint32_t address) const
    {
        constexpr uint32_t maps[2] = CINE_MEMORY;
        // The unit writes there too, as soon as it is open.
        return address >= maps[0] && address < maps[1] ? unit.maps_shown + memory_holds + (canon_uses_the_maps ? magic_lantern.now : 0) : read_word(address);
    }

private:
    std::function<void()> event;
    int event_at = 0;
    int (*stop_done)(void) = nullptr;
    int stop_at = 0, stop_ends = 0, stop_over_at = 0, closed_at = 0, cut_at = 0;
    bool cut = false;
    bool opened_once = false;

    void live_view_closes(int mode = A_MENU)
    {
        lv = 0;
        pc_gui_mode = mode;
        if (unit_closes)
            unit.live_view_closes();
        if (opened_once)
            unit_was_open_before();
        unit.on_display = 0;
    }
    void live_view_opens()
    {
        pc_gui_mode = 0;
        if (changed && unit_closes)
            opened_once |= unit.asks_the_hook();
        lv = 1;
    }
    void a_stop_goes_on()
    {
        if (!stop_done || !live_view_stops || magic_lantern.now - stop_at < 200)
            return;
        if (cut) {  // it is asked for still, until it is done or its time is over
            if (stop_done() || magic_lantern.now - stop_ends >= 0) {
                EXPECT_GE(magic_lantern.now - cut_at, 50) << "Magic Lantern has not seen the key yet and ends the mode that it has begun";
                stop_done = nullptr;
                cut = false;
            }
            return;
        }
        if (!lv && keys && magic_lantern.now - closed_at >= 200) {
            keys--;
            cut = true;
            cut_at = magic_lantern.now;
            live_view_opens();
            return;
        }
        if (lv && stop_done())
            stop_done = nullptr;  // no longer needed
        else if (lv) {
            live_view_closes();
            closed_at = magic_lantern.now;
        } else if (!stop_over_at && (stop_done() || magic_lantern.now - stop_ends >= 0))
            stop_over_at = magic_lantern.now;
        if (stop_over_at && magic_lantern.now - stop_over_at >= opens_after) {
            stop_done = nullptr;
            stop_over_at = 0;
            live_view_opens();
        }
    }
};

inline const struct cine_canon cine_canon_of_the_camera()
{
    struct cine_canon table = canon_with_the_unit();
    table.read = [](uint32_t address) { return Camera::now->read(address); };
    return table;
}

extern "C" {
const struct cine_canon cine_canon = cine_canon_of_the_camera();
struct cine_refused cine_refused;

// ---- Magic Lantern ----

void camera_time_passes(int ms) { Camera::now->time_goes_on(ms); }
int camera_stop_is_asked(int (*done)(void), int most_ms) { return Camera::now->stop_is_asked(done, most_ms); }
void camera_shows_text(const char *text)
{
    Camera::now->text_is_there = text;
    if (!text)
        return;
    EXPECT_TRUE(lv) << "a text over a menu: " << text;
    EXPECT_FALSE(__recording) << "a text over a clip: " << text;
    Camera::now->texts.push_back(text);
}
void camera_writes_log(const char *line) { Camera::now->log.push_back(line); }

// ---- the changes in Canon's program: test_cine_hooks_driver.cc has the real ones ----

uint32_t cine_row_is_on(void) { return Camera::now->on; }
uint32_t cine_canon_is_known(void) { return Camera::now->program_known; }
int cine_hooks_live_view_is_held(void) { return !lv && pc_gui_mode == A_MENU && !__recording; }
uint32_t cine_hooks_waveform_apply(void)
{
    Camera &camera = *Camera::now;
    EXPECT_TRUE(cine_hooks_live_view_is_held());
    EXPECT_FALSE(camera.changed);
    camera.changes_in++;
    if (camera.change_is_refused)
        return camera.change_is_refused;
    camera.changed = true;
    words[CINE_LIST_WORD] = uint32_t(uintptr_t(cine_lists));
    if (camera.at_a_change)
        camera.at_a_change();
    return CINE_FINE;
}
uint32_t cine_hooks_waveform_remove(void)
{
    Camera &camera = *Camera::now;
    EXPECT_TRUE(cine_hooks_live_view_is_held());
    EXPECT_TRUE(camera.changed);
    camera.changes_out++;
    if (camera.at_a_removal)
        camera.at_a_removal();
    if (camera.change_is_refused)
        return camera.change_is_refused;
    camera.changed = false;
    words[CINE_LIST_WORD] = CANONS_LISTS;
    return CINE_FINE;
}
}

#endif
