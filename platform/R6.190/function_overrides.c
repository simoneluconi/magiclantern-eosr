/** \file
 * Function overrides needed for R6 1.9.0 (based on R5 1.5.2)
 */
/*
 * Copyright (C) 2022 Magic Lantern Team
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the
 * Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor,
 * Boston, MA  02110-1301, USA.
 */

#include <dryos.h>
#include <property.h>
#include <bmp.h>
#include <config.h>
#include <consts.h>
#include <lens.h>
#include <edmac.h>
#include <tasks.h>
#include <module.h>

extern unsigned int task_max;

/* 1 from the start of a RAW video take until it is saved (0 without the module) */
static int (*crmraw_busy)() = MODULE_FUNCTION(crmraw_busy);
int raw_take_running(void) { return crmraw_busy(); }

/* The AF-assist lamp on the front, with the message Canon's LED driver sends to the MPU
 * (0xE01F759C on, 0xE01F7622 off, 0xE01F7694 blink): LED number, mode, repeat count (0 = no
 * end), on and off time in ms (high byte first), duty, 0. The MPU keeps the blink going by
 * itself. The MPU ignores the duty, but times down to 1 ms work: a fast blink dims the lamp
 * (tested on camera). */
extern int SpecificToPartner(int class, int sub, int len, const uint8_t * buf);

void front_lamp_set(int on, int on_ms, int off_ms)
{
    uint8_t msg[12] = { 0, !on ? 0 : on_ms ? 2 : 1, 0, on_ms >> 8, on_ms, off_ms >> 8, off_ms, 0, 0 };
    SpecificToPartner(0x10, 0, 9, msg);
}

extern int uart_printf(const char * fmt, ...);

/*
 * Partition tables stuff. Got inlined in new generations, but this is a pretty standard one.
 * Struct copied from bootflags.c as there's no header to include right now.
 */


struct chs_entry
{
    uint8_t head;
    uint8_t sector; //sector + cyl_msb
    uint8_t cyl_lsb;
}__attribute__((packed));

struct partition
{
    uint8_t  state;
    struct   chs_entry start;
    uint8_t  type;
    struct   chs_entry end;
    uint32_t start_sector;
    uint32_t size;
}__attribute__((aligned,packed));

struct partition_table
{
    uint8_t  state; // 0x80 = bootable
    uint8_t  start_head;
    uint16_t start_cylinder_sector;
    uint8_t  type;
    uint8_t  end_head;
    uint16_t end_cylinder_sector;
    uint32_t sectors_before_partition;
    uint32_t sectors_in_partition;
}__attribute__((packed));

void fsuDecodePartitionTable(void * partIn, struct partition_table * pTable){
    struct partition * part = (struct partition *) partIn;
    pTable->state      = part->state;
    pTable->type       = part->type;
    pTable->start_head = part->start.head;
    pTable->end_head   = part->end.head;
    pTable->sectors_before_partition = part->start_sector;
    pTable->sectors_in_partition     = part->size;

    //tricky bits - TBD
    pTable->start_cylinder_sector = 0;
    pTable->end_cylinder_sector   = 0;

    uart_printf("Bootflag: %02x\n", pTable->state);
    uart_printf("Type: %02x\n", pTable->type);
    uart_printf("Head start: %02x end %02x\n", pTable->start_head, pTable->end_head);
    uart_printf("Sector start: %08x size %08x\n", pTable->sectors_before_partition, pTable->sectors_in_partition);
    uart_printf("CS: Start %04x End %04x\n", pTable->start_cylinder_sector, pTable->end_cylinder_sector);
}

/** GUI **/
//see comments in stub.S
void gui_init_end(void){ }

//Not sure if all args are uint.
extern void gui_enqueue_message(uint32_t, uint32_t, uint32_t, uint32_t);
void GUI_Control(int bgmt_code, int obj, int arg, int unknown){
    gui_enqueue_message(0, bgmt_code, obj, arg);
}

// fake WINSYS_BMP_DIRTY_BIT_NEG
int winsys_bmp_dirty_bit_neg = 0;

void LoadCalendarFromRTC(struct tm *tm)
{
    _LoadCalendarFromRTC(tm, 0, 0, 16);
}

int get_task_info_by_id(int unknown_flag, int task_id, void *task_attr)
{
    // task_id is something like two u16s concatenated.  The flag argument,
    // present on D45 but not on D678 allows controlling if the task info request
    // uses the whole thing, or only the low half.
    //
    // ML calls with this set to 1, meaning task_id is used as is,
    // if 0, the high half is masked out first.
    //
    // D678 doesn't have the 1 option, we use the low half as index
    // to find the full value.
    //
    // init.c sets first_task to the struct of task index 1, and DryOS
    // addresses base + (idx - 1) * 0x5C (R6 1.9.0: 0xE011E846), hence the -1.
    int idx = task_id & 0xffff;
    if (idx == 0)
        return -1;
    struct task *task = first_task + (idx - 1);
    return _get_task_info_by_id(task->taskId, task_attr);
}

/** File I/O **/

/**
 * _FIO_GetFileSize returns now 64bit size in form of struct.
 * This probably should be integrated into fio-ml for CONFIG_DIGIC_VIII
 */
extern int _FIO_GetFileSize64(const char *, void *);
int _FIO_GetFileSize(const char * filename, uint32_t * size){
    uint32_t size64[2];
    int code = _FIO_GetFileSize64(filename, &size64);
    *size = size64[0]; //return "lower" part
    return code;
}

/** WRONG: temporary overrides to get CONFIG_HELLO_WORLD working **/

void SetEDmac(unsigned int channel, void *address, struct edmac_info *ptr, int flags)
{
    return;
}

void ConnectWriteEDmac(unsigned int channel, unsigned int where)
{
    return;
}

void ConnectReadEDmac(unsigned int channel, unsigned int where)
{
    return;
}

void StartEDmac(unsigned int channel, int flags)
{
    return;
}

void AbortEDmac(unsigned int channel)
{
    return;
}

void RegisterEDmacCompleteCBR(int channel, void (*cbr)(void*), void* cbr_ctx)
{
    return;
}

void UnregisterEDmacCompleteCBR(int channel)
{
    return;
}

void RegisterEDmacAbortCBR(int channel, void (*cbr)(void*), void* cbr_ctx)
{
    return;
}

void UnregisterEDmacAbortCBR(int channel)
{
    return;
}

void RegisterEDmacPopCBR(int channel, void (*cbr)(void*), void* cbr_ctx)
{
    return;
}

void UnregisterEDmacPopCBR(int channel)
{
    return;
}

void _EngDrvOut(uint32_t reg, uint32_t value)
{
    return;
}

uint32_t shamem_read(uint32_t addr)
{
    return 0;
}

void _engio_write(uint32_t* reg_list)
{
    return;
}

unsigned int UnLockEngineResources(struct LockEntry *lockEntry)
{
    return 0;
}

/*
 * Task stacks come from DryOS system memory, and on R6 a 64 KiB stack does
 * not fit any more: the lua module's tasks (0x10000) made Canon fail with
 * Err 70, at module load and on "Run Script". With 16 KiB, Lua loaded;
 * ML's own 32 KiB tasks (menu_redraw_task, livev_loprio_task) run fine.
 * Cap every stack ML or a module asks for at 32 KiB (TASK_STACK_MAX), so
 * modules written for other cameras still start here.
 */
#define TASK_STACK_MAX 0x8000
extern uint32_t _task_create(const char *name, uint32_t priority, uint32_t stack_size,
                             void *entry, void *arg);

/* When the DryOS create fails (no system memory block for the stack, or no
 * free task slot), Canon's _task_create asserts (SystemIF::KerTask.c:209,
 * seen on camera from run_in_separate_task in PLAY mode). So check first
 * (src/tasks.c) and return Canon's own "create failed" code (5, odd) instead. */
#define TASK_CREATE_FAILED 5

/*
 * ML's task stacks from ML's memory, not from DryOS system memory: that pool
 * is ~900 KiB and nearly full in LV, and ML with its modules took ~200 KiB of
 * it. Canon's network start (Wi-Fi scan, FTP_Initialize) then found no block
 * for its NwMgr task: Err 70, SystemIF::KerTask.c:209 (camera 2026-12-15;
 * free 29 KiB, largest 16 KiB with modules; no Err 70 without them).
 * task_create_with_stack (src/tasks.c) runs the task on our block; the block
 * is freed once the task has ended (checked at the next task_create).
 */
#define ML_STACKS_MAX 64
static struct { uint32_t task; void *mem; int pending; } ml_stacks[ML_STACKS_MAX];

/* free the stacks of tasks that have ended */
static void ml_stacks_reap(void)
{
    for (int i = 0; i < ML_STACKS_MAX; i++)
    {
        void *mem = 0;
        uint32_t old = cli();
        if (ml_stacks[i].mem && !ml_stacks[i].pending && task_ended(ml_stacks[i].task))
        {
            mem = ml_stacks[i].mem;
            ml_stacks[i].mem = 0;
        }
        sei(old);
        if (mem) free(mem);
    }
}

/* 0 = not started this way (no slot, no memory, refused): use DryOS' own stack */
static uint32_t ml_stack_task_create(const char *name, uint32_t priority, uint32_t stack_size,
                                     void *entry, void *arg)
{
    if (!mem_ready() || !stack_size) return 0;
    ml_stacks_reap();

    int slot = -1;
    uint32_t old = cli();
    for (int i = 0; i < ML_STACKS_MAX; i++)
    {
        if (!ml_stacks[i].mem && !ml_stacks[i].pending)
        {
            ml_stacks[i].pending = 1;
            slot = i;
            break;
        }
    }
    sei(old);
    if (slot < 0) return 0;

    uint32_t size = (stack_size + 7) & ~7;
    void *mem = malloc(size + 8);
    uint32_t task = 0;
    if (mem)
    {
        void *stack = (void *)(((uintptr_t) mem + 7) & ~7);
        task = task_create_with_stack(name, priority, stack, size, entry, arg);
        if (task & 1)
        {
            free(mem);
            mem = 0;
            task = 0;
        }
    }
    old = cli();
    ml_stacks[slot].task = task;
    ml_stacks[slot].mem = mem;
    ml_stacks[slot].pending = 0;
    sei(old);
    return task;
}

uint32_t task_create(const char *name, uint32_t priority, uint32_t stack_size,
                     void *entry, void *arg)
{
    if (stack_size > TASK_STACK_MAX)
    {
        DryosDebugMsg(0, 15, "task_create(%s): stack 0x%x -> 0x%x", name, stack_size, TASK_STACK_MAX);
        stack_size = TASK_STACK_MAX;
    }
    uint32_t task = ml_stack_task_create(name, priority, stack_size, entry, arg);
    if (task)
    {
        return task;
    }
    if (!task_create_fits(stack_size))
    {
        struct dryos_sysmem_info info;
        sysmem_get_info(&info);
        DryosDebugMsg(0, 15, "task_create(%s): no room, stack 0x%x, sysmem free %d max %d, tasks %d/%d",
                      name, stack_size, info.free, info.free_block_max, task_count(), task_max);
        return TASK_CREATE_FAILED;
    }
    return _task_create(name, priority, stack_size, entry, arg);
}
