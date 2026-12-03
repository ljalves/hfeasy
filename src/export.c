/* HFeasy

Export of the whole device configuration as a JSON document
(web page /export).
*/

#include "hfeasy.h"
#include <stdarg.h>

/* tiny JSON writer on a bounded buffer */
struct jw {
	char *buf;
	int len;
	int max;
};

static void USER_FUNC jw_put(struct jw *w, const char *fmt, ...)
{
	va_list ap;
	int n;

	if (w->len >= w->max - 1)
		return;
	va_start(ap, fmt);
	n = vsnprintf(w->buf + w->len, w->max - w->len, fmt, ap);
	va_end(ap);
	if (n > 0)
		w->len += n;
	if (w->len > w->max - 1)
		w->len = w->max - 1;
}

/* write ',' (if needed) and "key": */
static void USER_FUNC jw_key(struct jw *w, const char *key)
{
	if (w->len > 0) {
		char c = w->buf[w->len - 1];
		if (c != '{' && c != '[')
			jw_put(w, ",");
	}
	jw_put(w, "\"%s\":", key);
}

static void USER_FUNC jw_int(struct jw *w, const char *key, long v)
{
	jw_key(w, key);
	jw_put(w, "%ld", v);
}

static void USER_FUNC jw_str(struct jw *w, const char *key, const char *s)
{
	jw_key(w, key);
	jw_put(w, "\"");
	for (; *s != '\0'; s++) {
		unsigned char c = (unsigned char) *s;
		if (c == '"' || c == '\\')
			jw_put(w, "\\%c", c);
		else if (c == '\n')
			jw_put(w, "\\n");
		else if (c == '\r')
			jw_put(w, "\\r");
		else if (c == '\t')
			jw_put(w, "\\t");
		else if (c < 0x20)
			jw_put(w, "\\u%04x", c);
		else
			jw_put(w, "%c", c);
	}
	jw_put(w, "\"");
}

static void USER_FUNC jw_open(struct jw *w, const char *key)
{
	if (key != NULL)
		jw_key(w, key);
	else if (w->len > 0 && w->buf[w->len - 1] == '}')
		jw_put(w, ",");
	jw_put(w, "{");
}

static void USER_FUNC jw_close(struct jw *w)
{
	jw_put(w, "}");
}

/* Query a module AT command and export its value as it is returned by the
 * module ("+ok=<value>"), so the same string can be sent back as AT+<cmd>=<value>.
 * Commands that fail or are unsupported are exported as an empty string. */
static void USER_FUNC jw_at(struct jw *w, const char *key, const char *cmd)
{
	char tmp[32], ans[200], *v = "", *e;

	snprintf(tmp, sizeof(tmp) - 1, "AT+%s\r\n", cmd);
	memset(ans, 0, sizeof(ans));
	hfat_send_cmd(tmp, strlen(tmp) + 1, ans, sizeof(ans) - 1);
	if (strncmp(ans, "+ok", 3) == 0) {
		v = strchr(ans, '=');
		v = (v != NULL) ? v + 1 : "";
	}
	for (e = v; *e != '\0'; e++) {
		if (*e == '\r' || *e == '\n') {
			*e = '\0';
			break;
		}
	}
	jw_str(w, key, v);
}

static void USER_FUNC httpd_page_export(char *url, char *rsp)
{
	struct hfeasy_state *state = config_get_state();
	struct hfeasy_config *c = &state->cfg;
	struct jw w;
	int i;
	time_t now;
	char dt[40];

	w.buf = rsp;
	w.len = 0;
	w.max = HTTPD_MAX_PAGE_SIZE - 200;
	rsp[0] = '\0';

	jw_open(&w, NULL);
	jw_str(&w, "format", "hfeasy-config");
	jw_str(&w, "firmware", "HFeasy");
	jw_int(&w, "version_major", HFEASY_VERSION_MAJOR);
	jw_int(&w, "version_minor", HFEASY_VERSION_MINOR);
	/* date and time of the export (only when the clock has been set by NTP) */
	now = hf_time();
	if (now >= (60*60*24*365)) {
		struct tm tm;
		time_t loc = now + (time_t) c->tz * 60 * 60;

		gmtime_r(&now, &tm);
		snprintf(dt, sizeof(dt), "%04d-%02d-%02dT%02d:%02d:%02dZ",
			tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
		jw_str(&w, "datetime_utc", dt);
		gmtime_r(&loc, &tm);
		snprintf(dt, sizeof(dt), "%04d-%02d-%02dT%02d:%02d:%02d%c%02d:00",
			tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec,
			c->tz < 0 ? '-' : '+', c->tz < 0 ? -c->tz : c->tz);
		jw_str(&w, "datetime", dt);
		jw_int(&w, "timestamp", (long) now);
	} else {
		jw_str(&w, "datetime", "");
		jw_str(&w, "datetime_note", "clock not synchronized");
	}
	jw_int(&w, "config_ver", c->ver);
	jw_str(&w, "mac", state->mac_addr_s);
	jw_str(&w, "module_name", state->module_name);

	/* configuration stored by HFeasy */
	jw_open(&w, "hfeasy");
	jw_str(&w, "friendly_name", c->friendly_name);
	jw_int(&w, "httpd_settings", c->httpd_settings);
	jw_int(&w, "led1", c->led[0]);
	jw_int(&w, "led2", c->led[1]);
	jw_int(&w, "device", c->device);
	jw_key(&w, "gpio_config");
	jw_put(&w, "[");
	for (i = 0; i < CONFIG_GPIO_CONFIG + 1; i++)
		jw_put(&w, "%s%d", i ? "," : "", c->gpio_config[i]);
	jw_put(&w, "]");
	jw_int(&w, "recovery_time", c->recovery_time);
	jw_int(&w, "debounce_time", c->debounce_time);
	jw_int(&w, "recovery_count", c->recovery_count);
	jw_int(&w, "pwron_state", c->pwron_state);
	jw_int(&w, "tz", c->tz);
	jw_int(&w, "countdown_off", (long) c->countdown[0]);
	jw_int(&w, "countdown_on", (long) c->countdown[1]);
	jw_str(&w, "cron", c->cron);
	jw_str(&w, "mqtt_server_hostname", c->mqtt_server_hostname);
	jw_int(&w, "mqtt_server_port", c->mqtt_server_port);
	jw_str(&w, "mqtt_server_user", c->mqtt_server_user);
	jw_str(&w, "mqtt_server_pass", c->mqtt_server_pass);
	jw_str(&w, "mqtt_topic", c->mqtt_topic);
	jw_str(&w, "mqtt_full_topic", c->mqtt_full_topic);
	jw_int(&w, "mqtt_qos", c->mqtt_qos);
	jw_str(&w, "mqtt_on_value", c->mqtt_on_value);
	jw_str(&w, "mqtt_off_value", c->mqtt_off_value);
	jw_close(&w);

	/* configuration stored by the WiFi module (AT commands).
 * The WiFi SSID and the WiFi/AP keys (WSSSID, WSKEY, WAKEY) are deliberately
 * NOT exported for security reasons. */
	jw_open(&w, "at");
	jw_at(&w, "WMODE", "WMODE");
	jw_at(&w, "WANN", "WANN");
	jw_at(&w, "WSDNS", "WSDNS");
	jw_at(&w, "WAP", "WAP");
	jw_at(&w, "LANN", "LANN");
	jw_at(&w, "WADHCP", "WADHCP");
	jw_at(&w, "WEBU", "WEBU");
	jw_at(&w, "NTPEN", "NTPEN");
	jw_at(&w, "NTPSER", "NTPSER");
	jw_at(&w, "NTPRF", "NTPRF");
	jw_close(&w);

	jw_close(&w);
	log_printf("export: %d bytes", w.len);
}

void USER_FUNC export_init(void)
{
	httpd_add_page("/export", httpd_page_export, "plain");
}
