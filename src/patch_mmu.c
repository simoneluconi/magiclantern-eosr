// Memory patching, using MMU on supported cams,
// so far seems to be Digic 7, 8 and X.

#include <dryos.h>
#include "patch.h"
#include "mmu_utils.h"
#include "dryos_rpc.h"
#include "sgi.h"
#include "cpu.h"

#if defined(CONFIG_MMU_REMAP)

#ifndef CONFIG_DIGIC_78X
#error "So far, we've only seen MMU on Digic 7 and up.  This file makes that assumption re assembly, you'll need to fix something"
#endif

#ifndef CONFIG_RPC
#error "We use inter-core RPC on MMU cams to reduce the window where the two cores see different memory content"
// The RPC stuff is pretty easy to find and this removes a lot of conditional ifdefs,
// for having cpu0 get cpu1 to take MMU updates
#endif

#ifndef CONFIG_MMU
#error "Attempting to build patch_mmu.c but cam not listed as having an MMU - this is probably a mistake"
#endif

// CONFIG_MMU_RUNTIME_PAGES: this many more 64kB pages for patches, taken
// from Canon's AllocateMemory pool once DryOS is up (mmu_runtime_pages_init),
// instead of from the memory reserved at boot. Their L2 tables come from the
// same allocation; the boot space only holds the small mmu_L2_page_info
// structs for them. Early patches can't use them. For cams where the boot
// space comes out of a small user_mem.
#ifdef CONFIG_MMU_RUNTIME_PAGES
#define MMU_RUNTIME_PAGES CONFIG_MMU_RUNTIME_PAGES
#else
#define MMU_RUNTIME_PAGES 0
#endif

// CONFIG_MMU_RUNTIME_L2_TABLES: how many L2 tables (one per 1 MB section
// holding remapped pages) the runtime pages can use. Pages in the same
// section share a table, so this can be lower than the page count; it is
// one per runtime page by default.
#ifdef CONFIG_MMU_RUNTIME_L2_TABLES
#define MMU_RUNTIME_L2_TABLES CONFIG_MMU_RUNTIME_L2_TABLES
#else
#define MMU_RUNTIME_L2_TABLES MMU_RUNTIME_PAGES
#endif

// CONFIG_MMU_RUNTIME_PAGES_MAX: room for this many runtime pages in all.
// CONFIG_MMU_RUNTIME_PAGES of them are taken at boot; a feature that needs
// more only while it is enabled takes them with
// mmu_reserve_pages_for_patches().
// Defaults to CONFIG_MMU_RUNTIME_PAGES (nothing on demand).
#ifdef CONFIG_MMU_RUNTIME_PAGES_MAX
#define MMU_RUNTIME_PAGES_MAX CONFIG_MMU_RUNTIME_PAGES_MAX
#else
#define MMU_RUNTIME_PAGES_MAX MMU_RUNTIME_PAGES
#endif
#if MMU_RUNTIME_PAGES_MAX < MMU_RUNTIME_PAGES
#error "CONFIG_MMU_RUNTIME_PAGES_MAX must be at least CONFIG_MMU_RUNTIME_PAGES"
#endif
#if MMU_RUNTIME_PAGES_MAX > 0
static uint8_t *runtime_pages[MMU_RUNTIME_PAGES_MAX];
#endif

// CONFIG_MMU_RUNTIME_PAGES_PER_BLOCK: mmu_reserve_pages_for_patches() takes
// at most this many pages per AllocateMemory block. Canon's pool can be too
// fragmented for a large block: on R6 a ~710 kB one failed once while
// 4-page steps worked.
#ifdef CONFIG_MMU_RUNTIME_PAGES_PER_BLOCK
#define MMU_RUNTIME_PAGES_PER_BLOCK CONFIG_MMU_RUNTIME_PAGES_PER_BLOCK
#else
#define MMU_RUNTIME_PAGES_PER_BLOCK 4
#endif
#if MMU_RUNTIME_PAGES_PER_BLOCK < 1
#error "CONFIG_MMU_RUNTIME_PAGES_PER_BLOCK must be at least 1"
#endif

#if !defined(PTR_ALLOC_MEM_START)
// If AllocMem start is defined, we assume MMU tables should be located there.
// Otherwise we reserve space in magiclantern.bin for CONFIG_MMU_REMAP_PAGES
// remapped pages.  calc_mmu_globals() gives each page its own L2 table:
// 0x10000 per remapped page, (0x10000 aligned)
//  0x4900 for the L1 table, (0x4000 aligned)
//   0x300 padding
//   0x400 per L2 table (0x400 aligned) // need one per 1MB region containing remaps
// sizeof(struct mmu_L2_page_info) per L2 table
// sizeof(struct mmu_L2_page_info) per runtime L2 table (the table itself is
//   allocated with the runtime pages)
//
// A cam can set CONFIG_MMU_REMAP_PAGES in internals.h when its patches
// touch more than one 64kB page.  Each page costs about 65kB of RAM.
//
// Its own section, first in .bss (magiclantern.lds.S): in this file's .bss, its
// 64 kB alignment padded both the file's other variables and the array to 64 kB
// boundaries (R6: 50 + 53 + 65 kB of padding, taken from DryOS user_mem).
#ifndef CONFIG_MMU_REMAP_PAGES
#define CONFIG_MMU_REMAP_PAGES 1
#endif
#if CONFIG_MMU_REMAP_PAGES < 1
#error "CONFIG_MMU_REMAP_PAGES must be at least 1"
#endif
static uint8_t generic_mmu_space[CONFIG_MMU_REMAP_PAGES * (MMU_PAGE_SIZE
                                                           + MMU_L2_TABLE_SIZE
                                                           + sizeof(struct mmu_L2_page_info))
                                 + MMU_RUNTIME_L2_TABLES * sizeof(struct mmu_L2_page_info)
                                 + MMU_L1_TABLE_SIZE + 0x300]
               __attribute__((aligned(0x10000), section(".bss.mmu_space")));
#endif

#include "platform/mmu_patches.h"

extern uint32_t is_cpu1_ready; // set via task_create_ex() on cpu1, cpu1_ready()

// This function expects a bitfield of cpu_ids. Bit 0 is cpu0, bit 1 cpu1, etc.
extern int send_software_interrupt(uint32_t interrupt, uint32_t shifted_cpu_id);
extern void *memcpy_dryos(void *dst, const void *src, uint32_t count);
//extern void early_printf(char *fmt, ...);

// Boot pages are handed out in order and kept for the boot (the early and
// permanent patches use them). Runtime pages (runtime_pages[k], NULL where no
// page is backed) are taken lowest free first and come back when nothing is
// patched in them any more (mmu_release_step), so the newest blocks empty
// first and can go back to Canon.
static uint32_t boot_pages_used = 0;
#if MMU_RUNTIME_PAGES_MAX > 64
#error "MMU_RUNTIME_PAGES_MAX: runtime page slots are tracked in a 64-bit mask"
#endif
#if MMU_RUNTIME_PAGES_MAX > 0
static uint64_t runtime_used = 0;   // bit k: runtime_pages[k] backs a remapped page
#endif

// Free pages: boot pages not handed out yet, plus backed runtime pages not in use.
static uint32_t free_backing_pages(void)
{
    uint32_t n = global_mmu_conf.max_64k_pages_remapped - boot_pages_used;
#if MMU_RUNTIME_PAGES_MAX > 0
    for (uint32_t k = 0; k < MMU_RUNTIME_PAGES_MAX; k++)
        if (runtime_pages[k] && !(runtime_used & (1ULL << k)))
            n++;
#endif
    return n;
}

static uint8_t *take_backing_page(void)
{
    if (boot_pages_used < global_mmu_conf.max_64k_pages_remapped)
        return global_mmu_conf.phys_mem_pages + MMU_PAGE_SIZE * boot_pages_used++;
#if MMU_RUNTIME_PAGES_MAX > 0
    for (uint32_t k = 0; k < MMU_RUNTIME_PAGES_MAX; k++)
    {
        if (runtime_pages[k] && !(runtime_used & (1ULL << k)))
        {
            runtime_used |= 1ULL << k;
            return runtime_pages[k];
        }
    }
#endif
    return NULL;
}

static int assign_64k_to_L2_table(struct patch *patch,
                                  struct mmu_L2_page_info *L2_page)
{
    // SJE TODO can / should we use a semaphore here?  I'm not sure we can
    // given the fairly early context we want to call this.

    // An L2 section is split into 64kB "large pages", of which there can be 16
    // in use.  Determine which of these wants to be used.
    uint32_t i = (uint32_t)patch->addr & 0x000f0000;
    i >>= 16;
    qprintf("L2 backing page index: 0x%08x\n", i);

    // If possible, use that page, else, bail (we have run out of
    // available RAM to use for backing ROM edits).
    uint8_t **pages = L2_page->phys_mem;
    if (pages[i] == NULL)
    {
        pages[i] = take_backing_page();
        if (pages[i] == NULL)
            return -1;
        qprintf("Rom->Ram copy: 0x%08x, 0x%08x\n", (uint32_t)patch->addr & 0xffff0000, pages[i]);
        memcpy_dryos(pages[i],
                     (uint8_t *)((uint32_t)patch->addr & 0xffff0000),
                     MMU_PAGE_SIZE);
    }
    else
    { // We hit a page already allocated by a previous patch
      // and can re-use it.
        return 0;
    }
    return 0;
}

// Given an array of possible pages, some of which may be in use,
// determine which page should be used for a given patch.
// 
// This is to make patches in the same 64kB region use the same
// page in ram.
//
// Returns info on the L2 table that should be use for the patch.
// Which ram page within that region can be determined by masking
// the patch address, an L2 table handles 1MB of ram and can have
// up to 16 associated 64k ram pages assigned.  This depends on
// global_mmu_conf.max_64k_pages_remapped, which is a limit
// across *all* L2 tables.
//
// Returns NULL if no page can be found; this means there are too
// many patches for the pages, all are in use and the patch
// doesn't share an address.  Or, that a patch spans a 64kB
// boundary, this is not handled.
static struct mmu_L2_page_info *find_L2_for_patch(struct patch *patch,
                                                  struct mmu_L2_page_info *l2_pages,
                                                  uint32_t num_pages)
{
    // L2 tables cover 1MB of remapped mem each

    if (num_pages == 0)
        return NULL;

    // check our patch doesn't span two 64kB pages, this is unhandled (currently)
    if (patch->addr + patch->size > (uint8_t *)(((uint32_t)patch->addr & 0xffff0000) + MMU_PAGE_SIZE))
        return NULL;

    // loop backwards so we assign unused pages forwards,
    // meaning if called on a sorted set of pages they're
    // assigned sorted by address.
    struct mmu_L2_page_info *unused_page = NULL;
    struct mmu_L2_page_info *l2_page = NULL;
    for(uint32_t i = num_pages; i != 0; i--)
    {
        l2_page = (l2_pages + i - 1);
        if (l2_page->virt_page_mapped == ((uint32_t)patch->addr & 0xfff00000) &&
            l2_page->in_use)
        {
            if (assign_64k_to_L2_table(patch, l2_page) == 0)
                return l2_page;
            else
                return NULL;
        }
        else if (l2_page->in_use == 0
#if MMU_RUNTIME_L2_TABLES > 0
                 && l2_page->L2_table != NULL // runtime table not allocated (yet)
#endif
                )
        {
            unused_page = l2_page;
        }
    }
    if(unused_page == NULL) // no matching pages and no free pages; too many patches
    {
        //early_printf("Too many distinct patch addresses for available patch pages\n");
        return NULL;
    }

    // page was free, no matches found, use this page
    if (assign_64k_to_L2_table(patch, unused_page) == 0)
    {
        unused_page->virt_page_mapped = (uint32_t)patch->addr & 0xfff00000;
        return unused_page;
    }
    return NULL; // could not assign 64k page, probably exhausted pool of pages
}

// Given info on a set of translation tables, and info about a patch,
// update the tables to redirect accesses to some address range to
// a copy held in ram.  This copy will be edited as described by the patch.
// Note this does not instruct the CPU to use the new tables.
//
// The patch struct describes what address should be patched,
// individual patches can be large (up to 64kB).
//
// NB this function doesn't update TTBR registers.
// It does invalidate relevant cache entries.
//
// You shouldn't call this directly, instead use apply_patch(),
// which handles sleep/wake of cpu1, and ensuring it also takes the patch.
// L2 large page flags: flags_rom as Canon maps ROM, flags_new the same with
// RAM's memory type (for a ROM page backed by a RAM copy).
static void mmu_page_flags(uint32_t *flags_rom, uint32_t *flags_new)
{
    uint32_t rom_base_addr = MAIN_FIRMWARE_ADDR & 0xff000000;
    // get original rom and ram memory flags
    *flags_rom = get_l2_largepage_flags_from_l1_section(rom_base_addr, CANON_ORIG_MMU_TABLE_ADDR);
    uint32_t flags_ram = get_l2_largepage_flags_from_l1_section(0x10000000, CANON_ORIG_MMU_TABLE_ADDR);
    // determine flags for our L2 page to give it RAM cache attributes
    *flags_new = (*flags_rom & ~L2_LARGEPAGE_MEMTYPE_MASK) | (flags_ram & L2_LARGEPAGE_MEMTYPE_MASK);
}

static int apply_data_patch(struct mmu_config *mmu_conf,
                            struct patch *patch)
{
    uint32_t flags_rom, flags_new;
    mmu_page_flags(&flags_rom, &flags_new);

    qprintf("\npatch->addr: 0x%08x\n", (uint32_t)(patch->addr));

    uint32_t aligned_patch_addr = (uint32_t)patch->addr & 0xffff0000;

    // NB there is no check for whether address being patched is originally in ram.
    // It's wasteful to use this routine to patch ram.
    // If you use apply_patches(), it should only get to here if you're targeting rom.

    struct mmu_L2_page_info *target_page = find_L2_for_patch(patch,
                                                             mmu_conf->L2_tables,
                                                             mmu_conf->max_L2_tables);

    if (target_page == NULL)
    {
        qprintf("Target page NULL: 0x%08x\n", patch);
        return E_PATCH_BAD_MMU_PAGE;
    }
    if (patch->size < 4)
    {
        qprintf("Not applying patch, size < 4\n");
        return E_PATCH_TOO_SMALL;
    }

    // add page to tables
    qprintf("Doing TT edit: 0x%08x\n", aligned_patch_addr);
    qprintf("Target L2: 0x%08x\n", target_page->L2_table);

    qprintf("Splitting L1 for: 0x%08x\n", patch->addr);
    // point containing L1 table entry to our L2
    split_l1_supersection((uint32_t)patch->addr, (uint32_t)mmu_conf->L1_table);
    if (target_page->in_use == 0)
    { // this wipes the L2 table so we must only do it the first time
      // we map a page in this section.
      // The pages of the section that still point to ROM keep ROM's memory
      // type (outer write-back). With RAM's type (outer non-cacheable) they
      // lose the L2 cache for the rest of the boot: on the R6 the time limit
      // remaps a page in 0xE07 (DryOS kernel: semaphores, scheduler, memory),
      // the whole kernel slowed down, and quick REC stops at 50/59.94p with
      // Canon's "Standby: Low res." froze the camera (issues #14 / #16).
      // Only the page remapped to RAM below gets RAM's type.
        replace_section_with_l2_table((uint32_t)patch->addr,
                                      (uint32_t)mmu_conf->L1_table,
                                      (uint32_t)target_page->L2_table,
                                      flags_rom);
        target_page->in_use = 1;
    }

    // Remap ROM page in RAM
    uint32_t i = (uint32_t)patch->addr & 0x000f0000;
    i >>= 16;
    qprintf("Phys mem: 0x%08x\n", target_page->phys_mem[i]);
    replace_rom_page(aligned_patch_addr,
                     (uint32_t)target_page->phys_mem[i],
                     (uint32_t)target_page->L2_table,
                     flags_new);

    // Edit patch region in RAM copy
    if (patch->size > 4)
    {
        memcpy_dryos(target_page->phys_mem[i] + ((uint32_t)patch->addr & 0xffff),
                     patch->new_values,
                     patch->size);
        qprintf("*patch->new_values: 0x%08x\n\n", *patch->new_values);
    }
    else if (patch->size == 4)
    {
        qprintf("target: 0x%x\n", (target_page->phys_mem[i] + ((uint32_t)patch->addr & 0xffff)));
        *(uint32_t *)(target_page->phys_mem[i] + ((uint32_t)patch->addr & 0xffff)) = patch->new_value;
        qprintf("patch->new_value: 0x%08x\n\n", patch->new_value);
    }

    // sync caches over edited table region
    dcache_clean((uint32_t)target_page->L2_table, MMU_L2_TABLE_SIZE);
    dcache_clean_multicore((uint32_t)target_page->L2_table, MMU_L2_TABLE_SIZE);

    // ensure icache takes new code if relevant
    icache_invalidate((uint32_t)patch->addr, MMU_PAGE_SIZE);

    dcache_clean((uint32_t)mmu_conf->L1_table, MMU_L1_TABLE_SIZE);
    dcache_clean_multicore((uint32_t)mmu_conf->L1_table, MMU_L1_TABLE_SIZE);

    dcache_clean((uint32_t)target_page->phys_mem[i], MMU_PAGE_SIZE);
    dcache_clean(aligned_patch_addr, MMU_PAGE_SIZE);

    return 0;
}

struct mmu_config global_mmu_conf = {0};

// Given a region described by start_addr and size,
// attempts to fit required MMU structures inside it.
// The more space, the more pages will be available
// to simultaneously remap.  We use 64kB pages for a
// guesstimated tradeoff between flexibility and speed.
//
// Below a minimum size, it isn't possible to remap,
// and a negative value will be returned to signify error.
//
// This adjusts global_mmu_conf, but doesn't do any
// copying / setup of MMU structs themselves.
static int calc_mmu_globals(uint32_t start_addr, uint32_t size)
{
    // absolute minimum size is 1 64kB page (0x10000),
    // 1 L1 table (0x4900), 1 L2 table (0x400) and
    // 1 struct to track metadata.  In that order we
    // need 0x300 padding to meet alignment for L2 table.
    uint32_t min_required_space = MMU_PAGE_SIZE + MMU_L1_TABLE_SIZE
                                  + 0x300 + MMU_L2_TABLE_SIZE
                                  + sizeof(struct mmu_L2_page_info);
    if (size < min_required_space)
        return -1;

    // We have various alignment requirements.  We can work from
    // either end of the region.  Find the end needing the smallest
    // change to fit our highest alignment req.
    uint32_t start_adjust = MMU_PAGE_SIZE - (start_addr & (MMU_PAGE_SIZE - 1));
    if (start_adjust == MMU_PAGE_SIZE)
        start_adjust = 0;

    uint32_t end_addr = start_addr + size;
    uint32_t end_adjust = end_addr & (MMU_PAGE_SIZE - 1);
    uint32_t aligned_end = end_addr & ~(MMU_PAGE_SIZE - 1);

    int fill_forwards = 1;
    uint32_t aligned_start = start_addr + start_adjust;
    uint32_t aligned_space = end_addr - start_addr - start_adjust;
    if (end_adjust < start_adjust)
    {
        fill_forwards = 0;
        aligned_space = aligned_end - start_addr;
    }

    qprintf("Start, size, end: %x, %x, %x\n", start_addr, size, end_addr);
    qprintf("start_adj, end_adj: %x, %x\n", start_adjust, end_adjust);
    qprintf("Fill, space: %d, %x\n",
            fill_forwards, aligned_space);

    if (aligned_space < min_required_space)
        return -2;

    // Now we know it's possible to fit some set of structs
    // in the available space.  We have some fixed things, and
    // some variable things.
    //
    // There's a single 0x4900 size, 0x4000 aligned region,
    // the L1 table.
    //
    // Every remap in a unique 0x10_0000 VA region requires
    // an L2 table, size 0x400, 0x400 aligned, and we have
    // some metadata for each L2 table (no specific alignment
    // requirements, it contains pointers and dwords, so, 4).
    //
    // Every page we remap requires a 0x1_0000 region,
    // which must be 0x1_0000 aligned.
    //
    // For example, if you want to remap 0xe003_2000,
    // you need an L2 table for the 0xe000_0000:0xe010_0000
    // region, and some 0x1_0000 aligned block that will hold
    // the new content for 0xe003_0000:0xe004_0000.
    //
    // If you then want to edit 0xe003_3000, no new
    // space is required.  If you want to edit 0xe004_1000,
    // you need a new 64k page, but you don't need a new L2
    // table.

    // Our strategy for using the space is fairly simple.
    //
    // There's never any point having more L2 tables
    // than 64k pages.  L2 tables are small, so we waste
    // little if we have one for every possible 64k page,
    // even if some end up unused.
    //
    // Therefore, try and fit as many 64k pages as possible,
    // backing off one page if needed to fit the other structs.

    uint8_t *L2_tables = NULL;
    uint32_t num_64k_pages = aligned_space / MMU_PAGE_SIZE;
    qprintf("num pages: %d\n", num_64k_pages);
    int reqs_met = 0;
    while(!reqs_met && num_64k_pages > 0)
    {
        global_mmu_conf.max_64k_pages_remapped = num_64k_pages;
        // one L2 table per boot page here, plus info structs for the
        // runtime tables, which are allocated with the runtime pages
        uint32_t n_L2 = num_64k_pages + MMU_RUNTIME_L2_TABLES;
        uint32_t n_L2_here = num_64k_pages;
        global_mmu_conf.max_L2_tables = n_L2;
        if (fill_forwards)
        {
            global_mmu_conf.phys_mem_pages = (uint8_t *)aligned_start;
            global_mmu_conf.L1_table = (uint8_t *)(aligned_start
                                        + MMU_PAGE_SIZE * num_64k_pages);
            uint32_t L1_table_end = (uint32_t)global_mmu_conf.L1_table + MMU_L1_TABLE_SIZE;

            // pad to align on 0x400 for L2 tables
            L2_tables = (uint8_t *)ROUND_UP(L1_table_end, MMU_L2_TABLE_SIZE);
            uint32_t L2_tables_end = (uint32_t)L2_tables
                                        + MMU_L2_TABLE_SIZE * n_L2_here;

            // need space for L2 info structs.  These are small
            // and may fit in the padding gap
            struct mmu_L2_page_info *L2_info_start = NULL;
            if ((uint32_t)L2_tables - L1_table_end
                > sizeof(struct mmu_L2_page_info) * n_L2)
            {
                L2_info_start = (struct mmu_L2_page_info *)L1_table_end;
            }
            else
            {
                L2_info_start = (struct mmu_L2_page_info *)L2_tables_end;
            }
            uint32_t L2_info_end = (uint32_t)L2_info_start
                                    + sizeof(struct mmu_L2_page_info) * n_L2;
            global_mmu_conf.L2_tables = L2_info_start;

            // check if the proposed arrangement goes outside available space
            if ((L2_info_end <= end_addr)
                && (L2_tables_end <= end_addr))
            { // everything fits, exit the loop
                qprintf("met reqs, fill forwards\n");
                reqs_met = 1;
            }
        }
        else
        {
            uint32_t phys_mem_start = (aligned_end - MMU_PAGE_SIZE * num_64k_pages);
            if (phys_mem_start < start_addr)
                goto cont;
            global_mmu_conf.phys_mem_pages = (uint8_t *)phys_mem_start;

            // L2 tables align well with the start of the 64k pages
            L2_tables = (uint8_t *)(phys_mem_start - MMU_L2_TABLE_SIZE * n_L2_here);
            if ((uint32_t)L2_tables < start_addr)
                goto cont;

            // L1 table before those
            global_mmu_conf.L1_table = (uint8_t *)(ROUND_DOWN(
                            (uint32_t)L2_tables - MMU_L1_TABLE_SIZE, MMU_L1_TABLE_ALIGN));
            if ((uint32_t)global_mmu_conf.L1_table < start_addr)
                goto cont;

            // L1 table is a weird size so there will be a gap,
            // try and fit things in it.
            uint32_t L1_table_end = (uint32_t)global_mmu_conf.L1_table + MMU_L1_TABLE_SIZE;
            uint32_t L2_tables_start = (uint32_t)L2_tables;
            struct mmu_L2_page_info *L2_info_start = NULL;
            if (L2_tables_start - L1_table_end
                > sizeof(struct mmu_L2_page_info) * n_L2)
            {
                L2_info_start = (struct mmu_L2_page_info *)L1_table_end;
            }
            else
            {
                L2_info_start = (struct mmu_L2_page_info *)(global_mmu_conf.L1_table
                                    - (sizeof(struct mmu_L2_page_info) * n_L2));
            }
            if ((uint32_t)L2_info_start < start_addr)
                goto cont;
            global_mmu_conf.L2_tables = L2_info_start;
            qprintf("met reqs, fill backwards\n");
            reqs_met = 1;
        }
    cont:
        qprintf("reducing pages\n");
        num_64k_pages--; // this is intended to happen max of once
    }

    qprintf("mmu_config:\n");
    qprintf("L1_table:   0x%x\n", global_mmu_conf.L1_table);
    qprintf("max_L2_tab:   %d\n", global_mmu_conf.max_L2_tables);
    qprintf("L2 tables:  0x%x\n", L2_tables);
    qprintf("L2 structs: 0x%x\n", global_mmu_conf.L2_tables);
    qprintf("max_64k:      %d\n", global_mmu_conf.max_64k_pages_remapped);
    qprintf("phys_mem:   0x%x\n", global_mmu_conf.phys_mem_pages);

    // initialise L2 page info
    if (L2_tables == NULL)
        return -4;
    for (uint32_t i = 0; i < global_mmu_conf.max_L2_tables; i++)
    {
        for (uint8_t j = 0; j < 16; j++)
        {
            global_mmu_conf.L2_tables[i].phys_mem[j] = NULL;
        }
#if MMU_RUNTIME_L2_TABLES > 0
        // runtime tables are NULL until mmu_runtime_pages_init() allocates them
        if (i >= global_mmu_conf.max_64k_pages_remapped)
            global_mmu_conf.L2_tables[i].L2_table = NULL;
        else
#endif
        global_mmu_conf.L2_tables[i].L2_table = (L2_tables + (i * MMU_L2_TABLE_SIZE));
        global_mmu_conf.L2_tables[i].virt_page_mapped = 0x0;
        global_mmu_conf.L2_tables[i].in_use = 0x0;
    }

    return 0;
}

// wraps DryOS change_mmu_tables(),
// along with correct cli()/sei(), cache syncs
void change_mmu_tables_wrapper(void)
{
    uint32_t cpu_id = get_cpu_id();
    uint32_t cpu_mmu_offset = MMU_L1_TABLE_SIZE - 0x100 + cpu_id * 0x80;
    uint32_t old_int = cli();
    change_mmu_tables(global_mmu_conf.L1_table + cpu_mmu_offset,
                      global_mmu_conf.L1_table,
                      cpu_id);
    sei(old_int);
    _sync_caches();
}

static uint32_t mmu_globals_initialised = 0;
static void init_mmu_globals(void)
{
    if (mmu_globals_initialised)
        return;
    if (get_cpu_id() != 0)
        return;

#if defined(CONFIG_ALLOCATE_MEMORY_POOL)
    // use AllocMem pool: this requires RESTARTSTART
    // to be set appropriately to locate ML there.
    // PTR_ALLOC_MEM_START must be earlier,
    // size for MMU stuff is (RESTARTSTART - PTR_ALLOC_MEM_START)
    uint32_t orig_AM_start = *(uint32_t *)PTR_ALLOC_MEM_START;
    if (RESTARTSTART <= orig_AM_start)
        return;
    uint32_t mmu_space = RESTARTSTART - orig_AM_start;

    int res = calc_mmu_globals(orig_AM_start,
                               mmu_space);

#else
    // use space within magiclantern.bin
    int res = calc_mmu_globals((uint32_t)generic_mmu_space,
                               sizeof(generic_mmu_space));
#endif
    if (res != 0)
    {
        qprintf("calc_mmu_globals ret: %d\n", res);
        return;
    }

    // copy and fixup Canon original tables to our location
    int32_t align_fail = copy_mmu_tables_ex((uint32_t)global_mmu_conf.L1_table,
                                            CANON_ORIG_MMU_TABLE_ADDR,
                                            MMU_L1_TABLE_SIZE);
    if (align_fail != 0)
    {
#if defined(CONFIG_ALLOCATE_MEMORY_POOL)
        // We're now in a tricky situation.  MMU table setup
        // failed, but we want to patch an AllocMem constant.
        // Without this, DryOS will initialise AM with ML code
        // in the middle of the region, which causes their tasks
        // to fail (I assume due to heap corruption, it doesn't
        // emul far enough for me to check thoroughly).
        //
        // We can't easily zero the region and abort, because...
        // this code is already running there.
        //
        // Practically though, this should never happen,
        // only if the L1 table isn't 0x4000 aligned,
        // and we control that.
        while(1)
        {
            info_led_blink(4, 200, 200);
            msleep(1000);
        }
#endif
        return;
    }

    mmu_globals_initialised = 1;

}

// cpu1 stands still while cpu0 changes something. cpu0 does not wait without an end
// for it: with interrupts off that would be a dead camera.
//
// It gets the number of the request, not a pointer into the stack of cpu0: a
// request that cpu0 has given up can still reach cpu1 later. It finds another
// number then, and goes on at once.
#define CPU1_REPEAT_US 1000     // DryOS can drop a request without an error: ask again
#define CPU1_TIMEOUT_US 20000   // it takes less than 30 us on 200D when nothing is in the way
// For apply_patch() and mmu_remap_rom_page(), whose callers mostly don't try again:
// so long that a cpu1 which is only late still gets there: CPU1_LONG_TIMEOUT_US.
static volatile uint32_t cpu1_wanted;   // number of the request that is to stand still, 0: none
static volatile uint32_t cpu1_stands;   // number of the request that does
static volatile int cpu1_takes_tables;  // cpu1 loads the MMU tables again before it goes on

// How often cpu0 has given up waiting for cpu1 since boot: a diagnostic, 0 is normal.
uint32_t mmu_cpu1_timeouts = 0;

static void cpu1_stand_still(void *number)
{
    uint32_t cpu_id = get_cpu_id();
    if (cpu_id != 1)
        return;

    uint32_t old_int = cli();
    if (cpu1_wanted == (uint32_t)number)
    {
        const int takes_tables = cpu1_takes_tables;
        cpu1_stands = (uint32_t)number;
        while (cpu1_wanted == (uint32_t)number)
        {
            asm("dsb 0xf");
        }
        // update TTBRs (this DryOS function also triggers TLBIALL)
        if (takes_tables)
            change_mmu_tables(global_mmu_conf.L1_table + MMU_L1_TABLE_SIZE - 0x100 + cpu_id * 0x80,
                              global_mmu_conf.L1_table,
                              cpu_id);
        asm("dsb 0xf");
        cpu1_stands = 0;
    }
    asm("dsb 0xf");
    sei(old_int);
}

// With interrupts off on cpu0. 0: cpu1 stands still until cpu1_go_on(). Negative:
// it did not come in time and runs on, so nothing may be changed.
static int cpu1_stop(uint32_t timeout_us, int takes_tables)
{
    static uint32_t number;
    static int given_up;    // an earlier request is still on its way, or DryOS has dropped it
    number++;
    struct RPC_args args =
    {
        .RPC_func = cpu1_stand_still,
        .RPC_arg = (void *)number
    };
    const uint64_t start = get_us_clock();

    int busy = 1;           // the request before this one can still be under way on cpu1
    uint64_t asked = start;

    cpu1_takes_tables = takes_tables;
    cpu1_wanted = number;
    asm("dsb 0xf");
    while (cpu1_stands != number)
    {
        const uint64_t now = get_us_clock();
        if (now - start > timeout_us)
        {
            cpu1_wanted = 0;
            asm("dsb 0xf");
            mmu_cpu1_timeouts++;
            given_up |= !busy;
            return -1;
        }
        if (busy && request_RPC_now(&args) != RPC_BUSY)
        {
            busy = given_up = 0;
            asked = now;
        }
        else if ((!busy || given_up) && now - asked > CPU1_REPEAT_US)
        {
            repeat_RPC();
            asked = get_us_clock();
        }
        asm("dsb 0xf");
    }
    return 0;
}

static void cpu1_go_on(void)
{
    cpu1_wanted = 0;
    while (cpu1_stands != 0)
    {
        asm("dsb 0xf");
    }
}

#if MMU_RUNTIME_PAGES_MAX > 0
#include "tasks.h"
extern void *_AllocateMemory(size_t size);
extern void _FreeMemory(void *ptr);
extern int GetSizeOfMaxRegion(int *max_region);

static uint32_t free_runtime_L2_tables(void)
{
    uint32_t n = 0;
    for (uint32_t i = global_mmu_conf.max_64k_pages_remapped; i < global_mmu_conf.max_L2_tables; i++)
        if (global_mmu_conf.L2_tables[i].L2_table == NULL)
            n++;
    return n;
}

// AllocateMemory blocks of runtime pages: what AllocateMemory returned and
// which runtime_pages[] slots the block backs. A block whose pages are all
// free can go back to Canon (mmu_release_step), except the permanent one
// taken at boot. L2 tables are allocated apart (1 kB each) and kept: a table
// stays attached to its section once used (all its pages may point back to
// ROM), so releasing never changes an L1 entry.
struct mmu_runtime_block
{
    void *mem;
    uint64_t slots;
    uint32_t permanent;
};
static struct mmu_runtime_block runtime_blocks[MMU_RUNTIME_PAGES_MAX];

// Last time a page was remapped, patched, unpatched or reserved: pages and
// blocks are given back only after a quiet time (mmu_release_step), so a
// feature that reserves and then applies never loses its pages in between.
static volatile uint32_t mmu_activity_ms = 0;
static void mmu_activity(void)
{
    mmu_activity_ms = get_ms_clock();
}

static uint32_t free_runtime_slots(void)
{
    uint32_t n = 0;
    for (uint32_t k = 0; k < MMU_RUNTIME_PAGES_MAX; k++)
        if (runtime_pages[k] == NULL)
            n++;
    return n;
}

// Adds n_pages 64kB pages and n_L2_tables L2 tables (one per 1 MB section
// that holds remapped pages) for ROM patches, from Canon's AllocateMemory
// pool: the pages in one block (up to 64kB of it is lost to the page
// alignment), the tables in another one, never freed. permanent: the pages
// are never given back either.
// Task context only: it allocates. It only grows the pool and doesn't touch
// the MMU tables: apply_patch() maps pages from it as usual, and cpu1 takes
// them through apply_patch()'s SGI sync. Either everything asked for is added
// or nothing is. Returns 0, or a negative value if nothing was added.
static int mmu_add_runtime_pages(uint32_t n_pages, uint32_t n_L2_tables, int permanent)
{
    if (!mmu_globals_initialised)
        return -1;
    if (get_cpu_id() != 0)
        return -2;
    if (n_pages == 0 && n_L2_tables == 0)
        return 0;
    if (n_L2_tables > MMU_RUNTIME_L2_TABLES)
        return -3;

    // the cached alias is the physical address the L1/L2 entries point to
    void *mem = NULL, *tmem = NULL;
    uint32_t base = 0;
    uint8_t *tables = NULL;
    if (n_pages)
    {
        mem = _AllocateMemory(n_pages * MMU_PAGE_SIZE + MMU_PAGE_SIZE);
        if (mem == NULL)
        {
            qprintf("MMU runtime pages: AllocateMemory failed\n");
            return -4;
        }
        base = ROUND_UP((uint32_t)CACHEABLE(mem), MMU_PAGE_SIZE);
    }
    if (n_L2_tables)
    {
        tmem = _AllocateMemory(n_L2_tables * MMU_L2_TABLE_SIZE + MMU_L2_TABLE_SIZE);
        if (tmem == NULL)
        {
            if (mem) _FreeMemory(mem);
            qprintf("MMU runtime L2 tables: AllocateMemory failed\n");
            return -4;
        }
        tables = (uint8_t *)ROUND_UP((uint32_t)CACHEABLE(tmem), MMU_L2_TABLE_SIZE);
    }

    uint32_t old_int = cli();
    if (free_runtime_slots() < n_pages
        || free_runtime_L2_tables() < n_L2_tables)
    {
        sei(old_int);
        if (mem) _FreeMemory(mem);
        if (tmem) _FreeMemory(tmem);
        return -5;
    }
    global_mmu_conf.runtime_pages = runtime_pages;
    uint64_t slots = 0;
    for (uint32_t k = 0, added = 0; k < MMU_RUNTIME_PAGES_MAX && added < n_pages; k++)
    {
        if (runtime_pages[k] == NULL)
        {
            runtime_pages[k] = (uint8_t *)(base + added++ * MMU_PAGE_SIZE);
            slots |= 1ULL << k;
        }
    }
    if (mem)
    {
        for (uint32_t b = 0; b < MMU_RUNTIME_PAGES_MAX; b++)
        {
            if (runtime_blocks[b].mem == NULL)
            {
                runtime_blocks[b].mem = mem;
                runtime_blocks[b].slots = slots;
                runtime_blocks[b].permanent = permanent;
                break;
            }
        }
    }
    uint32_t t = 0;
    for (uint32_t i = global_mmu_conf.max_64k_pages_remapped;
         i < global_mmu_conf.max_L2_tables && t < n_L2_tables; i++)
    {
        if (global_mmu_conf.L2_tables[i].L2_table == NULL)
            global_mmu_conf.L2_tables[i].L2_table = tables + MMU_L2_TABLE_SIZE * t++;
    }
    global_mmu_conf.runtime_64k_pages += n_pages;
    sei(old_int);

    qprintf("MMU runtime pages: +%d at 0x%x, +%d L2 tables at 0x%x\n",
            n_pages, base, n_L2_tables, tables);
    return 0;
}

// The L2 table that remaps the 1 MB section holding addr, or NULL.
static struct mmu_L2_page_info *L2_for_section(uint32_t addr)
{
    for (uint32_t i = 0; i < global_mmu_conf.max_L2_tables; i++)
    {
        struct mmu_L2_page_info *t = &global_mmu_conf.L2_tables[i];
        if (t->in_use && t->virt_page_mapped == (addr & 0xfff00000))
            return t;
    }
    return NULL;
}

// Makes sure the pool can remap what patches[0..count) touch: the 64kB ROM
// pages not remapped yet, and the 1 MB sections without an L2 table yet.
// Pages still remapped, by these patches or by any others, are reused
// (unpatching keeps them mapped, with the ROM bytes back in the RAM copy,
// until mmu_release_step gives them back), and free boot or runtime pages
// and tables count, so a feature asks for its own patches only, whatever
// else was enabled before in this boot. Adds only what is missing
// (mmu_add_runtime_pages), in AllocateMemory blocks of at most
// MMU_RUNTIME_PAGES_PER_BLOCK pages; blocks whose pages are all free again
// go back to Canon later. Calling it again for patches already applied adds
// nothing, so a feature can call it each time it is enabled, before
// apply_patches(). Task context only.
// Returns 0, or a negative value if the pool still lacks pages: if one
// allocation fails, the blocks added before it stay in the pool and the
// next call counts them.
int mmu_reserve_pages_for_patches(const struct patch *patches, uint32_t count)
{
    if (!mmu_globals_initialised)
        return -1;
    mmu_activity();

    uint32_t new_pages = 0;
    uint32_t new_sections = 0;
    for (uint32_t c = 0; c < count; c++)
    {
        uint32_t addr = (uint32_t)patches[c].addr;
        if (!IS_ROM_PTR(addr))
            continue; // RAM is patched in place (apply_patch)

        // count each page and section once
        int seen_page = 0;
        int seen_section = 0;
        for (uint32_t k = 0; k < c; k++)
        {
            uint32_t other = (uint32_t)patches[k].addr;
            if (!IS_ROM_PTR(other))
                continue;
            if ((other & 0xffff0000) == (addr & 0xffff0000))
                seen_page = 1;
            if ((other & 0xfff00000) == (addr & 0xfff00000))
                seen_section = 1;
        }

        struct mmu_L2_page_info *t = L2_for_section(addr);
        if (!seen_page && (t == NULL || t->phys_mem[(addr >> 16) & 0xf] == NULL))
            new_pages++;
        if (!seen_section && t == NULL)
            new_sections++;
    }

    uint32_t old_int = cli();
    uint32_t free_pages = free_backing_pages();
    uint32_t free_tables = 0;
    for (uint32_t i = 0; i < global_mmu_conf.max_L2_tables; i++)
    {
        if (global_mmu_conf.L2_tables[i].in_use == 0
            && global_mmu_conf.L2_tables[i].L2_table != NULL)
            free_tables++;
    }
    sei(old_int);

    uint32_t n_pages = new_pages > free_pages ? new_pages - free_pages : 0;
    uint32_t n_L2 = new_sections > free_tables ? new_sections - free_tables : 0;

    // refuse up front what can never fit, so that only an allocation can
    // fail below
    if (free_runtime_slots() < n_pages
        || free_runtime_L2_tables() < n_L2)
        return -5;

    // in blocks of at most MMU_RUNTIME_PAGES_PER_BLOCK pages, the L2
    // tables with the first one. Each block must fit Canon's largest free
    // region: AllocateMemory asked for more did not return on R6 (12-04: the
    // pool fragmented to a 183 kB largest region after many LCD / EVF / HDMI
    // switches, a 4-page block request never came back), so smaller blocks
    // are used, and nothing is asked for when not even one page fits.
    while (n_pages || n_L2)
    {
        uint32_t n = n_pages < MMU_RUNTIME_PAGES_PER_BLOCK ? n_pages
                                                           : MMU_RUNTIME_PAGES_PER_BLOCK;
        int max_region = 0;
        if (GetSizeOfMaxRegion(&max_region) != 0)
            max_region = 0;
        for (;;)
        {
            uint32_t align = n ? MMU_PAGE_SIZE : MMU_L2_TABLE_SIZE;
            uint32_t need = n * MMU_PAGE_SIZE + n_L2 * MMU_L2_TABLE_SIZE + align;
            if ((int)(need + 4096) <= max_region)
                break;
            if (n <= 1)
            {
                qprintf("MMU runtime pages: largest free region %d, %d needed\n", max_region, need);
                return -6;
            }
            n--;
        }
        int err = mmu_add_runtime_pages(n, n_L2, 0);
        if (err)
            return err;
        n_pages -= n;
        n_L2 = 0;
    }
    mmu_activity();
    return 0;
}

// Giving runtime pages back. mmu_release_mode: 0 keep them for the boot (as
// before), 1 a page nothing is patched in any more maps ROM again and goes
// back to ML's free pages, 2 also free blocks go back to Canon's pool.
// Readable and writable over PTP (diagnostics, mmu_release_stats too).
uint32_t mmu_release_mode = 2;
struct mmu_release_stats mmu_release_stats;

#define MMU_RELEASE_QUIET_MS        5000    // no MMU activity this long before a page goes
#define MMU_RELEASE_BLOCK_QUIET_MS  30000   // and before a block goes back to Canon

// Pages whose RAM copy differed from ROM when they were given back: they
// stay remapped (bit j of the L2 table info index), never tried again.
static uint16_t page_stuck[64];

// ROM patches currently applied in the 64kB page at va.
static int patches_in_page(uint32_t va)
{
    int n = 0;
    for (int i = 0; i < num_patches; i++)
    {
        uint32_t a = (uint32_t)patches_global[i].addr;
        if (IS_ROM_PTR(a) && (a & 0xffff0000) == va)
            n++;
    }
    return n;
}

// The runtime_pages[] slot of a RAM page, or -1 (a boot page).
static int runtime_slot(uint8_t *page)
{
    for (int k = 0; k < MMU_RUNTIME_PAGES_MAX; k++)
        if (runtime_pages[k] == page)
            return k;
    return -1;
}

// Maps the ROM page va (in the L2 table t, page j) to ROM again, if nothing
// is patched in it. Same window as a remap (patch_memory_rom): interrupts off
// on cpu0, cpu1 parked in its RAM busy loop, then both take the tables
// again. Code running in the page on either core sees the same bytes on both
// mappings: no patch is left in it, and the RAM copy is compared with ROM
// through the new mapping before the page is freed; if they differ, the RAM
// mapping is put back and the page is kept. Returns 1 if the page was given back.
static int mmu_release_page(struct mmu_L2_page_info *t, int ti, uint32_t j)
{
    uint32_t va = t->virt_page_mapped | (j << 16);
    uint8_t *ram = t->phys_mem[j];
    int slot = runtime_slot(ram);
    if (slot < 0)
        return 0;

    uint32_t flags_rom, flags_new;
    mmu_page_flags(&flags_rom, &flags_new);
    uint32_t cpu_mmu_offset = MMU_L1_TABLE_SIZE - 0x100;    // cpu0

    uint32_t old_int = cli();
    uint64_t t_cli = get_us_clock();
    if (patches_in_page(va) || t->phys_mem[j] != ram)
    {
        sei(old_int);
        return 0;
    }

    uint32_t local_is_cpu1_ready = is_cpu1_ready;
    if (local_is_cpu1_ready && cpu1_stop(CPU1_TIMEOUT_US, 1) < 0)
    {
        sei(old_int);       // the page stays, and mmu_release_step() tries again
        return 0;
    }

    replace_rom_page(va, va, (uint32_t)t->L2_table, flags_rom);
    dcache_clean((uint32_t)t->L2_table, MMU_L2_TABLE_SIZE);
    dcache_clean_multicore((uint32_t)t->L2_table, MMU_L2_TABLE_SIZE);
    change_mmu_tables(global_mmu_conf.L1_table + cpu_mmu_offset, global_mmu_conf.L1_table, 0);

    // va reads ROM now
    int same = 1;
    for (uint32_t o = 0; o < MMU_PAGE_SIZE; o += 4)
    {
        if (*(volatile uint32_t *)(va + o) != *(uint32_t *)(ram + o))
        {
            same = 0;
            break;
        }
    }
    if (!same)
    {
        replace_rom_page(va, (uint32_t)ram, (uint32_t)t->L2_table, flags_new);
        dcache_clean((uint32_t)t->L2_table, MMU_L2_TABLE_SIZE);
        dcache_clean_multicore((uint32_t)t->L2_table, MMU_L2_TABLE_SIZE);
        change_mmu_tables(global_mmu_conf.L1_table + cpu_mmu_offset, global_mmu_conf.L1_table, 0);
        if (ti < (int) COUNT(page_stuck))
            page_stuck[ti] |= 1 << j;
        mmu_release_stats.mismatches++;
    }
    else
    {
        t->phys_mem[j] = NULL;
        runtime_used &= ~(1ULL << slot);
        mmu_release_stats.pages_released++;
    }

    // cpu1 takes the tables (and flushes its TLB) before it runs again
    if (local_is_cpu1_ready)
        cpu1_go_on();
    uint32_t irqoff_us = (uint32_t)(get_us_clock() - t_cli);
    if (irqoff_us > mmu_release_stats.max_irqoff_us)
        mmu_release_stats.max_irqoff_us = irqoff_us;
    sei(old_int);
    _sync_caches();
    return same;
}

// A block whose pages are all free goes back to Canon's AllocateMemory pool.
static int mmu_release_block(void)
{
    for (int b = 0; b < MMU_RUNTIME_PAGES_MAX; b++)
    {
        struct mmu_runtime_block *blk = &runtime_blocks[b];
        if (!blk->mem || blk->permanent || (blk->slots & runtime_used))
            continue;
        void *mem = blk->mem;
        uint32_t old_int = cli();
        if (blk->slots & runtime_used)
        {
            sei(old_int);
            continue;
        }
        for (int k = 0; k < MMU_RUNTIME_PAGES_MAX; k++)
        {
            if (blk->slots & (1ULL << k))
            {
                runtime_pages[k] = NULL;
                global_mmu_conf.runtime_64k_pages--;
            }
        }
        blk->mem = NULL;
        blk->slots = 0;
        sei(old_int);
        // no MMU change: none of these pages is mapped any more
        _FreeMemory(mem);
        mmu_release_stats.blocks_freed++;
        return 1;
    }
    return 0;
}

// ROM patches and their pages in one line, for ML's logs.
void mmu_state_line(char *line, int size)
{
    int used = 0;
    for (int k = 0; k < MMU_RUNTIME_PAGES_MAX; k++)
        if (runtime_used & (1ULL << k))
            used++;
    snprintf(line, size, "ROM patches: %d, boot pages %d/%d, runtime pages %d/%d, release mode %d, "
             "released %d pages %d blocks (%d kept, irq off %d us), cpu1 timeouts %d",
             num_patches, boot_pages_used, global_mmu_conf.max_64k_pages_remapped,
             used, global_mmu_conf.runtime_64k_pages, mmu_release_mode,
             mmu_release_stats.pages_released, mmu_release_stats.blocks_freed,
             mmu_release_stats.mismatches, mmu_release_stats.max_irqoff_us, mmu_cpu1_timeouts);
}

// From a periodic task on cpu0 (tweak_task, through movtweak_step): at most
// one page or one block per second, only after a quiet time with no remap,
// patch, unpatch or reserve, and no recording (busy): Canon still closes the
// file and restarts its LiveView for a while after a REC stop, and quick
// record / stop cycles put a release right there each time.
void mmu_release_step(int busy)
{
    static uint32_t last_ms;
    if (busy)
    {
        mmu_activity();
        return;
    }
    if (!mmu_release_mode || !mmu_globals_initialised || get_cpu_id() != 0)
        return;
    uint32_t now = get_ms_clock();
    if (now - last_ms < 1000)
        return;
    last_ms = now;
    uint32_t quiet = now - mmu_activity_ms;
    if (quiet < MMU_RELEASE_QUIET_MS)
        return;

    for (uint32_t ti = 0; ti < global_mmu_conf.max_L2_tables; ti++)
    {
        struct mmu_L2_page_info *t = &global_mmu_conf.L2_tables[ti];
        if (!t->in_use)
            continue;
        for (uint32_t j = 0; j < 16; j++)
        {
            if (!t->phys_mem[j] || runtime_slot(t->phys_mem[j]) < 0)
                continue;
            if (ti < COUNT(page_stuck) && (page_stuck[ti] & (1 << j)))
                continue;
            if (patches_in_page(t->virt_page_mapped | (j << 16)))
                continue;
            mmu_release_page(t, ti, j);
            return;     // one page per step
        }
    }

    if (mmu_release_mode >= 2 && quiet >= MMU_RELEASE_BLOCK_QUIET_MS)
        mmu_release_block();
}
#endif

#if MMU_RUNTIME_PAGES > 0
// Take the CONFIG_MMU_RUNTIME_PAGES pages from Canon's AllocateMemory pool.
// Runs as an INIT_FUNC: DryOS is up, interrupts are on (patches are applied
// with interrupts off, so they can't allocate), and ML's own patches are
// applied later, once ml_started.
static void mmu_runtime_pages_init(void *unused)
{
    uint32_t n_L2 = MMU_RUNTIME_PAGES < MMU_RUNTIME_L2_TABLES ? MMU_RUNTIME_PAGES : MMU_RUNTIME_L2_TABLES;
    mmu_add_runtime_pages(MMU_RUNTIME_PAGES, n_L2, 1);
}
INIT_FUNC("mmu_runtime_pages", mmu_runtime_pages_init);
#endif

// Applies compile-time specified patches from platform/XXD/include/platform/mmu_patches.h
// This is called quite early in boot, before stdlib is initialised, and before cpu1
// is fully brought up on dual cores.  This means malloc and RPC are not available.
// Patches to rom via this function won't be immediately visible to code on cpu1;
// they will become visible later in boot, when change_mmu_tables() gets triggered on cpu1.
//
// Where possible, using apply_normal_patches() is preferred, it's cleaner and
// more consistent.  That happens later; this function is for when you really
// need to patch very early code.
static int apply_early_patches(void)
{
    // FIXME: not yet implemented.  This needs to do something vaguely similar to
    // code patches below, possibly breaking things into 4 byte patches to avoid
    // needing malloc (or some other mechanism to get space for the data).
    /*
    if (COUNT(early_data_patches))
    {
        if (apply_patches(mmu_data_patches, COUNT(mmu_data_patches)))
            return -1;
    }
    */

    if (COUNT(early_code_patches))
    {
        struct patch code_patches[COUNT(early_code_patches) * 2] = {};
        uint8_t code_hooks[8 * COUNT(early_code_patches)] = {};

        for (uint32_t i = 0; i != COUNT(early_code_patches); i++)
        {
            // Our hook is 4 bytes for mov pc, [pc + 4], then 4 for the destination.
            // Thumb rules around PC mean the +4 offset differs
            // depending on where we write it in mem; PC is seen as +2
            // if the Thumb instr is 2-aligned, +4 otherwise.
            //
            // We split this into two patches, meaning we can use the 4 byte
            // storage of new_value / old_value.  We want this because apply_patches()
            // will use malloc() if it uses new_values / old_values.
            // We run this function too early for malloc to have any working allocators;
            // the OS will assert.  I think we could avoid this if we had another
            // allocator choice in our overloaded malloc, used when we're in this
            // very early context.
            code_hooks[8 * i + 0] = 0xdf;
            code_hooks[8 * i + 1] = 0xf8;
            code_hooks[8 * i + 2] = 0x00;
            code_hooks[8 * i + 3] = 0xf0;
            code_hooks[8 * i + 4] = (uint8_t)(early_code_patches[i].target_function_addr & 0xff);
            code_hooks[8 * i + 5] = (uint8_t)((early_code_patches[i].target_function_addr >> 8) & 0xff);
            code_hooks[8 * i + 6] = (uint8_t)((early_code_patches[i].target_function_addr >> 16) & 0xff);
            code_hooks[8 * i + 7] = (uint8_t)((early_code_patches[i].target_function_addr >> 24) & 0xff);
            if (early_code_patches[i].patch_addr & 0x2)
                code_hooks[8 * i + 2] += 2;

            code_patches[i * 2].addr = (uint8_t *)early_code_patches[i].patch_addr;
            code_patches[i * 2].old_value = *(uint32_t *)(&(early_code_patches[i].orig_content));
            code_patches[i * 2].new_value = *(uint32_t *)(&(code_hooks[8 * i]));
            code_patches[i * 2].size = 4;
            code_patches[i * 2].description = early_code_patches[i].description;
            code_patches[i * 2].is_instruction = 1;

            code_patches[i * 2 + 1].addr = (uint8_t *)early_code_patches[i].patch_addr + 4;
            code_patches[i * 2 + 1].old_value = *(uint32_t *)(&(early_code_patches[i].orig_content[4]));
            code_patches[i * 2 + 1].new_value = *(uint32_t *)(&(code_hooks[8 * i + 4]));
            code_patches[i * 2 + 1].size = 4;
            code_patches[i * 2 + 1].description = early_code_patches[i].description;
            code_patches[i * 2 + 1].is_instruction = 1;
        }
        if (apply_patches(code_patches, COUNT(early_code_patches) * 2))
            return -2;
    }
    return 0;
}

// apply_patches() for the boot, where nobody could switch the feature on again
// later: when cpu1 did not come in time, once more after a while. With a cpu1 that
// never answers the five tries take 5 * 200 ms + 4 * 50 ms = 1.2 s.
static int apply_boot_patches(struct patch *patches, uint32_t count)
{
    int err = apply_patches(patches, count);
    for (int i = 0; i < 4 && (err & E_PATCH_CPU1_SUSPEND_FAIL); i++)
    {
        msleep(50);
        err = apply_patches(patches, count);
    }
    return err;
}

// This applies compile-time specified patches, happening later than
// apply_early_patches().  This is done via a task, and happens late enough
// that we can use malloc and RPC, allowing us to patch on both cores.
int apply_normal_patches(void)
{
    int i = 0;
    for (; i < 5; i++)
    {
        if (is_cpu1_ready == 1)
            break;
        msleep(50);
    }
    qprintf("In apply_normal_patches(): %d\n", i);
    // If cpu1 still isn't ready, something probably went wrong.
    // The patch routines won't try to use it, so only cpu0 will
    // see the patches.

    if (COUNT(normal_data_patches))
    {
        if (apply_boot_patches(normal_data_patches, COUNT(normal_data_patches)))
            return -2;
    }

    if (COUNT(normal_code_patches))
    {
        struct patch code_patches[COUNT(normal_code_patches)] = {};
        uint8_t code_hooks[8 * COUNT(normal_code_patches)] = {};

        for (uint32_t i = 0; i != COUNT(normal_code_patches); i++)
        {
            if (convert_f_patch_to_patch(&normal_code_patches[i],
                                         &code_patches[i],
                                         &code_hooks[8 * i]))
                return -3;
        }
        if (apply_boot_patches(code_patches, COUNT(normal_code_patches)))
            return -3;
    }
    return 0;
}

// cpu0 uses create_task_ex(init1_task, <etc>) to start tasks etc
// on cpu1.
//
// init_remap_mmu() may trigger init1_task_wrapper to be called,
// by modifying the memory holding the address used by cpu0
// for the call param.  This is dependent on CONFIG_INIT1_HIJACK.
//
// This gives us a convenient place to make cpu1 take our
// updated MMU tables.
//
// Therefore, any changes to memory made here (or earlier),
// should be visible to all cpu1 tasks.
#ifdef CONFIG_INIT1_HIJACK
static void init1_task_wrapper(void)
{
    // get orig value of init1_task()
    void (*init1_task)(void) = *(void(*)(void))(*(uint32_t *)PTR_INIT1_TASK);
    // possibly not needed, but we are about to change the content
    // read through PTR_INIT1_TASK so let's ensure we get orig value
    asm(
        "dsb;"
    );

    // update TTBRs, handover to the real init1_task
    change_mmu_tables_wrapper();
    init1_task();
}
#endif // CONFIG_INIT1_HIJACK

static int init_remap_mmu(void)
{
    static uint32_t mmu_remap_cpu0_init = 0;

    uint32_t cpu_id = get_cpu_id();

    // Both CPUs want to use the updated MMU tables, but
    // only one wants to do the setup.
    if (cpu_id == 0)
    {
        // Technically, the following check is not race safe.
        // Don't call it twice from the same CPU, in simultaneously scheduled tasks.
        if (mmu_remap_cpu0_init == 0)
        {
            init_mmu_globals();

            if (!mmu_globals_initialised)
                return -1;

            // Later on we use SGI to get cpu1 to take MMU table changes.
            // This early on we don't, problems with DryOS not being fully init'd,
            // but we can init the required ML parts here.
            register_wake_handler();
            if (sgi_wake_handler_index == 0)
                return -3;
            qprintf("Registered cpu1 wake handler\n");

            #if defined(CONFIG_ALLOCATE_MEMORY_POOL)
            // We must patch the Alloc Mem start constant,
            // or DryOS will clobber ML memory (which we're currently running from!)
            // when it inits the AM system (inside Canon's init1 task,
            // we are running just before that).
            //
            // We don't need to do this on cpu1, both cpus use the same AllocMem
            // pool which cpu0 inits.
            //
            // I'm unsure if apply_patch() would work here, it requires
            // DryOS to install SGI handler for interrupt 0xc,
            // due to use of _request_RPC().  Haven't checked if that
            // occurs this early.
            uint32_t new_AM_start = RESTARTSTART + ALLOC_MEM_STOLEN;

            struct patch patch = { .addr = (uint8_t *)PTR_ALLOC_MEM_START,
                                   .old_value = *(uint32_t *)PTR_ALLOC_MEM_START,
                                   .new_value = new_AM_start,
                                   .size = 4,
                                   .description = NULL };
            apply_data_patch(&global_mmu_conf, &patch);
            #endif

            #ifdef CONFIG_INIT1_HIJACK
            uint32_t init1_task_wrapper_addr = (uint32_t)init1_task_wrapper | 0x1;
            struct patch patch2 = { .addr = (uint8_t *)PTR_INIT1_TASK,
                                    .old_value = *(uint32_t *)PTR_INIT1_TASK,
                                    .new_value = init1_task_wrapper_addr,
                                    .size = 4,
                                    .description = NULL };
            apply_data_patch(&global_mmu_conf, &patch2);
            #endif // CONFIG_INIT1_HIJACK

            // Perform early hard-coded patches in include/platform/mmu_patches.h
            int err = apply_early_patches();
            if (err < 0)
            {
                qprintf("Error from apply_early_patches: %d\n", err);
                return -2;
            }

            // update TTBRs (this DryOS function also triggers TLBIALL)
            change_mmu_tables_wrapper();
            mmu_remap_cpu0_init = 1;

            // I wanted to trigger cpu1 remap via request_RPC()
            // here, but this causes memory errors.  Looks like
            // something triggers an allocation before those
            // subsystems are initialised?  Not sure what.
            //
            // Instead, we can hijack init1, still letting us remap
            // before cpu1 starts tasks.
        }
    }

    return 0;
}

int mmu_init(void)
{
    if (mmu_globals_initialised)
        return 0; // presumably, mmu_init() was already called

    uint32_t cpu_id = get_cpu_id();
    if (cpu_id != 0)
        return -1;

    return init_remap_mmu();
}

//
// external API declared in patch.h
//

uint32_t read_value(uint8_t *addr, int is_instruction)
{
    // On D45 this is more complicated (the name read_value() is quite deceptive!)
    // We keep this function to provide the same API
    return *(uint32_t *)addr;
}

// Longest time patch_memory_rom() kept interrupts off, in microseconds,
// since boot: a diagnostic for code that must not lose interrupts.
uint32_t mmu_patch_max_irqoff_us = 0;

// You probably don't want to call this directly.
// This is used by apply_patch() after it decides what kind
// of memory is at the address, since on D78X we want to use
// different routes for RAM and ROM changes.
//
// When cpu1 does not come within timeout_us, nothing is changed and
// E_PATCH_CPU1_SUSPEND_FAIL comes back.
static int patch_memory_rom(struct patch *patch, uint32_t timeout_us)
{
    uint32_t cpu_id = get_cpu_id();
    if (cpu_id != 0)
        return E_PATCH_WRONG_CPU;

    if (!mmu_globals_initialised)
        return E_PATCH_MMU_NOT_INIT;

    if (patch->size < 4)
        return E_PATCH_TOO_SMALL;

#if MMU_RUNTIME_PAGES_MAX > 0
    mmu_activity();
#endif
    uint32_t old_int = cli();
    uint64_t t_cli = get_us_clock();

    // cpu0 waits for cpu1 to be in the wait loop.
    // If cpu1 isn't up yet, we don't trigger an MMU table update.
    // Caller is responsible for getting it to run an update
    // if you need to patch cpu0 very early.
    uint32_t local_is_cpu1_ready = is_cpu1_ready;
    if (local_is_cpu1_ready && cpu1_stop(timeout_us, 1) < 0)
    {
        sei(old_int);
        return E_PATCH_CPU1_SUSPEND_FAIL;
    }

    // cpu0 cli, update ttbrs, wake cpu1, sei

    uint32_t cpu_mmu_offset = MMU_L1_TABLE_SIZE - 0x100 + cpu_id * 0x80;

    int err = apply_data_patch(&global_mmu_conf, patch);
    // NB even on err we don't return early here.
    // CPU1 is going to update MMU tables, and we don't have a mechanism
    // to stop it.  Therefore it's better to do the same here;
    // apply_data_patch() should leave the tables sane, so it's better
    // to have them consistent.

    // update TTBRs (this DryOS function also triggers TLBIALL)
    change_mmu_tables(global_mmu_conf.L1_table + cpu_mmu_offset,
                      global_mmu_conf.L1_table,
                      cpu_id);
    qprint("MMU tables updated\n");

    // cpu0 wakes cpu1, which updates ttbrs, sei
    if (local_is_cpu1_ready)
        cpu1_go_on();
    uint32_t irqoff_us = (uint32_t)(get_us_clock() - t_cli);
    if (irqoff_us > mmu_patch_max_irqoff_us)
        mmu_patch_max_irqoff_us = irqoff_us;
    sei(old_int);

    // SJE TODO we could be more selective about the cache flush,
    // if so, take care to ensure cpu1 also updates.  See apply_data_patch(),
    // which does already flush cache selectively, so can probably re-use
    // that logic, but it also wants to run on cpu1.
    _sync_caches();
    return err;
}

static int patch_memory_ram(struct patch *patch)
{
    uint32_t cpu_id = get_cpu_id();
    if (cpu_id != 0)
        return E_PATCH_WRONG_CPU;

    if (patch->size < 4)
        return E_PATCH_TOO_SMALL;

    uint32_t old_int = cli();
    // cpu0 waits for cpu1 to be in the wait loop
    uint32_t local_is_cpu1_ready = is_cpu1_ready;
    if (local_is_cpu1_ready && cpu1_stop(CPU1_LONG_TIMEOUT_US, 0) < 0)
    {
        sei(old_int);
        return E_PATCH_CPU1_SUSPEND_FAIL;
    }

    // cpu0 patch ram, wake cpu1, sei

    if (patch->size > 4)
    {
        memcpy_dryos(patch->addr, patch->new_values, patch->size);
    }
    else
    {
        *(uint32_t *)(patch->addr) = patch->new_value;
    }

    dcache_clean((uint32_t)patch->addr, patch->size);
    dcache_clean_multicore((uint32_t)patch->addr, patch->size);
    icache_invalidate((uint32_t)patch->addr, patch->size);

    // cpu0 wakes cpu1
    if (local_is_cpu1_ready)
        cpu1_go_on();
    sei(old_int);

    // SJE TODO we could be more selective about the cache flush,
    // if so, take care to ensure cpu1 also updates
    _sync_caches();
    return E_PATCH_OK;
}

int apply_patch(struct patch *patch)
{
    // The IS_ROM_PTR() check is for multiple reasons.
    //
    // There is the obvious inefficiency of wasting MMU metadata space
    // for patching RAM, which can be edited directly, but also a more subtle
    // problem: you can't use MMU to patch TCM RAM.
    //
    // This last point is relevant on at least 200D 1.0.1,
    // where the 0x4000:0x34914 region (possibly more) seems to be TCM-like.
    // I am not sure on this, since checking the TCM config on real hw suggests
    // there's no TCM configured.  But the writes that setup this region
    // don't clear cache (TCM has no cache), and certainly this region cannot
    // be remapped with MMU (TCM does not respect MMU; instead the underlying
    // memory should be remapped, but TCM overrides the address range).
    // Non-standard TCM implementation?  Incompetence on my part
    // checking for TCM config?
    //
    // Many ARM systems use TCM, and in any case, it's better to directly edit RAM.

    if (IS_ROM_PTR((uint32_t)patch->addr))
        return patch_memory_rom(patch, CPU1_LONG_TIMEOUT_US);
    else
        return patch_memory_ram(patch);
}

// Given a pointer, return a pointer to the physical mem
// backing the VA of the pointer.
// If NULL is returned, the VA is not remapped.
//
// Can be used to edit rom content after it's already been patched;
// find the backing ram and change that.  Strongly advised not
// to use this function directly, instead, use unpatch_memory(),
// and then patch again.  This is efficient, no MMU table changes
// occur, it's mostly memcpy() if the page is already remapped.
// If you edit a remapped page outside of the normal patch system,
// future patches or unpatches may trash your change.
static uint8_t *find_phys_mem(uint32_t virtual_addr)
{
    if (!IS_ROM_PTR(virtual_addr))
    { // RAM addresses don't get remapped
        return (uint8_t *)virtual_addr;
    }

    uint32_t L2_aligned_virt_addr = virtual_addr & 0xfff00000;
    struct mmu_L2_page_info *L2_table = NULL;
    for (uint32_t i = 0; i < global_mmu_conf.max_L2_tables; i++)
    {
        if (global_mmu_conf.L2_tables[i].virt_page_mapped == L2_aligned_virt_addr)
        {
            L2_table = &global_mmu_conf.L2_tables[i];
            break;
        }
    }
    if (L2_table == NULL) // no table maps this section
        return NULL;

    // we now know that *some* addresses in the containing region
    // are remapped, but not if the specific VA is

    uint32_t low_half_virt_addr = virtual_addr & 0x0000ffff;
    uint32_t page_index = virtual_addr & 0x000f0000;
    page_index >>= 16;
    if (L2_table->phys_mem[page_index] == NULL)
        return NULL;

    return L2_table->phys_mem[page_index] + low_half_virt_addr;
}

// Remaps the 64kB ROM page holding addr to its RAM copy, content unchanged,
// if it isn't remapped yet: the first remap of a page copies 64kB of ROM
// and cleans the caches with interrupts off (patch_memory_rom). Called for
// each page before a batch of patches goes in with interrupts off for the
// whole batch (apply_patches), so that each page costs one short section
// of its own instead of adding up in one long one. Returns 0 if the page
// is (now) remapped, or the patch error.
static int remap_rom_page(uint32_t addr, uint32_t timeout_us)
{
    if (!IS_ROM_PTR(addr))
        return 0;
    if (!mmu_globals_initialised)
        return E_PATCH_MMU_NOT_INIT;
    if (find_phys_mem(addr) != NULL)
        return 0;

    uint32_t word = addr & ~3;
    struct patch p =
    {
        .addr = (uint8_t *)word,
        .old_value = *(uint32_t *)word,
        .new_value = *(uint32_t *)word,
        .size = 4,
        .description = "remap",
    };
    return patch_memory_rom(&p, timeout_us);
}

int mmu_remap_rom_page(uint32_t addr)
{
    return remap_rom_page(addr, CPU1_LONG_TIMEOUT_US);
}

int mmu_try_remap_rom_page(uint32_t addr)
{
    return remap_rom_page(addr, CPU1_TIMEOUT_US);
}

// Patches that only make sense together, such as the two words of a hook: cpu1
// waits from before the first one until after the last, and interrupts are off on
// cpu0, so nobody ever runs half of them. All go in, or none. Only on cpu0, for
// patches of 4 bytes whose pages are remapped already (mmu_remap_rom_page).
// E_PATCH_CPU1_SUSPEND_FAIL: cpu1 did not come in time. Nothing is changed, and
// the caller can try again later. The same as apply_patches(), without the pages,
// without a message, and with a short wait.
int apply_patches_together(struct patch *patches, uint32_t count)
{
    for (uint32_t c = 0; c < count; c++)
        if (patches[c].size != 4 || find_phys_mem((uint32_t)patches[c].addr) == NULL)
            return E_PATCH_MALFORMED;
    uint32_t bad;
    return apply_patch_batch(patches, count, CPU1_TIMEOUT_US, &bad);
}

// Writes the old bytes of a patch over the RAM version. The patch stays in
// patches_global, with its backup.
static int restore_old_bytes(struct patch *p)
{
    if (!is_patch_still_applied(p))
        return E_UNPATCH_OVERWRITTEN;

    // find backing ram addr for VA
    uint8_t *phys_mem = find_phys_mem((uint32_t)p->addr);
    if (phys_mem == NULL)
    {
        // This addr is not patched.  Shouldn't happen, since
        // to get here we have to find it in patches_global
        return E_UNPATCH_NOT_PATCHED;
    }

    // size < 4 can't happen, patch system doesn't allow these to be applied
    if (p->size > 4)
        memcpy(phys_mem, p->old_values, p->size);
    else
        *(uint32_t *)(phys_mem) = p->old_value;

    dcache_clean((uint32_t)phys_mem, p->size);
    dcache_clean_multicore((uint32_t)phys_mem, p->size);
    icache_invalidate((uint32_t)phys_mem, p->size);
    return E_UNPATCH_OK;
}

// For apply_patches(): cpu1 stands still until let_cpu1_go_on_after_patches(), so
// that it is there for the whole batch. Until then nothing may wait for it.
// *stopped stays 0 when cpu1 isn't up yet, or stands still already.
// E_PATCH_CPU1_SUSPEND_FAIL: it did not come in time, and nothing may be changed.
// E_PATCH_MMU_NOT_INIT: a patch is in ROM, but the MMU setup failed at boot.
int stop_cpu1_for_patches(const struct patch *patches, uint32_t count, uint32_t timeout_us, int *stopped)
{
    if (!is_cpu1_ready)
        return E_PATCH_OK;

    int in_rom = 0;
    for (uint32_t c = 0; c < count; c++)
        in_rom |= IS_ROM_PTR((uint32_t)patches[c].addr) != 0;
    // cpu1 would load tables that were never set up
    if (in_rom && !mmu_globals_initialised)
        return E_PATCH_MMU_NOT_INIT;
    if (cpu1_stop(timeout_us, in_rom) < 0)
        return E_PATCH_CPU1_SUSPEND_FAIL;

    // It waits already: the single patches must not ask it once more. Nobody
    // else can read this now.
    is_cpu1_ready = 0;
    *stopped = 1;
    return E_PATCH_OK;
}

void let_cpu1_go_on_after_patches(void)
{
    is_cpu1_ready = 1;
    cpu1_go_on();
}

// The way back of apply_patches(), when a patch of the batch was refused: takes back
// what is in, from number "first" of patches_global on, the newest first. cpu1 still
// stands still, so it never runs half of a hook that is being taken back.
//
// A patch that cannot be taken back stays in the list, and its error comes back.
// The others, up to number "prepared", are only marked: forget_patches() ends it.
int take_back_patches(int first, int prepared)
{
    int err = E_UNPATCH_OK;
    for (int i = prepared - 1; i >= first; i--)
    {
        const int refused = i < num_patches ? restore_old_bytes(&patches_global[i]) : E_UNPATCH_OK;
        if (!refused)
            patches_global[i].addr = NULL;
        err |= refused;
    }
    return err;
}

// After take_back_patches(): they leave the list. Their memory comes back as a list,
// each block begins with the address of the next: free() can wait for cpu1.
void *forget_patches(int first, int prepared)
{
    void *memory = NULL;
    int left = first;
    for (int i = first; i < prepared; i++)
    {
        struct patch *p = &patches_global[i];
        if (p->addr)
            patches_global[left++] = *p;
        else if (p->size > 4)
        {
            *(void **)p->new_values = memory;
            memory = p->new_values;
        }
    }
    num_patches = left;
    return memory;
}

// Undo the patching done by one of the above calls.
// The unpatch only copies the old ROM bytes over the RAM version; the page
// stays remapped (an unpatch is often followed by a new patch in the same
// page). Once no patch is left in it, mmu_release_step() maps the page to
// ROM again, after a quiet time.
int _unpatch_memory(uint32_t _addr)
{
    uint8_t *addr = (uint8_t *)_addr;
    int err = E_UNPATCH_OK;
#if MMU_RUNTIME_PAGES_MAX > 0
    mmu_activity();
#endif
    uint32_t old_int = cli();

    dbg_printf("unpatch_memory(%x)\n", addr);

    // SJE TODO, should this check if addr
    // exists within the range of any patch?
    // This makes the function name more truthful,
    // and would be analogous with how old code works.
    // Old code did only check exact match on addr, but also
    // only patched 4 bytes at a time and assumed aligned
    // addresses.
    //
    // search for patch
    struct patch *p = NULL;
    int32_t i;
    for (i = 0; i < num_patches; i++)
    {
        if (patches_global[i].addr == addr)
        {
            p = &(patches_global[i]);
            break;
        }
    }

    if (p == NULL)
    { // patch not found
        goto end;
    }

    // cpu1 stands still meanwhile, as in apply_patches(): it never runs a hook that is
    // only half taken back. If it does not come in time, the bytes go back anyway, as
    // most callers don't try again; the next patches of a batch then don't wait for it.
    static int cpu1_late_ms;
    int stopped = 0;
    if (is_cpu1_ready && get_cpu_id() == 0
        && !(cpu1_late_ms && get_ms_clock() - cpu1_late_ms < 1000))
    {
        stopped = cpu1_stop(CPU1_TIMEOUT_US, 0) == 0;
        cpu1_late_ms = stopped ? 0 : get_ms_clock() | 1;
    }
    err = restore_old_bytes(p);
    if (stopped)
        cpu1_go_on();
    if (err)
        goto end;

    if (p->size > 4)
    {
        free(p->new_values);
        p->new_values = NULL;
        p->old_values = NULL;
    }

    // remove from our data structure (shift the other array items)
    for (i = i + 1; i < num_patches; i++)
    {
        patches_global[i-1] = patches_global[i];
    }
    num_patches--;

end:
    sei(old_int);
    return err;
}

#endif // CONFIG_MMU_REMAP
