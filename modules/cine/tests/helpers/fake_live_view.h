// The words of a camera in movie mode that is about to open its live view for the first time: all as it has to be, so that the
// waveform unit may open with it. A test then makes one of them wrong.
#ifndef CINE_FAKE_LIVE_VIEW_H
#define CINE_FAKE_LIVE_VIEW_H
#include <algorithm>
#include <iterator>

#include "fake_camera_words.h"

constexpr uint32_t PARAMETERS = 0x00500000u;         // Canon's record of parameters for the live view
constexpr uint32_t ENABLED = PARAMETERS + 0x5Cu;     // 1: it waits for the unit at every picture
constexpr uint32_t PICTURE = 0x00600000u;            // Canon's record of the next live picture
constexpr uint32_t UNIT_FLAGS = CINE_PATH + 8u;      // bit 25: the unit is open
constexpr uint32_t WAITS = CINE_PATH + 0x58u;        // bit 4: the live view waits for the unit
constexpr uint32_t CLEARED = 0x1C5u;                 // the two interrupts of the unit
constexpr uint32_t FINISHED = 0x185u;
constexpr uint16_t SIZES[][3] = CINE_SIZES;          // width, height, and the width that is counted
constexpr uint32_t WIDTH = SIZES[0][0], HEIGHT = SIZES[0][1];

constexpr uint32_t users(uint32_t unit) { return CINE_UNIT_USERS + 4u * unit; }
constexpr uint32_t handler(uint32_t number) { return CINE_INTERRUPTS + 8u * number; }
constexpr uint32_t cores(uint32_t number) { return CINE_INTERRUPTS + 0x1600u + 4u * (number / 16u); }

inline bool is_a_size_of_this_camera(uint32_t width, uint32_t height)
{
    return std::any_of(std::begin(SIZES), std::end(SIZES), [=](const auto &size) { return size[0] == width && size[1] == height; });
}

inline void next_picture_is(uint32_t width, uint32_t height)
{
    words[PICTURE + 0xE0u] = width;
    words[PICTURE + 0xE4u] = height;
}

// Canon has the size in strips: the first one, each between, the last one, and the number of the last one.
inline void live_picture_is(uint32_t width, uint32_t height)
{
    words[CINE_PICTURE_NOW + 8u] = width;
    words[CINE_PICTURE_NOW + 16u] = 16;
    words[CINE_PICTURE_NOW + 20u] = 16;
    words[CINE_PICTURE_NOW + 24u] = height - 32u;
    words[CINE_PICTURE_NOW + 28u] = 2;
}

inline void canon_prepares_a_live_view()
{
    words = {
        {CINE_PARAMETERS, PARAMETERS}, {PARAMETERS + 0x10u, 0x57}, {PARAMETERS + 0x14u, 13}, {PARAMETERS + 0x3Cu, 13}, {PARAMETERS + 0x1Cu, 3},
        {users(8), 2}, {users(3), 1}, {users(9), 4}, {users(4), 1},
        {CINE_TRIGGER, CINE_TRIGGER_GOOD}, {CINE_PICTURE, PICTURE}, {CINE_MAGNIFY, 1}, {CINE_LIVE_MODE, 3},
        {CINE_LIST_WORD, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(cine_lists))}, {CINE_MEMORY_SET, 1},
    };
    set_byte(CINE_MEMORY_RIGHT, 1);
    next_picture_is(WIDTH, HEIGHT);
    live_picture_is(WIDTH, HEIGHT);
}

// The first opening of the unit leaves Canon's own handlers behind.
inline void unit_was_open_before()
{
    words[handler(CLEARED)] = CINE_CLEARED_HANDLER;
    words[cores(CLEARED)] = 2u << 10;
    words[CINE_CLEARED_RECEIVER] = CINE_CLEARED_CANON;
    words[handler(FINISHED)] = CINE_FINISHED_HANDLER;
    words[cores(FINISHED)] = 2u << 10;
}

#endif