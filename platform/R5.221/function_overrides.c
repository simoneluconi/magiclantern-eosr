/** \file
 * Functions that the EOS R5 2.2.1 lacks or where Magic Lantern needs another form.
 * Mostly the same as platform/R6.190/function_overrides.c, where the reasons are.
 */
#include <dryos.h>
#include <property.h>
#include <bmp.h>
#include <config.h>
#include <consts.h>
#include <lens.h>
#include <edmac.h>
#include <tasks.h>

extern int uart_printf(const char * fmt, ...);
extern int raw_task_create(void (*entry)(void *), void *arg, int zero, int stack,
                           int priority, int options, const char *name);
extern int raw_task_start(int id);

int winsys_bmp_dirty_bit_neg = 0;

/* No calls of Canon's functions by name: some of them write to flash or take pictures. */
int call(const char *name, ...) { return -1; }

/* No access to the sectors of a card: ML's code for boot flags gets an error from every read, finds
 * no partition it knows and gives up. */
static int no_sectors() { return -1; }
static struct { int (*read_block)(); int (*write_block)(); void *more[6]; } no_device = { no_sectors, no_sectors, { 0 } };
void *sd_device[2] = { &no_device, &no_device };

/* Canon's memory suites are not used here (CONFIG_MEMORY_SHOOT_MALLOC_NOT_WORKING) */
struct memSuite; struct memChunk;
int FreeMemoryResource(struct memSuite *suite, void (*done)(unsigned int), unsigned int arg) { return -1; }
struct memChunk *GetFirstChunkFromSuite(struct memSuite *suite) { return 0; }
struct memChunk *GetNextMemoryChunk(struct memSuite *suite, struct memChunk *chunk) { return 0; }
void *GetMemoryAddressOfMemoryChunk(struct memChunk *chunk) { return 0; }

/* Refused: this port never changes a property. There is no address for Canon's function either. */
void _prop_request_change(unsigned property, const void *addr, size_t len) { }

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

/* ML's task stacks come from ML's memory: Canon's system memory is small (R6: Err 70 without this).
 * A stack is freed once its task has ended, checked at the next task_create. */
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


/* like Canon's CreateTask (0xE07E706E), which would assert where this one answers with an error */
uint32_t task_create(const char *name, uint32_t priority, uint32_t stack_size, void *entry, void *arg)
{
    if (stack_size > 0x8000)
        stack_size = 0x8000;
    uint32_t task = ml_stack_task_create(name, priority, stack_size, entry, arg);
    if (task)
        return task;
    if (!task_create_fits(stack_size))
        return 5;
    int id = raw_task_create(entry, arg, 0, stack_size ? stack_size : 0x2000, priority, 0, name);
    if (id == -1)
        return 5;
    raw_task_start(id);
    return id << 1;
}
