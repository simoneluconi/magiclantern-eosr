/* Canon's own playback lists .CRM files (EOS R6 1.9.0).
 *
 * The card scan's per-file step ctgFileSet (E06E2D2C) classifies a .CRM (E06E2C54 returns 0x80)
 * but has no case for that type: the entry stays an "other file" (type bit 0, flag bit 1 "not
 * valid") and every count and listing skips it, also for a CRM from another camera. The rest of
 * the catalogue handles CRM (path builder, object type 7, the movie player's CRM reader). The
 * hook runs Canon's ctgFileSet unchanged and then fills a .CRM entry as its HEIF and movie
 * cases do (E06E2EB2, E06E3020, E06E32CC): type 0x80, the 4-character prefix at +0x14, movie
 * kind 5, valid, protect and archive from the FAT attributes, the day number.
 *
 * Cards are scanned when they are mounted, before modules load: the files already in DCIM are
 * registered once with FC_ReScanFile (E0776D94), and each take when it is closed.
 * Nothing is written to the card; without the module Canon hides the files again. */
#include <dryos.h>
#include <patch.h>
#include <patch_mmu.h>
#include <propvalues.h>
#include <fio-ml.h>
#include "crmraw.h"
#include "crm_names.h"

#define CTG_FILE_SET        0xE06E2D2Cu     /* (entry, dirent) */
#define CTG_FILE_SET_WORD   0xE06E3090u     /* the word its first ldr r3, [pc, #860] loads */
#define FC_RESCAN_FILE      0xE0776D94u     /* (handle): one file again, under the catalogue lock */
#define CTG_DCIM_FOLDER     100u            /* 100CANON */
#define CTG_TYPE_CRM        7u              /* object type of a CRM in a handle (E03578F8) */
#define CRM_PLAY_WORK_INSN  0xE0448534u     /* movs r0, #0x82 + the first half of a bl (word-aligned) */
#ifndef CRM_PLAY_DECODE
#define CRM_PLAY_DECODE 0                   /* see crm_writer.h: off until playback decodes safely */
#endif

/* entry (0x2C bytes, ctgFileProlog E06E23A6) and FIO find data */
#define E_FLAGS             2               /* bit 0 conflict, 1 not valid, 4 protect, 5 archive */
#define E_TYPES             4               /* u16: 1 other, 2 CRW/CR2/CR3, 4 JPG, 0x20 movie, 0x80 CRM, 0x100 HEIF, 0x200 illegal */
#define E_CRM_PREFIX        0x14
#define E_DAY               0x28            /* u16 */
#define E_MOVIE_KIND        0x2A            /* bits 0-2: CRM 5 */
#define D_ATTR              0
#define D_TIME              0x10
#define D_NAME              0x18            /* 8.3, upper case after Canon's step */

static const uint8_t ctg_file_set_code[8] = { 0x2D, 0xE9, 0xFF, 0x47, 0x0D, 0x46, 0xD7, 0x4B };
static const uint8_t fc_rescan_code[8]    = { 0xF8, 0xB5, 0xE3, 0xA5, 0x06, 0x46, 0x2B, 0x46 };

/* Canon's first three instructions (push.w {r0-r10, lr}; mov r5, r1; ldr r3, [pc, #860]), then
 * the rest of ctgFileSet in ROM; the pc-relative load reads the same ROM word */
int crm_ctg_canon(uint8_t *entry, uint8_t *dirent);
asm(
    ".text\n"
    ".syntax unified\n"
    ".thumb\n"
    ".align 2\n"
    ".global crm_ctg_canon\n"
    ".type crm_ctg_canon, %function\n"
    ".thumb_func\n"
    "crm_ctg_canon:\n"
    "    push.w  {r0-r10, lr}\n"
    "    mov     r5, r1\n"
    "    ldr     r3, 1f\n"
    "    ldr     r3, [r3]\n"
    "    ldr.w   pc, 2f\n"
    "    .align 2\n"
    "1:  .word   0xE06E3090\n"
    "2:  .word   0xE06E2D35\n"
    ".size crm_ctg_canon, . - crm_ctg_canon\n"
);

static int __attribute__((used)) crm_ctg_hook(uint8_t *e, uint8_t *de)
{
    uint16_t before = *(volatile uint16_t *)(e + E_TYPES);
    int ret = crm_ctg_canon(e, de);
    const char *n = (const char *)(de + D_NAME);
    if (n[8] != '.' || n[9] != 'C' || n[10] != 'R' || n[11] != 'M' || n[12]) return ret;
    uint16_t t = *(volatile uint16_t *)(e + E_TYPES);
    /* only Canon's "other file" verdict: not a conflict, an illegal attribute or an entry that
     * already holds a CR3/JPG/movie/CRM/HEIF of the same number */
    if (!(t & 1u) || (t & 0x3A6u) || (e[E_FLAGS] & 1u)) return ret;
    if (!(before & 1u)) t &= (uint16_t)~1u;
    for (int i = 0; i < 4; i++) e[E_CRM_PREFIX + i] = (uint8_t)n[i];
    e[E_MOVIE_KIND] = (uint8_t)((e[E_MOVIE_KIND] & ~7u) | 5u);
    *(volatile uint16_t *)(e + E_DAY) = (uint16_t)(*(volatile uint32_t *)(de + D_TIME) / 86400u);
    e[E_FLAGS] = (uint8_t)((e[E_FLAGS] & ~2u) | ((de[D_ATTR] & 1u) << 4) | (((de[D_ATTR] >> 5) & 1u) << 5));
    *(volatile uint16_t *)(e + E_TYPES) = (uint16_t)(t | 0x80u);
    return ret;
}

static int play_state;              /* 0 not yet, 1 on, -1 refused */

static int code_is(uint32_t at, const uint8_t *b)
{
    for (int i = 0; i < 8; i++) if (((const volatile uint8_t *)(uintptr_t)at)[i] != b[i]) return 0;
    return 1;
}

/* Canon registers DCIM/100CANON/<prefix>nnnn.CRM of card drive ('A', 'B') again, through the hook */
void crm_play_register(char drive, uint32_t number)
{
    if (play_state != 1 || (drive != 'A' && drive != 'B') || !number || number > 9999u) return;
    uint32_t handle = ((uint32_t)(drive - 'A' + 1) << 30) | (CTG_DCIM_FOLDER << 18) | (number << 4) | CTG_TYPE_CRM;
    int r = ((int (*)(uint32_t))(FC_RESCAN_FILE | 1u))(handle);
    char card[2] = { drive, 0 };
    if (r) crm_note("playback: rescan of card %s 100-%04d refused (%x)", card, (int)number, r);
}

/* a take whose header was written (an ftyp box first): a take cut off by a power loss has a
 * zeroed header region, which Canon's browse code is not shown */
static int has_header(const char *dir, const char *name)
{
    char path[48];
    snprintf(path, sizeof(path), "%s%s", dir, name);
    uint8_t *buf = fio_malloc(512);
    if (!buf) return 0;
    int ok = 0;
    FILE *f = FIO_OpenFile(path, O_RDONLY | O_SYNC);
    if (f)
    {
        ok = FIO_ReadFile(f, buf, 512) == 512 && !memcmp(buf + 4, "ftyp", 4);
        FIO_CloseFile(f);
    }
    fio_free(buf);
    return ok;
}

/* the CRMs already in X:/DCIM/100CANON (the scan at mount left them hidden) */
static void register_all(char drive)
{
    char dir[] = "A:/" CRM_DCIM_DIR "/";
    dir[0] = drive;
    if (!is_dir(dir)) return;
    struct fio_file *file = alloc_fio_file();
    if (!file) return;
    /* the names first, the files read after the directory search is closed */
    static char names[128][13];
    int found = 0, n = 0;
    struct fio_dirent *d = FIO_FindFirstEx(dir, file);
    if (!IS_ERROR(d))
    {
        do
        {
            struct file_info info = convert_fio_file_info(file);
            const char *s = info.name;
            if (!(info.mode & ATTR_DIRECTORY) && crm_dcim_number(s) && !strcmp(s + 8, ".CRM") && found < 128)
                snprintf(names[found++], sizeof(names[0]), "%s", s);
        } while (FIO_FindNextEx(d, file) == 0);
        FIO_FindClose(d);
    }
    free(file);
    for (int i = 0; i < found; i++)
        if (has_header(dir, names[i])) { crm_play_register(drive, crm_dcim_number(names[i])); n++; }
    if (n || found) crm_note("playback: %d of %d CRM in %s registered", n, found, dir);
}

/* once, from the seconds clock: outside playback and Canon dialogs, not recording */
void crm_play_step(void)
{
    if (play_state || is_play_or_qr_mode() || RECORDING || gui_state != GUISTATE_IDLE) return;
    if (!code_is(CTG_FILE_SET, ctg_file_set_code) || !code_is(FC_RESCAN_FILE, fc_rescan_code)
        || *(const volatile uint32_t *)CTG_FILE_SET_WORD != 0xE0FC5874u)
    {
        play_state = -1;
        crm_note("playback: Canon code differs, .CRM stay hidden");
        return;
    }
    struct function_hook_patch hook = {
        .patch_addr = CTG_FILE_SET,
        .target_function_addr = (uint32_t)crm_ctg_hook,
        .description = "crmraw: .CRM in playback",
    };
    memcpy(hook.orig_content, ctg_file_set_code, sizeof(ctg_file_set_code));
    static uint8_t hook_code[8];
    struct patch p[2];
    uint32_t n = 1;
    int err = convert_f_patch_to_patch(&hook, &p[0], hook_code);
#if CRM_PLAY_DECODE
    /* The player's CRM memory set-up (E0448520) asks Canon's resource manager for work memory
     * user 0x82, which none of the R6's tables has: Canon asserts (RscMgrWorkMem.c 720). MP4
     * playback asks for user 0x33 at the same point (E044848E), large enough for what the CRM
     * path reads (parts 0 and 1); only one movie plays at a time. movs r0, #0x82 -> #0x33. */
    p[1] = (struct patch) {
        .addr = (uint8_t *)CRM_PLAY_WORK_INSN, .old_value = 0xF36A2082u, .new_value = 0xF36A2033u,
        .size = 4, .description = "crmraw: CRM playback work memory", .is_instruction = 1,
    };
    n = 2;
#endif
    if (!err) err = mmu_reserve_pages_for_patches(p, n);
    if (!err) err = apply_patches(p, n);
    play_state = err ? -1 : 1;
    crm_note("playback hook: %s (%d)", err ? "refused" : "on", err);
    if (play_state == 1) { register_all('A'); register_all('B'); }
}

int crm_play_on(void) { return play_state == 1; }
