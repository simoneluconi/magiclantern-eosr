// The camera's memory as a table of words: what a test does not set is 0. For the sources that only look at words of Canon's.
//
// Canon works on meanwhile: a test can let a word change right after another one was read (after_read), or just before the n-th read from now
// (reads_to_the_change and change).
#ifndef CINE_FAKE_CAMERA_WORDS_H
#define CINE_FAKE_CAMERA_WORDS_H
#include <gmock/gmock.h>
#include <cstdint>
#include <functional>
#include <map>
extern "C" {
#include "cine_waveform.h"
}

inline std::map<uint32_t, uint32_t> words;
inline std::function<void(uint32_t address)> after_read;
inline std::function<void()> change;
inline int reads_to_the_change = 0;

inline uint32_t word(uint32_t address)
{
    const auto at = words.find(address);
    return at == words.end() ? 0 : at->second;
}

inline void set_byte(uint32_t address, uint32_t value)
{
    const uint32_t shift = 8u * (address & 3u);
    uint32_t &in = words[address & ~3u];
    in = (in & ~(0xFFu << shift)) | value << shift;
}

inline uint32_t read_word(uint32_t address)
{
    EXPECT_EQ(address & 3u, 0u) << "not the address of a word";
    EXPECT_NE(address >> 18, 0xD2820000u >> 18) << "a display that has just been switched off has no clock: this stops the camera";
    if (reads_to_the_change && !--reads_to_the_change)
        change();
    const uint32_t value = word(address);
    if (const auto then = after_read)  // a copy: it may put another one in its place
        then(address);
    return value;
}

// The table through which the sources reach the camera, for those that only read.
inline struct cine_canon canon_that_reads()
{
    struct cine_canon table = {};
    table.read = read_word;
    return table;
}

#endif