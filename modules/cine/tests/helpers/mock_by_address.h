/* For the tests in C++ that look at each call of a function of Canon's or of Magic Lantern's: with which numbers, in which order, and what is not called after a
 * refusal. GoogleTest and GoogleMock come from the system, or from the folder in GTEST (README.md). */
#ifndef CINE_MOCK_BY_ADDRESS_H
#define CINE_MOCK_BY_ADDRESS_H

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <sys/mman.h>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <set>

/* The place of Canon's program: plain memory here */
constexpr uint32_t PROGRAM = 0xE0000000u, PROGRAM_BYTES = 0x02000000u;
inline uint32_t &word_at(uint32_t address) { return *reinterpret_cast<uint32_t *>(uintptr_t{address}); }
inline uint8_t *bytes_at(uint32_t address) { return reinterpret_cast<uint8_t *>(uintptr_t{address}); }      /* a function has an odd number */
inline void program_place()
{
    void *const at = reinterpret_cast<void *>(uintptr_t{PROGRAM});
    ASSERT_EQ(mmap(at, PROGRAM_BYTES, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, -1, 0), at);
}

/* A function in C that hands its call to the mock of that name which is there now */
template <auto Method> struct Hand;
template <class Mock, class Answer, class... Values, Answer (Mock::*Method)(Values...)> struct Hand<Method> {
    static Answer over(Values... values) { return (Mock::now->*Method)(values...); }
    static void *address() { return reinterpret_cast<void *>(&over); }
};
#define HAND(method) Hand<&method>::address()

/* Our sources call Canon's functions by the numbers of platform/.../cine_*.h. At each of them stands a jump to its mock here: a short one of two bytes, because some
 * functions of Canon's have only four, to a long one near by */
struct CanonFunction { uint32_t number; void *mock; };
inline void canon_functions(std::initializer_list<CanonFunction> all)
{
    std::set<uint32_t> taken;
    const auto free = [&](uint32_t at, uint32_t bytes) { for (uint32_t i = 0; i < bytes; i++) if (taken.count(at + i)) return false; return true; };
    const auto take = [&](uint32_t at, uint32_t bytes) { for (uint32_t i = 0; i < bytes; i++) taken.insert(at + i); };
    for (const CanonFunction &f : all) {
        EXPECT_TRUE(f.number & 1u) << std::hex << f.number << " has no bit for Thumb";
        EXPECT_TRUE(free(f.number, 2)) << std::hex << f.number << " stands for two functions";
        take(f.number, 2);
    }
    for (const CanonFunction &f : all) {
        uint32_t at = f.number + 2;
        while (!free(at, 12) && at < f.number + 2 + 127) at++;
        if (at >= f.number + 2 + 127)
            for (at = f.number - 14; !free(at, 12) && at > f.number + 2 - 128;) at--;
        ASSERT_TRUE(free(at, 12));
        take(at, 12);
        uint8_t near_by[2] = {0xEB, static_cast<uint8_t>(at - f.number - 2)}, far[12] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0};
        memcpy(far + 2, &f.mock, 8);
        memcpy(bytes_at(f.number), near_by, sizeof(near_by));
        memcpy(bytes_at(at), far, sizeof(far));
    }
}

#endif