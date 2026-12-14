/* HFeasy

Copyright (c) 2019 Luis Alves

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#include "hfeasy.h"

static hftimer_handle_t hfeasy_systimers[HFTIMER_ID_TOTAL];


void process_init(void)
{
    for (int i = 0; i < HFTIMER_ID_TOTAL; i++)
        hfeasy_systimers[i] = NULL;
}

hftimer_handle_t hfeasy_timer_create(uint32_t timer_id, int32_t period,
    bool auto_reload, hf_timer_callback p_callback)
{
    hftimer_handle_t t;
    if (timer_id >= HFTIMER_ID_TOTAL) {
        log_printf(LOG_ERROR, "process", "fail to add system timer bad id (%d)", timer_id);
        return NULL;
    }
    t = hftimer_create("tmr", period, auto_reload, timer_id, p_callback, 0);
    if (t == NULL)
        log_printf(LOG_ERROR, "process", "fail to create system timer (%d)", timer_id);
    hfeasy_systimers[timer_id] = t;
    return t;
}

hftimer_handle_t hfeasy_timer_get(uint32_t id)
{
    return hfeasy_systimers[id];
}

void hfeasy_stop_timers(void)
{
    for (int i = 0; i < HFTIMER_ID_TOTAL; i++)
        hftimer_stop(hfeasy_systimers[i]);
}
