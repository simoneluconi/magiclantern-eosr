/** \file
 * EOS R5 2.2.1: start Canon's firmware, then a task of our own that starts Magic Lantern when the
 * camera is ready (ml.c). No hook in Canon's scheduler.
 */
#include "shim.h"
#include "ml.h"

extern int raw_task_create(void (*entry)(void *), void *arg, int zero, int stack,
                           int priority, int options, const char *name);
extern int raw_task_start(int id);
extern void canon_camif_start(void);
extern int canon_camif_status(void);

uint32_t camif_polls;
int32_t camif_result = -2;

/* The bootloader clears the memory of the lens and stabiliser cores when it loads
 * autoexec.bin; Canon's own start function has to run again (see boot-d678.c). */
void __attribute__((used)) camif_restart(void)
{
    canon_camif_start();
    for (camif_polls = 0; camif_polls < 1000000; camif_polls++)
    {
        camif_result = canon_camif_status();
        if (camif_result != 1)
            return;
    }
}

uint32_t camif_stack[1024] __attribute__((aligned(8)));

/* on a stack of its own: Canon's startup stack is small and close to per-CPU data */
void __attribute__((naked)) fixup_boot_memory(void)
{
    asm("push {r4, lr}\n"
        "mov  r4, sp\n"
        "ldr  r0, =camif_stack + 4096\n"
        "mov  sp, r0\n"
        "ldr  r0, =camif_restart\n"
        "blx  r0\n"
        "mov  sp, r4\n"
        "pop  {r4, pc}\n"
        ".ltorg\n");
}

/* one round every 500 ms */
void start_step(uint32_t round)
{
#ifdef CONFIG_PTP
    usb_step(round);        /* first: it still works when Magic Lantern does not start */
#endif
    ml_step(round);
}

static void start_task(void *arg)
{
    for (uint32_t round = 0; ; round++)
    {
        msleep(500);
        start_step(round);
    }
}

/* runs in Canon's init task, right after its own work */
void platform_post_init(void)
{
    /* Canon's scheduler refuses calls in interrupt context or with scheduling locked */
    if ((int) MEM(0x100C) > 0 || (int) MEM(0x102C) > 0)
        return;
    int id = raw_task_create(start_task, 0, 0, 0x2000, 0x1e, 0, "r5_start");
    if (id != -1)
        raw_task_start(id);
}
