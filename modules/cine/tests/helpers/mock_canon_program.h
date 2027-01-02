// Canon's functions that cine_canon_api.c calls, as a mock. What the real ones answer (read in Canon's program):
//   others_wait, others_go    0: good
//   color, opacity, show     0: good
#ifndef CINE_MOCK_CANON_PROGRAM_H
#define CINE_MOCK_CANON_PROGRAM_H
#include "mock_by_address.h"

extern "C" {
#include "cine_waveform.h"
}

typedef void (*Done)(uint32_t);

class CanonProgram {
public:
    inline static CanonProgram *now;
    CanonProgram() { now = this; }
    ~CanonProgram() { now = nullptr; }

    // The waveform unit.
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

    // The layer of the diagram on a display.
    MOCK_METHOD(int, color, (const uint32_t *words));
    MOCK_METHOD(int, opacity, (uint32_t display, uint32_t opacity));
    MOCK_METHOD(int, show, (const uint32_t *words));
    MOCK_METHOD(uint32_t, rear_off, (uint32_t who, uint32_t layer, uint32_t a, uint32_t b));
    MOCK_METHOD(uint32_t, finder_off, (uint32_t who, uint32_t layer, uint32_t a, uint32_t b));
    MOCK_METHOD(uint32_t, rear_on, (uint32_t who, uint32_t layer, uint32_t a, uint32_t b));
    MOCK_METHOD(uint32_t, finder_on, (uint32_t who, uint32_t layer, uint32_t a, uint32_t b));
};

// Four that Magic Lantern has names for already (stubs.S).
extern "C" {
int DISP_LayerOffPanel(int who, int layer, int a, int b) { return CanonProgram::now->rear_off(who, layer, a, b); }
int DISP_LayerOffEvf(int who, int layer, int a, int b) { return CanonProgram::now->finder_off(who, layer, a, b); }
int DISP_LayerOnPanel(int who, int layer, int a, int b) { return CanonProgram::now->rear_on(who, layer, a, b); }
int DISP_LayerOnEvf(int who, int layer, int a, int b) { return CanonProgram::now->finder_on(who, layer, a, b); }
}

// Puts each mock at the address of its function.
inline void canon_program_stands()
{
    using C = CanonProgram;
    canon_functions({
        {CINE_FN_OTHERS_WAIT, HAND(C::others_wait)},
        {CINE_FN_OTHERS_GO, HAND(C::others_go)},
        {CINE_FN_TO_CORE, HAND(C::to_core)},
        {CINE_FN_ON_DONE, HAND(C::on_done)},
        {CINE_FN_AREA, HAND(C::area)},
        {CINE_FN_LEVELS, HAND(C::levels)},
        {CINE_FN_MATRIX, HAND(C::matrix)},
        {CINE_FN_SPOT, HAND(C::spot)},
        {CINE_FN_LINE, HAND(C::line)},
        {CINE_FN_START, HAND(C::start)},
        {CINE_FN_COLOR, HAND(C::color)},
        {CINE_FN_OPACITY, HAND(C::opacity)},
        {CINE_FN_SHOW, HAND(C::show)},
    });
}

#endif