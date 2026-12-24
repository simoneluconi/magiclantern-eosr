/** \file
 * bleusb for the R6 1.9.0: keep Bluetooth on while the USB cable is connected to a computer.
 *
 * Canon stops Bluetooth whenever USB is connected to a host: BLEMGR's SelectBleAction
 * (0xE07568FA, r4 = BLE state, *(0xF260)) prints " SelectBleAction : STOP(usbConnectTarget)"
 * when the state's usbConnectTarget word (+0x460) is non-zero. Canon recomputes that word from the
 * USB state, so the only lasting change is the check itself:
 *   E0756964  ldr.w r0, [r4, #0x460]    (stock word 0x0460F8D4)
 *   E0756968  cbz   r0, ...             (no USB target: no STOP)
 * becomes  movs r0, #0 ; nop  (0xBF002000), through ML's apply_patches (MMU remap, RAM only:
 * the ROM is stock at every boot).
 *
 * Useful on the bench (a phone app linked over Bluetooth while the camera is tethered over USB)
 * and for tethered shooting with a phone remote. Canon's GUI still greys "GPS device:
 * Smartphone" with USB connected; that setting is unaffected and works once set.
 *
 * SelectBleAction runs on Bluetooth events: the patch acts from the next one. Applied by the
 * module's task ~1.2 s after boot when ON, which is AFTER Canon's first evaluation: with USB
 * already plugged at power-on, Bluetooth stays off until Airplane mode on/off (tested 2026-12-20).
 * USB plugged after boot: the patch is already in place (not tested yet). The property behind the word is
 * PROP_CONNECT_TARGET 0x8003000F (BLEMGR's dispatcher 0xE04A9F24 stores it at +0x460); not
 * written here, it describes the USB link to the whole camera.
 */

#include <module.h>
#include <dryos.h>
#include <menu.h>
#include <patch.h>
#include <config.h>

/* src/patch_mmu.c (not declared in patch.h for modules) */
extern int mmu_reserve_pages_for_patches(const struct patch * patches, uint32_t count);

#define BU_CHECK_ADDR   0xE0756964      /* SelectBleAction: ldr.w r0, [r4, #0x460] */
#define BU_CHECK_STOCK  0x0460F8D4
#define BU_CHECK_PATCH  0xBF002000      /* movs r0, #0 ; nop */

#define RD32(a) (*(volatile uint32_t *)(a))

static CONFIG_INT("bleusb.on", bu_on, 0);       /* menu, saved */

static int bu_applied = 0;
static const char * bu_why = "";                /* why the last apply was refused, for the menu */

/* ML/LOGS/BLEUSB.LOG: one line per apply / removal (task context only, rare) */
static void bu_log(const char * fmt, ...)
{
    if (ml_shutdown_requested) return;
    char buf[128];
    va_list ap;
    va_start(ap, fmt);
    int n = snprintf(buf, sizeof(buf), "%d ", get_ms_clock());
    vsnprintf(buf + n, sizeof(buf) - n, fmt, ap);
    va_end(ap);
    FILE * f = FIO_CreateFileOrAppend("ML/LOGS/BLEUSB.LOG");
    if (!f) return;
    FIO_WriteFile(f, buf, strlen(buf));
    FIO_WriteFile(f, "\n", 1);
    FIO_CloseFile(f);
}

static void bu_apply(void)
{
    uint32_t now = RD32(BU_CHECK_ADDR);
    if (now != BU_CHECK_STOCK)
    {
        bu_why = "ROM not stock (other firmware or patch?)";
        bu_log("refused: %08x at %08x", now, BU_CHECK_ADDR);
        return;
    }
    struct patch p =
    {
        .addr = (uint8_t *) BU_CHECK_ADDR,
        .old_value = BU_CHECK_STOCK,
        .new_value = BU_CHECK_PATCH,
        .size = 4,
        .description = "bleusb: Bluetooth on with USB",
        .is_instruction = 1,
    };
    int r = mmu_reserve_pages_for_patches(&p, 1);
    if (r)
    {
        /* -6: Canon's pool is fragmented (many LCD <-> EVF switches), a restart gives it back */
        bu_why = r == -6 ? "Low memory: restart the camera" : "Not enough memory for the patch";
        bu_log("mmu_reserve_pages_for_patches = %d", r);
        return;
    }
    int e = apply_patches(&p, 1);
    bu_log("apply: %x, word now %08x", e, RD32(BU_CHECK_ADDR));
    if (e)
    {
        bu_why = e & E_PATCH_TOO_MANY_PATCHES ? "Too many ML patches active"
               : e & E_PATCH_BAD_MMU_PAGE ? "No MMU page left"
               : e & E_PATCH_OLD_VALUE_MISMATCH ? "ROM not stock (other firmware or patch?)"
               : e & E_PATCH_ALREADY_PATCHED ? "Already patched by something else"
               : "ROM patch refused";
        return;
    }
    bu_applied = 1;
    bu_why = "";
}

static void bu_remove(void)
{
    int e = unpatch_memory(BU_CHECK_ADDR);
    bu_log("remove: %x, word now %08x", e, RD32(BU_CHECK_ADDR));
    if (!e) bu_applied = 0;
}

/* Follows the menu entry: ON applies, OFF removes, without a restart. A refused apply or a failed
 * removal is not retried until the entry changes again (no log line every 200 ms). */
static void bu_task(void)
{
    int tried_apply = 0;
    int tried_remove = 0;
    TASK_LOOP
    {
        if (ml_shutdown_requested) break;
        if (bu_on)
        {
            tried_remove = 0;
            if (!bu_applied && !tried_apply)
            {
                bu_apply();
                tried_apply = 1;
            }
        }
        else
        {
            tried_apply = 0;
            if (bu_applied && !tried_remove)
            {
                bu_remove();
                tried_remove = 1;
            }
        }
        msleep(200);
    }
}

/* ------------------------------------------------------------------------
 * menu
 * ------------------------------------------------------------------------ */

static MENU_UPDATE_FUNC(bu_update)
{
    if (bu_on && !bu_applied && bu_why[0])
        MENU_SET_WARNING(MENU_WARN_NOT_WORKING, "Refused: %s", bu_why);
    else if (bu_on)
        MENU_SET_WARNING(MENU_WARN_INFO, "USB plugged at power-on: Airplane mode on and off once.");
}

static struct menu_entry bu_menu[] =
{
    {
        .name   = "Bluetooth with USB",
        .priv   = &bu_on,
        .max    = 1,
        .update = bu_update,
        .help   = "Keeps Bluetooth on with USB connected to a computer.",
        .help2  = "Phone GPS and remote shutter while tethered.",
    },
};

/* ------------------------------------------------------------------------
 * module
 * ------------------------------------------------------------------------ */

static unsigned int bu_init(void)
{
    if (!is_camera("R6", "*"))
    {
        printf("bleusb: R6 only\n");
        return CBR_RET_ERROR;
    }
    menu_add("Debug", bu_menu, COUNT(bu_menu));
    /* 0x1000 as alli/fps24: bu_log, mmu_reserve_pages_for_patches and apply_patches run on it */
    task_create("bleusb_task", 0x1e, 0x1000, bu_task, 0);
    return 0;
}

static unsigned int bu_deinit(void)
{
    /* at power off touch nothing: the patch is in RAM, stock at the next boot */
    if (ml_shutdown_requested) return 0;
    if (bu_applied) bu_remove();
    return 0;
}

MODULE_INFO_START()
    MODULE_INIT(bu_init)
    MODULE_DEINIT(bu_deinit)
MODULE_INFO_END()

MODULE_CONFIGS_START()
    MODULE_CONFIG(bu_on)
MODULE_CONFIGS_END()
