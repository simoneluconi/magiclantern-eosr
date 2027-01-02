/* Lines for Magic Lantern's own log. See cine_log.h */
#include "dryos.h"
#include "cine_log.h"

/* debug.c. 0 with an older Magic Lantern that has no such log */
extern WEAK_FUNC(ret_0) int debug_log_enabled(void);
extern WEAK_FUNC(ret_0) int debug_log_line(const char *who, const char *text);

void cine_log_write(const char *format, ...)
{
    if (!debug_log_enabled())
        return;
    char text[240];
    va_list list;
    va_start(list, format);
    vsnprintf(text, sizeof(text) - 1, format, list);       /* Canon's writes one byte more than it is told */
    va_end(list);
    debug_log_line("cine", text);
}
