/** \file
 * EOS R5 2.2.1: what is special about this camera when Magic Lantern starts and runs.
 *
 * The start task (start.c) calls ml_step() twice a second. It starts Magic Lantern when Canon's
 * screen is up, and only if the files are on the card and the last start did not crash.
 * There is no hook in Canon's scheduler and no change of camera settings.
 */
#include "dryos.h"
#include "bmp.h"
#include "menu.h"
#include "compositor.h"
#include "propvalues.h"
#include "gui.h"
#include "ml.h"

#define MARKER      "B:/R5MENU.TRY"
#define ML_FILES    "B:/ML/FONTS/argnor23.rbf"
#define CARD_ROUNDS 60                      /* 30 s after the start the card must be there */
#define LAYER       2                       /* Canon uses 0 and 1, there are only 4 */
#define MARV_SIG    0x5652414D
#define GUI_MAIN    0xE04A7745              /* Canon's GuiMainTask */
#define TASK_BYTES  0x5C
#define GUIMODE_USB 0xE091                  /* the screen while a computer is connected */

extern void *pool_try_allocate(uint32_t pool, uint32_t size);
extern void pool_free(void *p);
extern void canon_set_gui_mode(int mode);
extern void gui_enqueue_message(uint32_t type, uint32_t param, uint32_t obj, uint32_t arg);
extern int _FIO_CreateFile(const char *name);
extern int _FIO_RemoveFile(const char *name);
extern int _FIO_WriteFile(int fd, const void *buf, int size);
extern int canon_close_file(int fd);
extern int _FIO_GetFileSize64(const char *name, uint64_t *size);
extern struct semaphore *winsys_sem;
extern struct MARV *_rgb_vram_info;
extern struct MARV *rgb_vram_info;
extern int ml_start_later(void);                        /* src/init.c */
extern int ml_handle_gui_event(struct event *event);    /* src/gui.c */
extern int ml_started;
extern const char *get_assert_msg();
extern void *_alloc_dma_memory(uint32_t size);

volatile uint32_t ml_state, ml_error;
static volatile uint32_t events, last_button;
static uint32_t opened_over;                /* Canon's GUI mode when ML's menu opened */

/* ---- screen ---- */

/* The memory of ML's layer (960 x 540): the graphics processor only takes memory from Canon's pool
 * for it, which is full. Canon's two surfaces are 2048 x 1080, and it draws in the upper left
 * 1024 x 540 of them; this is the lower half of the second one (level display), as on the R6
 * (platform/R6.190/compositor-r6.c). Written uncached: Canon drops the cache before drawing. */
static uint8_t *spare_rows(uint32_t size)
{
    struct MARV *s = XCM_GetSourceSurface(_pXCM, 1);
    if (RENDERER_2X_FLAG || !s || ((uintptr_t) s & 3) || s->signature != MARV_SIG
        || s->flags != XIMR_FLAGS_LAYER_RGBA || s->width != 2048 || s->height != 1080)
        return 0;
    uint8_t *p = (uint8_t *) CACHEABLE(s->bitmap_data) + 540 * 2048 * 4;
    if (size > 540 * 2048 * 4 || ((uintptr_t) p & 0xFF))
        return 0;
    return UNCACHEABLE(p);
}

void *compositor_layer_memory(uint32_t size)
{
    uint8_t *p = spare_rows(size);
    /* the next free layer has to be the third: Canon's functions refuse more than four */
    if (!p || !XCM_GetSourceSurface(_pXCM, 0) || XCM_GetSourceSurface(_pXCM, LAYER))
        return 0;
    /* in use after all? */
    for (uint32_t i = 0; i < size; i += 4)
        if (*(volatile uint32_t *) (p + i))
        {
            ml_error = 10;
            return 0;
        }
    return p;
}

/* ---- buttons ---- */

typedef void (*gui_handler)(struct event *);
static gui_handler canon_handlers[GMT_NFUNCS];

/* ML's menu opens from the shooting screen, and from the one while a computer is connected.
 * Everywhere else the erase button is Canon's. */
static int may_open(uint32_t mode)
{
    return mode == 0 || mode == GUIMODE_USB;
}

/* Under ML's menu, Canon shows its own one: then the dials change no exposure (docs/r6/
 * PORTING-NOTES.md, 2.1). The screen with a computer connected stays as it is. */
int ml_gui_mode(void)
{
    return opened_over ? opened_over : GUIMODE_MENU;
}

void SetGUIRequestMode(int mode)
{
    /* back to shooting only from Canon's MENU: a computer may be connected meanwhile */
    if (!opened_over && (mode == GUIMODE_MENU || (mode == 0 && CURRENT_GUI_MODE == GUIMODE_MENU)))
        canon_set_gui_mode(mode);
}

/* 0 = the event was for ML */
static int ml_button(struct event *event)
{
    uint32_t mode = CURRENT_GUI_MODE;
    if (event->param >= 0 && event->param < BGMT_PRESS_HALFSHUTTER)
        last_button = event->param;
    if (event->param != BGMT_TRASH)
        return ml_handle_gui_event(event);
    if (!gui_menu_shown())
    {
        if (!may_open(mode))
            return !IS_FAKE(event);
        opened_over = mode;
    }
    /* the computer's screen is not idle for Canon (13), but ML's menu may open and close there */
    int state = gui_state;
    if (opened_over == GUIMODE_USB)
        gui_state = GUISTATE_IDLE;
    int r = ml_handle_gui_event(event);
    if (opened_over == GUIMODE_USB)
        gui_state = state;
    return r;
}

/* in Canon's GuiMainTask, instead of its functions for the 7 kinds of events */
void ml_gui_event(struct event *event)
{
    uint32_t type = event->type;
    events++;
    if (type == 0)
    {
        if (!ml_button(event) || IS_FAKE(event) || event->param < 0)
            return;                 /* ML's own events are never for Canon */
    }
    else if (!ml_handle_gui_event(event))
        return;
    if (type < GMT_NFUNCS && canon_handlers[type])
        canon_handlers[type](event);
}

/* ML's own button events, always marked as such. Not before ml_gui_event() takes them out again:
 * Canon does not know them */
void GUI_Control(int bgmt_code, int obj, int arg, int unknown)
{
    if (ml_state == ML_RUNNING)
        gui_enqueue_message(0, bgmt_code, 0, FAKE_BTN);
}

/* GuiMainTask copies Canon's table of 7 event functions to its stack once, at its start
 * (0xE04A7744), and calls through this copy. Exactly one copy must be there. */
static gui_handler *find_gui_table(void)
{
    uint32_t tasks = MEM(0x40E0), count = MEM(0x4100);
    const uint32_t *want = (const uint32_t *) GMT_FUNCTABLE;
    gui_handler *found = 0;

    if (tasks < 0x1000 || tasks >= 0x40000000 || count > 1000)
        return 0;
    for (uint32_t t = 0; t < count; t++)
    {
        struct task *task = (struct task *) (tasks + t * TASK_BYTES);
        if ((uint32_t) task->entry != GUI_MAIN)
            continue;
        uint32_t start = task->stackStartAddr, size = task->stackSize;
        if (start < 0x1000 || start >= 0x40000000 || size > 0x10000 || ((start | size) & 3))
            return 0;
        for (uint32_t a = start; a + 4 * GMT_NFUNCS <= start + size; a += 4)
        {
            int i = 0;
            while (i < GMT_NFUNCS && MEM(a + 4 * i) == want[i])
                i++;
            if (i < GMT_NFUNCS)
                continue;
            if (found)
                return 0;
            found = (gui_handler *) a;
        }
    }
    return found;
}

/* ---- menu contents ---- */

int r5_temperature(void)
{
    /* sensor A: 1/16 degree, 0x7FFF = no value yet */
    int t = *(volatile int16_t *) (TEMPERATURE_ADDR + 12 * 3 + 4);
    return t == 0x7FFF ? 0 : (t + 8) >> 4;
}

static MENU_UPDATE_FUNC(memory_update)
{
    uint32_t pool = MEM(MEMORY_POOL);
    MENU_SET_VALUE("%d KB", (int) MEM(pool + 0x28) / 1024);
}

/* Canon's table of sensors: entry->priv is the number, the name is the menu entry's */
static MENU_UPDATE_FUNC(sensor_update)
{
    int t = *(volatile int16_t *) (TEMPERATURE_ADDR + 12 * (int) entry->priv + 4);
    if (t == 0x7FFF)
        MENU_SET_VALUE("no value yet");
    else
        MENU_SET_VALUE("%d C", (t + 8) >> 4);
}

static MENU_UPDATE_FUNC(temperature_update)
{
    int highest = -1000;
    for (int i = 0; i < TEMPERATURE_SIZE / 12; i++)
    {
        int t = *(volatile int16_t *) (TEMPERATURE_ADDR + 12 * i + 4);
        if (t != 0x7FFF)
            highest = MAX(highest, t);
    }
    if (highest == -1000)
        MENU_SET_VALUE("unknown");
    else
        MENU_SET_VALUE("%d C", (highest + 8) >> 4);
}

static struct menu_entry r5_debug_menu[] = {
    {
        .name = "Camera temperature",
        .update = temperature_update,
        .icon_type = IT_SUBMENU,
        .help = "The highest of Canon's temperature sensors. Open for all.",
        .select = menu_open_submenu,
        .children = (struct menu_entry[]) {
            {
                .name = "DCDC",
                .priv = (void *) 0,
                .update = sensor_update,
                .icon_type = IT_ALWAYS_ON,
                .help = "Probably the power supply.",
            },
            {
                .name = "DRAM",
                .priv = (void *) 1,
                .update = sensor_update,
                .icon_type = IT_ALWAYS_ON,
                .help = "Probably the memory.",
            },
            {
                .name = "MIMI",
                .priv = (void *) 2,
                .update = sensor_update,
                .icon_type = IT_ALWAYS_ON,
                .help = "Canon's name. Location not known.",
            },
            {
                .name = "A",
                .priv = (void *) 3,
                .update = sensor_update,
                .icon_type = IT_ALWAYS_ON,
                .help = "Canon's name, location not known. Also in LiveView's top bar.",
            },
            {
                .name = "TFT",
                .priv = (void *) 4,
                .update = sensor_update,
                .icon_type = IT_ALWAYS_ON,
                .help = "Probably the rear screen.",
            },
            {
                .name = "SH",
                .priv = (void *) 5,
                .update = sensor_update,
                .icon_type = IT_ALWAYS_ON,
                .help = "Probably the shutter.",
            },
            {
                .name = "IISA",
                .priv = (void *) 6,
                .update = sensor_update,
                .icon_type = IT_ALWAYS_ON,
                .help = "Canon's name. Location not known.",
            },
            {
                .name = "IISB",
                .priv = (void *) 7,
                .update = sensor_update,
                .icon_type = IT_ALWAYS_ON,
                .help = "Canon's name. Location not known.",
            },
            MENU_EOL
        },
    },
    {
        .name = "Canon's free memory",
        .update = memory_update,
        .icon_type = IT_ALWAYS_ON,
        .help = "In Canon's main memory pool.",
    },
};

static void r5_menu_init()
{
    menu_add("Debug", r5_debug_menu, COUNT(r5_debug_menu));
}
INIT_FUNC("r5_menu", r5_menu_init);

/* ---- start ---- */

static int display_ready(void)
{
    uint32_t xcm = (uint32_t) _pXCM, sem = (uint32_t) winsys_sem;
    return xcm >= 0x1000 && xcm < 0x40000000 && !(xcm & 3) && sem && !(sem & 1)
        && _rgb_vram_info && DISPLAY_IS_ON && spare_rows(960 * 540 * 4);
}

static int marker_there(void)
{
    uint64_t size;
    return _FIO_GetFileSize64(MARKER, &size) == 0;
}

static int files_there(void)
{
    uint64_t size;
    return _FIO_GetFileSize64(ML_FILES, &size) == 0 && size;
}

static int write_marker(void)
{
    static uint8_t *dma;            /* the card's hardware reads it: uncached memory */
    if (!dma && !(dma = _alloc_dma_memory(32)))
        return 0;
    int fd = _FIO_CreateFile(MARKER);
    if (fd < 0)
        return 0;
    memcpy(dma, "menu\n", 5);
    int ok = _FIO_WriteFile(fd, dma, 5) == 5;
    canon_close_file(fd);
    return ok;
}

static uint32_t start(void)
{
    /* ML takes about 1.3 MB of Canon's memory; the rest stays for Canon */
    void *test = pool_try_allocate(MEM(MEMORY_POOL), 3 * 1024 * 1024);
    if (!test)
        return 1;
    pool_free(test);
    if (!find_gui_table())
        return 2;
    return ml_start_later() ? 0 : 3;
}

/* last: from here on ML gets the buttons */
static uint32_t take_buttons(void)
{
    gui_handler *table = find_gui_table();
    if (!table)
        return 2;
    memcpy(canon_handlers, table, sizeof(canon_handlers));
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    for (int i = 0; i < GMT_NFUNCS; i++)
        if (table[i])
            __atomic_store_n(&table[i], ml_gui_event, __ATOMIC_SEQ_CST);
    return 0;
}

static void failed(uint32_t error)
{
    if (!ml_error)
        ml_error = error;
    ml_state = ML_FAILED;
}

/* If ML crashes the camera while it starts, the marker file stays on the card and the next
 * start leaves ML out. After 20 s without a crash the marker goes away. */
void ml_step(uint32_t round)
{
    static uint32_t since;
    static int marker;

    if (ml_state == ML_WAITING)
    {
        if (round < 20 || !display_ready())
            return;
        since = round;
        /* the files first: a card that is not ready yet has no marker either */
        if (!files_there())
        {
            if (round >= CARD_ROUNDS)
                ml_state = ML_NO_FILES;
        }
        else if (marker_there())
        {
            marker = 1;
            ml_state = ML_SKIPPED;
        }
        else if (!write_marker())
        {
            marker = 1;             /* maybe there without content */
            failed(6);
        }
        else
        {
            marker = 1;
            ml_state = ML_STARTING;
            uint32_t r = start();
            if (r)
                failed(r);
        }
    }
    else if (ml_state == ML_STARTING)
    {
        if (ml_started && _rgb_vram_layer_id == LAYER)
        {
            uint32_t r = take_buttons();
            if (r)
                failed(r);
            else
                ml_state = ML_RUNNING;
        }
        else if (round - since >= 30)
            failed(ml_started ? 7 : 4);
    }
    if (marker && round - since >= 40)
    {
        _FIO_RemoveFile(MARKER);
        marker = 0;
    }
}

#ifdef CONFIG_PTP
/* for tests from the computer (usb.c); buttons only while ML would take them itself */
int ml_command(uint32_t what, uint32_t arg, uint32_t *out)
{
    switch (what)
    {
    case 0:
        out[0] = ml_state;
        out[1] = ml_error;
        out[2] = ml_state == ML_RUNNING && gui_menu_shown();
        out[3] = get_assert_msg()[0] ? (uint32_t) get_assert_msg() : 0;
        out[4] = MEM(MEM(MEMORY_POOL) + 0x28);
        return 1;
    case 1:
        out[0] = _rgb_vram_layer_id;
        out[1] = rgb_vram_info ? (uint32_t) CACHEABLE(rgb_vram_info->bitmap_data) : 0;
        out[2] = CURRENT_GUI_MODE;
        out[3] = events;
        out[4] = last_button;
        return 1;
    case 2:
        if (ml_state != ML_RUNNING || arg >= BGMT_PRESS_HALFSHUTTER
            || (!gui_menu_shown() && arg != BGMT_TRASH))
            return 0;
        /* not fake_simple_button(): while a computer is connected, Canon locks its buttons, and ML
         * then sends none. This one only reaches ML (ml_gui_event) */
        GUI_Control(arg, 0, FAKE_BTN, 0);
        return 1;
    case 3:
        if (ml_state != ML_RUNNING || gui_menu_shown())
            return 0;
        NotifyBox(5000, "Magic Lantern");
        return 1;
    case 6:                         /* the power goes off now on purpose: not a crash for src/module.c */
        if (ml_state != ML_RUNNING)
            return 0;
        out[0] = FIO_RemoveFile("ML/MODULES/LOADING.LCK");
        return 1;
    }
    return 0;
}
#endif
