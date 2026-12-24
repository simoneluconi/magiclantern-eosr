/* BMP screenshots */

#include "dryos.h"
#include "bmp.h"
#include "imgconv.h"
#include "beep.h"
#include "screenshot.h"

#ifdef FEATURE_SCREENSHOT

/* The image is the 720x480 BMP area; todo: support HDMI resolutions? */
#define SHOT_W 720
#define SHOT_H 480

/* The file is written in strips of rows from a small DMA buffer, as it is
 * converted, not from an image-sized one: two 1 MB blocks (image and file
 * buffer) may not be free when Canon's pool is shared with ML's large buffers
 * (CONFIG_MEMORY_SHOOT_MALLOC_NOT_WORKING), and taking them can starve Canon. */
#define SHOT_STRIP_ROWS 16

/* 24-bit BMP, rows padded to a multiple of 4 bytes */
static uint32_t bmp_row_bytes(uint32_t width)
{
    return (width * 3 + 3) & ~3u;
}

static void put_le32(uint8_t * p, uint32_t v)
{
    p[0] = v & 0xff;
    p[1] = (v >> 8) & 0xff;
    p[2] = (v >> 16) & 0xff;
    p[3] = (v >> 24) & 0xff;
}

/* the 54-byte file and image header of a 24-bit BMP stored top row first;
 * written as bytes (endianness, unaligned access) */
static void bmp_header(uint8_t * h, uint32_t width, uint32_t height)
{
    // working from:
    // https://cdn.hackaday.io/files/274271173436768/Simplified%20Windows%20BMP%20Bitmap%20File%20Format%20Specification.htm
    memset(h, 0, 54);
    h[0] = 'B';
    h[1] = 'M';
    put_le32(h + 2, 54 + height * bmp_row_bytes(width));   // file size
    put_le32(h + 10, 54);                                   // image data offset
    put_le32(h + 14, 40);                                   // image header size
    put_le32(h + 18, width);
    // BMP data is stored from bottom row to top; a negative height
    // stores it top row first
    put_le32(h + 22, -height);
    h[26] = 1;                                              // planes
    h[28] = 24;                                             // bpp
    // compression, image size, x / y pixels per meter, colours used,
    // important colours: all 0
}

/* What a screenshot reads: ML's overlay and Canon's LV image. The copies are
 * taken quickly to minimize motion artifacts (tearing); without memory for a
 * copy, the live buffer is read instead. */
struct shot_src
{
    const uint8_t * bmp_copy;   /* SHOT_W x SHOT_H, or NULL: read bvram */
    const uint8_t * bvram;
    const uint32_t * yuv;       /* vram_lv layout, or NULL */
    int save_bmp;
};

static inline int shot_bmp_pixel(const struct shot_src * s, int x, int y)
{
    return s->bmp_copy ? s->bmp_copy[x + y * SHOT_W] : s->bvram[BM(x,y)];
}

#ifdef CONFIG_DIGIC_45
/* row y of the image, in file order (B, G, R) */
static void shot_row(uint8_t * out, int y, const struct shot_src * s)
{
    for (int x = 0; x < SHOT_W; x++)
    {
        int p = 0;
        uint8_t Y = 0; int8_t U = 0; int8_t V = 0;
        uint32_t pal = 0; uint8_t opacity = 0;

        if (s->save_bmp)
        {
            /* get pixel at (x,y) */
            p = shot_bmp_pixel(s, x, y);

            /* get palette entry (including our DIGIC pokes, if any) */
            pal = shamem_read(LCD_Palette[3*p]);
            if (!pal)
                pal = LCD_Palette[3*p + 2];
            opacity = (pal >> 24) & 0xFF;
            Y = (pal >> 16) & 0xFF;
            U = (pal >>  8) & 0xFF;
            V = (pal >>  0) & 0xFF;
        }
        else
        {
            /* don't save BMP overlay => just pretend the entire palette is transparent */
            pal = 0x00FF0000;
        }

        uint32_t uyvy = 0;
        int lv_row = s->yuv && BM2LV_Y(y) >= 0 && BM2LV_Y(y) < vram_lv.height
                            && BM2LV_X(x) >= 0 && BM2LV_X(x) < vram_lv.width;

        /* handle transparency (incomplete, needs more reverse engineering) */
        if (pal == 0x00FF0000) /* fully transparent */
        {
            if (lv_row)
            {
                uyvy = yuv422_get_pixel((uint32_t *) s->yuv, BM2LV(x,y)/2);
            }
            Y = UYVY_GET_AVG_Y(uyvy);
            U = UYVY_GET_U(uyvy);
            V = UYVY_GET_V(uyvy);
        }
        else if (opacity == 0 || opacity == 1)  /* semi-transparent? */
        {
            if (lv_row)
            {
                uyvy = yuv422_get_pixel((uint32_t *) s->yuv, BM2LV(x,y)/2);
            }
            uint8_t Y2 = UYVY_GET_AVG_Y(uyvy);
            int8_t U2 = UYVY_GET_U(uyvy);
            int8_t V2 = UYVY_GET_V(uyvy);

            Y = ((int)Y + (int)Y2) / 2;
            U = ((int)U + (int)U2) / 2;
            V = ((int)V + (int)V2) / 2;
        }
        /* other transparency codes? */

        /* convert to RGB */
        int R,G,B;
        yuv2rgb(Y, U, V, &R, &G, &B);

        *out++ = B;
        *out++ = G;
        *out++ = R;
    }
}
#elif defined(CONFIG_DIGIC_678X)
/* row y of the image, in file order */
static void shot_row(uint8_t * out, int y, const struct shot_src * s)
{
    for (int x = 0; x < SHOT_W; x++)
    {
        int p = 0;
        uint8_t Y = 0; int8_t U = 0; int8_t V = 0;
        int R, G, B, A;
        uint32_t colour;

        // "save_bmp" means save ML drawn elements,
        // "yuv" means Canon Liveview elements.
        if (s->save_bmp)
        {
            /* get pixel at (x,y) */
            p = shot_bmp_pixel(s, x, y);

            colour = indexed2rgb(p);
            R = colour & 0xff;
            G = (colour & 0xff00) >> 0x8;
            B = (colour & 0xff0000) >> 0x10;
            A = (colour & 0xff000000) >> 0x18;
        }
        else
        {
            // don't save BMP overlay => force pixel transparent
            A = 0x00;
        }

        uint32_t uyvy = 0;
        if (A == 0x00) // ML pixel transparent, consider drawing Canon pixel
        {
            // the LV image may cover only part of ML's LV area
            // (CONFIG_FACEYUV_LV, movie mode: the 16:9 band); black outside
            if (s->yuv && BM2LV_Y(y) >= 0 && BM2LV_Y(y) < vram_lv.height
                       && BM2LV_X(x) >= 0 && BM2LV_X(x) < vram_lv.width)
            {
                uyvy = yuv422_get_pixel((uint32_t *) s->yuv, BM2LV(x,y)/2);
            }
            Y = UYVY_GET_AVG_Y(uyvy);
            U = UYVY_GET_U(uyvy);
            V = UYVY_GET_V(uyvy);
            yuv2rgb(Y, U, V, &B, &G, &R);
        }
        // same byte order as the full-image buffer this replaces
        *out++ = R;
        *out++ = G;
        *out++ = B;
    }
}
#else
    #error "Expected Digic 4-X inclusive"
#endif // Digic version checks

int take_screenshot( char* filename, uint32_t mode )
{
    /* image buffers */
    uint8_t *bmp_copy = NULL;
    uint32_t *yuv_copy = NULL;
    uint8_t *strip = NULL;
    FILE *f = NULL;
    char path[100];
    int ok = 0;
    const char * why = "not enough memory";

    beep();
    info_led_on();

    /* what to save? */
    int save_bmp = mode & SCREENSHOT_BMP;
    int save_yuv = mode & SCREENSHOT_YUV;

    uint8_t *bvram = bmp_vram();
    uint8_t *lvram = NULL;
    struct vram_info *vram_info = get_yuv422_vram();
    if (vram_info != NULL)
        lvram = vram_info->vram;
#ifdef CONFIG_DIGIC_678X // SJE FIXME confirmed on 7 and 8 only
    if (YUV422_LV_BUFFER_DISPLAY_ADDR == 0x01000000) // indicates uninit buffer
        lvram = NULL;
#endif

    if (!lvram)
    {
        /* can we save the YUV buffer? (it might be uninitialized, e.g. in photo mode before going to LV) */
        save_yuv = 0;
    }
    if (save_bmp && !bvram)
    {
        save_bmp = 0;
    }

    struct shot_src src = { .save_bmp = save_bmp, .bvram = bvram };

    /* do a fast temporary copy of the VRAMs to minimize motion artifacts (tearing) */
    if (save_yuv)
    {
        /* the whole LV image: height rows of pitch bytes */
        uint32_t yuv_size = vram_lv.height * vram_lv.pitch;
        yuv_copy = tmp_malloc(yuv_size);
        if (yuv_copy)
            memcpy(yuv_copy, lvram, yuv_size);
        src.yuv = yuv_copy ? yuv_copy : (uint32_t *) lvram;
    }

    if (save_bmp)
    {
        bmp_copy = tmp_malloc(SHOT_W * SHOT_H);
        if (bmp_copy)
        {
            for (int y = 0; y < SHOT_H; y++)
            {
                memcpy(bmp_copy + y * SHOT_W, &bvram[BM(0,y)], SHOT_W);
            }
            src.bmp_copy = bmp_copy;
        }
    }

    /* output buffer: one strip of rows (DMA memory, for the card) */
    const uint32_t row_bytes = bmp_row_bytes(SHOT_W);
    /* fewer rows if the DMA pool is fragmented (R6: 16 rows need 34 KB
     * in one piece, more than is left after many LCD <-> EVF switches) */
    int strip_rows = SHOT_STRIP_ROWS;
    strip = fio_malloc(strip_rows * row_bytes);
    while (!strip && strip_rows > 1)
    {
        strip_rows /= 2;
        strip = fio_malloc(strip_rows * row_bytes);
    }
    if (!strip)
        goto end;

    /* output filename */
    if (filename == SCREENSHOT_FILENAME_AUTO)
    {
        get_numbered_file_name("VRAM%d.BMP", 9999, path, sizeof(path));
    }
    else
    {
        if (strchr(filename, '%'))
        {
            get_numbered_file_name(filename, 9999, path, sizeof(path));
        }
        else
        {
            snprintf(path, sizeof(path), "%s", filename);
        }
    }

    why = "card write failed";
    f = FIO_CreateFile(path);
    if (!f)
        goto end;

    /* 8-bit RGB BMP */
    bmp_header(strip, SHOT_W, SHOT_H);
    if (FIO_WriteFile(f, strip, 54) != 54)
        goto end;

    for (int y0 = 0; y0 < SHOT_H; y0 += strip_rows)
    {
        int rows = MIN(strip_rows, SHOT_H - y0);
        for (int r = 0; r < rows; r++)
        {
            uint8_t * out = strip + r * row_bytes;
            shot_row(out, y0 + r, &src);
            memset(out + SHOT_W * 3, 0, row_bytes - SHOT_W * 3);
        }
        int len = rows * row_bytes;
        if (FIO_WriteFile(f, strip, len) != len)
            goto end;
    }
    ok = 1;

end:
    if (f)
    {
        FIO_CloseFile(f);
        if (!ok)
            FIO_RemoveFile(path);       /* no empty or cut file */
    }
    if (strip)
        fio_free(strip);
    if (bmp_copy)
        free(bmp_copy);
    if (yuv_copy)
        free(yuv_copy);
    info_led_off();
    if (!ok)
        NotifyBox(3000, "Screenshot not saved: %s", why);
    return ok;
}

#endif // FEATURE_SCREENSHOT
