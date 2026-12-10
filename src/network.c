
#include "hfeasy.h"

#define WIFIMON_STACK_SIZE 1024


void get_ip_addr(char *ip)
{
	char ans[150];
	char *words[5] = {NULL};
	
	if (ip == NULL)
		return;
	
	hfat_send_cmd("AT+WANN\r\n", sizeof("AT+WANN\r\n"), ans, 150);
	if (hfat_get_words(ans, words, 5) > 0) {
		if ((ans[0]=='+') && (ans[1]=='o') && (ans[2]=='k')) {
			strcpy(ip, words[2]);
		}
	} else {
		strcpy(ip, "");
	}
}

static int send_wifi_at_command(const char *name, char *cmd, char *ans, int ans_len)
{
	int ret;

	memset(ans, 0, ans_len);
	ret = hfat_send_cmd(cmd, strlen(cmd) + 1, ans, ans_len);
	if (ret != HF_SUCCESS) {
		log_printf(LOG_ERROR, "network", "%s transport failure (%d)", name, ret);
		return -1;
	}
	if (strncmp(ans, "+ok", 3) != 0) {
		log_printf(LOG_ERROR, "network", "%s rejected the command", name);
		return -1;
	}

	log_printf(LOG_DEBUG, "network", "%s applied", name);
	return 0;
}

static int read_wifi_at_command(const char *name, char *cmd, char *ans, int ans_len,
		char **words, int words_len, int min_words)
{
	int ret;

	memset(ans, 0, ans_len);
	memset(words, 0, words_len * sizeof(*words));
	ret = hfat_send_cmd(cmd, strlen(cmd) + 1, ans, ans_len);
	if (ret != HF_SUCCESS || strncmp(ans, "+ok", 3) != 0) {
		log_printf(LOG_ERROR, "network", "%s query failed", name);
		return -1;
	}
	if (hfat_get_words(ans, words, words_len) < min_words) {
		log_printf(LOG_ERROR, "network", "%s returned an incomplete response", name);
		return -1;
	}
	return 0;
}

static int parse_wifi_option(char *url, char *name, char *scratch, int max, int *value)
{
	char *end;
	long parsed;

	if (httpd_arg_find(url, name, scratch) != 1 || scratch[0] == '\0')
		return -1;

	parsed = strtol(scratch, &end, 10);
	if (*end != '\0' || parsed < 0 || parsed > max)
		return -1;

	*value = (int)parsed;
	return 0;
}

static int valid_wifi_security(int auth, int enc, const char *password)
{
	size_t len = strlen(password);
	size_t i;

	if (auth == 0)
		return enc == 0;
	if (auth < 1 || auth > 2 || enc < 1 || enc > 2 || len < 8 || len > 64)
		return 0;
	if (len < 64)
		return 1;

	for (i = 0; i < len; i++) {
		if (!isxdigit((unsigned char)password[i]))
			return 0;
	}
	return 1;
}

static int valid_wifi_at_value(const char *value)
{
	const unsigned char *p = (const unsigned char *)value;

	while (*p != '\0') {
		if (*p < 0x20 || *p == 0x7f || *p == ',')
			return 0;
		p++;
	}
	return 1;
}


static const char *config_page_wifi =
	"<!DOCTYPE html><html><head><title>HFeasy config v%d.%d</title><link rel=\"stylesheet\" href=\"styles.css\"></head><body>"\
	"<h1>WiFi</h1><hr>"\
	"<a href=\"/\">Go back</a><br><span style=\"color:red\">%s</span>"\
	"<form action=\"config_wifi\" method=\"GET\"><table>"\
	"<TR><TH colspan=\"2\">WiFi config"\
	"<TR><TD>Mode<TD><select name=\"wmode\">"\
	"<option %s value=0>AP</option>"\
	"<option %s value=1>Client</option>"\
	"<option %s value=2>AP+Client</option>"\
	"</select>"\
	"<TR><TH colspan=\"3\">Client config"\
	"<TR><TD>SSID<TD><input type=\"text\" name=\"stassid\" maxlength=\"32\" value=\"%s\">"\
	"<TR><TD>Encryption<TD><select name=\"staauth\">"\
	"<option %s value=0>Open</option>"\
	"<option %s value=1>WPA</option>"\
	"<option %s value=2>WPA2</option>"\
	"</select>"\
	"<select name=\"staenc\">"\
	"<option %s value=0>NONE</option>"\
	"<option %s value=1>TKIP</option>"\
	"<option %s value=2>AES</option>"\
	"</select>"\
	"<TR><TD>Password<TD><input type=\"text\" name=\"stapass\" maxlength=\"64\" value=\"%s\">"\
	"<TR><TH colspan=\"3\">AP config"\
	"<TR><TD>SSID<TD><input type=\"text\" name=\"apssid\" maxlength=\"32\" value=\"%s\">"\
	"<TR><TD>Encryption<TD><select name=\"apauth\">"\
	"<option %s value=0>Open</option>"\
	"<option %s value=1>WPA</option>"\
	"<option %s value=2>WPA2</option>"\
	"</select>"\
	"<select name=\"apenc\">"\
	"<option %s value=0>NONE</option>"\
	"<option %s value=1>TKIP</option>"\
	"<option %s value=2>AES</option>"\
	"</select>"\
	"<TR><TD>Password<TD><input type=\"text\" name=\"appass\" maxlength=\"64\" value=\"%s\">"\
	"</table><input type=\"submit\" value=\"Apply\" name=\"apply\"></form>"\
	"</body></html>";
	
static void USER_FUNC httpd_page_config_wifi(char *url, char *rsp)
{
	char *tmp, *ans;
	char *words[5] = {NULL};
	int ret;
	int client_config_ok = 1;
	int wmode = 0, auth = 0, enc = 0, ap_auth = 0, ap_enc = 0;
	char *ssid, *pass, *ap_ssid, *ap_pass;
	char ap_mode[16] = "11BGN", ap_channel[8] = "AUTO";
	const char *status = "";
	int ap_params_ok = 0;
	
	tmp = hfeasy_malloc(HTTPD_URL_LEN + 350);
	if (tmp == NULL) {
		log_printf(LOG_ERROR, "network", "tmp@httpd_page_config_wifi malloc fail");
		return;
	}
	ans = tmp + HTTPD_URL_LEN;
	ssid = ans + 150;
	pass = ssid + 33;
	ap_ssid = pass + 65;
	ap_pass = ap_ssid + 33;

	strcpy(ssid, "");
	strcpy(pass, "");
	strcpy(ap_ssid, "");
	strcpy(ap_pass, "");
	
	ret = httpd_arg_find(url, "apply", tmp);
	if (ret > 0) {

		if (parse_wifi_option(url, "wmode", tmp, 2, &wmode) != 0 ||
			parse_wifi_option(url, "staauth", tmp, 2, &auth) != 0 ||
			parse_wifi_option(url, "staenc", tmp, 2, &enc) != 0 ||
			parse_wifi_option(url, "apauth", tmp, 2, &ap_auth) != 0 ||
			parse_wifi_option(url, "apenc", tmp, 2, &ap_enc) != 0) {
			status = "Invalid WiFi settings; no AT commands were sent.";
			goto render_page;
		}

		ret = httpd_arg_find(url, "stassid", tmp);
		if (ret != 1 || strlen(tmp) > 32 || !valid_wifi_at_value(tmp)) {
			status = "Client SSID must be at most 32 characters and contain no control characters or commas.";
			goto render_page;
		}
		strcpy(ssid, tmp);

		ret = httpd_arg_find(url, "stapass", tmp);
		if (ret != 1 || strlen(tmp) > 64 || !valid_wifi_at_value(tmp)) {
			status = "Client password must be at most 64 characters and contain no control characters or commas.";
			goto render_page;
		}
		strcpy(pass, tmp);

		ret = httpd_arg_find(url, "apssid", tmp);
		if (ret != 1 || strlen(tmp) == 0 || strlen(tmp) > 32 || !valid_wifi_at_value(tmp)) {
			status = "AP SSID must be 1-32 characters with no control characters or commas.";
			goto render_page;
		}
		strcpy(ap_ssid, tmp);

		ret = httpd_arg_find(url, "appass", tmp);
		if (ret != 1 || strlen(tmp) > 64 || !valid_wifi_at_value(tmp)) {
			status = "AP password must be at most 64 characters and contain no control characters or commas.";
			goto render_page;
		}
		strcpy(ap_pass, tmp);

		if (!valid_wifi_security(auth, enc, pass) ||
			!valid_wifi_security(ap_auth, ap_enc, ap_pass) ||
			(wmode != 0 && ssid[0] == '\0')) {
			status = "SSID, authentication, encryption, or password settings are invalid.";
			goto render_page;
		}

		sprintf(tmp, "AT+WSSSID=%s\r\n", ssid);
		if (send_wifi_at_command("AT+WSSSID", tmp, ans, 150) != 0) {
			client_config_ok = 0;
			status = "Client SSID was rejected; client mode was not changed.";
		} else {
			sprintf(tmp, "AT+WSKEY=%s,%s,%s\r\n",
					auth == 0 ? "OPEN" : (auth == 1 ? "WPAPSK" : "WPA2PSK"),
					enc == 0 ? "NONE" : (enc == 1 ? "TKIP" : "AES"), pass);
			if (send_wifi_at_command("AT+WSKEY", tmp, ans, 150) != 0) {
				client_config_ok = 0;
				status = "Client security settings were rejected; client mode was not changed.";
			}
		}

		if (read_wifi_at_command("AT+WAP", "AT+WAP\r\n", ans, 150, words, 5, 4) == 0 &&
			words[1] != NULL && words[3] != NULL &&
			strlen(words[1]) < sizeof(ap_mode) && strlen(words[3]) < sizeof(ap_channel)) {
			snprintf(ap_mode, sizeof(ap_mode), "%s", words[1]);
			snprintf(ap_channel, sizeof(ap_channel), "%s", words[3]);
			ap_params_ok = 1;
		} else {
			log_printf(LOG_ERROR, "network", "unable to read AP mode/channel; skipping AP SSID update");
		}
		if (ap_params_ok) {
			sprintf(tmp, "AT+WAP=%s,%s,%s\r\n", ap_mode, ap_ssid, ap_channel);
			if (send_wifi_at_command("AT+WAP", tmp, ans, 150) != 0 && status[0] == '\0')
				status = "AP settings were rejected.";
		} else if (status[0] == '\0') {
			status = "Could not read the AP mode/channel; AP SSID was not changed.";
		}

		if (ap_auth == 0)
			strcpy(tmp, "AT+WAKEY=OPEN,NONE\r\n");
		else
			sprintf(tmp, "AT+WAKEY=%s,%s,%s\r\n",
					ap_auth == 1 ? "WPAPSK" : "WPA2PSK",
					ap_enc == 1 ? "TKIP" : (ap_enc == 2 ? "AES" : "NONE"),
					ap_pass);
		if (send_wifi_at_command("AT+WAKEY", tmp, ans, 150) != 0 && status[0] == '\0')
			status = "AP security settings were rejected.";

		if (client_config_ok || wmode == 0) {
			sprintf(tmp, "AT+WMODE=%s\r\n",
					wmode == 0 ? "AP" : (wmode == 1 ? "STA" : "APSTA"));
			if (send_wifi_at_command("AT+WMODE", tmp, ans, 150) != 0)
				status = "Wi-Fi mode change was rejected.";
		} else {
			log_printf(LOG_ERROR, "network", "not changing Wi-Fi mode after client config failure");
		}
		
	} else {
		if (read_wifi_at_command("AT+WMODE", "AT+WMODE\r\n", ans, 150, words, 5, 2) == 0 &&
			words[1] != NULL) {
			if (strcmp(words[1], "AP") == 0)
				wmode = 0;
			else if (strcmp(words[1], "STA") == 0)
				wmode = 1;
			else if (strcmp(words[1], "APSTA") == 0)
				wmode = 2;
			else
				log_printf(LOG_ERROR, "network", "AT+WMODE returned an unknown mode");
		}

		if (read_wifi_at_command("AT+WSSSID", "AT+WSSSID\r\n", ans, 150, words, 5, 2) == 0 &&
			words[1] != NULL && strlen(words[1]) <= 32)
			strcpy(ssid, words[1]);
		else
			log_printf(LOG_WARN, "network", "unable to read a valid client SSID");

		if (read_wifi_at_command("AT+WSKEY", "AT+WSKEY\r\n", ans, 150, words, 5, 3) == 0 &&
			words[1] != NULL && words[2] != NULL) {
			if (strcmp(words[1], "OPEN") == 0)
				auth = 0;
			else if (strcmp(words[1], "WPAPSK") == 0)
				auth = 1;
			else if (strcmp(words[1], "WPA2PSK") == 0)
				auth = 2;
			else
				log_printf(LOG_ERROR, "network", "AT+WSKEY returned unknown authentication");

			if (strcmp(words[2], "NONE") == 0)
				enc = 0;
			else if (strcmp(words[2], "TKIP") == 0)
				enc = 1;
			else if (strcmp(words[2], "AES") == 0)
				enc = 2;
			else
				log_printf(LOG_ERROR, "network", "AT+WSKEY returned unknown encryption");

			if (words[3] != NULL && strlen(words[3]) <= 64)
				strcpy(pass, words[3]);
			else if (words[3] != NULL)
				log_printf(LOG_ERROR, "network", "AT+WSKEY returned an oversized password");
		}

		if (read_wifi_at_command("AT+WAP", "AT+WAP\r\n", ans, 150, words, 5, 4) == 0 &&
			words[2] != NULL && strlen(words[2]) <= 32)
			strcpy(ap_ssid, words[2]);
		else
			log_printf(LOG_WARN, "network", "unable to read a valid AP SSID");

		if (read_wifi_at_command("AT+WAKEY", "AT+WAKEY\r\n", ans, 150, words, 5, 3) == 0 &&
			words[1] != NULL && words[2] != NULL) {
			if (strcmp(words[1], "WPAPSK") == 0)
				ap_auth = 1;
			else if (strcmp(words[1], "WPA2PSK") == 0)
				ap_auth = 2;
			else if (strcmp(words[1], "OPEN") != 0)
				log_printf(LOG_ERROR, "network", "AT+WAKEY returned unknown authentication");

			if (strcmp(words[2], "TKIP") == 0)
				ap_enc = 1;
			else if (strcmp(words[2], "AES") == 0)
				ap_enc = 2;
			else if (strcmp(words[2], "NONE") != 0)
				log_printf(LOG_ERROR, "network", "AT+WAKEY returned unknown encryption");

			if (words[3] != NULL && strlen(words[3]) <= 64)
				strcpy(ap_pass, words[3]);
			else if (words[3] != NULL)
				log_printf(LOG_ERROR, "network", "AT+WAKEY returned an oversized password");
		}
	}
	
render_page:
	sprintf(rsp, config_page_wifi, HFEASY_VERSION_MAJOR, HFEASY_VERSION_MINOR,
					status,
					wmode == 0 ? "selected" : "",
					wmode == 1 ? "selected" : "",
					wmode == 2 ? "selected" : "",
					ssid,
					auth == 0 ? "selected" : "",
					auth == 1 ? "selected" : "",
					auth == 2 ? "selected" : "",
					enc == 0 ? "selected" : "",
					enc == 1 ? "selected" : "",
					enc == 2 ? "selected" : "",
					pass,
					ap_ssid,
					ap_auth == 0 ? "selected" : "",
					ap_auth == 1 ? "selected" : "",
					ap_auth == 2 ? "selected" : "",
					ap_enc == 0 ? "selected" : "",
					ap_enc == 1 ? "selected" : "",
					ap_enc == 2 ? "selected" : "",
					ap_pass);

	log_printf(LOG_DEBUG, "httpd", "page_size=%d", strlen(rsp));
	hfeasy_free(tmp);
}

static const char *config_page_network =
	"<!DOCTYPE html><html><head><title>HFeasy config v%d.%d</title><link rel=\"stylesheet\" href=\"styles.css\"></head><body onload=\"check()\">"\
	"<h1>WiFi</h1><hr>"\
	"<a href=\"/\">Go back</a>"\
	"<form action=\"config_network\" method=\"GET\"><table>"\
	"<TR><TH colspan=\"2\">Network settings"\
	"<TR><TD>DHCP (automatic IP)<TD><input id=\"idhcp\" %s type=\"checkbox\" name=\"dhcp\" value=\"1\" onclick=\"check()\">"\
	"<TR><TD>IP address<TD><input id=\"iip\" type=\"text\" name=\"ip\" value=\"%s\">"\
	"<TR><TD>Subnet mask<TD><input id=\"imask\" type=\"text\" name=\"mask\" value=\"%s\">"\
	"<TR><TD>Gateway<TD><input id=\"igw\" type=\"text\" name=\"gw\" value=\"%s\">"\
	"<TR><TD>DNS<TD><input id=\"idns\" type=\"text\" name=\"dns\" value=\"%s\">"\
	"</table><input type=\"submit\" value=\"Apply\" name=\"apply\"></form>"\
	"<script type=\"text/javascript\">"\
	"function check() {"\
  "if(document.getElementById(\"idhcp\").checked == true){"\
	"document.getElementById(\"iip\").disabled = true;"\
	"document.getElementById(\"imask\").disabled = true;"\
	"document.getElementById(\"igw\").disabled = true;"\
	"document.getElementById(\"idns\").disabled = true;"\
	"}else{"\
	"document.getElementById(\"iip\").disabled = false;"\
	"document.getElementById(\"imask\").disabled = false;"\
	"document.getElementById(\"igw\").disabled = false;"\
	"document.getElementById(\"idns\").disabled = false;"\
	"}}"\
	"</script>"\
	"</body></html>";

static void USER_FUNC httpd_page_config_network(char *url, char *rsp)
{
	char *tmp, *ans;
	char *words[6] = {NULL};
	char dhcp = 0, *ip, *mask, *gw, *dns;
	int ret;
	
	tmp = hfeasy_malloc(300 + 20 * 4);
	if (tmp == NULL) {
		log_printf(LOG_ERROR, "network", "tmp@httpd_page_config_network malloc fail");
		return;
	}
	ans = tmp + 150;
	ip = ans + 150;
	mask = ip + 20;
	gw = mask + 20;
	dns = gw + 20;

	strcpy(ip, "");
	strcpy(mask, "");
	strcpy(gw, "");
	strcpy(dns, "");

	ret = httpd_arg_find(url, "apply", tmp);
	if (ret > 0) {
		ret = httpd_arg_find(url, "dhcp", tmp);
		if (ret > 0) {
			dhcp = 1;
			hfat_send_cmd("AT+WANN=DHCP\r\n", sizeof("AT+WANN=DHCP\r\n"), ans, 64);
		} else {
			ret = httpd_arg_find(url, "ip", tmp);
			if (ret > 0)
				strcpy(ip, tmp);
			
			ret = httpd_arg_find(url, "mask", tmp);
			if (ret > 0)
				strcpy(mask, tmp);

			ret = httpd_arg_find(url, "gw", tmp);
			if (ret > 0)
				strcpy(gw, tmp);

			sprintf(tmp, "AT+WANN=static,%s,%s,%s\r\n", ip, mask, gw);
			hfat_send_cmd(tmp, sizeof(tmp), ans, 150);

			/* set dns */
			ret = httpd_arg_find(url, "dns", tmp);
			if (ret > 0)
				strcpy(dns, tmp);
			sprintf(tmp, "AT+WSDNS=%s\r\n", dns);
			hfat_send_cmd(tmp, sizeof(tmp), ans, 150);
		}
	} else {
		/* get params */
		hfat_send_cmd("AT+WANN\r\n", sizeof("AT+WANN\r\n"), ans, 150);
		if (hfat_get_words(ans, words, 5) > 0) {
			if ((ans[0]=='+') && (ans[1]=='o') && (ans[2]=='k')) {
				if (strcmp(words[1], "DHCP") == 0)
					dhcp = 1;
				
				strcpy(ip, words[2]);
				strcpy(mask, words[3]);
				strcpy(gw, words[4]);
			}
		}
		hfat_send_cmd("AT+WSDNS\r\n", sizeof("AT+WSDNS\r\n"), ans, 150);
		if (hfat_get_words(ans, words, 2) > 0) {
			if ((ans[0]=='+') && (ans[1]=='o') && (ans[2]=='k'))
				strcpy(dns, words[1]);
		}
	} 
	
	sprintf(rsp, config_page_network, HFEASY_VERSION_MAJOR, HFEASY_VERSION_MINOR,
					dhcp ? "checked": "", ip, mask, gw, dns);
	hfeasy_free(tmp);
}

//static void USER_FUNC wifi_monitor_thread(hftimer_handle_t timer)
static void USER_FUNC wifi_monitor_thread(void)
{
	char *ans = NULL;
	char *cmd;
	char *words[5] = {NULL};
	ip_addr_t station_ip;
	int mode;
	int station_connected = 0;
	int station_has_ip = 0;

	while (1) {
		STACK_MONITOR("wifimon", WIFIMON_STACK_SIZE);
		if (ans != NULL)
			hfeasy_free(ans);
		sleep(60);
		ans = hfeasy_malloc(150 + 32);
		cmd = ans + 150;
		if (read_wifi_at_command("AT+WMODE", "AT+WMODE\r\n", ans, 150,
				words, 5, 2) != 0 || words[1] == NULL) {
			log_printf(LOG_ERROR, "wifimon", "Wi-Fi monitor could not read mode");
			continue;
		}
		if (strcmp(words[1], "AP") == 0)
			mode = 0;
		else if (strcmp(words[1], "STA") == 0)
			mode = 1;
		else if (strcmp(words[1], "APSTA") == 0)
			mode = 2;
		else {
			log_printf(LOG_ERROR, "wifimon", "Wi-Fi monitor got unknown mode");
			continue;
		}
		if (mode != 0) {
			if (read_wifi_at_command("AT+WSLK", "AT+WSLK\r\n", ans, 150,
					words, 5, 2) != 0 || words[1] == NULL) {
				log_printf(LOG_ERROR, "wifimon", "Wi-Fi monitor could not read station link status");
				continue;
			}
			log_printf(LOG_DEBUG, "wifimon", "wslk=%s", words[1]);

			station_connected = strcmp(words[1], "Disconnected") != 0;
			if (station_connected) {
				if (read_wifi_at_command("AT+WANN", "AT+WANN\r\n", ans, 150,
						words, 5, 3) != 0 || words[2] == NULL) {
					log_printf(LOG_ERROR, "wifimon", "Wi-Fi monitor could not read station IP");
				continue;
				}
				station_has_ip = inet_aton(words[2], &station_ip) != 0 &&
					!ip_addr_isany(&station_ip);
			}
		}
		if (station_connected && station_has_ip)
			continue;
		if (mode == 2) {
			log_printf(LOG_WARN, "wifimon",
					"station is disconnected or has no IP; AP+STA is already enabled");
			continue;
		}
		log_printf(LOG_DEBUG, "wifimon", "failsafe: enabling APSTA mode");
		strcpy(cmd, "AT+WMODE=APSTA\r\n");
		if (send_wifi_at_command("AT+WMODE", cmd, ans, 150) != 0) {
			log_printf(LOG_ERROR, "wifimon", "Wi-Fi monitor failed to enable AP+STA mode");
			continue;
		}
		log_printf(LOG_WARN, "wifimon",
				"station is disconnected or has no IP; enabling AP+STA and restarting in 1 second");
		msleep(1000);
		hfsys_reset();
	}
}

void USER_FUNC network_init(void)
{
	/* wait for wifi driver init */
	while (!hfnet_wifi_is_active())
		msleep(100);

	/* wifi connection monitor (failsafe)
	   if device is in STA mode and can't connect to a network in 1 minute
	   APSTA mode is enabled */
	if(hfthread_create((PHFTHREAD_START_ROUTINE) wifi_monitor_thread,
		"wifimon", WIFIMON_STACK_SIZE / 4, NULL, HFTHREAD_PRIORITIES_LOW, NULL, NULL) != HF_SUCCESS)
		log_printf(LOG_ERROR, "wifimon", "error starting thread");

	httpd_add_page("/config_network", httpd_page_config_network, NULL);
	httpd_add_page("/config_wifi", httpd_page_config_wifi, NULL);
}
