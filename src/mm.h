#ifndef _MM_H_
#define _MM_H_

#include "hfeasy.h"
#include <stddef.h>

#define hfeasy_malloc(__size)   hfmem_malloc(__size)
#define hfeasy_free(__ptr)       hfmem_free(__ptr)

#if defined(__LPXX00__)
#define HFEASY_MONITOR_STACK
#endif


#ifdef HFEASY_MONITOR_STACK
extern unsigned long uxTaskGetStackHighWaterMark(void *task);

#define STACK_MONITOR(__name, __stack_size) static unsigned long _last = 0; { \
    unsigned int _now = hfsys_get_time(); \
    unsigned free_b = (unsigned)uxTaskGetStackHighWaterMark(NULL); \
    if (_now > (_last + 5000)) { _last = _now; \
        u_printf("[DEBUG:stackmon] %s stack %u fre %u\n", __name, __stack_size, free_b); } \
    if (free_b == 0) \
        u_printf("[PANIC:stackmon] stack full for thread %s!!!\n", __name); \
    else if (free_b <= (__stack_size*0.25)) \
        u_printf("[WARN:stackmon] stack critially low for thread %s (%u bytes)\n", __name, free_b); \
}

void report_stack(const char *name, unsigned stack_bytes);

#else
#define STACK_MONITOR(__name, __stack_size) {}
#define report_stack(...) {}
#endif


#endif /* _MM_H_ */
