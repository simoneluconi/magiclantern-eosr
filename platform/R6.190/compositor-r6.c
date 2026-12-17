/** \file
 * R6.190: memory for ML's own XCM layer (CONFIG_COMPOSITOR_LAYER_MEMORY,
 * src/compositor.c).
 *
 * Ximr reads its source layers through the memif arbiter, which takes
 * Canon's GUI surfaces (DRAM channel 2, CPU 0x2xxxxxxx) but not ML's heap
 * (channel 1): a layer there asserts "MemifArbiter.c:133" in CtrlSrv at
 * Canon's next transfer (seen on camera, 2026-12-17). Canon's GUI pool has
 * no room left: it holds exactly its two surfaces.
 *
 * Canon's two GUI surfaces (RENDERER_InitializeScreen 0xE0233CC6) are
 * 2048x1080 RGBA, but its GUI canvas is the 1024x540 top-left part on
 * every output (LCD, EVF, HDMI; table E1027F58). Only the 2x renderer
 * (RENDERER_2X_FLAG, whose setter is never called) would use the rest.
 * Layer 1 holds Canon's electronic level. Rows 540..1079 of its surface
 * (4.4 MB) stay untouched: checked on camera over the INFO screens, Q,
 * Canon's and ML's menus, playback, magnify and LCD <-> EVF switches.
 * ML's layer (960x540, 2 MB) lives there.
 *
 * Canon invalidates the cache over a layer before Ximr reads it, so ML
 * writes it through the uncached alias only (pixels written through the
 * cache were lost, seen on camera).
 */

#include "dryos.h"
#include "bmp.h"
#include "compositor.h"

#define SURFACE_W   2048
#define SURFACE_H   1080
#define CANVAS_H    540
#define MARV_SIG    0x5652414D

void * compositor_layer_memory(uint32_t size)
{
    if (RENDERER_2X_FLAG)
        return NULL;

    struct MARV * s = XCM_GetSourceSurface(_pXCM, 1);
    if (!s || s->signature != MARV_SIG || s->flags != XIMR_FLAGS_LAYER_RGBA ||
        s->width != SURFACE_W || s->height != SURFACE_H)
    {
        DryosDebugMsg(0, 15, "compositor: Canon's layer 1 is not the expected surface");
        return NULL;
    }

    uint32_t spare = (SURFACE_H - CANVAS_H) * SURFACE_W * 4;
    uint8_t * p = (uint8_t *) CACHEABLE(s->bitmap_data) + CANVAS_H * SURFACE_W * 4;
    if (size > spare || ((uintptr_t) p & 0xFF))
        return NULL;

    return UNCACHEABLE(p);
}
