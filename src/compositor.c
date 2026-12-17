/** \file
 * VRAM Compositor interface
 */

/**
 * There's a hardware accelerated compositor running on Digic 6+ cameras.
 * It has couple of variants (pure Ximr, XCM) - see further comments.
 *
 * For more detailed explanation on how this was discovered, look at forums:
 * https://www.magiclantern.fm/forum/index.php?topic=26024
 */

/**
 * Terminology:
 * Zico core    - Xtensa core, running DryOS, used for graphics acceeleration,
 *                GUI rendering and compositing. Connected with GPU (Takumi
 *                GV550 IP core)
 * mzrm         - Marius - Zico remote messaging (?). RPC used to talk between
 *                main ARM core (named Marius on D6) and Zico.
 * Ximr         - Render MIXer (?). Low level compositor on D6 and up.
 * Ximr Context - Data structure representing Ximr configuration, sent via mzrm
 *                using XimrExe() to Zico for render.
 * Input layer  - Layer (described by MARV struct) to be included in mix.
 * XOC          - Ximr Output Chunk. Buffer where final image is rendered.
 * XCM          - Ximr Context Maker. "Userspace" tool to deal with Ximr setup.
 *                Exists on D8 and up, from EOS R (M50 uses pure Ximr)
 */

#include "dryos.h"
#include "bmp.h"
#include "compositor.h"

#ifdef CONFIG_COMPOSITOR_DEDICATED_LAYER
/**
 * refreshVrmsSurface (renamed to VMIX_TransferRectangleToVram somewhere around 850D)
 * is used by Canon code to render Input layers into XOC.
 *
 * On pure XIMR cameras it uses XIMR functions to setup Ximr Context
 */
extern void      refreshVrmsSurface();
extern uint32_t  display_refresh_needed;

/**
 * Stores our layer ID. Defaults to Canon GUI layer, so in case
 * alocation failed - everything falls back to non-compositing behaviour.
 */
int _rgb_vram_layer_id = CANON_GUI_LAYER_ID;
struct MARV * pNewLayer;

/**
 * Not sure if sync_caches() call is needed. It was when I was drawing
 * over Canon buffers, but now when we have our own may be unnecessary.
 */
void _compositor_force_redraw()
{
#ifndef CONFIG_DIGIC_X
    // R6: no such flag found (VMIX_TransferRectangleToVram); not needed,
    // bmp.c does XimrExe itself
    display_refresh_needed = 1;
#endif
    ml_refresh_display_needed = 1;
    sync_caches();
    //refreshVrmsSurface(); // not needed as we do XimrExe() in bmp.c
}

struct MARV *_compositor_create_layer(uint32_t bmp_w, uint32_t bmp_h)
{
    // buffer for MARV structure
    struct MARV* pNewLayer = malloc(sizeof(struct MARV));
    if(pNewLayer == NULL) return NULL;
    
#ifdef CONFIG_COMPOSITOR_LAYER_MEMORY
    // memory that Ximr may read, from the platform (e.g. R6: not ML's heap),
    // uncacheable and aligned to 0x100; never freed
    extern void * compositor_layer_memory(uint32_t size);
    uint8_t* pBitmapData = compositor_layer_memory(bmp_w * bmp_h * 4);
    if(pBitmapData == NULL) {
        free(pNewLayer);
        return NULL;
    }
#else
    // buffer for layer data, +0x100 for alignment
    uint8_t* pBitmapData = malloc((BMP_VRAM_SIZE * 4) + 0x100);
    if(pBitmapData == NULL) {
        free(pNewLayer); // cleanup
        return NULL;
    }

    // Align to 0x100 and use uncacheable region.
    // This is expected by some Zico functions.
    pBitmapData = UNCACHEABLE((uint8_t*)((((uintptr_t)pBitmapData + 0x100) >> 8) << 8));
#endif

    // fill MARV data
    pNewLayer->signature    = 0x5652414D;  // MARV
    pNewLayer->bitmap_data  = pBitmapData;
    pNewLayer->opacity_data = 0x0;
    pNewLayer->flags        = XIMR_FLAGS_LAYER_RGBA; // see compositor.h
#ifdef CONFIG_DIGIC_X
    extern uint64_t MemifWindow_GetIBusAddress(uint8_t* buf);
    pNewLayer->memif_1      = 0xFFFFFFFF;   // no idea
    pNewLayer->ibus_addr    = MemifWindow_GetIBusAddress(CACHEABLE(pBitmapData));
#endif
    pNewLayer->width        = (uint32_t)bmp_w;
    pNewLayer->height       = (uint32_t)bmp_h;
    // Probably pmem is not needed. No issues observed so far.
    pNewLayer->pmem         = 0x0;

    DryosDebugMsg(0, 15, "MARV 0x%08x, bitmap_data 0x%08x", pNewLayer, pBitmapData);

    return pNewLayer;
}

#ifdef CONFIG_COMPOSITOR_XCM
/**
 * Implementation specific to models with Ximr Context Maker (XCM)
 */

#if !defined(CONFIG_COMPOSITOR_XCM_V1) && !defined(CONFIG_COMPOSITOR_XCM_V2)
#error "CONFIG_COMPOSITOR_XCM enabled, but no XCM type was defined!"
#endif

#if defined(CONFIG_DIGIC_X) && !defined(CONFIG_COMPOSITOR_LAYER_MEMORY)
#error XCM is not yet implemented for DIGIC_X, see compositor.c for details!
#endif
/*
 * Digic X uses the new "IBus" stuff for some kind of memory banking.
 * Ximr requires buffers to be "on specific ibus", otherwise camera asserts:
 * R6, a layer in ML's heap (DRAM channel 1): ASSERT MemifArbiter.c:133 in
 * CtrlSrv at Canon's next transfer. Canon's GUI surfaces are on channel 2.
 * So the platform provides the memory (CONFIG_COMPOSITOR_LAYER_MEMORY).
 */

#ifdef CONFIG_COMPOSITOR_XCM_V1
/*
 * Structures specific to EOS R / PowerShot SX740
 * XCM_SetSourceSurface(), XCM_SetSourceArea(), XOC_SetLayerEnable() calls are
 * done on each redraw (in refreshVrmsSurface() ) based on structures below.
 *
 * VMIX_Layers        List of *MARV for all existing layers
 * VMIX_LayersEnable  Controls if layer with given ID is displayed or not.
 */
extern struct MARV *VMIX_Layers[XIMR_MAX_LAYERS];
#ifdef CONFIG_R
extern uint32_t VMIX_LayersEnable[XIMR_MAX_LAYERS]; // R only, DNE on SX740
#endif // CONFIG_R
#endif // CONFIG_COMPOSITOR_XCM_V1

#ifdef CONFIG_COMPOSITOR_XCM_V2
/*
 * Pure XCM API is used
 */
extern uint32_t XCM_SetSourceSurface(void * pXCM, uint layer, struct MARV * pMARV);
extern uint32_t XCM_SetSourceArea(void * pXCM, uint layer, uint16_t srcX, uint16_t srcY, uint16_t srcW, uint16_t srcH);
#ifndef CONFIG_DIGIC_X
extern uint32_t XOC_SetLayerEnable(int p1, int p2, uint layer, int p4);
#endif
#endif // CONFIG_COMPOSITOR_XCM_V2

#ifdef XCM_SOURCE_AREA
extern uint32_t XCM_MakeContext(void * pXCM);
/* our layer was set up: the Ximr contexts need a rebuild (compositor_layer_follow) */
static volatile int xcm_changed = 0;
#endif

/*
 * CONFIG_COMPOSITOR_XCM_V2 models use a single array of structures, and won't
 * override settings of the layers that we've created.
 * Left for reference only:
 *
 * struct RENDERER_LayerMedatata
 * {
 *   struct MARV* pMARV;  // pointer to layer MARV
 *    uint32_t w;   // layer width
 *    uint32_t h;   // layer height
 * };
 * extern struct RENDERER_LayerMedatata RENDERER_LayersMetadata[XIMR_MAX_LAYERS];
 *
 * ======
 *
 * On models since 850D(?), XCM_SetColorMatrixType() was added to XCM API.
 * extern uint32_t XCM_SetColorMatrixType(void * pXCM, uint layer, uint matrixType);
 * As tested on 850D: matrixType 0, 1, 2
 * 0: RGB->BT709FULL
 * 1: RGB->BT709VIDEO
 * 2: RGB->BT709FULL (?!) WINSYS_getMixColorMatrixIndex supports only 0-1
 *
 * Since XCM defaults to 0 on a new layer, we ommit this call.
 */

/*
 * Create a new VRAM (MARV) structure, alloc buffer for VRAM.
 * Call compositor to enable newly created layer.
 */
int compositor_layer_setup()
{
    // So far it seems that default GUI layer is always 0
    int newLayerID = 0;

    // Find first available, non used layer slot
    while( newLayerID < XIMR_MAX_LAYERS 
      && XCM_GetSourceSurface(_pXCM, newLayerID) != NULL)
    {
        newLayerID++;
    }

    DryosDebugMsg(0, 15, "Found %d layers", newLayerID);
    if(newLayerID >= XIMR_MAX_LAYERS)
    {
        DryosDebugMsg(0, 15, "Too many layers: %d/%d, aborting!",
                newLayerID, XIMR_MAX_LAYERS);
        return 1;
    }

    // compute our layer size
    uint32_t bmp_w = BMP_W_PLUS - BMP_W_MINUS;
    uint32_t bmp_h = BMP_H_PLUS - BMP_H_MINUS;

    // create layer
    pNewLayer = _compositor_create_layer(bmp_w, bmp_h);
    if(pNewLayer == NULL){
        DryosDebugMsg(0, 15, "Failed to create a new layer. Falling back to _rgb_vram_info");
        return 1;
    }
    /*
     * The code below seems to be R specific. RP/R6 seems to use single struct
     * for that.
     */

#ifdef CONFIG_COMPOSITOR_XCM_V1
    VMIX_Layers[newLayerID] = pNewLayer;
#ifdef CONFIG_R
    VMIX_LayersEnable[newLayerID] = 1;
#endif // CONFIG_R
#endif // CONFIG_COMPOSITOR_XCM_V1

#ifdef CONFIG_COMPOSITOR_XCM_V2
    XCM_SetSourceSurface(_pXCM, newLayerID, pNewLayer);
    XCM_SetSourceArea(_pXCM, newLayerID, -BMP_W_MINUS, -BMP_H_MINUS, BMP_W_PLUS + BMP_W_MINUS, BMP_H_PLUS + BMP_H_MINUS);
#ifndef CONFIG_DIGIC_X
    XOC_SetLayerEnable(0, 0, newLayerID, 1); // seems layer is enabled by default
#endif
    // R6: XOC_SetLayerEnable (0xE019E6E8) takes the output chunk, and its
    // layer mask is 0xFFFFFFFF (all layers on, seen on camera)
#endif // CONFIG_COMPOSITOR_XCM_V2

    // save rgb_vram_info as last step, in case something above fails.
    rgb_vram_info   = pNewLayer;
    _rgb_vram_layer_id = newLayerID;
#ifdef XCM_SOURCE_AREA
    xcm_changed = 1;
#endif

    // erase buffer and force redraw
    rgba_buffer_clear();
    return 0;
}

#ifdef XCM_SOURCE_AREA
/*
 * Canon moves its GUI layer inside its canvas at each screen change (R6:
 * LCD, EVF and HDMI use different parts of it), and the area set above
 * only fits the LCD. Keep our layer over the same part of the screen:
 * our pixel (0,0) is ML's (BMP_W_MINUS, BMP_H_MINUS), Canon's canvas pixel
 * for ML's (0,0) is (COMPOSITOR_CANVAS_X0, COMPOSITOR_CANVAS_Y0).
 * apply = 0: only tell whether ours differs, or the layer is new (1);
 * apply = 1: set it and rebuild the Ximr contexts (XCM_MakeContext, as
 * Canon does before its own XimrExe), under winsys_sem: refresh_yuv_from_rgb,
 * before XimrExe. ML's XimrExe alone reuses the old context.
 */
int compositor_layer_follow(int apply)
{
    if (_rgb_vram_layer_id == CANON_GUI_LAYER_ID) return 0;
    int changed = xcm_changed;

    volatile uint16_t *canon = XCM_SOURCE_AREA(_pXCM, CANON_GUI_LAYER_ID);
    volatile uint16_t *ours  = XCM_SOURCE_AREA(_pXCM, _rgb_vram_layer_id);
    int x = canon[0] - (COMPOSITOR_CANVAS_X0 + BMP_W_MINUS);
    int y = canon[1] - (COMPOSITOR_CANVAS_Y0 + BMP_H_MINUS);
    int w = canon[2], h = canon[3];
    if (w <= 0 || h <= 0) return 0;

    // Canon's area may be wider than our layer (R6: HDMI 4096, the whole
    // canvas): show what we have, slightly stretched
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    w = MIN(w, BMP_W_PLUS - BMP_W_MINUS - x);
    h = MIN(h, BMP_H_PLUS - BMP_H_MINUS - y);

    if (ours[0] != x || ours[1] != y || ours[2] != w || ours[3] != h)
    {
        if (apply) XCM_SetSourceArea(_pXCM, _rgb_vram_layer_id, x, y, w, h);
        changed = 1;
    }
    if (changed && apply)
    {
        XCM_MakeContext(_pXCM);
        xcm_changed = 0;
    }
    return changed;
}
#endif

/*
// TODO: Write implementationf for pure Ximr, if we ever want it.
#elif defined(CONFIG_COMPOSITOR_XIMR)
*/
#endif // CONFIG_COMPOSITOR_XCM

#endif // CONFIG_COMPOSITOR_DEDICATED_LAYER
