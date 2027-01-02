/* The module cine: a waveform that the camera's own chip counts, over the live picture for movies. The processor only draws the
 * lines and numbers, once, and again when they change.
 *
 * This file has the row in the menu, its settings and the task. cine_waveform.h says which file does what. While the row is off nothing is changed in
 * Canon's program, nothing is opened and no memory is taken, only the task looks at the switch. */
#include "dryos.h"
#include "module.h"
#include "config.h"
#include "menu.h"
#include "timer.h"
#include "cine_ml.h"
#include "cine_waveform.h"
#include "cine_log.h"

/* The settings, kept after power off */
static CONFIG_INT("cine.wave.on",    wave_on,    0);
static CONFIG_INT("cine.wave.size",  wave_size,  CINE_SIZE_TWICE);
static CONFIG_INT("cine.wave.left",  wave_left,  1);
static CONFIG_INT("cine.wave.scale", wave_scale, 1);
static CONFIG_INT("cine.wave.color", wave_color, CINE_TRACE_GREEN);
static CONFIG_INT("cine.wave.opacity", wave_opacity, CINE_OPACITY_60);

/* The settings in one word. A number that no row can give, as a damaged settings file has it, counts as the normal one */
static uint32_t choice_of_settings(void)
{
    const uint32_t size = (uint32_t)wave_size < CINE_SIZES_MANY ? (uint32_t)wave_size : CINE_SIZE_TWICE;
    const uint32_t color = (uint32_t)wave_color < CINE_TRACES ? (uint32_t)wave_color : CINE_TRACE_GREEN;
    const uint32_t opacity = (uint32_t)wave_opacity < CINE_OPACITIES ? (uint32_t)wave_opacity : CINE_OPACITY_60;
    return CINE_CHOICE_MAKE(size, wave_left != 0, wave_scale != 0, color) | CINE_OPACITY(opacity);
}

uint32_t cine_row_is_on(void) { return wave_on != 0; }

/* Below the row: why it does nothing, or nothing when all is well */
static MENU_UPDATE_FUNC(wave_update)
{
    const uint32_t why = cine_waveform_status(wave_on != 0);
    if (why)
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "%s", cine_reason_text(why));
    else if (wave_on && !cine_waveform_is_checked())
        MENU_SET_WARNING(MENU_WARN_INFO, "Comes about 5 s after the menu closes, once after a start.");
}

static MENU_UPDATE_FUNC(position_update)
{
    if (wave_size == CINE_SIZE_FULL)
        MENU_SET_WARNING(MENU_WARN_INFO, "Fullscreen stands in the middle.");
}

static struct menu_entry wave_menu[] =
{
    {
        .name   = "HW Waveform",        /* zebra.c keeps the place below its own row Waveform for this name */
        .priv   = &wave_on,
        .max    = 1,
        .update = wave_update,
        .help   = "Waveform that the camera's own chip counts, on every picture.",
        .help2  = "Movie mode, Full HD and 4K up to 60p. Not on HDMI.",
        .children = (struct menu_entry[])
        {
            {
                .name      = "Size",
                .priv      = &wave_size,
                .max       = CINE_SIZES_MANY - 1,
                .choices   = CHOICES("Normal", "2x", "Fullscreen"),
                .icon_type = IT_SIZE,
                .help      = "2x: twice as wide and high.",
                .help2     = "Fullscreen: over the whole picture.",
            },
            {
                .name      = "Position",
                .priv      = &wave_left,
                .max       = 1,
                .update    = position_update,
                .choices   = CHOICES("Right", "Left"),
                .icon_type = IT_DICE,
                .help      = "On which side of the picture it stands.",
            },
            {
                .name      = "Trace Color",
                .priv      = &wave_color,
                .max       = CINE_TRACES - 1,
                .choices   = CHOICES("White", "Green", "Amber"),
                .icon_type = IT_DICE,
                .help      = "The color of the trace.",
            },
            {
                .name      = "Opacity",
                .priv      = &wave_opacity,
                .max       = CINE_OPACITIES - 1,
                .choices   = CHOICES("100%", "80%", "60%", "40%", "20%"),
                .icon_type = IT_DICE,
                .help      = "Of trace and background. Lines and numbers stay as they are.",
                .help2     = "The lower, the more of the picture shines through.",
            },
            {
                .name      = "Lines and Numbers",
                .priv      = &wave_scale,
                .max       = 1,
                .help      = "White lines at 0, 20, 40 ... 100 percent, black ones between.",
                .help2     = "With Canon Log 0 and 100 are its black and white.",
            },
            MENU_EOL
        },
    },
};

/* The stack is in the module's own memory: none is asked from Magic Lantern */
static uint32_t stack[0x1000 / 4] __attribute__((aligned(8)));

static void wave_task(void *unused)
{
    (void)unused;
    msleep(1000);                       /* the other modules are loaded meanwhile */
    cine_log_write("module for EOS %s %s", CINE_CAMERA, CINE_FIRMWARE);
    TASK_LOOP
    {
        if (ml_shutdown_requested)
            break;
        cine_waveform_step(cine_row_is_on(), choice_of_settings());
        msleep(CINE_TICK_MS);
    }
    cine_opening.wanted = 0;            /* nobody looks after the unit any more */
}

static unsigned int cine_init(void)
{
    if (!is_camera(CINE_CAMERA, CINE_FIRMWARE))
    {
        printf("cine: EOS %s %s only\n", CINE_CAMERA, CINE_FIRMWARE);
        return CBR_RET_ERROR;
    }
    menu_add("Overlay", wave_menu, COUNT(wave_menu));
    const uint32_t task = (uint32_t)task_create_with_stack("cine_task", 0x1a, stack, sizeof(stack), wave_task, 0);
    return !task || (task & 1) ? CBR_RET_ERROR : 0;
}

MODULE_INFO_START()
    MODULE_INIT(cine_init)
MODULE_INFO_END()

MODULE_CONFIGS_START()
    MODULE_CONFIG(wave_on)
    MODULE_CONFIG(wave_size)
    MODULE_CONFIG(wave_left)
    MODULE_CONFIG(wave_scale)
    MODULE_CONFIG(wave_color)
    MODULE_CONFIG(wave_opacity)
MODULE_CONFIGS_END()
