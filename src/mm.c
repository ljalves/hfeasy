#include "hfeasy.h"

#ifdef HFEASY_MONITOR_STACK

void report_stack(const char *name, unsigned stack_bytes) {
    unsigned free_b = (unsigned)uxTaskGetStackHighWaterMark(NULL);
    u_printf("[LOG_DEBUG:%s] /4 peak used %u of %u bytes (min free %u)\n",
           name, stack_bytes - free_b, stack_bytes, free_b);
}
#endif

