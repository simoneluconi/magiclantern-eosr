/** \file
 * Open gate 4K: every Canon address, size and stock value for the R6 1.9.0.
 *
 * How it works: docs/r6/OPEN-GATE-INTERNALS.md. Every value here was read in the
 * firmware or on the camera (proven first with a test module); the module checks each
 * stock value before it writes anything.
 */

#ifndef _og_r6_190_h_
#define _og_r6_190_h_

/* ---- Canon RAM state (read only) ---- */
#define OG_IMGCTRL      0x17658     /* +8 sensor slot, +0x10 VD */
#define OG_LV_DIVIDER   0x11E28     /* LV frame divider */
#define OG_LVCAP        0x1200C     /* +0x3C capture-mode -> sensor slot map pointer */
#define OG_Y2V          0x12AA8     /* +0x64 path id: 3 = 4K movie, 0x35 = photo LV */
#define OG_FRAMEDATA    0x130A68    /* +0x24 LvCapMode, +0x28 programmed slot */
#define OG_TIMING_INFO  0x11EA8     /* +0x20 timing table pointer, +0x24 fps index (= column) */
#define OG_BLOB_PTRS    0x375B4     /* +0x18 / +0x1C live CMOS / DIGIC blobs */
#define OG_MEMNAV       0xA000      /* MemoryNavigator object pointer, +8 active sub-map */

#define OG_PATH_MOVIE   3
#define OG_PATH_MOVIE_DIS 4         /* 4K movie with Canon's Movie digital IS on (issue #6: capmode 0x1B, slot 10) */
#define OG_PATH_PHOTO   0x35
#define OG_PATH_PHOTO_SMOOTH 0x32   /* photo LV with Disp. performance: Smooth */
#define OG_CAPMODE_4K30 0x1B        /* 4K UHD <= 30p, no crop */
#define OG_CAPMODE_4KCROP 0x33      /* 4K crop <= 30p */
#define OG_SLOT_4K30    10          /* stock sensor slot of 0x1B */
#define OG_SLOT_FULL    9           /* 4K 50p slot: full-height line time, used by open gate */

/* ---- sensor slot 9 at full height (write tested on the camera) ----
 * Live DRAM blobs, edited in place; stock / new pairs. Entries with stock == new are
 * address checks of the register list. */
#define OG_BLOB_CMOS    0x42B8116C
#define OG_BLOB_DIGIC   0x42B8AA48
struct og_cell { uint32_t addr; uint8_t size; uint32_t stock, val; };
static const struct og_cell og_sensor_cells[] =
{
    { 0x42B83B44, 4, 0x157540FD, 0x157B403D },     /* CMOS ModeInit reg 0x055 (rows) */
    { 0x42B83B98, 4, 0x1FCBB418, 0x1FCEB418 },     /* CMOS ModeInit reg 0x07F (output rows - 4) */
    { 0x42B8905C, 4, 0x157540FD, 0x157B403D },     /* CMOS SR list reg 0x055 */
    { 0x42B8FD90, 4, 0xD2413064, 0xD2413064 },     /* check: D2413064 */
    { 0x42B8FD94, 4, 0x00000341, 0x00000401 },     /* readout HD - 1 (942 + 84 DAF - 1) */
    { 0x42B8FDB8, 4, 0xD24124C0, 0xD24124C0 },
    { 0x42B8FDBC, 4, 0x0BB7160F, 0x0EB7160F },     /* DIGIC read window 3000 -> 3768 rows */
    { 0x42B8FDC8, 4, 0xD24124D0, 0xD24124D0 },
    { 0x42B8FDCC, 4, 0x0BB7160F, 0x0EB7160F },
    { 0x42B8FDD0, 4, 0xD241252C, 0xD241252C },
    { 0x42B8FDD4, 4, 0x0BB7160F, 0x0EB7160F },
    { 0x42B8FDE0, 4, 0xD241253C, 0xD241253C },
    { 0x42B8FDE4, 4, 0x0BB7160F, 0x0EB7160F },
    { 0x42B8FDE8, 4, 0xD2412594, 0xD2412594 },
    { 0x42B8FDEC, 4, 0x0BB7160F, 0x0EB7160F },
    { 0x42B8FDF8, 4, 0xD24125A4, 0xD24125A4 },
    { 0x42B8FDFC, 4, 0x0BB7160F, 0x0EB7160F },
    /* HEAD output of slot 9 */
    { 0x42B8C470, 4, 0xD2412B04, 0xD2412B04 },
    { 0x42B8C474, 4, 0x0BB7160F, 0x0EB7160F },
    { 0x42B8C480, 4, 0xD2412B0C, 0xD2412B0C },
    { 0x42B8C484, 4, 0x0BB7160F, 0x0EB7160F },
    { 0x42B8C488, 4, 0xD2412B10, 0xD2412B10 },
    { 0x42B8C48C, 4, 0x0BB70000, 0x0EB70000 },
    /* line time 524 -> 576 ticks (sensor mode 3's full-height 1x1 line
     * time): CMOS ModeInit 0x041 / 0x043 and DIGIC D2408198 / D240819C = HD - 1 / HD. Canon
     * rebuilds the sensor window words 0x027-0x02E from the timing cells by itself */
    { 0x42B83B24, 4, 0x1040020B, 0x1040023F },     /* CMOS ModeInit reg 0x041 = HD - 1 */
    { 0x42B83B28, 4, 0x10C0020B, 0x10C0023F },     /* CMOS ModeInit reg 0x043 = HD - 1 */
    { 0x42B8BA00, 4, 0xD2408198, 0xD2408198 },     /* check: D2408198 */
    { 0x42B8BA04, 4, 0x0000020B, 0x0000023F },     /* D2408198 = HD - 1 */
    { 0x42B8BA08, 4, 0xD240819C, 0xD240819C },     /* check: D240819C */
    { 0x42B8BA0C, 4, 0x0000020C, 0x00000240 },     /* D240819C = HD */
};
/* the four line-time words above, put back by the property handler if it cannot take the
 * module lock at a change to a setting the open gate does not support (og_lost): a slot-9
 * movie mode (4K 50/59.94p) must never start with the HD-576 words on Canon's HD-524 cells */
static const uint32_t og_hd_words[4] = { 0x42B83B24, 0x42B83B28, 0x42B8BA04, 0x42B8BA0C };
/* SSG D2408280/90/98 are derived by Canon from ROD: never written. */

/* ---- timing table row 15, the column of the movie fps ----
 * u16 cell = TIMING + off + 15*0x20 + 2*col; cartridge u32 = TIMING + 0x1180 + 15*0x40 + 4*col.
 * Column = Canon's fps index: 2 = 29.97p, 3 = 25p, 4 = 23.98p. Line time HD 576 (21 us),
 * full-height ROD 1027 (Canon's rules): FL = floor(period / HD), RPS =
 * floor((period - 1 ms) / HD); 25p takes FL 1874, not 1875 (1875 x 576 is the exact period,
 * Canon always leaves a positive trim; VD reads 1875). The BUF_A FIFO fills 9 % slower than
 * at slot 9's own HD 524, which left too little margin at 29.97p (camera: 3:2 29.97p
 * 3 x 5 min, 4:3 29.97p 3 min, 3:2 23.98p, clean). */
#define OG_TIMING_TABLE 0x42BAA11C
#define OG_TCELL(off, col)  (OG_TIMING_TABLE + (off) + 15 * 0x20 + 2 * (col))
#define OG_TCART(col)       (OG_TIMING_TABLE + 0x1180 + 15 * 0x40 + 4 * (col))
/* fps100 = Canon's exact rate x 100 (PROP_MOVIE_CONTROL_PARAM word 1).
 * 24.00p (fps24 module) is its own fps index 9: column 9, all 0 in the stock table, on the
 * 60.00 Hz base sync (27 MHz / 24 = 1,125,000 per frame, 23.98p: 1,126,125). The fps24
 * module fills it with column 4's stock-height cells and FL 986 / RPS 963 (OG_T9_*); the
 * open gate cells follow the same rules at HD 576: FL floor(1,125,000 / 576) = 1953, RPS
 * floor(1,098,000 / 576) = 1906 */
struct og_rate { uint8_t col; const char * name; uint16_t fl_stock, fl, rps_stock, rps, fps100; };
static const struct og_rate og_rates[] =
{
    { 2, "29.97p", 790, 1564, 766, 1517, 2997 },
    { 3, "25p",    947, 1874, 923, 1828, 2500 },
    { 4, "23.98p", 987, 1955, 964, 1908, 2398 },
    { 9, "24.00p", 986, 1953, 963, 1906, 2400 },
};
#define OG_COL_2400      9          /* filled by the fps24 module, or here before the patch */
/* SetP (+0x280: the line of the next-frame setup interrupt, evfSetParamInterrupt) and the
 * cartridge (ESync output 2, us) follow Canon's rule for the readout end: SetP = ROD -
 * round(109,000 / HD), 4.04 ms before the readout end; cartridge = ceil(SetP * HD / 27) +
 * 1000 us. The 50p values 627 / 0x3371 (readout end 835) started that work inside our longer
 * readout: every BUF_A error logged then fell ~4.9 ms after SetP, at VD + 17.07 ms (fixed
 * with 819 / 0x41FF at HD 524) */
#define OG_T_SETP_STOCK  655        /* +0x280 */
#define OG_T_SETP        838
#define OG_T_ROD_STOCK   751        /* +0x500 */
#define OG_T_ROD         1027
#define OG_T_HD_STOCK    1140       /* +0xA00, HD ticks */
#define OG_T_HD          576
#define OG_T_HDUS_STOCK  42         /* +0xC80, HD us = floor(HD / 27) */
#define OG_T_HDUS        21
#define OG_T_FLAG        1          /* +0xF00, check only */
#define OG_T_CART_STOCK  0x6FF0
#define OG_T_CART        0x49BE     /* ceil(838 * 576 / 27) + 1000 us */

/* ---- raw ring: MemoryNavigator LV raw entry (type 0x12) of both 4K sub-maps ----
 * {region 5, offset 0, slot 0x16D4DE0, count 3} -> 2 slots of 0x1E70000 */
#define OG_MNAV_SUB_A   0x490
#define OG_MNAV_SUB_B   0xED0
#define OG_MNAV_RAW     (0x10 * 0x12)
#define OG_RAW_SLOT_STOCK 0x16D4DE0
#define OG_RAW_N_STOCK    3
#define OG_RAW_SLOT       0x1E70000
#define OG_RAW_N          2

/* ---- capture-mode map: LvCapMode 0x1B -> slot 9 ---- */
#define OG_MAP_ROM      0xE0FEEE60  /* copy start (keeps the two u16 tables in front) */
#define OG_MAP_TBL      0xE0FEEF00
#define OG_MAP_LEN      0x1B4
#define OG_LIT_MAP1     0xE03247EC  /* SensorDrive: the slot that is programmed */
#define OG_LIT_MAP2     0xE0325D0C  /* sensor-mode change check */

/* ---- SAP input frame size per sensor mode ---- */
#define OG_SAP_TBL      0xE1EE18AC
#define OG_SAP_LEN      0x140
#define OG_LIT_SAP      0xE037EA20

/* ---- MvRawPro readout tables, record #0 at 3660 rows from y 102 ---- */
#define OG_MVRAW_LO     0xE1F6521C
#define OG_MVRAW_HI     0xE1F66A60
#define OG_MVRAW_SUB    0xE1F65738
#define OG_REC0         0xE1F65784
#define OG_LIT_KEYS     0xE07F9EA8
#define OG_LIT_SUB      0xE07F9EAC
struct og_edit { uint32_t addr; uint32_t stock, val; };
static const struct og_edit og_rec_edits[] =
{
    { OG_REC0 + 0x1C, 3000, 3768 }, { OG_REC0 + 0x2C, 96, 102 }, { OG_REC0 + 0x34, 2904, 3660 },
    { OG_REC0 + 0x4C, 3000, 3768 }, { OG_REC0 + 0x58, 96, 102 }, { OG_REC0 + 0x60, 2904, 3660 },
    { OG_REC0 + 0x74, 2904, 3660 }, { OG_REC0 + 0x94, 2903, 3659 }, { OG_REC0 + 0xA4, 2904, 3660 },
    { OG_REC0 + 0xB4, 2904, 3660 }, { OG_REC0 + 0xDC, 2904, 3660 }, { OG_REC0 + 0xEC, 2904, 3660 },
    { OG_REC0 + 0x3C, 1548, 1932 }, { OG_REC0 + 0x7C, 1452, 1830 },
    /* the shrink to the LV / AF / face image (Viton, FaceYuv): Canon's 2886 rows and 1368x720
     * output, from the stock sensor rows (top offset (3660 - 2886) / 2 = 387, as Canon's FHD,
     * HFR and 4K crop records centre theirs), so faces lie in the AF area and are focused on
     * where they are. The whole 3654 rows into 912 fed Viton, which took
     * the top 721: faces were found in the top 79 % only and focused 10 % below */
    { 0xE1F663B8 + 0x10, 9, 387 },
    { 0xE1F66698 + 0x20, 2903, 3659 }, { 0xE1F66698 + 0x30, 2904, 3660 },
    { 0xE1F66698 + 0x48, 967, 1219 }, { 0xE1F66698 + 0x58, 966, 1218 },
};

/* ---- OB integration sizes, 4K FIT entry 5496x2904 -> 5496x3660 ---- */
#define OG_OBI_LO       0xE1F374DC
#define OG_OBI_HI       0xE1F375A8
#define OG_OBI_H_4K     0xE1F374F8
#define OG_LIT_OBI      0xE039AB34

/* ---- LV develop record of path 3, behind a .data pointer ---- */
#define OG_DEV_PTR      0x3F0A0
#define OG_DEV_REC      0xE1F7F480
#define OG_DEV_LEN      0x9B0
#define OG_DEV_PIPE1    0x384       /* vertical fields of pipe 1 */
#define OG_DEV_SCALE1   0x60        /* scale block of pipe 1 */
#define OG_DEV_DMA1     0xB4        /* pyramid EDMAC descriptors of pipe 1 */

/* ---- MvPostDevelop of path 3 and its display crop table ---- */
#define OG_POST_PTR     0x2DB5C
#define OG_POST_REC     0xE1CA7D58
#define OG_POST_LEN     0xF0
#define OG_CROP_TBL     0xE1CA7B00
#define OG_CROP_LEN     0x50

/* ---- SAP stage 8 (HIVSHD) per-row tables ---- */
#define OG_ST8_CTX      0x38C78     /* +0xC V offset knots, +0x14 VIR knots */
#define OG_ST8_VIR_BASE 0x1F3A8     /* *(.)+0x148+4i, i < 26 */
#define OG_ST8_VOFF_BASE 0x1F064    /* *(.)+0x780+4k, k < 4 */
#define OG_ST8_VIR_N    26
#define OG_ST8_VOFF_N   4
#define OG_ST8_KNOTS_STOCK 96
#define OG_ST8_KNOTS    120

/* ---- SAP stage 1 (Defmark) defect list (layout read from the list on the camera) ----
 * Getter E0180E08: calibration block *(0x389A4), modes 9/10/16/17 list at +0x50, size in
 * bytes at +0x68. Entries of 4 bytes: bits 31-16 the distance in pixels from the previous
 * one, counted along the rows of the 5648 x 3000 stock frame (they add up to 5648 x 3000 - 1),
 * bits 15-0 the kind (bits 3-0: 1, 2, 7, 0; 0xF the last). The first 96 rows are OB: they stay
 * at the top in the open gate frame, whose image starts 384 sensor rows higher */
#define OG_DFMK_BLK_PTR 0x389A4
#define OG_DFMK_LIST    0x50
#define OG_DFMK_SIZE    0x68
#define OG_DFMK_W       5648
#define OG_DFMK_H       3000
#define OG_DFMK_OB      96
#define OG_DFMK_SHIFT   384
#define OG_DFMK_MAX     0x40000     /* bytes; stock 126416 */
#define OG_DFMK_STEP    0x7FFF      /* longest distance written (stock at most 5913) */
#define OG_DFMK_FILL    0xFF81      /* filler kind: the commonest single-pixel entry */
#define OG_DFMK_END     0x000F      /* the last entry's kind, at the frame's last pixel */
#define OG_DFMK_FRAME_H 3768        /* open gate readout rows (96 OB + 3672) */
/* The 6 magnify (mode 11) lists, {addr, word} at +0x18 + 8 i, at most 48000 bytes each, use
 * the same 5648-wide coordinates in windows of the sensor that start with the 96 OB rows:
 * list 0 covers the open gate image rows 96..503 (sensor rows above the stock frame), list 5
 * stock rows 2136.. (OG_DFMK_L5_ROW) down to sensor rows below it. They hold about a quarter
 * of the defects: in the overlaps every entry of theirs is in the mode 9 list, same pixel
 * and kind (read on the camera: 58 of 236 and 1788 of 7800) */
#define OG_DFMK_L0      0x18
#define OG_DFMK_L5      0x40
#define OG_DFMK_LMAX    48000
#define OG_DFMK_L5_ROW  2136

/* ---- ROM words (code or data), each with its stock value ---- */
struct og_word { uint32_t addr, stock, val; uint8_t insn; const char * what; };

/* SAP stage 2/6/8 windows to row 3767.
 * Stage 8 (modes 9/16/17, E0C781EA) also corrects the rows of the 40 Dual Pixel AF line
 * groups: register D24143AC = start | end << 16 (ctx 0x38C78 +0x30 / +0x34), D24143B8 = 3 |
 * 40 << 16 (+0x2C / +0x44); the groups lie every 72 readout rows from the start. Canon's start
 * 144 is in readout rows, but the sensor puts the AF lines at fixed sensor rows (CMOS 0x064 /
 * 0x065, rows 554..3372), and the open gate readout starts 384 rows higher: they are at
 * readout row 528 on. With start 144 the correction lands 24 rows (384 mod 72) off and leaves
 * fixed horizontal bands, a bright and a dark pair every 72 rows (camera 12-11: +-4 codes at
 * luma ~200, issue #7). Start 528 = 0x84 << 2 (no 16-bit movs for it): the four words below
 * rewrite E0C781EE..E0C78203 as
 *   movs r0,#0x84 / (str.w sb / strd ip,fp as stock) / lsls r0,r0,#2 / str r1,[r6,#0x2c] /
 *   str r0,[r6,#0x30] / movw r0,#0xE8F (end 2959 -> 3727) / str r0,[r6,#0x34]
 * The stock strd also stored +0x38 = 0: every branch of the switch writes 0 there, so it is
 * always 0 already */
static const struct og_word og_sapwin_words[] =
{
    { 0xE0C7780C, 0x0BB70087, 0x0EB70087, 0, "OG SAP stage 2 window" },
    { 0xE0C77DD0, 0x0BB70060, 0x0EB70060, 0, "OG SAP stage 6 window" },
    { 0xE0C781EC, 0x20908B04, 0x20848B04, 1, "OG SAP stage 8: movs r0,#0x84" },
    { 0xE0C781F8, 0x100BE9C6, 0x62F10080, 1, "OG SAP stage 8: lsls r0,#2; str r1,+0x2c" },
    { 0xE0C781FC, 0x308FF640, 0xF6406330, 1, "OG SAP stage 8: str r0,+0x30 (AF start 528); movw" },
    { 0xE0C78200, 0x040DE9C6, 0x6370608F, 1, "OG SAP stage 8: #0xE8F (end 3727); str r0,+0x34" },
};

/* stage-8 SetPath loads 120 knots for modes 9/16/17, mode 10 keeps 96 */
static const struct og_word og_knot_words[] =
{
    { 0xE0C78160, 0x0B60F04F, 0x0B78F04F, 1, "OG stage 8 knots 120" },
    { 0xE0C78214, 0xE0124658, 0xE0122060, 1, "OG stage 8 mode 10 keeps 96" },
};

/* AE window of the 4K entry (AeitgCombatPrm table E104B230, entry 1 = 5496x2904 @ (144, y),
 * readout coordinates; its block grid E104B45C is relative to it) and its 24 x 16 grid on the
 * whole open gate frame: the window ends at the last image line (readout row
 * 3761 of 3767). With the stock height it ended inside the frame (crop row 2898, or 3282 with
 * y 480), and the HEAD buffer overflowed in the readout lines that followed (BUF_A, Err 70;
 * camera A/B: only this change of three kept 4:3 LV clean). The grid stays 16 rows
 * of blocks (228 rows each, 16 x 228 = 3648 from y 6). Page 0xE1040000 */
static const struct og_word og_ae_words[] =
{
    { 0xE104B254, 0xB58, 0xE4C, 0, "OG AE window H 3660 (4K)" },
    { 0xE104B264, 0x60, 0x66, 0, "OG AE window y 102 (4K)" },
    { 0xE104B460, 0x0C, 0x06, 0, "OG AE grid y 6" },
    { 0xE104B468, 0xB40, 0xE40, 0, "OG AE grid H 3648" },
    { 0xE104B47C, 0xB4, 0xE4, 0, "OG AE block H first" },
    { 0xE104B480, 0xB4, 0xE4, 0, "OG AE block H middle" },
    { 0xE104B484, 0xB4, 0xE4, 0, "OG AE block H last" },
};

/* Canon's AF area / AF frame / face and eye frames come in FaceYuv coordinates and are put
 * in a canvas (E05D8F32) that is mapped onto the 3:2 display: (3H/2, H) when 3H > 2W, else a
 * hard-coded 640x426, so a 640x360 movie FaceYuv is taken for the middle 360 of 426 (LCD
 * 506 px @ 47). The open gate FaceYuv holds the centred 2886 of the 3648 rows shown (LCD
 * ~475 px @ 63): frames were drawn up to 15 px low at the bottom. The else branch now
 * makes the canvas (W, W - H/2 - 1): 640x360 -> 640x459 (frames within 3.5 px), 640x426
 * -> 640x426 as stock; EVF and touch AF use the same canvas. Page 0xE05D0000.
 * Photo LV keeps the stock canvas with every stills aspect: the only writer of the FaceYuv
 * size (E05D5854, via E0809510) takes it from E08094C0, which gives 640x426 for all photo
 * LV aspect modes 0..11 (1:1, 4:3 and 16:9 are Canon's black belts over a 3:2 FaceYuv) */
static const struct og_word og_canvas_words[] =
{
    { 0xE05D8F4C, 0xF44FE004, 0x8002E004, 1, "OG AF/face canvas: strh r2,[r0]" },
    { 0xE05D8F50, 0x80017120, 0x0151EBA2, 1, "OG AF/face canvas: sub.w r1,r2,r1,lsr #1" },
    { 0xE05D8F54, 0x71D5F44F, 0xBF003901, 1, "OG AF/face canvas: subs r1,#1; nop" },
};

/* Canon's local tone unit (a pyramid filter) stays off. Clarity other than 0 and an active Auto
 * Lighting Optimizer switch it on with one word that E0C5AC98 hands to the movie develop on
 * every frame; its grid is laid out for the stock bands, and with the open gate rows the LV
 * never started again (grey screen, no answer; issue #19, camera 12-27). The word now reads 0:
 *   ldr.w r0,[r0,#0x480] -> movs r0,#0; nop
 * so both have no effect on the open gate picture. Page 0xE0C50000 */
static const struct og_word og_ltone_words[] =
{
    { 0xE0C5AE44, 0x0480F8D0, 0xBF002000, 1, "OG local tone unit off" },
};
#define OG_LV_CLARITY   0x131F88    /* the LV's copy: -4..4, 0 off */
#define OG_LV_ALO       0x131F68    /* the LV's copy: 3 off (also in M / B with Canon's option) */

/* memmap record 3 frame heights read by ORCA, the LCD and the encoder */
static const struct og_word og_memmap_words[] =
{
    { 0xE0FFA778, 2160, 2736, 0, "OG memmap rec 3 height (4096)" },
    { 0xE0FFA784, 2160, 2736, 0, "OG memmap rec 3 height (3840)" },
};

/* Y2V stage start stores display mode/aspect 0/0: the 3:2 photo window */
static const struct og_word og_disp_words[] =
{
    { 0xE01310C0, 0x981E9017, 0x20009017, 1, "OG LCD 3:2 window (mode)" },
    { 0xE01310C4, 0x981F9015, 0xBF009015, 1, "OG LCD 3:2 window (aspect)" },
};

/* encoder 4096x2736 */
static const struct og_word og_enc_words[] =
{
    { 0xE03879B8, 0x10240D24, 0x05240D24, 1, "OG enc S1 UHD -> case-8 slot" },
    { 0xE03879BC, 0x08051524, 0x24051524, 1, "OG enc S2 tbb[9] -> default" },
    { 0xE03879C0, 0x5000F44F, 0x5080F44F, 1, "OG enc S3 width 4096" },
    { 0xE03879C4, 0xF44FE001, 0xF6406008, 1, "OG enc S4" },
    { 0xE03879C8, 0x600850F0, 0x601020B0, 1, "OG enc S5 height 2736" },
    { 0xE03879CC, 0xBD706013, 0xBD70BD70, 1, "OG enc S6" },
    { 0xE03B85B4, 0x2704D109, 0x2703BF00, 1, "OG enc S7 size index 3" },
    { 0xE03BB4DC, 0x1A16130E, 0x2116130E, 1, "OG enc S8 ring -> 8K slot" },
    { 0xE03BB520, 0xF44F5600, 0xF44F5680, 1, "OG enc S9 ring width" },
    { 0xE03BB524, 0xE0055787, 0xE005672B, 1, "OG enc S10 ring height" },
    { 0xE03BB538, 0x2A072107, 0x2A072105, 1, "OG enc R1 ring depth 5" },
    { 0xE036A0B4, 0xF8C42107, 0xF8C42105, 1, "OG enc R2 encoder images 5" },
    { 0xE03BB87C, 0x094C0000, 0x08660000, 0, "OG enc M1 image pool" },
    { 0xE03BB450, 0x082AF44F, 0x0860F44F, 1, "OG enc M2 CME" },
    { 0xE03BB440, 0x01B4F44F, 0x01E4F44F, 1, "OG enc M3 reduced image" },
    { 0xE03BB458, 0x3AAAF44F, 0x3AD8F44F, 1, "OG enc M4" },
    { 0xE03761B8, 0x08080608, 0x06080608, 1, "OG enc ORCA resize width 4096" },
    { 0xE03761D8, 0x429A6687, 0x429A66AB, 1, "OG enc ORCA resize height 2736" },
    { 0xE03B713C, 0x900770AA, 0x900770D7, 1, "OG enc B1 codec frame buffer" },
    { 0xE03B7140, 0x7088F04F, 0x70ACF04F, 1, "OG enc B2 codec frame buffer" },
    /* B1 stays in pool 8 on DRAM ch5, as stock, not on ch4 with the raw ring / HEAD write.
     * Room for the larger B1: the four type-8 buffers of pool 8 (literal E03B7320, its only
     * reader ldr.w sb at E03B714A) 0x273F000 -> 0x256F000, still larger than a whole
     * uncompressed picture; VCodecApi only checks them non-zero, 64-aligned and equal. Pool 8
     * 0x0B23C000: 3:2 uses 0x0B09C000, 4:3 exactly 0x0B23C000 (camera:
     * B1 at 5:07800000) */
    { 0xE03B7320, 0x0273F000, 0x0256F000, 0, "OG enc type-8 buffers (B1 in pool 8)" },
    /* HEVC 10-bit UHD rows: level 5.1/5.2 -> 6.1 for the
     * 4096x2736 picture size; IPB bitrate x 1.267 (= the area ratio), ALL-I unchanged */
    { 0xE1F1E7CC, 52, 61, 0, "OG enc level 30p ALL-I" },
    { 0xE1F1E7FC, 52, 61, 0, "OG enc level 25p ALL-I" },
    { 0xE1F1E82C, 51, 61, 0, "OG enc level 30p IPB" },
    { 0xE1F1E834, 170000, 215000, 0, "OG enc kbps 30p IPB" },
    { 0xE1F1E85C, 51, 61, 0, "OG enc level 25p IPB" },
    { 0xE1F1E864, 170000, 215000, 0, "OG enc kbps 25p IPB" },
    { 0xE1F1E88C, 51, 61, 0, "OG enc level 30p IPB Light" },
    { 0xE1F1E894, 85000, 108000, 0, "OG enc kbps 30p IPB Light" },
    { 0xE1F1E8BC, 51, 61, 0, "OG enc level 25p IPB Light" },
    { 0xE1F1E8C4, 85000, 108000, 0, "OG enc kbps 25p IPB Light" },
    { 0xE1F1E8EC, 52, 61, 0, "OG enc level 24p ALL-I" },
    { 0xE1F1E91C, 51, 61, 0, "OG enc level 24p IPB" },
    { 0xE1F1E924, 170000, 215000, 0, "OG enc kbps 24p IPB" },
    { 0xE1F1E94C, 51, 61, 0, "OG enc level 24p IPB Light" },
    { 0xE1F1E954, 85000, 108000, 0, "OG enc kbps 24p IPB Light" },
    /* H.264 8-bit UHD rows (Canon Log off), same group: level
     * 5.1 -> 6.1 (5.1 allows 36,864 macroblocks per frame, 4096x2736 has 43,776; 61 is the
     * code of Canon's own H.264 ALL-I rows); IPB bitrate x 1.267 as for HEVC */
    { 0xE1F1D26C, 51, 61, 0, "OG enc H.264 level 30p IPB" },
    { 0xE1F1D274, 120000, 152000, 0, "OG enc H.264 kbps 30p IPB" },
    { 0xE1F1D29C, 51, 61, 0, "OG enc H.264 level 25p IPB" },
    { 0xE1F1D2A4, 120000, 152000, 0, "OG enc H.264 kbps 25p IPB" },
    { 0xE1F1D2CC, 51, 61, 0, "OG enc H.264 level 30p IPB Light" },
    { 0xE1F1D2D4, 60000, 76000, 0, "OG enc H.264 kbps 30p IPB Light" },
    { 0xE1F1D2FC, 51, 61, 0, "OG enc H.264 level 25p IPB Light" },
    { 0xE1F1D304, 60000, 76000, 0, "OG enc H.264 kbps 25p IPB Light" },
    { 0xE1F1D35C, 51, 61, 0, "OG enc H.264 level 24p IPB" },
    { 0xE1F1D364, 120000, 152000, 0, "OG enc H.264 kbps 24p IPB" },
    { 0xE1F1D38C, 51, 61, 0, "OG enc H.264 level 24p IPB Light" },
    { 0xE1F1D394, 60000, 76000, 0, "OG enc H.264 kbps 24p IPB Light" },
};

/* ---- 4:3 mode, 3840x2880 at 25p (tested on the camera). Full sensor height, centre 4864 columns: the develop scales
 * 5472x3648 to 4320x2882 (1.2667 both ways), the store keeps 4096x2880 at x 112 y 1, ORCA crops
 * the centre 3840 at 1:1 ----
 * og_words43: the 4:3 value of words of the tables above (same stock check). A value equal to
 * the stock value is not patched */
struct og_alt { uint32_t addr, val; };
static const struct og_alt og_words43[] =
{
    { 0xE0FFA778, 2880 },           /* memmap rec 3 heights */
    { 0xE0FFA784, 2880 },
    /* no aspect 2 (E01310C4 movs r0,#2, the stills 4:3 view): 2160p HDMI has no record for
     * it. The 4:3 frame goes through the 3:2 records, which the core sizes (consts.h) */
    /* encoder 3840x2880, ring depth 5. Canon's frame rule: stride align1024(2.5 w) = 10240 B,
     * rows align64(h) = 2880. At 2880 rows the Sitter ME mode (h16 > 2880 -> 2) and the ARM CME
     * mode (w > 4096 -> 2) both stay 1. Each value disassembled over the
     * open-gate words */
    { 0xE03879C0, 0x6070F44F },     /* S3 mov.w r0,#0xF00 */
    { 0xE03879C8, 0x60103040 },     /* S5 movw r0,#0xB40 */
    { 0xE03BB520, 0xF44F6670 },     /* S9 mov.w r6,#0xF00 */
    { 0xE03BB524, 0xE0056734 },     /* S10 mov.w r7,#0xB40 */
    { 0xE03BB87C, 0x08CA0000 },     /* M1 5 x 10240 x 2880 */
    { 0xE03BB450, 0x0866F44F },     /* M2 CME 1024 x 1472 x 10 = 0xE60000 (M3 / M4 cover 2880) */
    { 0xE03761B8, 0x08080608 },     /* ORCA width stock: 3840, a centred 1:1 crop of the store */
    { 0xE03761D8, 0x429A66B4 },     /* ORCA height mov.w r6,#0x5A0 */
    { 0xE03B713C, 0x900770E4 },     /* B1 0x1C80000 >= 2 x 5120 x 2880 */
    { 0xE03B7140, 0x70B4F04F },     /* B2 2 x 4096 x 2880 (pool 6 = B2 / 4, exact) */
};
/* 4:3 only: the encoder size classifier, 3840 x any -> index 3 (bne -> nop, as S7 for 4096) */
static const struct og_word og_enc43_words[] =
{
    { 0xE03B85AC, 0x2703D10D, 0x2703BF00, 1, "OG enc 4:3 size index 3 (3840)" },
};

/* 4:3: geometry of the develop and the store */
#define OG_HIN          5472        /* develop input width */
#define OG_HB0          1376        /* develop input band H of pipe 0 */
#define OG_HOUT_STOCK   4096
#define OG_POST_OFS_TBL 0xE1CA7A40  /* stock MvPostDevelop offset table (+0xB0 / +0xB4) */
#define OG_POST_OFS_FLAGS 0x00010003    /* as Canon's path 4 table E1CA7A4C */

/* 4:3: LV YUV slots, MemoryNavigator type 0 of both 4K sub-maps (region 6). A 4096x2880 store
 * takes ~32.7 MB at the fixed 11,264 B pitch: 4 x 0x1E00000 -> 3 x 0x2200000 */
#define OG_MNAV_YUV         0x00
#define OG_YUV_SLOT_STOCK   0x1E00000
#define OG_YUV_N_STOCK      4
#define OG_YUV_SLOT_43      0x2200000
#define OG_YUV_N_43         3

/* 4:3: the LCD / EVF / HDMI window records (.data 0x245C8, 0x30 B: panel W,H; VRAM W,H; area
 * W,H; window W,H; x,y in area; x,y in VRAM). ORCA sizes the resizer output from the AREA and
 * the display places it at x,y (camera: area W = window W gives the pillarboxed 4:3 picture).
 * The core owns and checks them (lv_display_window_set_frame, CONFIG_LV_DISPLAY_WINDOW,
 * LV_DISP_WIN_FRAME_RECORDS): the 3:2 records of each output, sized to the 4:3 frame */

/* HDMI: the 16:9 centre of the frame on the whole screen (menu). ORCA has an input rectangle
 * {IW, IH, IRW, IRH} and a crop offset for each output, but Canon's LiveView code gives all of
 * them the same. Two hooks give the HDMI resizer (Line1) its own, while the core has the 16:9
 * window in the HDMI records (lv_win_hdmi_fill):
 * - A, in SetParamAndFrame, for "add.w r2, sp, #0x618; strd r1, r0, [sp]": the rectangle;
 * - B, in SetFrame, for "ldrd r0, r1, [r0, #0x1c0]; bl E082F77E": the offset, (IW - IRW) / 2
 *   and (IH - IRH) / 2 from Line1's own parameters, Canon's formula.
 * The size written is Canon's own 3840x2160 or 1920x1080, never more: the buffer holds no
 * larger picture and nothing clips it. Page 0xE07F0000 (used already) */
#define OG_HDMI_A           0xE07FFEFC
#define OG_HDMI_A_0         0x62C3F50D
#define OG_HDMI_A_1         0x1000E9CD
#define OG_HDMI_A_BACK      0xE07FFF05
#define OG_HDMI_B           0xE07FFD38
#define OG_HDMI_B_0         0x0170E9D0
#define OG_HDMI_B_1         0xFD1FF02F
#define OG_HDMI_B_BACK      0xE07FFD41
#define OG_HDMI_SET_OFFSET  0xE082F77F      /* Line1's offset pair, 0x1C9E8 */
#define OG_VENEER           0xF000F8DF      /* ldr.w pc, [pc, #0]: jump to the next word */

/* runtime MMU pages: E0130000 E0320000 E0360000 E0370000 E0380000 E0390000 E03B0000
 * E07F0000 E0C70000 E0FF0000 E1F10000 (11) in sections E01 E03 E07 E0C E0F E1F (6).
 * Reserved by mmu_reserve_pages_for_patches() (core) for the patch list itself; the core
 * allocates in blocks of a few pages (one ~710 KB block failed once). */

/* ---- Canon's player and the open gate clips (every stock value checked in the firmware
 * and again before patching).
 * Only clips taller than 2160 rows take a new path; every other clip runs Canon's code with
 * Canon's values. The decisions are made by small functions in the module (opengate.c,
 * og_pb_*), reached through 8-byte jumps placed in MVP_GetMovieSize E04EF1F4 (no caller):
 * - K: ChkFrameRate lets 4096x2736 and 3840x2880 through (2160 rows as before);
 * - P2 / P2b: the playback size index maps 4096 / 3840 x any height to the DCI / UHD index
 *   (else an assert, MovPlayer.c 0x1373 / 0x1377); also used by frame grab and trim;
 * - T: "Compress & save" is refused for clips taller than 2160 rows, as Canon refuses DCI
 *   (its time estimate asserts on 3840x2880): MVP_CheckTransCodeFile reads the width 4096
 *   for them, so Canon's own DCI compare refuses;
 * - N: 4 decoded frames instead of 6 (6 tall frames do not fit Canon's buffers);
 * - W / R: 2 convert buffers instead of 3 (the third would overlap the decoded frames);
 * - D: the resize reads every second line of the whole frame (pitch 2w, rows h/2), so its
 *   2x2 split parts are smaller than a DCI clip's;
 * - F: Canon's display fit, then the output widths rounded down to a multiple of 4, for the
 *   resize and the display alike: the split halves the width, and a part of odd width kills
 *   the camera (3:2 in the 900x600 LCD box: 898 -> 896).
 * Pages E0400000, E0410000, E04E0000 (section E04). */
#define OG_PB_VENEER        0xF000F8DF      /* ldr.w pc, [pc, #0]: jump to the next word */
#define OG_PB_RUNTIME       0               /* stock marks a veneer target: the module function */
static const struct og_word og_pb_words[] =
{
    { 0xE0401B84, 0x61A82006, 0xFB3AF0ED, 1, "OG play: decoded frames (bl N)" },
    { 0xE04035B8, 0x5FFFE92D, 0xBE34F0EB, 1, "OG play: display fit (b.w F)" },
    { 0xE0407CFC, 0xF8D46141, 0xF0E76141, 1, "OG play: convert buffers, producer (bl W)" },
    { 0xE0407D00, 0x1C400908, 0xBF00FA81, 1, "OG play: convert buffers, producer" },
    { 0xE0408484, 0x21036101, 0xF0E66101, 1, "OG play: convert buffers, consumer (bl R)" },
    { 0xE0408488, 0x0914F8D4, 0xBF00FEC1, 1, "OG play: convert buffers, consumer" },
    { 0xE041BEA4, 0x6820F961, 0xF0D3F961, 1, "OG play: resize input (bl D)" },
    { 0xE041BEA8, 0x68609000, 0xBF00F9B5, 1, "OG play: resize input" },
    { 0xE041BEAC, 0x6AB89001, 0x6AB8BF00, 1, "OG play: resize input" },
    { 0xE04EB9D0, 0xD12942A1, 0xFC10F003, 1, "OG play: ChkFrameRate 3840 (bl K)" },
    { 0xE04EB9F8, 0xD11542A1, 0xFBFCF003, 1, "OG play: ChkFrameRate 4096 (bl K)" },
    { 0xE04EF1F4, 0xF04FB510, OG_PB_VENEER, 1, "OG play: jump K" },
    { 0xE04EF1F8, 0x680034FF, OG_PB_RUNTIME, 1, "OG play: jump K" },
    { 0xE04EF1FC, 0x19C0F8D0, OG_PB_VENEER, 1, "OG play: jump N" },
    { 0xE04EF200, 0x6F70F5B1, OG_PB_RUNTIME, 1, "OG play: jump N" },
    { 0xE04EF204, 0xF5B1D003, OG_PB_VENEER, 1, "OG play: jump W" },
    { 0xE04EF208, 0xD0076FF0, OG_PB_RUNTIME, 1, "OG play: jump W" },
    { 0xE04EF20C, 0xF8D0E00C, OG_PB_VENEER, 1, "OG play: jump R" },
    { 0xE04EF210, 0xF5B119C4, OG_PB_RUNTIME, 1, "OG play: jump R" },
    { 0xE04EF214, 0xD1076F07, OG_PB_VENEER, 1, "OG play: jump D" },
    { 0xE04EF218, 0xE0052401, OG_PB_RUNTIME, 1, "OG play: jump D" },
    { 0xE04EF21C, 0x19C4F8D0, OG_PB_VENEER, 1, "OG play: jump T" },
    { 0xE04EF220, 0x6F87F5B1, OG_PB_RUNTIME, 1, "OG play: jump T" },
    { 0xE04EF224, 0x2400D100, OG_PB_VENEER, 1, "OG play: jump F" },
    { 0xE04EF228, 0x21037900, OG_PB_RUNTIME, 1, "OG play: jump F" },
    { 0xE04EF888, 0x39C0F8D0, 0xFCC8F7FF, 1, "OG play: no Compress & save above 2160 rows (bl T)" },
    { 0xE04EFB84, 0x2000D005, 0x2000E005, 1, "OG play: size index 4096 x any" },
    { 0xE04EFB98, 0x2000D005, 0x2000E005, 1, "OG play: size index 3840 x any" },
};
#define OG_PB_JUMPS         0xE04EF1F4      /* first veneer; 7 of 8 bytes, in og_pb_fn[] order */
#define OG_PB_FIT_RET       0xE04035BD      /* the display fit after its push.w (Thumb) */
#define OG_PB_REFUSE        0xE04EBA29      /* ChkFrameRate: "W=%ld,H=%ld", return 1 (Thumb) */

/* the fps24 module patches this word (Canon's 24.00p row caption, stock 0) */
#define OG_FPS24_ROW_WORD 0xE1F107D0

#endif
