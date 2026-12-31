/* src/patch_mmu.c, src/patch.c and src/dryos_rpc.c on a PC, with two made-up cores: for test_patch_mmu.py.
 * The cores take turns instead of running at once, so each run is the same: a core goes on until the code waits, asks for the
 * time or cleans a cache. The second core can come late or never, and DryOS can drop a request, as on the camera. */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>

/* The real headers of the camera, without the few things that need its processor */
#include "features.h"
#include "compiler.h"
#undef SIZE_CHECK_STRUCT        /* a pointer has 8 bytes here */
#define SIZE_CHECK_STRUCT(name, size) struct size_of_##name
#define uintptr_t uint32_t      /* addresses of the camera */
#include "dryos.h"
#include "tasks.h"
#include "cpu.h"
#include "mmu_utils.h"
#include "patch.h"

static void look(void);
static uint32_t interrupts_off(void);
static void interrupts_back(uint32_t before);
uint32_t core;
#define cli interrupts_off
#define sei interrupts_back
#define get_cpu_id() core
#define _sync_caches() do { } while (0)
#define asm(...) look()
const int most_patches = MAX_PATCHES;
char console[100];              /* the last line that patch.c has written */
#define puts(text) snprintf(console, sizeof(console), "%s", text)

/* one patch at boot, which the test fills in */
#define __PLATFORM_MMU_PATCHES_H__
static struct patch early_data_patches[0], normal_data_patches[1];
static struct function_hook_patch early_code_patches[0], normal_code_patches[0];
#include "../../src/patch.c"
#include "../../src/patch_mmu.c"
#include "../../src/dryos_rpc.c"
#undef asm

#define PROGRAM 0xE0200000u     /* made-up ROM: two pages that are remapped already, and one that is not */
#define RAM 0x10000000u
#define PAGE_WORDS (MMU_PAGE_SIZE / 4)
#define NEVER UINT64_MAX

uint32_t is_cpu1_ready = 1;

/* What the test sets */
uint64_t cpu1_comes_at;         /* until then the second core takes no request, in us */
int cpu1_serves = -1;           /* so many requests, then no more; -1: all */
int dryos_drops;                /* so many requests, without an error */
int changes_ram;                /* the second core changes the word in RAM just before it stands still */
int overwrites;                 /* the second core writes something else over the first word as soon as it is changed */

/* What it looks at */
uint64_t now_us;
int stops;                      /* how often the second core stood still */
int tables_taken;               /* how often it loaded the MMU tables */
int requests;
int half_seen;                  /* the second core ran while only one of the first two words was changed */
int half_seen_back;             /* the same, after it had seen both of them changed */
int blocks;                     /* memory that is taken and not given back */
int semaphore_taken;
int interrupts[2];
int slept_ms;
uint32_t stood;                 /* number of the request that it stands still for, 0: it runs */

static ucontext_t cores[2];
static char stack[256 * 1024];
static void (*slot)(void *);    /* DryOS has one, and calls it again until it is cleared */
static void *slot_value;

static void stuck(const char *where)
{
    fprintf(stderr, "waits without an end: %s\n", where);
    _exit(3);
}

static uint32_t interrupts_off(void) { return interrupts[core]++; }
static void interrupts_back(uint32_t before) { interrupts[core] = before; }

/* The other core's turn */
static void look(void)
{
    if (++now_us > 60000000)
        stuck("60 seconds");
    if (core == 1 && cpu1_stands != stood)
    {
        stood = cpu1_stands;
        stops += stood != 0;
    }
    const uint32_t me = core;
    core = !me;
    swapcontext(&cores[me], &cores[!me]);
}

static void second_core(void)
{
    uint32_t *word = (uint32_t *)(uint64_t)PROGRAM;
    for (int whole = 0;;)
    {
        const int half = (word[0] == 0x1000) != (word[1] == 0x1001);
        half_seen += half;
        half_seen_back += half && whole;
        whole |= word[0] != 0x1000 && word[1] != 0x1001;
        if (overwrites && word[0] != 0x1000)
            word[0] = 0xBAD;
        if (slot && now_us >= cpu1_comes_at && cpu1_serves)
        {
            if (cpu1_serves > 0) cpu1_serves--;
            if (changes_ram) *(uint32_t *)(uint64_t)RAM = 0xBAD;
            interrupts[1]++;
            slot(slot_value);
            interrupts[1]--;
        }
        look();
    }
}

int _request_RPC(void (*function)(void *), void *value)
{
    requests++;
    if (dryos_drops)
        dryos_drops--;
    else if (!slot)
    {
        slot = function;
        slot_value = value;
    }
    return 0;
}
int clear_RPC_request(void) { slot = NULL; return 0; }

int take_semaphore_now(struct semaphore *s)
{
    if (semaphore_taken) return 1;
    semaphore_taken = 1;
    return 0;
}
int take_semaphore(struct semaphore *s, int timeout)
{
    if (take_semaphore_now(s)) stuck("take_semaphore");
    return 0;
}
int give_semaphore(struct semaphore *s) { semaphore_taken = 0; return 0; }

uint64_t get_us_clock(void) { now_us += 10; look(); return now_us; }
int get_ms_clock(void) { return now_us / 1000; }
void msleep(int ms) { slept_ms += ms; now_us += ms * 1000; look(); }

void change_mmu_tables(uint8_t *a, uint8_t *b, uint32_t cpu_id)
{
    if (core == 1) tables_taken++;
    look();
}
void dcache_clean(uint32_t a, uint32_t b) { look(); }
void dcache_clean_multicore(uint32_t a, uint32_t b) { look(); }
void icache_invalidate(uint32_t a, uint32_t b) { look(); }

/* A remapped page is written directly here, there are no tables to change */
int32_t split_l1_supersection(uint32_t a, uint32_t b) { return 0; }
void replace_section_with_l2_table(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {}
void replace_rom_page(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {}
uint32_t get_l2_largepage_flags_from_l1_section(uint32_t a, uint32_t b) { return 0; }
void *memcpy_dryos(void *to, const void *from, uint32_t count) { return memcpy(to, from, count); }

#undef malloc
#undef free
extern void *malloc(size_t bytes);
extern void free(void *at);
/* Both take a semaphore, which the second core can hold */
void *__mem_malloc(size_t bytes, unsigned int flags, const char *name, unsigned int line)
{
    if (cpu1_stands || interrupts[0]) stuck("malloc");
    blocks++;
    return malloc(bytes);
}
void __mem_free(void *at)
{
    if (cpu1_stands) stuck("free");
    blocks -= at != NULL;
    free(at);
}

/* Only for the start of the camera, the memory of new pages and the menu, which no test gets to */
int sgi_wake_handler_index;
void register_wake_handler(void) { stuck("register_wake_handler"); }
int32_t copy_mmu_tables_ex(uint32_t a, uint32_t b, uint32_t c) { return 1; }
void *_AllocateMemory(size_t bytes) { return NULL; }
void _FreeMemory(void *at) {}
int GetSizeOfMaxRegion(int *bytes) { return 1; }
void menu_add(const char *name, struct menu_entry *entry, int count) {}
void menu_open_submenu(struct menu_entry *entry, int delta) {}

static struct mmu_L2_page_info table;
static uint8_t spare[MMU_PAGE_SIZE], level_one[MMU_L1_TABLE_SIZE];

/* The word n of the program is 0x1000 + n */
int prepare(void)
{
    const int access = PROT_READ | PROT_WRITE, how = MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED;
    uint8_t *program = mmap((void *)(uint64_t)PROGRAM, 3 * MMU_PAGE_SIZE, access, how, -1, 0);
    uint32_t *ram = mmap((void *)(uint64_t)RAM, 0x1000, access, how, -1, 0);
    if (program == MAP_FAILED || ram == MAP_FAILED)
        return -1;
    for (uint32_t i = 0; i < 3 * PAGE_WORDS; i++)
        ((uint32_t *)program)[i] = 0x1000 + i;
    *ram = 0x1000;
    table.phys_mem[0] = program;
    table.phys_mem[1] = program + MMU_PAGE_SIZE;
    table.virt_page_mapped = PROGRAM;
    table.in_use = 1;
    global_mmu_conf = (struct mmu_config){ .L1_table = level_one, .L2_tables = &table, .max_L2_tables = 1 };
    runtime_pages[0] = spare;
    mmu_globals_initialised = 1;

    getcontext(&cores[1]);
    cores[1].uc_stack.ss_sp = stack;
    cores[1].uc_stack.ss_size = sizeof(stack);
    makecontext(&cores[1], second_core, 0);
    return 0;
}

uint32_t word_at(uint32_t address) { return *(uint32_t *)(uint64_t)address; }
void let_pass(int us) { for (const uint64_t end = now_us + us; now_us < end;) look(); }
int number_of_patches(void) { return num_patches; }
int rows_in_the_menu(void)
{
    int rows = 0;
    while (patch_menu[0].children[rows].priv != MENU_EOL_PRIV)
        rows++;
    return rows;
}
int third_page_is_remapped(void) { return table.phys_mem[2] != NULL; }
void no_page_is_free(void) { runtime_pages[0] = NULL; }
void mmu_setup_has_failed(void) { mmu_globals_initialised = 0; }
int release_third_page(void) { return mmu_release_page(&table, 0, 2); }

struct change { uint32_t address, old_value, new_value, size; };

static struct patch as_patch(const struct change *c)
{
    static uint32_t eight[2][2];
    struct patch p = { .addr = (uint8_t *)(uint64_t)c->address, .size = c->size, .description = "test" };
    if (c->size <= 4)
    {
        p.old_value = c->old_value;
        p.new_value = c->new_value;
        return p;
    }
    for (int i = 0; i < 2; i++)
    {
        eight[0][i] = c->old_value + i;
        eight[1][i] = c->new_value + i;
    }
    p.old_values = (uint8_t *)eight[0];
    p.new_values = (uint8_t *)eight[1];
    return p;
}

int apply(const struct change *changes, uint32_t count, int together)
{
    struct patch list[count + 1];
    for (uint32_t i = 0; i < count; i++)
        list[i] = as_patch(&changes[i]);
    return (together ? apply_patches_together : apply_patches)(list, count);
}

int apply_at_boot(const struct change *change)
{
    normal_data_patches[0] = as_patch(change);
    return apply_normal_patches();
}
