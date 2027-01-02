#ifndef _cine_log_h_
#define _cine_log_h_

/* Lines for a report about a camera: with Debug > Debug logs on they are in ML/LOGS/DEBUG.LOG, as "cine: ...". As printf(), without %u. Nothing happens
 * while Debug logs is off. Nothing here names a person or a single camera */
void __attribute__((format(printf, 1, 2))) cine_log_write(const char *format, ...);

#endif
