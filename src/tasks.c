// This module keeps track of ML tasks.
// It also displays info about DryOS tasks, and requests ML tasks to return at shutdown.
//
// Credits:
// * Indy for task information: http://groups.google.com/group/ml-devel/browse_thread/thread/26cb46acd262b953
// * AJ for the idea of shutting down ML tasks manually, rather than letting DryOS do this job

#include "dryos.h"
#include "task_utils.h"
#include "property.h"
#include "bmp.h"
#include "tskmon.h"
#include "menu.h"
#include "crop-mode-hack.h"

/* for CBRs */
#include "config.h"
#include "lens.h"

int ml_shutdown_requested = 0;

#ifndef CONFIG_VXWORKS
#ifdef CONFIG_TSKMON
#if defined(FEATURE_SHOW_CPU_USAGE) || defined(FEATURE_SHOW_TASKS)
static taskload_t tskmon_task_loads[TSKMON_MAX_TASKS];
#endif
#ifdef FEATURE_SHOW_CPU_USAGE
int show_cpu_usage_flag = 0;
#endif
#ifdef FEATURE_SHOW_TASKS
static int task_load_update_request = 0;
#endif
#endif

void task_update_loads() // called every second from clock_task
{
#ifdef CONFIG_TSKMON
    #ifdef FEATURE_SHOW_CPU_USAGE
    if (show_cpu_usage_flag)
    {
        static int k = 0; k++;
        if (k & 1) return; // update every 2 seconds
        
        int cu = tskmon_update_loads(tskmon_task_loads);
        
        #if defined(CONFIG_7D)
        int x = 500;
        #else
        int x = 50;
        #endif
        int c = cu > 800 ? COLOR_RED : cu > 300 ? COLOR_YELLOW : cu > 100 ? COLOR_CYAN : COLOR_WHITE;
        bmp_printf(FONT(FONT_MED, c, COLOR_BLACK), x, 50, "CPU: %3d.%d%% ", cu/10, cu%10);
        
        if (show_cpu_usage_flag >= 2)
        {
            int y = 50 + font_med.height;
            for (int i = 0; i < TSKMON_MAX_TASKS; i++)
            {
                int cpu_percent = show_cpu_usage_flag == 2 ? tskmon_task_loads[i].absolute : tskmon_task_loads[i].relative;
                if (cpu_percent)
                {
                    const char * name = "";
                    
                    if(i < TSKMON_MAX_TASKS-1)
                    {
                        name = get_task_name_from_id(i);
                        if (streq(name, "PowerMgr"))
                            continue;
                    }
                    else
                    {
                        name = "Interrupts";
                    }
                    char short_name[] = "           \0";
                    memcpy(short_name, name, MIN(sizeof(short_name)-2, strlen(name)));
                    int c = cpu_percent > 800 ? COLOR_RED : cpu_percent > 300 ? COLOR_YELLOW : cpu_percent > 100 ? COLOR_CYAN : (i == TSKMON_MAX_TASKS-1) ? COLOR_ORANGE : COLOR_WHITE;
                    bmp_printf(FONT(FONT_SMALL, c, COLOR_BLACK), x, y, 
                    "%s: %2d.%1d%%", 
                    short_name, cpu_percent/10, cpu_percent%10);
                    y += font_small.height;
                    if (y > 400) break;
                }
            }
            
            static int prev_y = 0;
            if (y < prev_y) bmp_fill(0, x, y, font_small.width*18, prev_y - y);
            prev_y = y;
        }
    }
    #endif
    
    #ifdef FEATURE_SHOW_TASKS
    if (task_load_update_request) // for menu
    {
        tskmon_update_loads(tskmon_task_loads);
        task_load_update_request = 0;
    }
    #endif
#endif
}
#endif

#if 0 // for debugging only (tskmon checks all tasks in background, so it shouldn't be needed)

/* manually checks peak stack usage for current task (just call it from any task) */
/* returns free stack space */
int task_check_stack()
{
    struct task_attr_str task_attr;
    int id = current_task->taskId;

    /* works, gives the same result as DryOS routine, so... let's just use the DryOS one
     *
//#ifdef CONFIG_TSKMON
    tskmon_stack_check(id);
    msleep(50); // wait until the task is rescheduled, so tskmon can check it
    uint32_t stack_used = 0;
    uint32_t stack_free = 0;
    tskmon_stack_get_max(id, &stack_used, &stack_free);
    bmp_printf(FONT_MED, 0, 0, "free: %d used: %d", stack_free, stack_used);
    return stack_free;
//#elif !defined(CONFIG_VXWORKS)
    */
    
    int r = get_task_info_by_id(1, id, &task_attr);
    if (r == 0)
    {
        int free = task_attr.size - task_attr.used;
        bmp_printf(FONT(FONT_MED, free ? COLOR_WHITE : COLOR_RED, COLOR_BLACK), 0, 0, "%s: stack free: %d used: %d   ", get_task_name_from_id(id), free, task_attr.used);
        return free;
    }
    return -1;
    //#endif
}
#endif

#ifdef FEATURE_SHOW_TASKS
static int tasks_show_flags = 0;
#define TASKS_PER_PAGE 70       /* two columns, with CONFIG_TASK_LIST_PAGES */

MENU_SELECT_FUNC(tasks_toggle_flags)
{
    #ifdef CONFIG_TSKMON
    menu_numeric_toggle(&tasks_show_flags, delta, 0, 3);
    #elif defined(CONFIG_TASK_LIST_PAGES)
    menu_numeric_toggle(&tasks_show_flags, delta, 0, CONFIG_TASK_LIST_PAGES);
    #else
    menu_numeric_toggle(&tasks_show_flags, delta, 0, 1);
    #endif
}

MENU_UPDATE_FUNC(tasks_print)
{
    if (!info->can_custom_draw)
        return;

    info->custom_drawing = CUSTOM_DRAW_THIS_MENU;
    
#if defined(CONFIG_VXWORKS)

    if (entry->selected) 
    {
        bmp_fill(40, 0, 0, 720, 480);
    }

    static int task_info[100];
    static int tasks[100];
    int N = get_active_task_list(tasks, 100);
    int x = 5, y = 5;
    bmp_printf(FONT_MED, x, y, (tasks_show_flags & 1) ? "Canon tasks" : "ML tasks");
    y += font_med.height;
    
    for (int i = 0; i < N; i++)
    {
        get_task_info(tasks[i], task_info);
        
        char *name = (char *)task_info[1] + 1;
        char short_name[] = "             \0";
        memcpy(short_name, name, MIN(sizeof(short_name)-2, strlen(name)));

        // Canon tasks are named in uppercase (exception: idle); ML tasks are named in lowercase.
        int is_canon_task = (name[0]  < 'a' || name[0] > 'z' || name[1]  < 'a' || name[1] > 'z');
        if((tasks_show_flags & 1) != is_canon_task)
        {
            continue;
        }

        int stack_size = task_info[10]; // from task_create calls
        int stack_unused_maybe = task_info[13];
        int mem_percent = 100 - stack_unused_maybe * 100 / stack_size; // seems OK, when higher than 100, camera no longer boots
        bmp_printf(SHADOW_FONT(FONT(FONT_MED, mem_percent < 50 ? COLOR_WHITE : mem_percent < 90 ? COLOR_YELLOW : COLOR_RED, 40)), 
            x, y, "%s: p=%d m=%d%%", 
            short_name, task_info[2], mem_percent);
        y += font_med.height - 1;
        if (y > 460)
        {
            x += 360;
            y = 10;
        }
    }

#else // DryOS - https://groups.google.com/forum/#!msg/ml-devel/JstGrNJiuVM/2L1QZpZ7F4YJ

    #ifdef CONFIG_TSKMON
    task_load_update_request = 1; // will update at next second clock tick
    #endif

    if (entry->selected) 
    {
        bmp_fill(38, 0, 0, 720, 480);
    }

    int task_id;
    unsigned int r;
    struct task_attr_str task_attr;
    char *name;
    extern unsigned int task_max;

    // wait_id: 0=sleep, 1=sem, 2=flg/event, 3=sendmq, 4=recvmq, 5=mutex
    // state: 0=ready, 1=wait, 2=susp, other=wait+s

    int x = 5;
    int y = 5;

    #ifdef CONFIG_TASK_LIST_PAGES
    /* 0 = ML's tasks, 1 and up = pages of Canon's: more than one screen on newer cameras */
    #define CANON_SHOWN (tasks_show_flags > 0)
    int skip = CANON_SHOWN ? (tasks_show_flags - 1) * TASKS_PER_PAGE : 0;
    int column_rows = 0;
    if (CANON_SHOWN)
        bmp_printf(FONT_MED, x, y, "Canon tasks %d/%d", tasks_show_flags, CONFIG_TASK_LIST_PAGES);
    else
        bmp_printf(FONT_MED, x, y, "ML tasks");
    #else
    #define CANON_SHOWN (tasks_show_flags & 1)
    bmp_printf(FONT_MED, x, y, 
        tasks_show_flags == 0 ? "ML tasks" :
        tasks_show_flags == 1 ? "Canon tasks" :
        tasks_show_flags == 2 ? "ML tasks (CPU)" :
                                "Canon tasks (CPU)"
        );
    #endif
    y += font_med.height;

    int total_tasks = 0;
    for (task_id = 1; task_id <= (int)task_max; task_id++)
    {
        r = get_task_info_by_id(1, task_id, &task_attr);
        if (r == 0)
        {
            total_tasks++;

            if (task_attr.name != NULL)
            {
                name = task_attr.name;
            }
            else
            {
                name = "?";
            }

            // Canon tasks are named in uppercase (exceptions: idle, init, init1); ML tasks are named in lowercase.
            int is_canon_task = (name[0] < 'a' || name[0] > 'z' || streq(name, "idle") || streq(name, "systemtask"));
            if(CANON_SHOWN != is_canon_task)
            {
                continue;
            }

            #ifdef CONFIG_TASK_LIST_PAGES
            if (skip-- > 0 || column_rows >= TASKS_PER_PAGE)
                continue;               /* on another page; still counted */
            if (column_rows == TASKS_PER_PAGE / 2)
            {
                x += 360;
                y = 5 + font_med.height;
            }
            column_rows++;
            #endif

            char short_name[] = "                    \0";
            
            memcpy(short_name, name, MIN(sizeof(short_name)-2, strlen(name)));

            #ifdef CONFIG_TSKMON
            /* print stack/cpu usage details */
            if(tasks_show_flags & 2)
            {
                int cpu_percent_abs = tskmon_task_loads[task_id].absolute / 10;
                int cpu_percent_abs_dec = tskmon_task_loads[task_id].absolute % 10;
                int cpu_percent_rel = tskmon_task_loads[task_id].relative / 10;
                int cpu_percent_rel_dec = tskmon_task_loads[task_id].relative % 10;
                
                bmp_printf(SHADOW_FONT(FONT(FONT_SMALL, cpu_percent_rel < 50 ? COLOR_WHITE : cpu_percent_rel < 90 ? COLOR_YELLOW : COLOR_RED, 38)), x, y, 
                "%3d %s: a=%2d.%1d%% r=%2d.%1d%%\n", 
                task_id, short_name, cpu_percent_abs, cpu_percent_abs_dec, 0, cpu_percent_rel, cpu_percent_rel_dec, 0);
            }
            else
            {
                uint32_t stack_used = 0;
                uint32_t stack_free = 0;
                
                tskmon_stack_check(task_id);
                tskmon_stack_get_max(task_id, &stack_used, &stack_free);
                
                int mem_percent = stack_used * 100 / task_attr.size;
                
                uint32_t color = mem_percent < 50 ? COLOR_WHITE : mem_percent < 90 ? COLOR_YELLOW : COLOR_RED;
                
                if(stack_free == 0)
                {
                    color = 50;
                }
                
                bmp_printf(SHADOW_FONT(FONT(FONT_SMALL, color, 38)), x, y,
                "%3d %s: p=%2x w=%2x m=%2d%% %d\n", 
                task_id, short_name, task_attr.pri, task_attr.wait_id, mem_percent, 0, task_attr.state);
            }
            #else
                int mem_percent = task_attr.size ? task_attr.used * 100 / task_attr.size : 0;
                #ifdef CONFIG_TASK_LIST_PAGES
                int color = mem_percent < 50 ? COLOR_WHITE : mem_percent < 90 ? COLOR_YELLOW : COLOR_RED;
                #else
                int color = task_id >= 99 ? COLOR_RED : COLOR_WHITE;
                #endif
                bmp_printf(SHADOW_FONT(FONT(FONT_SMALL, color, 38)), x, y,
                "%3d %s: p=%2x w=%2x m=%2d%% %d\n", 
                task_id, short_name, task_attr.pri, task_attr.wait_id, mem_percent, 0, task_attr.state);
            #endif

            #ifdef CONFIG_TASK_LIST_PAGES
            y += font_small.height;
            continue;
            #endif

            #if defined(CONFIG_60D) || defined(CONFIG_7D) || defined(CONFIG_DIGIC_V) || defined(CONFIG_DIGIC_678X)
            y += font_small.height - ((tasks_show_flags & 1) ? 1 : 0); // too many tasks - they don't fit on the screen :)
            #else
            y += font_small.height;
            #endif
            if (y > 460)
            {
                x += 360;
                y = 10 + font_med.height;
            }
            if (x > 710) // there is no more space, give up
                break;
        }
    }
    bmp_printf(
        FONT(FONT_MED, COLOR_GRAY(30), COLOR_BLACK), 
        720 - font_med.width * 9, 5, 
        "[%d/%d]", total_tasks, task_max
    );
#endif
}
#endif

#ifdef FEATURE_GPS_TWEAKS
#include "gps.h"
#endif

static void leds_on()
{
    _card_led_on();
//    info_led_on(); // crashes on 5D2, 500D, possibly also 50D
    delayed_call(20, leds_on, 0);
}

/* to refactor with CBR */
extern int module_shutdown();

static void ml_shutdown()
{
#ifdef CONFIG_RP
    // FIXME: this should be promoted to a FEATURE flag,
    // or the shutter close feature should be directly
    // added here, or both:

    extern void platform_pre_shutdown();
    platform_pre_shutdown();
#endif

    check_pre_shutdown_flag();
#ifdef FEATURE_CROP_MODE_HACK
    movie_crop_hack_disable();
#endif
    ml_shutdown_requested = 1;

#ifdef FEATURE_TALLY_LIGHT
    // the front lamp off: it could stay on after the camera is off
    extern void tally_light_step();
    tally_light_step();
#endif

#ifdef FEATURE_DISK_LOG
    // trigger final write for logging, disk_write_task() in log.c
    extern struct semaphore *log_disk_sem;
    if (log_disk_sem != NULL)
        give_semaphore(log_disk_sem);
#endif

    restore_af_button_assignment_at_shutdown();
#ifdef FEATURE_GPS_TWEAKS
    gps_tweaks_shutdown_hook();
#endif    
    config_save_at_shutdown();
#if defined(CONFIG_MODULES)
    module_shutdown();
#endif
}

PROP_HANDLER(PROP_TERMINATE_SHUT_REQ)
{
    /* 0=request, 3=execute, 4=cancel */
    /* 3 appears too late for saving config files */
    if (buf[0] == 0)
    {
        /* keep the LEDs on until shutdown completes */
        info_led_on();
        delayed_call(20, leds_on, 0);

        ml_shutdown();
    }
}

PROP_HANDLER(PROP_ABORT)
{
    /* emergency stop - do not save properties */
    /* -1 = init, 1 = trigger */

    if (buf[0] == 1)
    {
        /* 5D3: this prevents RING and RASEN from being saved
         * when opening battery door (check with e.g. PROP_VIDEO_SYSTEM) */
#ifdef CONFIG_5D3
        extern int terminateAbort_save_settings;
        terminateAbort_save_settings = 0;
#endif

        /* keep the LEDs on until shutdown completes */
        info_led_on();
        delayed_call(20, leds_on, 0);

        #if defined(CONFIG_MODULES)
        /* if no hard crash, load the modules after taking the battery out */
        module_shutdown();
        #endif
    }
}

#if defined(CONFIG_DIGIC_8X)
PROP_HANDLER(PROP_SHUTDOWN_REASON)
{
    DryosDebugMsg(0, 15, "SHUTDOWN REASON %d", buf[0]);
#ifdef CONFIG_R6
    // R6: the value delivered when the handler is registered, before
    // ML has started, is not understood yet; don't let it stop ML.
    // Real shutdowns still arrive later (tested on camera).
    extern int ml_started;
    if (buf[0] != 0 && ml_started)  ml_shutdown();
#else
    if (buf[0] != 0)  ml_shutdown();
#endif
}
#endif

#if 0
static int task_holding_bmp_lock = 0;
static int line_holding_bmp_lock = 0;
static char func_holding_bmp_lock[50] = "";

int CheckBmpAcquireRecursiveLock(void* lock, int line, const char* func)
{
    char* task_name = get_current_task_name();
    
    // just a warning, sometimes we can't get without it (e.g. at redraw), but it's best to avoid
    /*
    if (streq(task_name, "GuiMainTask"))
    {
        int x = 100;
        bmp_puts(FONT_MED, &x, &x, "BMP_LOCK GMT");
    }*/
    
    // this is really bad - don't ever try to block property handling task!
    if (streq(task_name, "PropMgr"))
    {
        extern int current_prop_handler;
        char msg[50];
        snprintf(msg, sizeof(msg), "BMP_LOCK PROP %x!!!", current_prop_handler);
        int x = 100;
        bmp_puts(FONT_MED, (unsigned int *)&x, (unsigned int *)&x, msg);
        beep();
        info_led_blink(20,50,50);
        ASSERT(0);
    }

    int wait = 2000;
    int r;
    while ((r = (int)AcquireRecursiveLock(lock, wait)))
    {
        char msg[100];
        snprintf(msg, sizeof(msg), "%s:%s:%d:\nRLock held by %s:%s:%d  ", get_current_task_name(), func, line, get_task_name_from_id(task_holding_bmp_lock), func_holding_bmp_lock, line_holding_bmp_lock);//, get_task_name_from_id(task_holding_bmp_lock));
        int x = 100;
        bmp_puts(FONT_MED, (unsigned int *)&x, (unsigned int *)&x, msg);
        ml_assert_handler(msg, __FILE__, __LINE__, __func__);
        wait = 0;
    }
    task_holding_bmp_lock = current_task->taskId;
    line_holding_bmp_lock = line;
    snprintf(func_holding_bmp_lock, sizeof(func_holding_bmp_lock), func);
    return r;
}

int CheckBmpReleaseRecursiveLock(void* lock)
{
    int r = (int)ReleaseRecursiveLock(lock);
    //~ task_holding_bmp_lock = -1;
    //~ char msg[50] = "                  ";
    //~ int x = 100;
    //~ bmp_puts(FONT_LARGE, &x, &x, msg);
    return r;
}
#endif

/* DryOS system memory and task slots, to check a task_create() before Canon
 * asserts on it (KerTask.c on R6 1.9.0 asserts when the create fails). */

/* the default when a camera has no GetSysMemInfo stub */
static int sysmem_info_missing(struct dryos_sysmem_info * info)
{
    return -1;
}
extern int GetSysMemInfo(struct dryos_sysmem_info * info) __attribute__((weak, alias("sysmem_info_missing")));

int sysmem_get_info(struct dryos_sysmem_info * info)
{
    memset(info, 0, sizeof(*info));
    return GetSysMemInfo(info) == 0 ? 0 : -1;
}

int task_count()
{
#ifdef CONFIG_VXWORKS
    return -1;
#else
    extern unsigned int task_max __attribute__((weak));
    if (!&task_max)
    {
        return -1;
    }

    /* get_task_info_by_id() needs first_task on some cams (D678 overrides);
     * init.c sets it in ml_init, after the first task_create calls */
    if (!first_task)
    {
        return -1;
    }

    int n = 0;
    struct task_attr_str task_attr;
    for (int id = 1; id <= (int) task_max; id++)
    {
        if (get_task_info_by_id(1, id, &task_attr) == 0)
        {
            n++;
        }
    }
    return n;
#endif
}

/* left free for Canon after ML's new task: system memory (in one block), task
 * slots. Small: on R6 1.9.0 only about 32 KiB of system memory is free in
 * movie LV, so a larger reserve would refuse almost every task. */
#ifndef CONFIG_TASK_SYSMEM_RESERVE
#define CONFIG_TASK_SYSMEM_RESERVE 0x1000
#endif
#ifndef CONFIG_TASK_SLOTS_RESERVE
#define CONFIG_TASK_SLOTS_RESERVE 4
#endif

/* a free task slot for one more task, leaving the reserve to Canon */
static int task_slot_fits(void)
{
#ifndef CONFIG_VXWORKS
    /* The reserves apply once ML has started: the tasks ML starts at boot
     * always got their slots and stacks, keep it that way. */
    extern int ml_started;
    int slots_reserve = ml_started ? CONFIG_TASK_SLOTS_RESERVE : 0;
    extern unsigned int task_max __attribute__((weak));
    int n = task_count();
    if (n >= 0 && n + 1 + slots_reserve > (int) task_max)
    {
        return 0;
    }
#endif
    return 1;
}

int task_create_fits(uint32_t stack_size)
{
    extern int ml_started;
    uint32_t sysmem_reserve = ml_started ? CONFIG_TASK_SYSMEM_RESERVE : 0;

    /* 0 = DryOS default stack (not known here; small); 0x40: block header and alignment */
    uint32_t need = (stack_size ? stack_size : 0x1000) + 0x40 + sysmem_reserve;

    struct dryos_sysmem_info info;
    if (sysmem_get_info(&info) == 0 && info.free_block_max < need)
    {
        return 0;
    }

    return task_slot_fits();
}

#ifdef CONFIG_TASK_CREATE_WITH_STACK
/* DryOS internals behind task_create() (stubs.S): create_task_internal
 * returns the task id, or -1 without asserting (bad priority, no free slot);
 * a non-zero stack is used as is and never given back to system memory. */
extern int create_task_internal(void *entry, void *arg, void *stack, uint32_t stack_size,
                                uint32_t priority, uint32_t flags, const char *name);
extern int start_task_internal(int id);
extern void *dryos_task_by_id(int id);

/* odd, as Canon's own "create failed" codes */
#define TASK_WITH_STACK_FAILED 5

uint32_t task_create_with_stack(const char *name, uint32_t priority, void *stack,
                                uint32_t stack_size, void *entry, void *arg)
{
    if (!entry || !stack || ((uintptr_t) stack & 7) || (stack_size & 7) || stack_size < 0x400
        || priority == 0 || priority >= 0xFF || !task_slot_fits())
    {
        DryosDebugMsg(0, 15, "task_create_with_stack(%s): refused, stack %x size 0x%x prio 0x%x",
                      name, stack, stack_size, priority);
        return TASK_WITH_STACK_FAILED;
    }

    /* flags 0: bit 7 would hand our stack to DryOS system memory when the task ends */
    int id = create_task_internal(entry, arg, stack, stack_size, priority, 0, name);
    if (id == -1)
    {
        DryosDebugMsg(0, 15, "task_create_with_stack(%s): create failed", name);
        return TASK_WITH_STACK_FAILED;
    }
    start_task_internal(id);
    return (uint32_t) id << 1;
}

int task_ended(uint32_t task)
{
    /* DryOS frees the task slot and switches away in one critical section,
     * so once the slot is free the stack is no longer in use. The id holds a
     * generation count: a reused slot has another id. */
    if (task & 1)
    {
        return 1;
    }
    int id = task >> 1;
    return id <= 0 || dryos_task_by_id(id) == 0;
}
#endif
