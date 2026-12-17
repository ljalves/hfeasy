#ifndef _HFEASY_H_
#define _HFEASY_H_

#include <hsf.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include <time.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>

#include "utils.h"
#include "gpio.h"
#include "httpd.h"
#include "mqttcli.h"
#include "buzzer.h"
#include "timer.h"
#include "config.h"
#include "led.h"
#include "relay.h"
#include "i2c.h"
#include "dimmer.h"
#include "network.h"
#include "mm.h"
#include "upgrade.h"
#include "process.h"
#include "hfflash.h"
#include "webfs.h"

#define HFEASY_VERSION_MAJOR	1
#define HFEASY_VERSION_MINOR	3



#define HFEASY_HF_DEBUG_LEVEL DEBUG_LEVEL_CLOSE

enum {
	LOG_ERROR = 0,
	LOG_WARN,
	LOG_INFO,
	LOG_DEBUG
};

#define HFEASY_LOG_LEVEL LOG_INFO
//#define HFEASY_LOG_UART

#endif
