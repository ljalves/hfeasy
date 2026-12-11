#if defined(__GNUC__)
#include <unistd.h>
#endif
#include "hfeasy.h"

#define HTTP_SERVER_PORT	80
#define HTTPD_MAX_PAGES		32

#define HTTPD_RECV_TIMEOUT 3000

#define HTTPD_CORS_HEADER "Access-Control-Allow-Origin: *\r\n"



extern int HSF_API hfhttpd_url_callback_register(hfhttpd_url_callback_t callback, int flag);

static const char *http_header = "HTTP/1.1 200 OK\r\n"\
"Content-type: text/%s\r\n%s"\
"Server: HFEASY\r\n"
"Connection: close\r\n\r\n";

static const char *redirect_page	=
	"<!DOCTYPE html><html><head>"\
	"<script language=\"JavaScript\">"\
	"document.write('<meta http-equiv=\"refresh\" content=\"0;url=' + window.location.protocol + '//' + window.location.hostname + ':8080/\"/>');"\
	"</script>"\
	"</head><body>"\
	"</body></html>";

static const char *hf_redirect_page	=
	"<!DOCTYPE html><html><head>"\
	"<script language=\"JavaScript\">"\
	"document.write('<meta http-equiv=\"refresh\" content=\"0;url=' + window.location.protocol + '//' + window.location.hostname + '/%s\"/>');"\
	"</script>"\
	"</head><body>"\
	"</body></html>";


static const char *auth_page =
	"HTTP/1.0 401 Unauthorized\r\n"\
	"Server: HTTPD\r\n"\
	"Date: Thu, 01 Jan 1970 00:20:05 GMT\r\n"\
	"WWW-Authenticate: Basic realm=\"USER LOGIN\"\r\n"\
	"Pragma: no-cache\r\n"\
	"Cache-Control: no-cache\r\n"\
	"Content-Type: text/html\r\n"\
	"Connection: close\r\n\r\n"\
	"<HTML><HEAD><TITLE>401 Unauthorized</TITLE></HEAD>"\
	"<BODY><H4>401 Unauthorized</H4>"\
	"Authorization required."\
	"</BODY></HTML>";


struct httpd_page {
	const char *url;
	void (*callback) (char *url, char *rsp);
	const char *type;
} httpd_pages[HTTPD_MAX_PAGES] = {
	{ .url = NULL },
};

static void b64dec(char *src, char *dst)
{
  int i = 0;
  char tmp[4];
	char *p = src;

	i = 0;
	while ((*p != '\0') || (i != 0)) {
		
		if ((*p == '\0') || (*p == '='))
			tmp[i] = 0;
		else if (*p >= 'a')
			tmp[i] = *p - 'a' + 26;
		else if (*p >= 'A')
			tmp[i] = *p - 'A';
		else
			tmp[i] = *p - '0' + 52;

		if (i == 3) {
			*dst++ = (tmp[0] << 2) | ((tmp[1] & 0x30) >> 4);
      *dst++ = ((tmp[1] & 0xf) << 4) | ((tmp[2] & 0x3c) >> 2);
      *dst++ = ((tmp[2] & 0x3) << 6) | tmp[3];
			i = 0;
		} else {
			i++;
		}
		
		if (*p != '\0')
			p++;
	}
	*dst = '\0';
}

static int httpd_check_auth(char *buf, struct sockaddr_in *client)
{
	struct hfeasy_state* state = config_get_state();

	char *ans;
	char *words[5] = {NULL};

	//static u32_t c;
	char *p, *e;
	char tmp[40];
	int ret = 0;
	
	ans = hfeasy_malloc(100);
	if (ans == NULL) {
		log_printf(LOG_ERROR, "httpd", "ans@httpd_check_auth malloc failed");
		return ret;
	}

	p = strstr(buf, "Authorization: Basic");
	if (p == NULL)
		return ret;

/*
	if (c == client->sin_addr.s_addr) {
		state->is_http_auth = 1;
		return;
	}
*/
	p += 21;
	e = strchr(p, '\r');
	if (e != NULL)
		*e = '\0';
	e = strchr(p, '\n');
	if (e != NULL)
		*e = '\0';

	b64dec(p, tmp);
	
	e = strchr(tmp, ':');
	if (e == NULL)
		return ret;
	*e++ = '\0';
	
	strcpy(ans, "AT+WEBU");
	if (at_cmd(ans, words, 3, 100)) {
		if ((strcmp(tmp, words[1]) == 0) && (strcmp(e, words[2]) == 0)) {
			//c = client->sin_addr.s_addr;
			ret = 1;
		}
	}
	hfeasy_free(ans);
	return ret;
}

static void USER_FUNC convert_ascii(char *str)
{
	char *in, *out, c, s[3] = {0, 0, 0};
	
	in = str;
	out = str;
	
	while (*in != '\0') {
		if (*in == '+') {
			*(out++) = ' ';
			in++;
		} else if (*in == '%') {
			memcpy(s, in + 1, 2);
			c = strtol(s, NULL, 16);
			if (c > 127)
				c = '?';
			*(out++) = c;
			in += 3;
		} else {
			*(out++) = *(in++);
		}
	}
	*out = '\0';
}

int USER_FUNC httpd_arg_find(char *url, char *arg, char *val)
{
	char *a, *s, *buf;
	int ret = 0;
	
	a = strchr(url, '?');
	if (a == NULL)
		return 0;

	buf = hfeasy_malloc(strlen(a) + 1);
	if (buf == NULL)
		return 0;
	strcpy(buf, a + 1);
	convert_ascii(buf);
	a = strtok(buf, "&");
	while (a != NULL) {
		s = strchr(a, '=');
		if (s != NULL)
			*s = '\0';
		if (strcmp(arg, a) == 0) {
			if (s == NULL || val == NULL) {
				ret = 2;
			} else {
				strcpy(val, s + 1);
				ret = 1;
			}
			break;
		}
		a = strtok(NULL, "&");
	}
	hfeasy_free(buf);
	return ret;
}


int USER_FUNC httpd_add_page(const char *url, void (*callback)(char *url, char *rsp), char *type)
{
	int i;
	
	for (i = 0; i < HTTPD_MAX_PAGES; i++) {
		if (strcmp(httpd_pages[i].url, url) == 0)
			break;
		if (httpd_pages[i].url == NULL)
			break;
	}
	if (i == HTTPD_MAX_PAGES)
		return -1;
	
	httpd_pages[i].url = url;
	httpd_pages[i].callback = callback;
	httpd_pages[i].type = type;
	log_printf(LOG_DEBUG, "httpd", "(%d) %s", i, (char*)url);
	
	return 0;
}

static int http_get_alldata_len(char *data)
{
	char *header_end;
	char *line_end;
	char *line;
	char *colon;
	char *value;
	int header_len;
	int content_len = 0;
	int have_content_len = 0;
	int parsed_len;
	int i;

	header_end = strstr(data, "\r\n\r\n");
	if (header_end == NULL)
		return -1;

	header_len = (int)(header_end - data) + 4;
	line_end = strstr(data, "\r\n");
	if (line_end == NULL || line_end > header_end)
		return -2;

	line = line_end + 2;
	while (line < header_end) {
		line_end = strstr(line, "\r\n");
		if (line_end == NULL || line_end > header_end)
			return -2;

		colon = memchr(line, ':', (size_t)(line_end - line));
		if (colon != NULL && colon - line == (int)strlen("Content-Length")) {
			static const char content_length_name[] = "content-length";
			for (i = 0; i < (int)sizeof(content_length_name) - 1; i++) {
				char ch = line[i];
				if (ch >= 'A' && ch <= 'Z')
					ch = (char)(ch - 'A' + 'a');
				if (ch != content_length_name[i])
					break;
			}
			if (i == (int)sizeof(content_length_name) - 1) {
				value = colon + 1;
				while (value < line_end && (*value == ' ' || *value == '\t'))
					value++;
				if (value == line_end || *value < '0' || *value > '9')
					return -2;

				parsed_len = 0;
				while (value < line_end && *value >= '0' && *value <= '9') {
					if (parsed_len > (INT_MAX - (*value - '0')) / 10)
						return -2;
					parsed_len = parsed_len * 10 + (*value++ - '0');
				}
				while (value < line_end && (*value == ' ' || *value == '\t'))
					value++;
				if (value != line_end ||
						(have_content_len && parsed_len != content_len))
					return -2;
				content_len = parsed_len;
				have_content_len = 1;
			}
		}
		line = line_end + 2;
	}

	if (!have_content_len) {
		if (memcmp(data, "POST ", 5) == 0)
			return -3;
		return header_len;
	}
	if (content_len > INT_MAX - header_len)
		return -2;
	return header_len + content_len;
}

static void http_send_error(int fd, const char *status, const char *message)
{
	char response[192];
	int len;

	len = snprintf(response, sizeof(response),
			"HTTP/1.1 %s\r\nContent-Type: text/plain\r\n"
			"Connection: close\r\nContent-Length: %u\r\n\r\n%s",
			status, (unsigned)strlen(message), message);
	if (len > 0 && len < (int)sizeof(response))
		write(fd, response, len);
}

static int https_recv_data(int fd, char *buffer, int len, int timeout_ms, struct sockaddr_in *s)
{
	struct hfeasy_state* state = config_get_state();
	fd_set fdR;
	struct timeval timeout;
	int ret, tmpLen, recvLen = 0;
	int request_len = -1;
	int header_len;
	int body_len;
	int is_post;

	while (recvLen < len) {
		if (recvLen <= 0) {
			timeout.tv_sec = timeout_ms / 1000;
			timeout.tv_usec = timeout_ms % 1000 * 1000;
		} else {
			timeout.tv_sec = HTTPD_RECV_TIMEOUT / 1000;
			timeout.tv_usec = (HTTPD_RECV_TIMEOUT % 1000) * 1000;
		}
		FD_ZERO(&fdR);
		FD_SET(fd, &fdR);
		ret = select(fd + 1, &fdR, NULL, NULL, &timeout);
		if (ret <= 0) {
			if (recvLen > 0)
				log_printf(LOG_WARN, "httpd", "request incomplete (received %d bytes, expected %d)",
						recvLen, request_len);
			return -1;
		}

		if (!FD_ISSET(fd, &fdR))
			continue;
		tmpLen = read(fd, buffer + recvLen, len - recvLen);
		if (tmpLen <= 0)
			return -1;

		recvLen += tmpLen;
		buffer[recvLen] = '\0';
		request_len = http_get_alldata_len(buffer);
		if (request_len == -1)
			continue;
		if (request_len == -2) {
			http_send_error(fd, "400 Bad Request", "Invalid request headers");
			return -1;
		}
		if (request_len == -3) {
			http_send_error(fd, "411 Length Required", "POST requires Content-Length");
			return -1;
		}
		if (request_len > len) {
			http_send_error(fd, "413 Payload Too Large", "Request exceeds server buffer");
			return -1;
		}
		if (recvLen >= request_len)
			break;
	}

	if (request_len < 0 || recvLen < request_len)
		return -1;

	if (recvLen > 5) {
		struct httpd_page *p = httpd_pages;
		char *buf, *a;
		char *r = buffer;
		char *url;
		char *sp1, *sp2, *body;
		size_t target_len, url_len, route_len;
		const char *separator;

		/* basic auth */
		if (state->cfg.httpd_settings & HTTPD_AUTH) {
			if (! httpd_check_auth(buffer, s)) {
				write(fd, auth_page, strlen(auth_page));
				return 0;
			}
		}

		sp1 = strchr(buffer, ' ');
		if (sp1 == NULL) {
			return -1;
		}
		sp2 = strchr(sp1+1, ' ');
		if (sp2 == NULL) {
			return -1;
		}
		is_post = memcmp(buffer, "POST ", 5) == 0;
		target_len = (size_t)(sp2 - (sp1 + 1));
		header_len = request_len;
		if (is_post) {
			char *header_end = strstr(buffer, "\r\n\r\n");
			if (header_end == NULL)
				return -1;
			header_len = (int)(header_end - buffer) + 4;
		}
		*sp2 = '\0';
		body_len = is_post ? request_len - header_len : 0;
		body = buffer + header_len;

		url_len = target_len;
		if (body_len > 0)
			url_len += 1 + (size_t)body_len;
		if (url_len >= HTTPD_URL_LEN) {
			http_send_error(fd, "414 URI Too Long", "Request target exceeds URL limit");
			return -1;
		}

		url = hfeasy_malloc(HTTPD_URL_LEN);
		if (url == NULL) {
			log_printf(LOG_ERROR, "httpd", "url@https_recv_data malloc failed");
			return -1;
		}
		memcpy(url, sp1 + 1, target_len);
		url_len = target_len;
		url[url_len] = '\0';
		if (body_len > 0) {
			separator = memchr(url, '?', url_len) == NULL ? "?" : "&";
			url[url_len++] = separator[0];
			if (memchr(body, '\0', (size_t)body_len) != NULL) {
				http_send_error(fd, "400 Bad Request", "Invalid form body");
				hfeasy_free(url);
				return -1;
			}
			memcpy(url + url_len, body, (size_t)body_len);
			url_len += (size_t)body_len;
		}
		url[url_len] = '\0';
		
		buf = hfeasy_malloc(201);
		if (buf == NULL) {
			log_printf(LOG_ERROR, "httpd", "buf@https_recv_data malloc failed");
			hfeasy_free(url);
			return -1;
		}
		
		a = strchr(url, '?');
		route_len = a == NULL ? strlen(url) : (size_t)(a - url);
		if (route_len >= 201) {
			hfeasy_free(buf);
			hfeasy_free(url);
			http_send_error(fd, "414 URI Too Long", "Request path exceeds routing limit");
			return -1;
		}
		memcpy(buf, url, route_len);
		buf[route_len] = '\0';

		while (p->url != NULL) {
			int s;
			struct hfeasy_state* state = config_get_state();
			if (strcmp(p->url, buf) == 0) {
				if (p->type != NULL)
					s = sprintf(r, http_header, p->type, state->cfg.httpd_settings & HTTPD_CORS ? HTTPD_CORS_HEADER : "");
				else
					s = sprintf(r, http_header, "html", state->cfg.httpd_settings & HTTPD_CORS ? HTTPD_CORS_HEADER : "");
				r += s;
				p->callback(url, r);
				write(fd, buffer, strlen(buffer));
				hfeasy_free(buf);
				hfeasy_free(url);
				return 0;
			}
			p++;
		}
		hfeasy_free(buf);
		hfeasy_free(url);
	}
	return -1;
}

#define HTTPD_STACK_SIZE (1024*2)



static void hfeasy_http_server(void)
{
	char *https_recv_buf;
	struct sockaddr_in local_addr, remote_addr;
	int listenfd, remotefd;
	
	if((listenfd = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
		log_printf(LOG_ERROR, "httpd", "socket create failed!");
		hfthread_destroy(NULL);
		return;
	}
	local_addr.sin_family = AF_INET;
	local_addr.sin_port = htons(HTTP_SERVER_PORT);
	local_addr.sin_len = sizeof(local_addr);
	local_addr.sin_addr.s_addr = INADDR_ANY;

	if(bind(listenfd, (struct sockaddr *)&local_addr, sizeof(local_addr)) < 0) {
		log_printf(LOG_ERROR, "httpd", "socket bind failed!");
		hfthread_destroy(NULL);
		return ;
	}
	
	if(listen(listenfd, 10) == -1) {
		log_printf(LOG_ERROR, "httpd", "socket listen failed!");
		hfthread_destroy(NULL);
		return;
	}

	log_printf(LOG_INFO, "httpd", "https_server start, port=%d", HTTP_SERVER_PORT);
	
	int len = sizeof(remote_addr);
	while(1) {
		STACK_MONITOR("httpd", HTTPD_STACK_SIZE);
		remotefd = accept(listenfd, (struct sockaddr *)&remote_addr, (socklen_t *)(&len));
		if(remotefd >= 0) {
			https_recv_buf = hfeasy_malloc(HTTPD_RECV_BUF_LEN);
			if (https_recv_buf) {
				memset(https_recv_buf, 0, HTTPD_RECV_BUF_LEN);
				https_recv_data(remotefd, https_recv_buf, HTTPD_RECV_BUF_LEN-1, HTTPD_RECV_TIMEOUT, &remote_addr);
				hfeasy_free(https_recv_buf);
			} else {
				log_printf(LOG_ERROR, "httpd", "https_recv_buf@https_recv_data malloc fail");
			}
		}

		close(remotefd);
	}
}



static const char *css_page =
  "* {box-sizing:border-box;font-family:Arial,Helvetica,sans-serif;}\r\n"\
  "body {max-width:1080px;margin:0 auto;padding:24px;background:#10171d;color:#d9e2e8;font-size:14px;line-height:1.5;}\r\n"\
  "h1 {margin:8px 0 16px;padding-bottom:12px;border-bottom:1px solid #2c3941;color:#f0f5f7;font-size:23px;font-weight:600;letter-spacing:.02em;}\r\n"\
  "h6 {color:#91a1ab;font-size:11px;text-align:center;}\r\n"\
  "small {color:#91a1ab;}\r\n"\
  "hr {height:0;margin:18px 0;border:0;border-top:1px solid #2c3941;}\r\n"\
  "a {color:#54c7b1;text-decoration:none;}\r\n"\
  "a:hover {color:#8ae5d2;text-decoration:underline;}\r\n"\
  "form {margin:14px 0 22px;}\r\n"\
  "table {width:100%;margin:14px 0 20px;border:1px solid #2b3942;border-collapse:collapse;background:#172128;color:#d9e2e8;}\r\n"\
  "th {padding:11px 14px;background:#202e36;color:#71d5c1;font-size:12px;font-weight:600;letter-spacing:.06em;text-align:left;text-transform:uppercase;}\r\n"\
  "td {padding:9px 14px;border-bottom:1px solid #28363e;vertical-align:middle;}\r\n"\
  "tr:last-child td {border-bottom:0;}\r\n"\
  "input,select,textarea {max-width:100%;padding:8px 10px;border:1px solid #394a54;border-radius:4px;background:#111a20;color:#e3ebef;font-size:14px;}\r\n"\
  "input[type=text],input[type=password],select {width:100%;max-width:340px;}\r\n"\
  "input[type=checkbox],input[type=radio] {width:auto;accent-color:#54c7b1;vertical-align:middle;}\r\n"\
  "input[type=file] {max-width:100%;}\r\n"\
  "input[type=submit],button,.button-link {display:inline-block;padding:9px 16px;border:1px solid #54c7b1;border-radius:4px;background:#287f72;color:#f3fffc;font-size:14px;font-weight:600;text-decoration:none;cursor:pointer;}\r\n"\
  "input[type=submit]:hover,button:hover,.button-link:hover {background:#349687;color:#fff;text-decoration:none;}\r\n"\
  "button:disabled {opacity:.55;cursor:default;}\r\n"\
  ".button-menu {display:inline-block;margin:5px;padding:9px 14px;border:1px solid #34454e;border-radius:4px;background:#1a272e;color:#dce7eb;text-decoration:none;}\r\n"\
  ".button-menu:hover {border-color:#54c7b1;background:#22343a;text-decoration:none;}\r\n"\
  "#btn_on {background:#287f72;}\r\n"\
  "#btn_off {border-color:#a75b5b;background:#733e43;}\r\n"\
  "textarea,pre {max-width:100%;border:1px solid #2b3942;border-radius:4px;background:#111a20;color:#d9e2e8;}\r\n"\
  "textarea {padding:10px;}\r\n"\
  "pre {padding:12px;overflow:auto;}\r\n"\
  "code {color:#8cddcb;}\r\n"\
  "@media (max-width:640px) {body {padding:14px;} td {padding:8px;} input[type=text],input[type=password],select {max-width:100%;}}\r\n";

void styles_cbk(char *url, char *rsp)
{
	strcpy(rsp, css_page);
}

void iweb_redirect_cbk(char *url, char *rsp)
{
	sprintf(rsp, hf_redirect_page, "iweb.html");
}

void hf_redirect_cbk(char *url, char *rsp)
{
	sprintf(rsp, hf_redirect_page, "hf");
}

void USER_FUNC httpd_init(void)
{
	struct hfeasy_state* state = config_get_state();

	if(hfthread_create((PHFTHREAD_START_ROUTINE) hfeasy_http_server,
		"hfhttp_server", HTTPD_STACK_SIZE / 4, NULL, HFTHREAD_PRIORITIES_MID, NULL, NULL) != HF_SUCCESS)
		log_printf(LOG_ERROR, "httpd", "error starting http server thread");

	httpd_add_page("/styles.css", styles_cbk, "css");
	httpd_add_page("/iweb.html", iweb_redirect_cbk, "html");
	httpd_add_page("/hf", hf_redirect_cbk, "html");
}
