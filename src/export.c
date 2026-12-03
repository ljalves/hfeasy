/* HFeasy

Export of the whole device configuration as a JSON document
(web page /export).
*/

#include "hfeasy.h"
#include <stdarg.h>
#include <stddef.h>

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

/* ------------------------------------------------------------------------
 * Import of the JSON produced by /export.
 *
 * The browser reads the file and sends each setting to /importset, one
 * request per setting (the HTTP buffer of the device is only 4KB). Nothing is
 * stored in flash until the user confirms with /save?save.
 * ---------------------------------------------------------------------- */

static const char *import_page =
	"<!DOCTYPE html><html><head><title>HFeasy import</title><link rel=\"stylesheet\" href=\"/styles.css\"></head><body>"\
	"<h1>Import config</h1><hr><a href=\"/\">Go back</a><br><br>"\
	"Select a file exported with <i>Export config</i>:<br>"\
	"<input type=\"file\" id=\"f\" accept=\".json\"><br><br>"\
	"<label><input type=\"checkbox\" id=\"n\"> Also import network settings "\
	"(WiFi mode, IP, DNS, access point, web login). The device may become unreachable if they are wrong.</label><br><br>"\
	"<button id=\"b\">Import</button><pre id=\"o\"></pre><div id=\"s\"></div>"\
	"<script type=\"text/javascript\">"\
	"const o=document.getElementById('o'),P=String.fromCharCode(37);"\
	"const L=t=>{o.textContent+=t+'\\n';};"\
	"const E=v=>encodeURIComponent(v).split(P+'20').join('+').split(P+'3A').join(':').split(P+'2C').join(',');"\
	"const Q=async q=>{const r=await fetch('/importset?'+q);return (await r.text()).trim();};"\
	"document.getElementById('b').onclick=async()=>{try{"\
	"o.textContent='';const fl=document.getElementById('f').files[0];if(!fl)throw 'no file selected';"\
	"const j=JSON.parse(await fl.text());"\
	"if(j.format!='hfeasy-config'||j.version_major!=1)throw 'not a HFeasy config file';"\
	"const net=document.getElementById('n').checked?1:0;let ok=0,sk=0,er=0;"\
	"const run=async(q,l)=>{if(q.length>190){er++;L(l+': value too long');return;}"\
	"const r=await Q(q);if(r=='ok')ok++;else if(r=='skip')sk++;else{er++;L(l+': '+r);}};"\
	"const h=j.hfeasy||{},a=j.at||{};"\
	"for(const k in h)await run('h='+k+'&v='+E(Array.isArray(h[k])?h[k].join(','):String(h[k])),k);"\
	"for(const k in a){if(a[k]==='')continue;await run('a='+k+'&net='+net+'&v='+E(a[k]),k);}"\
	"L('done: '+ok+' applied, '+sk+' skipped, '+er+' error(s)');"\
	"document.getElementById('s').innerHTML='<br><a href=\"/save?save\">Save to flash and restart</a>';"\
	"}catch(e){L('error: '+e);}};"\
	"</script></body></html>";

static void USER_FUNC httpd_page_import(char *url, char *rsp)
{
	snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "%s", import_page);
}

enum { F_STR, F_U8, F_U16, F_U32, F_INT, F_TIME };

struct import_field {
	const char *key;
	uint8_t type;
	uint16_t off;
	uint16_t size;
};

#define FLD(k, t, m) { k, t, offsetof(struct hfeasy_config, m), sizeof(((struct hfeasy_config *) 0)->m) }

static const struct import_field import_fields[] = {
	FLD("friendly_name", F_STR, friendly_name),
	FLD("httpd_settings", F_U8, httpd_settings),
	FLD("led1", F_U8, led[0]),
	FLD("led2", F_U8, led[1]),
	FLD("device", F_INT, device),
	FLD("recovery_time", F_U32, recovery_time),
	FLD("debounce_time", F_U32, debounce_time),
	FLD("recovery_count", F_U8, recovery_count),
	FLD("pwron_state", F_U8, pwron_state),
	FLD("tz", F_INT, tz),
	FLD("countdown_off", F_TIME, countdown[0]),
	FLD("countdown_on", F_TIME, countdown[1]),
	FLD("cron", F_STR, cron),
	FLD("mqtt_server_hostname", F_STR, mqtt_server_hostname),
	FLD("mqtt_server_port", F_U16, mqtt_server_port),
	FLD("mqtt_server_user", F_STR, mqtt_server_user),
	FLD("mqtt_server_pass", F_STR, mqtt_server_pass),
	FLD("mqtt_topic", F_STR, mqtt_topic),
	FLD("mqtt_full_topic", F_STR, mqtt_full_topic),
	FLD("mqtt_qos", F_U8, mqtt_qos),
	FLD("mqtt_on_value", F_STR, mqtt_on_value),
	FLD("mqtt_off_value", F_STR, mqtt_off_value),
};

/* AT settings that can be imported; net=1: can make the device unreachable
 * or lock the user out, only applied when explicitly requested */
struct import_at {
	const char *name;
	uint8_t net;
};

static const struct import_at import_ats[] = {
	{ "NTPEN", 0 },
	{ "NTPSER", 0 },
	{ "NTPRF", 0 },
	{ "WMODE", 1 },
	{ "WANN", 1 },
	{ "WSDNS", 1 },
	{ "WAP", 1 },
	{ "LANN", 1 },
	{ "WADHCP", 1 },
	{ "WEBU", 1 },
};

static int USER_FUNC import_gpio(struct hfeasy_config *c, const char *v)
{
	int tmp[CONFIG_GPIO_CONFIG + 1], n = 0;
	const char *p = v;
	char *e;

	while (*p != '\0' && n < CONFIG_GPIO_CONFIG + 1) {
		tmp[n++] = strtol(p, &e, 10);
		if (e == p)
			return 0;
		p = (*e == ',') ? e + 1 : e;
	}
	if (n != CONFIG_GPIO_CONFIG + 1 || *p != '\0')
		return 0;
	memcpy(c->gpio_config, tmp, sizeof(tmp));
	return 1;
}

static void USER_FUNC httpd_page_importset(char *url, char *rsp)
{
	struct hfeasy_state *state = config_get_state();
	char key[40], v[110], net[4];
	unsigned int i;

	strcpy(rsp, "error: bad request");
	v[0] = '\0';
	if (httpd_arg_find(url, "v", v) == 0)
		v[0] = '\0';

	if (httpd_arg_find(url, "h", key) == 1) {
		char *base;

		if (strcmp(key, "gpio_config") == 0) {
			strcpy(rsp, import_gpio(&state->cfg, v) ? "ok" : "error: bad gpio_config");
			return;
		}
		for (i = 0; i < sizeof(import_fields) / sizeof(import_fields[0]); i++) {
			const struct import_field *f = &import_fields[i];

			if (strcmp(key, f->key) != 0)
				continue;
			base = (char *) &state->cfg + f->off;
			switch (f->type) {
			case F_STR:
				strncpy(base, v, f->size - 1);
				base[f->size - 1] = '\0';
				if (strcmp(key, "cron") == 0)
					timer_cron_changed();
				break;
			case F_U8:
				*(uint8_t *) base = (uint8_t) atoi(v);
				break;
			case F_U16:
				*(uint16_t *) base = (uint16_t) atoi(v);
				break;
			case F_U32:
				*(uint32_t *) base = (uint32_t) strtoul(v, NULL, 10);
				break;
			case F_INT:
				if (strcmp(key, "device") == 0 && (atoi(v) < 0 || atoi(v) >= DEVICE_END)) {
					strcpy(rsp, "error: unknown device type");
					return;
				}
				*(int *) base = atoi(v);
				break;
			case F_TIME:
				*(time_t *) base = (time_t) atol(v);
				break;
			}
			strcpy(rsp, "ok");
			return;
		}
		strcpy(rsp, "error: unknown key");
		return;
	}

	if (httpd_arg_find(url, "a", key) == 1) {
		char cmd[150], ans[100];
		int allow_net = (httpd_arg_find(url, "net", net) == 1 && net[0] == '1');

		for (i = 0; i < sizeof(import_ats) / sizeof(import_ats[0]); i++) {
			const char *p;

			if (strcmp(key, import_ats[i].name) != 0)
				continue;
			if (import_ats[i].net && !allow_net) {
				strcpy(rsp, "skip");
				return;
			}
			for (p = v; *p != '\0'; p++) {
				if ((unsigned char) *p < 0x20) {
					strcpy(rsp, "error: bad character");
					return;
				}
			}
			snprintf(cmd, sizeof(cmd) - 1, "AT+%s=%s\r\n", key, v);
			memset(ans, 0, sizeof(ans));
			hfat_send_cmd(cmd, strlen(cmd) + 1, ans, sizeof(ans) - 1);
			strcpy(rsp, strncmp(ans, "+ok", 3) == 0 ? "ok" : "error: refused by module");
			return;
		}
		strcpy(rsp, "error: unknown AT setting");
		return;
	}
}

/* ------------------------------------------------------------------------
 * Export of the module web pages partition ("customized webpage" of the
 * module web server): read-only, served as base64 chunks that the browser
 * joins into a file, which can then be sent to another device with the
 * "Upgrade customized webpage" option of /iweb.html.
 * ---------------------------------------------------------------------- */

#define WEBEXP_CHUNK	2048

static const char *webexport_page =
	"<!DOCTYPE html><html><head><title>HFeasy web export</title><link rel=\"stylesheet\" href=\"/styles.css\"></head><body>"\
	"<h1>Export module web pages</h1><hr><a href=\"/\">Go back</a><br><br>"\
	"<button id=\"b\">Download</button> <span id=\"s\"></span>"\
	"<script type=\"text/javascript\">"\
	"document.getElementById('b').onclick=async()=>{try{"\
	"const s=document.getElementById('s');const parts=[];let o=0,n=1;"\
	"while(o<n){const t=(await (await fetch('/webexport?o='+o)).text()).trim().split(' ');"\
	"n=parseInt(t[0]);if(!(n>0))throw 'read error';const b=atob(t[1]||'');"\
	"const u=new Uint8Array(b.length);for(let i=0;i<b.length;i++)u[i]=b.charCodeAt(i);"\
	"parts.push(u);o+=u.length;s.textContent=o+' / '+n;if(u.length==0)break;}"\
	"const a=document.createElement('a');a.href=URL.createObjectURL(new Blob(parts));"\
	"const d=new Date(),q=n=>String(n).padStart(2,'0');a.download='hfeasy-webpage_'+d.getFullYear()+q(d.getMonth()+1)+q(d.getDate())+'-'+q(d.getHours())+q(d.getMinutes())+q(d.getSeconds())+'.bin';a.click();"\
	"}catch(e){document.getElementById('s').textContent='error: '+e;}};"\
	"</script></body></html>";

static void USER_FUNC b64_encode(const uint8_t *in, int len, char *out)
{
	static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	int i;

	for (i = 0; i < len; i += 3) {
		uint32_t v = in[i] << 16;
		if (i + 1 < len)
			v |= in[i + 1] << 8;
		if (i + 2 < len)
			v |= in[i + 2];
		*out++ = t[(v >> 18) & 63];
		*out++ = t[(v >> 12) & 63];
		*out++ = (i + 1 < len) ? t[(v >> 6) & 63] : '=';
		*out++ = (i + 2 < len) ? t[v & 63] : '=';
	}
	*out = '\0';
}

static void USER_FUNC httpd_page_webexport(char *url, char *rsp)
{
	char tmp[16];
	int total = WEB_ADDRESS_END - WEB_ADDRESS, off, n, hdr;

	if (httpd_arg_find(url, "o", tmp) != 1) {
		snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "%s", webexport_page);
		return;
	}

	off = atoi(tmp);
	n = total - off;
	if (n > WEBEXP_CHUNK)
		n = WEBEXP_CHUNK;
	if (off < 0 || n < 0)
		n = 0;
	hdr = sprintf(rsp, "%d ", total);
	/* the flash is memory mapped (XIP) */
	b64_encode((const uint8_t *) (WEB_ADDRESS + off), n, rsp + hdr);
}
void USER_FUNC export_init(void)
{
	httpd_add_page("/export", httpd_page_export, "plain");
	httpd_add_page("/import", httpd_page_import, NULL);
	httpd_add_page("/importset", httpd_page_importset, "plain");
	httpd_add_page("/webexport", httpd_page_webexport, NULL);
}
