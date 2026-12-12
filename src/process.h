#ifndef _PROCESS_H_
#define _PROCESS_H_

#include "hfeasy.h"

enum {
	HFTIMER_ID_DEBOUNCE = 0,
	HFTIMER_ID_RECOVERY,
	HFTIMER_ID_BUZZER,
	HFTIMER_ID_RESET,
	HFTIMER_ID_LED1,
	HFTIMER_ID_LED2,
	HFTIMER_ID_DIMMER,
	HFTIMER_ID_UP,
	HFTIMER_ID_DN,
	HFTIMER_ID_MEMMON,
	HFTIMER_ID_WIFIMON,
    HFTIMER_ID_TOTAL
};

void process_init(void);

hftimer_handle_t* hfeasy_timer_create(const char *name, int32_t period,
    bool auto_reload,uint32_t timer_id, hf_timer_callback p_callback,uint32_t flags);

hftimer_handle_t* hfeasy_timer_get(uint32_t id);

void hfeasy_stop_timers(void);

#endif
