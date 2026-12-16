/* HFeasy

Export of the whole device configuration as a JSON document
(web page /export).
*/

#include "hfeasy.h"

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
	char *tmp, *ans, *v = "", *e;

	tmp = hfeasy_malloc(32 + 200);
	if (tmp == NULL) {
		log_printf(LOG_ERROR, "export", "tmp@jw_at malloc fail");
		return;
	}
	ans = tmp + 32;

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
	hfeasy_free(tmp);
}

enum { F_STR, F_U8, F_U16, F_U32, F_INT, F_TIME, F_CRON };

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
	FLD("cron", F_CRON, cron),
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

static void USER_FUNC httpd_page_export(httpd_request_t *req)
{
	struct hfeasy_state *state = config_get_state();
	struct hfeasy_config *c = &state->cfg;
	struct jw w;
	char *cronbuf;
	unsigned int i;
	time_t now;
	char dt[40];
	int len = HTTPD_BUFFER_LEN;

	len -= httpd_send_header(req, HTTP_HDR_OK, HTTP_MIME_JSON, 0, 1);

	w.buf = req->wr_ptr;
	w.len = 0;
	w.max = len;
	w.buf[0] = '\0';

	cronbuf = hfeasy_malloc(TIMER_CRON_MAX);
	if (cronbuf == NULL) {
		log_printf(LOG_ERROR, "export", "cronbuf@httpd_page_export malloc fail");
		return;
	}

	jw_open(&w, NULL);
	jw_str(&w, "format", "hfeasy-config");
	jw_str(&w, "firmware", "HFeasy");
	jw_int(&w, "version_major", HFEASY_VERSION_MAJOR);
	jw_int(&w, "version_minor", HFEASY_VERSION_MINOR);
	jw_str(&w, "build", __DATE__ " " __TIME__);
	/* date and time of the export (only when the clock has been set by NTP) */
	now = hf_time();
	if (now >= (60*60*24*365)) {
		struct tm *tm;
		time_t loc = now + (time_t) c->tz * 60 * 60;

		tm = gmtime(&now);
		if (tm != NULL) {
			snprintf(dt, sizeof(dt), "%04d-%02d-%02dT%02d:%02d:%02dZ",
				tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec);
			jw_str(&w, "datetime_utc", dt);
		} else {
			jw_str(&w, "datetime_utc", "");
			jw_str(&w, "datetime_note", "time conversion failed");
		}
		tm = gmtime(&loc);
		if (tm != NULL) {
			snprintf(dt, sizeof(dt), "%04d-%02d-%02dT%02d:%02d:%02d%c%02d:00",
				tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec,
				c->tz < 0 ? '-' : '+', c->tz < 0 ? -c->tz : c->tz);
			jw_str(&w, "datetime", dt);
		} else {
			jw_str(&w, "datetime", "");
			jw_str(&w, "datetime_note", "time conversion failed");
		}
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
	for (i = 0; i < sizeof(import_fields) / sizeof(import_fields[0]); i++) {
		const struct import_field *f = &import_fields[i];
		char *base = (char *) c + f->off;

		switch (f->type) {
		case F_STR:  jw_str(&w, f->key, base); break;
		case F_CRON: timer_cron_get(c, cronbuf); jw_str(&w, f->key, cronbuf); break;
		case F_U8:   jw_int(&w, f->key, *(uint8_t *) base); break;
		case F_U16:  jw_int(&w, f->key, *(uint16_t *) base); break;
		case F_U32:  jw_int(&w, f->key, (long) *(uint32_t *) base); break;
		case F_INT:  jw_int(&w, f->key, *(int *) base); break;
		case F_TIME: jw_int(&w, f->key, (long) *(time_t *) base); break;
		}
	}
	jw_key(&w, "gpio_config");
	jw_put(&w, "[");
	for (i = 0; i < CONFIG_GPIO_CONFIG + 1; i++)
		jw_put(&w, "%s%d", i ? "," : "", c->gpio_config[i]);
	jw_put(&w, "]");
	jw_close(&w);

	/* configuration stored by the WiFi module (AT commands).
	 * The WiFi SSID and the WiFi/AP keys (WSSSID, WSKEY, WAKEY) are deliberately
	 * NOT exported for security reasons. */
	jw_open(&w, "at");
	for (i = 0; i < sizeof(import_ats) / sizeof(import_ats[0]); i++)
		jw_at(&w, import_ats[i].name, import_ats[i].name);
	jw_close(&w);

	jw_close(&w);

	req->wr_ptr += w.len;
	hfeasy_free(cronbuf);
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
	"<label><input type=\"checkbox\" id=\"n\"> Also import network settings (WiFi mode, IP, DNS, access point, web login): the device may become unreachable if they are wrong.</label><br><br>"\
	"<button id=\"b\">Import</button><pre id=\"o\"></pre><div id=\"s\"></div>"\
	"<script type=\"text/javascript\">"\
	"const P=String.fromCharCode(37),L=t=>o.textContent+=t+'\\n',E=v=>encodeURIComponent(v).split(P+'20').join('+').split(P+'3A').join(':').split(P+'2C').join(',');"\
	"b.onclick=async()=>{try{o.textContent='';const F=f.files[0];if(!F)throw 'no file';const j=JSON.parse(await F.text());"\
	"if(j.format!='hfeasy-config'||j.version_major!=1)throw 'not a HFeasy config';let ok=0,sk=0,er=0,c=0;"\
	"const R=async(q,l)=>{if(q.length>900){er++;L(l+': too long');return}const r=(await(await fetch('/importset',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:q})).text()).trim();if(r=='ok')ok++;else if(r=='skip')sk++;else{er++;L(l+': '+r)}if(l==l.toUpperCase())L(l+': '+r);s.textContent=++c+'/'+N};"\
	"const h=j.hfeasy||{},a=j.at||{},N=Object.keys(h).length+Object.keys(a).length;s.textContent='importing, please wait (about 1s per setting)...';"\
	"for(const k in h)await R('h='+k+'&v='+E(h[k]),k);"\
	"for(const k in a)if(a[k]!=='')await R('a='+k+'&net='+(n.checked?1:0)+'&v='+E(a[k]),k);"\
	"L('DONE: '+ok+' applied, '+sk+' skipped, '+er+' error(s). Network settings apply after the restart.');s.innerHTML='<a href=\"/save?save\">Save to flash and restart</a>'}catch(e){L('error: '+e)}}"\
	"</script></body></html>";

static void USER_FUNC httpd_page_import(httpd_request_t *req)
{
	int len = HTTPD_BUFFER_LEN;
	len -= httpd_send_header(req, HTTP_HDR_OK, HTTP_MIME_HTML, 0, 1);
	httpd_snprintf(req, len, "%s", import_page);
}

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

static void USER_FUNC httpd_page_importset(httpd_request_t *req)
{
	struct hfeasy_state *state = config_get_state();
	char *key, *net;
	char *v;
	char empty_val[] = "";
	unsigned int i;
	int len = HTTPD_BUFFER_LEN;

	len -= httpd_send_header(req, HTTP_HDR_OK, HTTP_MIME_HTML, 0, 1);

	if (httpd_arg_find(req, "v", &v) != 2)
		v = empty_val;

	if (httpd_arg_find(req, "h", &key) == 2) {
		char *base;

		if (strcmp(key, "gpio_config") == 0) {
			httpd_snprintf(req, len, "%s", import_gpio(&state->cfg, v) ? "ok" : "error: bad gpio_config");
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
				break;
			case F_CRON:
				timer_cron_set(&state->cfg, v);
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
					httpd_snprintf(req, len, "%s", "error: unknown device type");
					return;
				}
				*(int *) base = atoi(v);
				break;
			case F_TIME:
				*(time_t *) base = (time_t) atol(v);
				break;
			}
			httpd_snprintf(req, len, "%s", "ok");
			return;
		}
		httpd_snprintf(req, len, "%s", "error: unknown key");
		return;
	}

	if (httpd_arg_find(req, "a", &key) == 2) {
		char cmd[150], ans[100];
		int allow_net = (httpd_arg_find(req, "net", &net) == 2 && net[0] == '1');

		for (i = 0; i < sizeof(import_ats) / sizeof(import_ats[0]); i++) {
			const char *p;

			if (strcmp(key, import_ats[i].name) != 0)
				continue;
			if (import_ats[i].net && !allow_net) {
				httpd_snprintf(req, len, "%s", "skip");
				return;
			}
			for (p = v; *p != '\0'; p++) {
				if ((unsigned char) *p < 0x20) {
					httpd_snprintf(req, len, "%s", "error: bad character");
					return;
				}
			}
			snprintf(cmd, sizeof(cmd) - 1, "AT+%s=%s\r\n", key, v);
			memset(ans, 0, sizeof(ans));
			hfat_send_cmd(cmd, strlen(cmd) + 1, ans, sizeof(ans) - 1);
			log_printf(LOG_DEBUG, "export", "import AT+%s: %s", key, ans);
			if (strncmp(ans, "+ok", 3) == 0) {
				httpd_snprintf(req, len, "%s", "ok");
			} else {
				ans[30] = '\0';
				httpd_snprintf(req, len, "error: module answered '%s'", ans);
			}
			return;
		}
		httpd_snprintf(req, len, "%s", "error: unknown AT setting");
		return;
	}

	httpd_snprintf(req, len, "error: bad request");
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
	"b.onclick=async()=>{try{let p=[],o=0,n=1,t,u,x;"\
	"while(o<n){t=(await(await fetch('/webexport?o='+o)).text()).trim().split(' ');n=+t[0];if(!(n>0))throw 'read error';x=atob(t[1]||'');u=new Uint8Array(x.length);for(let i=0;i<x.length;i++)u[i]=x.charCodeAt(i);p.push(u);o+=u.length;s.textContent=o+'/'+n;if(!u.length)break}"\
	"const D=new Uint8Array(o);let k=0,r=-1,e;for(const z of p){D.set(z,k);k+=z.length}"\
	"for(let i=0;i<o;i++){e=(r^D[i])&255;for(let j=0;j<8;j++)e=e&1?(e>>>1)^0xEDB88320:e>>>1;r=(r>>>8)^e}r=~r>>>0;"\
	"const N=new TextEncoder().encode('hfeasy-webpage.bin'),m=N.length,B=a=>{const u=[];for(const[n,v]of a)for(let i=0;i<n;i++)u.push(v>>>8*i&255);return new Uint8Array(u)};"\
	"const a=document.createElement('a'),d=new Date(),q=k=>(''+k).padStart(2,0);"\
	"a.href=URL.createObjectURL(new Blob([B([[4,0x04034b50],[2,20],[2,0],[2,0],[2,0],[2,33],[4,r],[4,o],[4,o],[2,m],[2,0]]),N,D,"\
	"B([[4,0x02014b50],[2,20],[2,20],[2,0],[2,0],[2,0],[2,33],[4,r],[4,o],[4,o],[2,m],[2,0],[2,0],[2,0],[2,0],[4,0],[4,0]]),N,"\
	"B([[4,0x06054b50],[2,0],[2,0],[2,1],[2,1],[4,46+m],[4,30+m+o],[2,0]])]));"\
	"a.download='hfeasy-webpage_'+d.getFullYear()+q(d.getMonth()+1)+q(d.getDate())+'-'+q(d.getHours())+q(d.getMinutes())+q(d.getSeconds())+'.zip';a.click()}catch(e){s.textContent='error: '+e}}"\
	"</script></body></html>";

static size_t USER_FUNC b64_encode(const uint8_t *in, int len, char *out)
{
	static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	int i;
	char *start = out;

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
	return out - start;
}

static void USER_FUNC httpd_page_webexport(httpd_request_t *req)
{
	char *tmp;
	int total = WEB_ADDRESS_END - WEB_ADDRESS, off, n;
	int len = HTTPD_BUFFER_LEN;

	len -= httpd_send_header(req, HTTP_HDR_OK, HTTP_MIME_HTML, 0, 1);

	if (httpd_arg_find(req, "o", &tmp) != 2) {
		httpd_snprintf(req, len, "%s", webexport_page);
		return;
	}

	off = atoi(tmp);
	n = total - off;
	if (n > WEBEXP_CHUNK)
		n = WEBEXP_CHUNK;
	if (off < 0 || n < 0)
		n = 0;
	len -= httpd_snprintf(req, len, "%d ", total);
	/* the flash is memory mapped (XIP) */
	req->wr_ptr += b64_encode((const uint8_t *) (WEB_ADDRESS + off), n, req->wr_ptr);
}

void USER_FUNC export_init(void)
{
	httpd_add_page("/export", httpd_page_export);
	httpd_add_page("/import", httpd_page_import);
	httpd_add_page("/importset", httpd_page_importset);
	httpd_add_page("/webexport", httpd_page_webexport);
}
