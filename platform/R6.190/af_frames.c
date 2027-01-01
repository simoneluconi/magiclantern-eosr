/** \file
 * R6.190: Canon's AF frames and touch on a LiveView wider than Canon's 4K UHD.
 *
 * An AF point is a position in the 5128x3420 sensor pixels that Canon's 4K UHD uses (3:2,
 * centred on the 5472x3648 sensor), also with 4K DCI and the open gate, which show the whole
 * width. Canon draws it on the window of the 16:9 movie picture (LV_DISP_WIN_MOVIE_RECORDS),
 * stretched to 3:2 (0xE074C774), and turns a touch into a point as if those 5128 columns
 * filled the screen (0xE074E9CC). On a wider picture both are up to 3% off at the sides, the
 * same way: the frame is under the finger, and the focus is beside it.
 *
 * Two hooks, in a module's own patch set (lv_af_patches), do what Canon's code did until the
 * module says how much its picture shows (lv_af_frames):
 *  - where Canon copies the window for the AF frames (0xE06C2678, at each display setup) they
 *    get the part of the shown picture that holds the 5128x3420
 *  - a touch is moved by the same ratio
 * Both only compute, and run in Canon's LiveView and GUI tasks.
 */

#include "dryos.h"
#include "patch.h"
#include "bmp.h"

#define AF_COLS   5128
#define AF_ROWS   3420

#define AF_WIN_ADDR    0xE06C2678       /* r0 = the window record, sp + 4 = the copy */
#define AF_TOUCH_ADDR  0xE074E9CC       /* (720, 480, 5128, 3420, &x, &y) */
#define AF_TOUCH_FLICK 0xE05C7667       /* returns here: a distance in the magnified view */

/* one window record (LV_DISP_WIN_TABLE), and Canon's copy of it */
struct af_rec { uint32_t panel_w, panel_h, buf[2], area[2], win_w, win_h, off[2], pos_x, pos_y; };
struct af_win { uint32_t panel_w, panel_h; int32_t x, y, w, h; };

static volatile int af_cols;            /* sensor columns in the shown picture, 0 = Canon's own */
static volatile int af_frame;           /* shown through the 3:2 records, not the movie ones */

/* A module's LiveView shows "cols" sensor columns across its picture. frame = 1: through
 * LV_DISP_WIN_FRAME_RECORDS (open gate), 0: the movie ones (4K DCI). cols 0: Canon's values.
 * Read at the next display setup; the touch, at once */
void lv_af_frames(int cols, int frame)
{
    af_frame = frame;
    af_cols = cols;
}

/* returns r: if the patch goes while this runs, Canon's code goes on right behind the call */
static const struct af_rec * __attribute__((used)) af_win_copy(const struct af_rec * r, struct af_win * o)
{
    static const uint8_t movie[] = LV_DISP_WIN_MOVIE_RECORDS, shown[] = LV_DISP_WIN_FRAME_RECORDS;
    const struct af_rec * t = (const struct af_rec *) LV_DISP_WIN_TABLE;
    int cols = af_cols;

    *o = (struct af_win) { r->panel_w, r->panel_h, r->pos_x, r->pos_y, r->win_w, r->win_h };
    if (!cols) return r;
    for (int i = 0; i < COUNT(movie); i++)
    {
        if (r != &t[movie[i]]) continue;
        /* the picture on this output: the same output's 3:2 record for the open gate */
        const struct af_rec * p = af_frame ? &t[shown[i]] : r;
        int w = ((int) p->win_w * AF_COLS + cols / 2) / cols;
        int h = (w * AF_ROWS + AF_COLS / 2) / AF_COLS;
        o->x = (int) p->pos_x + ((int) p->win_w - w) / 2;
        o->y = (int) p->pos_y + ((int) p->win_h - h) / 2;
        o->w = w;
        o->h = h;
        break;
    }
    return r;
}

/* size = {720, 480}: the touch position of a finger, on a screen whose width shows the whole
 * sensor. Not a distance, and not the drawing, which comes here with other sizes */
static void __attribute__((used)) af_touch(int * size, int * x, int * y, uint32_t back)
{
    if (!af_cols || size[0] != 720 || size[1] != 480 || back == AF_TOUCH_FLICK) return;
    /* (x - 360) * 16/15 + 360, as x' of 1350; y the same */
    *x = COERCE(2 * *x - 45, 0, 1350);
    *y = COERCE(2 * *y - 30, 0, 900);
    size[0] = 1350;
    size[1] = 900;
}

#define AF_STR2(x) #x
#define AF_STR(x) AF_STR2(x)

extern void af_touch_hook(void);

asm(
    ".pushsection .text\n"
    ".syntax unified\n"
    ".thumb\n"
    ".align 2\n"
    ".global af_touch_hook\n"
    ".type af_touch_hook, %function\n"
    ".thumb_func\n"
    "af_touch_hook:\n"
    "    push    {r0, r1, r2, r3, ip, lr}\n"
    "    mov     r0, sp\n"
    "    ldrd    r1, r2, [sp, #24]\n"
    "    mov     r3, lr\n"
    "    ldr.w   ip, =af_touch\n"
    "    blx     ip\n"
    "    pop     {r0, r1, r2, r3, ip, lr}\n"
    "    push.w  {r0-r8, r9, r10, r11, lr}\n"   /* Canon's 8 bytes */
    "    mov     r4, r1\n"
    "    sub     sp, #4\n"
    "    ldr.w   pc, =" AF_STR(AF_TOUCH_ADDR) " + 8 + 1\n"
    ".ltorg\n"
    ".size af_touch_hook, . - af_touch_hook\n"
    ".popsection\n"
);

/* Canon's words, and ours: the jump to af_win_copy(r0, sp + 4) with its address behind it */
static const uint32_t af_win_old[4] = { 0x27016801, 0x68419101, 0x6A819102, 0x6AC19103 };
static const uint32_t af_win_new[4] =
{
    0xA9014B02,                         /* ldr r3, [pc, #8]; add r1, sp, #4 */
    0x27014798,                         /* blx r3; movs r7, #1 (as Canon's) */
    0xBF00E009,                         /* b 0xE06C2696; nop */
    (uint32_t) af_win_copy,
};
static const uint32_t af_touch_old[2] = { 0x4FFFE92D, 0xB081460C };
static const uint32_t af_touch_new[2] = { 0xF000F8DF, (uint32_t) af_touch_hook };   /* ldr.w pc, [pc, #0] */

/* the patches, for a module to apply and remove with its own. Returns their number (2) */
int lv_af_patches(struct patch * p)
{
    p[0] = (struct patch) { .addr = (uint8_t *) AF_WIN_ADDR, .old_values = (uint8_t *) af_win_old,
                            .new_values = (uint8_t *) af_win_new, .size = sizeof(af_win_new),
                            .is_instruction = 1, .description = "AF frames: picture wider than UHD" };
    p[1] = (struct patch) { .addr = (uint8_t *) AF_TOUCH_ADDR, .old_values = (uint8_t *) af_touch_old,
                            .new_values = (uint8_t *) af_touch_new, .size = sizeof(af_touch_new),
                            .is_instruction = 1, .description = "AF touch: picture wider than UHD" };
    return 2;
}
