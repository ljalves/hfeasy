/* HFeasy

Copyright (c) 2021 Luis Alves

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

const hfat_cmd_t user_define_at_cmds_table[] = {
	{NULL,NULL,NULL,NULL}
};

void app_init(void)
{
	log_printf(LOG_INFO, "main", "HFeasy started...");
}


static void memmory_monitor_cbk(void *arg)
{
	log_printf(LOG_DEBUG, "main", "free memory %u bytes", hfsys_get_memory());
}


int USER_FUNC app_main(void)
{
	hfdbg_set_level(HFEASY_HF_DEBUG_LEVEL);
#ifdef HFEASY_LOG_UART
	if(hfnet_start_uart(HFTHREAD_PRIORITIES_LOW, (hfnet_callback_t)NULL) != HF_SUCCESS)
		log_printf(LOG_ERROR, "main", "uart init fail!");
#endif

	log_printf(LOG_INFO, "main", "sdk version(%s) build date %s %s",
						hfsys_get_sdk_version(), __DATE__, __TIME__);
	
#if HFEASY_LOG_LEVEL >= LOG_DEBUG
	hftimer_start(hftimer_create("memmon", 5000, true, HFTIMER_ID_DN+1, memmory_monitor_cbk, 0));
#endif

	config_init();
	upgrade_init();
	network_init();
	hfeasy_gpio_init();
	led_init();
	relay_init();
	dimmer_init();
	buzzer_init();
	timer_init();
	export_init();
	httpd_init();
	mqttcli_init();
	return 1;
}
