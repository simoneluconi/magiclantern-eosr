/* Force-included instead of src/dryos.h: the files that run before
 * Magic Lantern need only these few things. */
#ifndef R5_USB_SHIM_H
#define R5_USB_SHIM_H
#define _dryos_h_

#include <stdint.h>
#include <stddef.h>
#include "config-defines.h"
#include "compiler.h"
#include "consts.h"
#include "qemu-util.h"

#define MEM(x) *(volatile uint32_t *)(x)
#define WEAK_FUNC(name) __attribute__((weak, alias(#name)))

typedef int (*init_task_func)(int, int, int, int);

extern void bzero32(void *buf, size_t len);
extern void create_init_task(void *info, uint32_t init_task, uint32_t c);
extern int init_task(int, int, int, int);
extern void cstart(void);
extern void msleep(int ms);
extern void sync_caches(void);
static int __attribute__((unused)) ret_0(void) { return 0; }
#endif
