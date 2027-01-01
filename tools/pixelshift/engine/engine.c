/** \file
 * Pixel shift merge in the browser: the glue around ps_core (MIT, see ps_core/LICENSE) and the
 * finishing steps. Freestanding WebAssembly, no libc; the page's workers (site/worker.js) call it.
 *
 * 1. e_start, e_frame x n, e_align, e_merge: ps_core aligns the photos on each other and merges
 *    their RAW samples into a picture twice as wide and high (linear camera RGB, no demosaic).
 *    Each worker merges its own bands of rows, all of them from the same alignment.
 * 2. e_finish: one tile of that picture at a time. Red and blue are brought over green (the
 *    lens's lateral colour), the blur of pixel and lens is undone (Richardson-Lucy), and the
 *    tile is reduced to the size asked.
 */

#include "ps_core.h"
#include "ps_fixed.h"

#define EXPORT(name)    __attribute__((export_name(#name))) name
#define IMPORT(name)    __attribute__((import_module("env"), import_name(#name)))

IMPORT(read_rows) int js_read_rows(unsigned frame, int y, unsigned rows, uint16_t * dst);
IMPORT(emit_rows) int js_emit_rows(uint32_t y, uint32_t rows, const uint16_t * rgb);
IMPORT(progress)  void js_progress(unsigned permille);

/* the compiler may call these by itself */
void * memset(void * d, int c, size_t n) { uint8_t * p = d; while (n--) *p++ = (uint8_t) c; return d; }
void * memcpy(void * d, const void * s, size_t n) { uint8_t * p = d; const uint8_t * q = s; while (n--) *p++ = *q++; return d; }

/* ------------------------------------------------------------------ memory */

extern uint8_t __heap_base;
static uintptr_t heap_top;

/* never freed one by one: e_reset() gives it all back */
uint32_t EXPORT(e_alloc)(uint32_t bytes)
{
    if (!heap_top) heap_top = ((uintptr_t) &__heap_base + 63) & ~(uintptr_t) 63;
    uintptr_t p = heap_top, end = p + ((bytes + 63u) & ~63u);
    uintptr_t have = (uintptr_t) __builtin_wasm_memory_size(0) << 16;
    if (end < p) return 0;
    if (end > have && __builtin_wasm_memory_grow(0, (end - have + 0xFFFF) >> 16) == (size_t) -1) return 0;
    heap_top = end;
    return (uint32_t) p;
}

void EXPORT(e_reset)(void)
{
    heap_top = 0;
}

/* ------------------------------------------------------------------- merge */

static ps_job job;
static ps_params params;
static ps_frame_info info[PS_MAX_FRAMES];
static ps_profile profile;
static ps_arena arena;

static int read_rows(void * ctx, unsigned f, int y, unsigned n, uint16_t * d) { (void) ctx; return js_read_rows(f, y, n, d); }
static int emit_rows(void * ctx, uint32_t y, uint32_t n, const uint16_t * p) { (void) ctx; return js_emit_rows(y, n, p); }
static uint32_t ticks(void * ctx) { (void) ctx; return 0; }
static int cancelled(void * ctx) { (void) ctx; return 0; }
static void progress(void * ctx, unsigned p) { (void) ctx; js_progress(p); }
static void yield(void * ctx) { (void) ctx; }

/* alg: enum ps_algorithm; ADAPTIVE leaves out what moved between the photos */
void EXPORT(e_start)(unsigned frames, int alg)
{
    ps_zero(&job, sizeof(job));
    ps_zero(&profile, sizeof(profile));
    ps_params_default(&params, (enum ps_algorithm) alg, 2);
    job.params = &params;
    job.frames = frames;
    job.info = info;
    job.source.read_rows = read_rows;
    job.sink.emit_rows = emit_rows;
    job.hal.ticks_us = ticks;
    job.hal.cancelled = cancelled;
    job.hal.progress = progress;
    job.hal.yield = yield;
    job.profile = &profile;
    job.arena = &arena;
}

/* w, h: the whole RAW; left, top, cw, ch: the picture in it. White balance as multipliers x 1024 */
void EXPORT(e_frame)(unsigned n, uint32_t w, uint32_t h, uint32_t left, uint32_t top, uint32_t cw, uint32_t ch,
                     uint32_t black, uint32_t white, uint32_t wr, uint32_t wb, uint32_t iso, uint32_t exp_us)
{
    if (n >= PS_MAX_FRAMES) return;
    ps_frame_info * f = &info[n];
    ps_zero(f, sizeof(*f));
    f->raw_width = w; f->raw_height = h;
    f->left = left; f->top = top; f->width = cw; f->height = ch;
    for (int i = 0; i < 4; i++) f->black[i] = (uint16_t) black;
    f->white = (uint16_t) white;
    f->wb_q10[0] = wr; f->wb_q10[1] = f->wb_q10[2] = 1024; f->wb_q10[3] = wb;
    f->iso = iso;
    f->exposure_num = exp_us; f->exposure_den = 1000000;
    f->orientation = 1;
}

/* enum ps_status */
int EXPORT(e_align)(void)
{
    size_t need = ps_job_memory(&params, job.frames, info);
    if (!need) return PS_ERR_ARGS;
    uint32_t mem = e_alloc((uint32_t) need);
    if (!mem) return PS_ERR_MEMORY;
    ps_arena_init(&arena, (void *) (uintptr_t) mem, need);
    int rc = ps_job_prepare(&job);
    return rc ? rc : ps_align(&job);
}

/* what the alignment found for one photo: 0 = used, 1, 2 = shift x, y in RAW pixels x 256,
 * 3 = the largest difference of the shift over the frame, x 256 */
int EXPORT(e_field)(unsigned n, int what)
{
    const ps_field * f = &job.field[n];
    return what == 0 ? f->valid : what == 1 ? f->affine_q16[4] : what == 2 ? f->affine_q16[5] : (int) f->spread_q8;
}

/* the bands first, first + step, first + 2 step... */
int EXPORT(e_merge)(unsigned first, unsigned step)
{
    job.band_first = first;
    job.band_step = step;
    return ps_merge(&job);
}

/* ------------------------------------------------------------------ finish */

#define MAX_TILE 768            /* margins included */
#define GAUSS_R  6

static float gk[GAUSS_R + 1];

/* rows first, then columns; the edges repeat */
static void gauss(const float * restrict s, float * restrict d, float * restrict t, int w, int h)
{
    for (int y = 0; y < h; y++)
    {
        float line[MAX_TILE + 2 * GAUSS_R];
        const float * p = s + y * w;
        for (int x = 0; x < GAUSS_R; x++) { line[x] = p[0]; line[GAUSS_R + w + x] = p[w - 1]; }
        for (int x = 0; x < w; x++) line[GAUSS_R + x] = p[x];
        float * restrict o = t + y * w;
        for (int x = 0; x < w; x++) o[x] = line[GAUSS_R + x] * gk[0];
        for (int k = 1; k <= GAUSS_R; k++)
        {
            const float g = gk[k], * a = line + GAUSS_R - k, * b = line + GAUSS_R + k;
            for (int x = 0; x < w; x++) o[x] += g * (a[x] + b[x]);
        }
    }
    for (int y = 0; y < h; y++)
    {
        float * restrict o = d + y * w;
        const float * c = t + y * w;
        for (int x = 0; x < w; x++) o[x] = c[x] * gk[0];
        for (int k = 1; k <= GAUSS_R; k++)
        {
            const float g = gk[k];
            const float * a = t + (y - k < 0 ? 0 : y - k) * w, * b = t + (y + k >= h ? h - 1 : y + k) * w;
            for (int x = 0; x < w; x++) o[x] += g * (a[x] + b[x]);
        }
    }
}

static float fabsf_(float a) { return a < 0 ? -a : a; }

/* cubic (Catmull-Rom), position in pixels, edges repeated */
static float cubic(const uint16_t * p, int w, int h, float y, float x)
{
    y = y < 0 ? 0 : y > h - 1 ? h - 1 : y;
    x = x < 0 ? 0 : x > w - 1 ? w - 1 : x;
    int iy = (int) y, ix = (int) x;
    float fy = y - iy, fx = x - ix, wy[4], wx[4], s = 0;
#define CR(W, f) W[0] = ((-.5f * f + 1.f) * f - .5f) * f; W[1] = (1.5f * f - 2.5f) * f * f + 1.f; \
                 W[2] = ((-1.5f * f + 2.f) * f + .5f) * f; W[3] = (.5f * f - .5f) * f * f
    CR(wy, fy); CR(wx, fx);
    for (int j = 0; j < 4; j++)
    {
        int yy = iy + j - 1; yy = yy < 0 ? 0 : yy >= h ? h - 1 : yy;
        float r = 0;
        for (int i = 0; i < 4; i++)
        {
            int xx = ix + i - 1; xx = xx < 0 ? 0 : xx >= w ? w - 1 : xx;
            r += wx[i] * p[(yy * w + xx) * 3];
        }
        s += wy[j] * r;
    }
    return s;
}

/* One tile. src: w x h pixels of the big picture (u16 RGB) whose first one is (x0, y0) of fw x fh.
 * out: the pixels ox .. ox + ow, oy .. oy + oh of the finished picture, `ratio` times smaller.
 * weights: for each output column then row, its first source pixel and `taps` weights (float),
 * made by the page (picture.js). gauss_k: GAUSS_R + 1 weights, n steps of Richardson-Lucy, each
 * from a point ahead in the direction of the last one: 13 of them do what 36 plain ones do.
 * The blur is one Gaussian for the square pixel, the lens and the merge together.
 * ca: red c1, c3, blue c1, c3: outward shift in RAW pixels = c1 r + c3 r^3 / 1e6 */
int EXPORT(e_finish)(const uint16_t * src, int w, int h, int x0, int y0, int fw, int fh, uint16_t * out, int ow, int oh,
                     const int * first, const float * weights, int taps, const float * gauss_k, int n, const float * ca)
{
    static float a[MAX_TILE * MAX_TILE], v[MAX_TILE * MAX_TILE], b[MAX_TILE * MAX_TILE], r[MAX_TILE * MAX_TILE], t[MAX_TILE * MAX_TILE],
                 u[MAX_TILE * MAX_TILE];
    if (w > MAX_TILE || h > MAX_TILE || w < 8 || h < 8) return 1;
    for (int i = 0; i <= GAUSS_R; i++) gk[i] = gauss_k[i];
    const int size = w * h;

    for (int c = 0; c < 3; c++)
    {
        const float c1 = c == 1 ? 0 : ca[c], c3 = c == 1 ? 0 : ca[c + 1];
        if (fabsf_(c1) + fabsf_(c3) < 1e-7f)
        {
            for (int i = 0; i < size; i++) a[i] = src[i * 3 + c];
        }
        else for (int y = 0; y < h; y++)
        {
            /* from the centre, in RAW pixels (two of these to one of those) */
            const float ry = (y0 + y + .5f - fh * .5f) * .5f;
            for (int x = 0; x < w; x++)
            {
                const float rx = (x0 + x + .5f - fw * .5f) * .5f;
                const float q = c1 + c3 * (rx * rx + ry * ry) * 1e-6f;
                a[y * w + x] = cubic(src + c, w, h, y + 2 * q * ry, x + 2 * q * rx);
            }
        }
        for (int i = 0; i < size; i++) { a[i] = a[i] < 4 ? 4 : a[i]; v[i] = u[i] = a[i]; }

        for (int k = 0; k < n; k++)
        {
            /* u: the step before; then it holds this step's starting point */
            float m = k < 2 ? 0 : (float) (k - 1) / (k + 2);
            m = m > .9f ? .9f : m;
            for (int i = 0; i < size; i++)
            {
                const float z = v[i] + m * (v[i] - u[i]);
                u[i] = v[i];
                v[i] = z < 4 ? 4 : z;
            }
            gauss(v, b, t, w, h);
            for (int i = 0; i < size; i++) r[i] = a[i] / (b[i] < 4 ? 4 : b[i]);
            gauss(r, b, t, w, h);
            for (int i = 0; i < size; i++) { const float z = v[i] * b[i]; v[i] = z < 4 ? 4 : z; }
        }

        /* down to the size asked: columns, then rows */
        for (int y = 0; y < h; y++)
            for (int x = 0; x < ow; x++)
            {
                const float * k = weights + x * taps, * p = v + y * w + first[x];
                float s = 0;
                for (int i = 0; i < taps; i++) s += k[i] * p[i];
                t[y * ow + x] = s;
            }
        for (int y = 0; y < oh; y++)
        {
            const float * k = weights + (ow + y) * taps, * p = t + first[ow + y] * ow;
            for (int x = 0; x < ow; x++) b[x] = 0;
            for (int i = 0; i < taps; i++)
                for (int x = 0; x < ow; x++) b[x] += k[i] * p[i * ow + x];
            uint16_t * o = out + (size_t) y * ow * 3 + c;
            for (int x = 0; x < ow; x++) { const float z = b[x] + .5f; o[x * 3] = z <= 0 ? 0 : z >= 65535 ? 65535 : (uint16_t) z; }
        }
    }
    return 0;
}
