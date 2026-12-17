#if defined(__GNUC__)
#include <unistd.h>
#endif
#include "hfeasy.h"

#define HTTPD_STACK_SIZE 		(1024*2)
#define HTTPD_SERVER_PORT		80
#define HTTPD_MAX_PAGES			32
#define HTTPD_RECV_TIMEOUT 		3000
#define HTTPD_CONNECT_TIMEOUT 	1000
#define HTTPD_SEND_TIMEOUT 		5000
#define HTTPD_FILE_CHUNK      	1024
#define HTTPD_STATIC_MAX_AGE  	3600

static struct httpd_page httpd_pages[HTTPD_MAX_PAGES] = {
	{ .url = NULL },
};

static const char *httpd_status_text(int code)
{
	switch (code) {
		case HTTP_HDR_OK: return "OK";
		case HTTP_HDR_SEE_OTHER: return "See Other";
		case HTTP_HDR_BAD_REQUEST: return "Bad Request";
		case HTTP_HDR_UNAUTHORIZED: return "Unauthorized";
		case HTTP_HDR_FORBIDDEN: return "Forbidden";
		case HTTP_HDR_NOT_FOUND: return "Not Found";
		case HTTP_HDR_METHOD_NOT_ALLOWED: return "Method Not Allowed";
		case HTTP_HDR_LENGTH_REQUIRED: return "Length Required";
		case HTTP_HDR_PAYLOAD_TOO_LARGE: return "Payload Too Large";
		case HTTP_HDR_URI_TOO_LONG: return "URI Too Long";
		case HTTP_HDR_INTERNAL_SERVER_ERROR: return "Internal Server Error";
		default: return "Unknown";
	}
}

const char *httpd_get_mime_type(int mime)
{
	switch (mime) {
		case HTTP_MIME_HTML: return "text/html";
		case HTTP_MIME_CSS: return "text/css";
		case HTTP_MIME_JS: return "text/javascript";
		case HTTP_MIME_JSON: return "application/json";
		case HTTP_MIME_OCTET_STREAM: return "application/octet-stream";
		case HTTP_MIME_TEXT: return "text/plain";
		case HTTP_MIME_FORM_URLENCODED: return "application/x-www-form-urlencoded";
		case HTTP_MIME_FORM_MULTIPART: return "multipart/form-data";
		case HTTP_MIME_PNG: return "image/png";
		case HTTP_MIME_JPG: return "image/jpeg";
		case HTTP_MIME_JPEG: return "image/jpeg";
		case HTTP_MIME_GIF: return "image/gif";
		case HTTP_MIME_SVG: return "image/svg+xml";
		case HTTP_MIME_ICO: return "image/x-icon";
		case HTTP_MIME_NONE: return "";
		default: return "application/octet-stream";
	}
}

static const struct { const char *ext; const int mime; } http_mime_tbl[] = {
	{ "html", HTTP_MIME_HTML },
	{ "htm",  HTTP_MIME_HTML },
	{ "css",  HTTP_MIME_CSS },
	{ "js",   HTTP_MIME_JS },
	{ "json", HTTP_MIME_JSON },
	{ "txt",  HTTP_MIME_TEXT },
	{ "png",  HTTP_MIME_PNG },
	{ "jpg",  HTTP_MIME_JPG },
	{ "jpeg", HTTP_MIME_JPEG },
	{ "gif",  HTTP_MIME_GIF },
	{ "svg",  HTTP_MIME_SVG },
	{ "ico",  HTTP_MIME_ICO },
};

static int hex_val(char c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

/* In-place decode; output is never longer than input. */
static void url_decode(char *s)
{
	char *w = s;

	while (*s) {
		if (*s == '+') {
			*w++ = ' ';
			s++;
		} else if (*s == '%' && hex_val(s[1]) >= 0 && hex_val(s[2]) >= 0) {
			*w++ = (char)((hex_val(s[1]) << 4) | hex_val(s[2]));
			s += 3;
		} else {
			*w++ = *s++;
		}
	}
	*w = '\0';
}

static char *httpd_line_end(char *p)
{
	for (;; p++) {
		if (p[1] == '\n' && (*p == '\r' || *p == '\0'))
			return p;
		if (*p == '\0')
			return NULL;
	}
}

char *httpd_header_get_field(char *header, const char *field)
{
	size_t name_len;
	char *line, *eol, *v;

	if (header == NULL || field == NULL)
		return NULL;
	name_len = strlen(field);
	if (name_len == 0)
		return NULL;

	eol = httpd_line_end(header);          /* skip the request line */
	if (eol == NULL)
		return NULL;
	line = eol + 2;

	for (;;) {
		eol = httpd_line_end(line);
		if (eol == NULL || eol == line)   /* end of data, or blank line */
			return NULL;

		if ((size_t)(eol - line) > name_len &&
		    line[name_len] == ':' &&
		    strncasecmp(line, field, name_len) == 0) {
			v = line + name_len + 1;
			while (v < eol && (*v == ' ' || *v == '\t'))
				v++;
			*eol = '\0';                  /* "\r\n" becomes "\0\n" */
			return v;
		}
		line = eol + 2;
	}
}

static void http_req_init(httpd_request_t *req, int fd, char *buffer, size_t len)
{
	struct hfeasy_state *s = config_get_state();
	memset(req, 0, sizeof(*req));
	req->socket_fd = fd;
	req->buffer    = buffer;
	req->wr_ptr    = buffer;
	req->buf_size  = len;
	req->reply_flags = s->cfg.httpd_settings & HTTPD_CORS ? HTTPD_REQ_CORS : 0;
}

/* Returns total request length (headers + body), or:
 *  -1 headers incomplete, -2 invalid, -3 POST without Content-Length.
 * *header_len is set whenever the header block is complete (return >= 0 or -3). */
static int httpd_get_req_length(char *data, int *header_len)
{
	char *end = strstr(data, "\r\n\r\n");
	char *v;
	int content_len = 0, n = 0;

	if (end == NULL)
		return -1;
	*header_len = (int)(end - data) + 4;      /* computed BEFORE any modification */

	v = httpd_header_get_field(data, "Content-Length");
	if (v == NULL)
		return memcmp(data, "POST ", 5) == 0 ? -3 : *header_len;

	if (*v < '0' || *v > '9')
		return -2;
	while (*v >= '0' && *v <= '9') {
		int d = *v++ - '0';
		if (n > (INT_MAX - d) / 10)
			return -2;
		n = n * 10 + d;
	}
	while (*v == ' ' || *v == '\t')
		v++;
	if (*v != '\0')
		return -2;
	content_len = n;

	if (content_len > INT_MAX - *header_len)
		return -2;
	return *header_len + content_len;
}

static int http_find_mime_type(char *data)
{
	char *v = httpd_header_get_field(data, "Content-Type");
	size_t vlen = 0;
	int i;

	if (v == NULL)
		return HTTP_MIME_NONE;
	while (v[vlen] != '\0' && v[vlen] != ';' && v[vlen] != ' ' && v[vlen] != '\t')
		vlen++;
	if (vlen == 0)
		return HTTP_MIME_OCTET_STREAM;

	for (i = 0; i < HTTP_MIME_END; i++) {
		const char *m = httpd_get_mime_type(i);
		if (m != NULL && strlen(m) == vlen && strncasecmp(v, m, vlen) == 0)
			return i;
	}
	return HTTP_MIME_OCTET_STREAM;
}

static int http_mime_from_name(const char *name)
{
	const char *dot = strrchr(name, '.');
	size_t i;

	if (dot != NULL)
		for (i = 0; i < sizeof(http_mime_tbl) / sizeof(http_mime_tbl[0]); i++)
			if (strcasecmp(dot + 1, http_mime_tbl[i].ext) == 0)
				return http_mime_tbl[i].mime;
	return HTTP_MIME_OCTET_STREAM;
}

void httpd_printf(httpd_request_t *req, const char *fmt, ...)
{
	va_list args;
	size_t buf_avail = req->buf_size - (req->wr_ptr - req->buffer);
	int r;

	if (buf_avail <= 1) {
		req->truncated = 1;
		return;
	}

	va_start(args, fmt);
	r = vsnprintf(req->wr_ptr, buf_avail, fmt, args);
	va_end(args);

	if (r < 0) {
		req->wr_ptr[0] = '\0';
		return;
	}
	if ((size_t)r >= buf_avail) {
		r = (int)(buf_avail - 1);
		req->truncated = 1;
	}
	req->wr_ptr += r;
	return;
}

static int httpd_write_all(httpd_request_t *req)
{
	size_t len = req->wr_ptr - req->buffer;
	char *buf = req->buffer;
	int fd = req->socket_fd;

	while (len > 0) {
		fd_set fdW;
		struct timeval tv;
		int n, ret;

		FD_ZERO(&fdW);
		FD_SET(fd, &fdW);
		tv.tv_sec  = HTTPD_SEND_TIMEOUT / 1000;
		tv.tv_usec = (HTTPD_SEND_TIMEOUT % 1000) * 1000;

		ret = select(fd + 1, NULL, &fdW, NULL, &tv);
		if (ret <= 0)
			return -1;              /* timeout or error */

		n = write(fd, buf, len);
		if (n < 0) {
			if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
				continue;
			return -1;
		}
		if (n == 0)
			return -1;

		buf += n;
		len -= (size_t)n;
	}
	req->wr_ptr = req->buffer;
	return 0;
}

static void httpd_write_header(httpd_request_t *req)
{
	struct hfeasy_state *state = config_get_state();

	httpd_printf(req, "HTTP/1.1 %d %s\r\n",
			req->reply_code, httpd_status_text(req->reply_code));

	if (req->reply_flags & HTTPD_REQ_AUTH)
		httpd_printf(req,
			"WWW-Authenticate: Basic realm=\"%s\"\r\n",
			state->cfg.friendly_name);

	httpd_printf(req,
			"Content-Type: %s\r\n",
			httpd_get_mime_type(req->reply_mime_type));

	if (req->content_len > 0) {
		httpd_printf(req,
			"Content-Length: %d\r\n", req->content_len);
	}

	if (req->reply_flags & HTTPD_REQ_CORS) {
		httpd_printf(req,
			"Access-Control-Allow-Origin: *\r\n");
	}

	if (req->cache_max_age > 0) {
		httpd_printf(req,
			"Cache-Control: max-age=%d\r\n", req->cache_max_age);
	} else {
		httpd_printf(req,
			"Cache-Control: no-store\r\n");
	}

	if (req->reply_flags & HTTPD_REQ_XNOSNIFF)
		httpd_printf(req,
			"X-Content-Type-Options: nosniff\r\n");

	httpd_printf(req,
		"Connection: close\r\n\r\n");

	return;
}

int httpd_set_header(httpd_request_t *req,
		int code, int mime, uint8_t flags, int content_len, int cache_max_age)
{
	req->wr_ptr = req->buffer;
	req->reply_code = code;
	req->reply_mime_type = mime;
	req->reply_flags |= flags;
	req->content_len = content_len;
	req->cache_max_age = cache_max_age;
	httpd_write_header(req);
	return req->truncated;
}

static void httpd_send_error(httpd_request_t *req, int code, const char *message)
{
	httpd_set_header(req,
		code,
		HTTP_MIME_TEXT,
		0,
		strlen(message),
		HTTPD_CACHE_OFF);

	httpd_printf(req, "%s", message);
	if (httpd_write_all(req) < 0)
		log_printf(LOG_ERROR, "httpd", "write failed");
}

static void httpd_send_unauthorized(httpd_request_t *req)
{
	const char body[] = "Unauthorized\n";

	httpd_set_header(req,
		HTTP_HDR_UNAUTHORIZED,
		HTTP_MIME_TEXT,
		HTTPD_REQ_AUTH,
		strlen(body),
		HTTPD_CACHE_OFF);

	httpd_printf(req, "%s", body);
	httpd_write_all(req);
}

static int httpd_send_file(httpd_request_t *req, char *url)
{
	webfs_file_t wf;
	char *name = url;
	uint32_t pos = 0;
	size_t chunk;
	int n;

	if (*name == '/')
		name++;
	if (*name == '\0')
		name = "index.html";

	if (webfs_open(name, &wf) != 0)
		return -1;

	httpd_set_header(req,
		HTTP_HDR_OK,
		http_mime_from_name(name),
		HTTPD_REQ_XNOSNIFF,
		(unsigned)wf.size,
		HTTPD_CACHE_STATIC_MAX_AGE);

	if (req->truncated || httpd_write_all(req) < 0)
		return -2;

	/* body */
	chunk = req->buf_size < HTTPD_FILE_CHUNK ? req->buf_size : HTTPD_FILE_CHUNK;
	while (pos < wf.size) {
		n = webfs_read(&wf, pos, req->wr_ptr, (uint32_t)chunk);
		if (n <= 0)
			return -3;
		req->wr_ptr += n;
		if (httpd_write_all(req) < 0)
			return -4;
		pos += (uint32_t)n;
	}
	return 0;
}

static int b64_val(int c)
{
	if (c >= 'A' && c <= 'Z') return c - 'A';
	if (c >= 'a' && c <= 'z') return c - 'a' + 26;
	if (c >= '0' && c <= '9') return c - '0' + 52;
	if (c == '+') return 62;
	if (c == '/') return 63;
	return -1;
}

static int base64_decode(const char *in, size_t n, char *out, size_t cap)
{
	uint32_t acc = 0;
	int bits = 0;
	size_t i, w = 0;

	while (n > 0 && in[n - 1] == '=')
		n--;
	for (i = 0; i < n; i++) {
		int v = b64_val((unsigned char)in[i]);
		if (v < 0)
			return -1;
		acc = (acc << 6) | (uint32_t)v;
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			if (w + 1 >= cap)
				return -1;                 /* keep room for NUL */
			out[w++] = (char)(acc >> bits);
			acc &= (1u << bits) - 1u;
		}
	}
	out[w] = '\0';
	return (int)w;
}

static int ct_equal(const char *a, const char *b)
{
	size_t la = strlen(a), lb = strlen(b), n = la > lb ? la : lb, i;
	unsigned d = (unsigned)(la ^ lb);

	for (i = 0; i < n; i++)
		d |= (unsigned char)(i < la ? a[i] : 0) ^
		     (unsigned char)(i < lb ? b[i] : 0);
	return d == 0;
}

static int httpd_check_auth(char *buffer)
{
	struct hfeasy_state *state = config_get_state();
	char cred[2 * HTTPD_AUTH_MAX + 2];
	char *h, *colon;
	int ok;

	if (!(state->cfg.httpd_settings & HTTPD_AUTH))
		return 1;

	h = httpd_header_get_field(buffer, "Authorization");
	if (h == NULL || strncasecmp(h, "Basic", 5) != 0 ||
	    (h[5] != ' ' && h[5] != '\t'))
		return 0;
	h += 5;
	while (*h == ' ' || *h == '\t')
		h++;

	if (base64_decode(h, strlen(h), cred, sizeof(cred)) < 0)
		return -1;
	colon = strchr(cred, ':');
	if (colon == NULL) {
		memset(cred, 0, sizeof(cred));
		return -1;
	}
	*colon++ = '\0';

	/* '&', not '&&': always run both compares */
	ok = ct_equal(cred, state->cfg.httpd_user) &
	     ct_equal(colon, state->cfg.httpd_pass);
	memset(cred, 0, sizeof(cred));
	return ok ? 1 : -1;
}

static int httpd_parse_args(httpd_request_t *req, char *query)
{
	while (query != NULL && *query != '\0') {
		char *next = strchr(query, '&');
		char *value;

		if (next != NULL)
			*next++ = '\0';

		if (*query != '\0') {
			value = strchr(query, '=');
			if (value != NULL)
				*value++ = '\0';

			url_decode(query);
			if (value != NULL)
				url_decode(value);

			if (req->arg_count >= HTTPD_MAX_ARGS) {
				log_printf(LOG_ERROR, "httpd", "too many arguments");
				return -1;
			}
			req->arg_list[req->arg_count].name = query;
			req->arg_list[req->arg_count].value = value;
			req->arg_count++;
		}
		query = next;
	}
	return 0;
}

	/**
	 * httpd_arg_find - Finds an argument in the HTTP request's query string or body.
	 * @req: The HTTP request structure.
	 * @arg: The name of the argument to find.
	 * @val: Pointer to store the value of the argument if found.
	 *
	 * Returns:
	 *   0 if not found
	 *   1 if argument exists but has no value
	 * 	 2 if argument exists and has a value
	 * 	-1 on error
	 */
int httpd_arg_find(httpd_request_t *req, char *arg, char **val)
{
	int i;

	if (req == NULL || arg == NULL)
		return 0;

	for (i = 0; i < req->arg_count; i++) {
		if (strcmp(req->arg_list[i].name, arg) == 0) {
			if (val != NULL)
				*val = req->arg_list[i].value;
			return req->arg_list[i].value ? 2 : 1;
		}
	}
	return 0;
}

int httpd_add_page(const char *url,
		httpd_callback_t callback, int is_public)
{
	int i;
	
	for (i = 0; i < HTTPD_MAX_PAGES; i++) {
		if (httpd_pages[i].url == NULL)
			break;
		if (strcmp(httpd_pages[i].url, url) == 0)
			break;
	}
	if (i == HTTPD_MAX_PAGES)
		return -1;
	
	httpd_pages[i].url = url;
	httpd_pages[i].callback = callback;
	httpd_pages[i].is_public = is_public;
	log_printf(LOG_DEBUG, "httpd", "(%d) %s", i, (char*)url);
	
	return 0;
}


static int http_recv_data(int fd, char *buffer, int len, struct sockaddr_in *s)
{
	fd_set fdR;
	struct timeval timeout;
	int ret, tmpLen, recvLen = 0;
	int request_len = -1;
	int header_len = 0;
	httpd_request_t req;

	if (fd < 0 || fd >= FD_SETSIZE) {
		log_printf(LOG_ERROR, "httpd", "invalid socket fd %d", fd);
		return -1;
	}

	http_req_init(&req, fd, buffer, (size_t)len);

	while (recvLen < len - 1) {
		if (recvLen <= 0) {
			timeout.tv_sec = HTTPD_CONNECT_TIMEOUT / 1000;
			timeout.tv_usec = (HTTPD_CONNECT_TIMEOUT % 1000) * 1000;
		} else {
			timeout.tv_sec = HTTPD_RECV_TIMEOUT / 1000;
			timeout.tv_usec = (HTTPD_RECV_TIMEOUT % 1000) * 1000;
		}
		FD_ZERO(&fdR);
		FD_SET(fd, &fdR);
		ret = select(fd + 1, &fdR, NULL, NULL, &timeout);
		if (ret <= 0) {
			if (recvLen > 0)
				log_printf(LOG_ERROR, "httpd",
						"request incomplete (received %d bytes, expected %d)",
						recvLen, request_len);
			log_printf(LOG_DEBUG, "httpd",
					"select ret=%d errno=%d recv=%d expected=%d",
					ret, errno, recvLen, request_len);
			return -1;
		}

		if (!FD_ISSET(fd, &fdR))
			continue;
		tmpLen = read(fd, buffer + recvLen, len - 1 - recvLen);
		if (tmpLen <= 0) {
			log_printf(LOG_ERROR, "httpd",
					"request incomplete (received %d bytes, expected %d)",
					recvLen, request_len);
			return -1;
		}

		recvLen += tmpLen;
		buffer[recvLen] = '\0';

		/* parse headers only until they are complete */
		if (request_len < 0) {
			request_len = httpd_get_req_length(buffer, &header_len);
			if (request_len == -1) {
				/* headers incomplete: reject embedded NULs, otherwise keep reading */
				if (memchr(buffer + recvLen - tmpLen, '\0', tmpLen) != NULL) {
					httpd_send_error(&req, HTTP_HDR_BAD_REQUEST,
								"Invalid request headers");
					log_printf(LOG_ERROR, "httpd", "embedded NUL in request headers");
					return -1;
				}
				continue;
			}
			if (request_len == -2) {
				httpd_send_error(&req, HTTP_HDR_BAD_REQUEST,
							"Invalid request headers");
				return -1;
			}
			if (request_len == -3) {
				httpd_send_error(&req, HTTP_HDR_LENGTH_REQUIRED,
							"POST requires Content-Length");
				return -1;
			}
			if (request_len >= len) {
				httpd_send_error(&req, HTTP_HDR_PAYLOAD_TOO_LARGE,
							"Request exceeds server buffer");
				return -1;
			}
		}
		if (recvLen >= request_len)
			break;
	}

	if (request_len < 0 || recvLen < request_len) {
		httpd_send_error(&req, HTTP_HDR_BAD_REQUEST, "Incomplete request");
		log_printf(LOG_ERROR, "httpd",
				"request incomplete (received %d bytes, expected %d)",
				recvLen, request_len);
		return -1;
	}

	if (recvLen > 5) {
		httpd_page_t *p;
		char *url, *args, *body = NULL;
		char *sp1, *sp2, *eol;
		size_t url_len, method_len, body_len = 0;

		if (header_len > request_len) {
			httpd_send_error(&req, HTTP_HDR_BAD_REQUEST, "Invalid request length");
			log_printf(LOG_ERROR, "httpd", "header_len %d > request_len %d",
					header_len, request_len);
			return -1;
		}

#if 0 // TODO
		/* basic auth */
		if (state->cfg.httpd_settings & HTTPD_AUTH) {
			if (! httpd_check_auth(buffer, s)) {
				write(fd, auth_page, strlen(auth_page));
				return 0;
			}
		}
#endif
		eol = strstr(buffer, "\r\n");
		if (eol == NULL) {                      /* should not happen, but be safe */
			httpd_send_error(&req, HTTP_HDR_BAD_REQUEST, "Invalid request line");
			log_printf(LOG_ERROR, "httpd", "invalid request line");
			return -1;
		}
		sp1 = memchr(buffer, ' ', (size_t)(eol - buffer));
		if (sp1 == NULL) {
			httpd_send_error(&req, HTTP_HDR_BAD_REQUEST, "Invalid request line");
			log_printf(LOG_ERROR, "httpd", "invalid request line");
			return -1;
		}
		method_len = (size_t)(sp1 - buffer);
		sp1++;                                  /* start of URL */
		sp2 = memchr(sp1, ' ', (size_t)(eol - sp1));
		if (sp2 == NULL || sp2 == sp1 || *sp1 != '/') {
			httpd_send_error(&req, HTTP_HDR_BAD_REQUEST, "Invalid request line");
			log_printf(LOG_ERROR, "httpd", "invalid request line");
			return -1;
		}
		url_len = (size_t)(sp2 - sp1);

		/* ---- method: only GET and POST reach a page callback ---- */
		if (method_len == 3 && memcmp(buffer, "GET", 3) == 0)
			req.method = HTTPD_METHOD_GET;
		else if (method_len == 4 && memcmp(buffer, "POST", 4) == 0)
			req.method = HTTPD_METHOD_POST;
		else {
			httpd_send_error(&req, HTTP_HDR_METHOD_NOT_ALLOWED, "Method not allowed");
			log_printf(LOG_ERROR, "httpd", "method not allowed");
			return -1;
		}

		/* ---- body copy (POST only) ---- */
		if (memcmp(buffer, "POST ", 5) == 0) {
			body_len = (size_t)(request_len - header_len);
			if (body_len > 0) {
				body = hfeasy_malloc(body_len + 1);
				if (body == NULL) {
					httpd_send_error(&req, HTTP_HDR_INTERNAL_SERVER_ERROR,
								"Memory allocation failed");
					log_printf(LOG_ERROR, "httpd",
								"memory allocation failed for request body");
					return -1;
				}
				memcpy(body, buffer + header_len, body_len);
				body[body_len] = '\0';
			}
		}

		/* ---- URL copy ---- */
		url = hfeasy_malloc(url_len + 1);
		if (url == NULL) {
			if (body != NULL)
				hfeasy_free(body);
			httpd_send_error(&req, HTTP_HDR_INTERNAL_SERVER_ERROR, "Memory allocation failed");
			log_printf(LOG_ERROR, "httpd", "memory allocation failed for URL");
			return -1;
		}
		memcpy(url, sp1, url_len);
		url[url_len] = '\0';

		args = memchr(url, '?', url_len);
		if (args != NULL)
			*(args++) = '\0';

		/* ---- capture everything needed from the headers BEFORE the callback ---- */
		req.mime_type = http_find_mime_type(buffer);
		if (httpd_header_get_field(buffer, "X-Requested-With") != NULL)
			req.flags |= HTTPD_REQ_XHR;

		req.args = args;
		req.body = body;
		req.body_len = body_len;

		if (httpd_parse_args(&req, args) < 0 ||
				(req.mime_type == HTTP_MIME_FORM_URLENCODED &&
				httpd_parse_args(&req, body) < 0)) {
			httpd_send_error(&req, HTTP_HDR_BAD_REQUEST, "Too many arguments");
			hfeasy_free(url);
			if (body != NULL)
				hfeasy_free(body);
			log_printf(LOG_ERROR, "httpd", "too many arguments");
			return -1;
		}

		/* check for internal (in code) pages */
		for (p = httpd_pages; p->url != NULL; p++)
			if (strcmp(p->url, url) == 0)
				break;

		if (p->url != NULL) {
			int ar = p->is_public ? 1 : httpd_check_auth(buffer);
			if (ar <= 0) {
				httpd_send_unauthorized(&req);
				if (ar < 0)
					sleep(1);
			} else {
				req.url = p->url;
				p->callback(&req);
				if (httpd_write_all(&req) < 0)
					log_printf(LOG_ERROR, "httpd", "write failed");
			}
		} else {
			int ar = httpd_check_auth(buffer);
			if (ar <= 0) {
				httpd_send_unauthorized(&req);
				if (ar < 0)
					msleep(1000);
			} else {
				int ret = httpd_send_file(&req, url);
				switch (ret) {
					case -1:
						log_printf(LOG_ERROR, "httpd", "file not found: %s", url);
						httpd_send_error(&req, HTTP_HDR_NOT_FOUND, "Not found");
						break;
					case -2:
						log_printf(LOG_ERROR, "httpd", "header truncated: %s", url);
						break;
					case -3:
						log_printf(LOG_ERROR, "httpd", "webfs_read failed: %s", url);
						break;
					case -4:
						log_printf(LOG_ERROR, "httpd", "send error: %s", url);
						break;
					default:
						log_printf(LOG_DEBUG, "httpd", "file served successfully: %s", url);
						break;
				}
			}
		}
		hfeasy_free(url);
		if (body != NULL)
			hfeasy_free(body);
		return 0;
	}
	return -1;
}

static void hfeasy_httpd(void)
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
	local_addr.sin_port = htons(HTTPD_SERVER_PORT);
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

	log_printf(LOG_INFO, "httpd", "https_server start, port=%d", HTTPD_SERVER_PORT);
	
	int len = sizeof(remote_addr);
	while(1) {
		STACK_MONITOR("httpd", HTTPD_STACK_SIZE);
		remotefd = accept(listenfd, (struct sockaddr *)&remote_addr, (socklen_t *)(&len));
		if(remotefd >= 0) {
			https_recv_buf = hfeasy_malloc(HTTPD_BUFFER_LEN);
			if (https_recv_buf) {
				memset(https_recv_buf, 0, HTTPD_BUFFER_LEN);
				if (http_recv_data(remotefd, https_recv_buf, HTTPD_BUFFER_LEN, &remote_addr) < 0)
					log_printf(LOG_ERROR, "httpd", "http_recv_data failed");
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

void USER_FUNC styles_cbk(httpd_request_t *req)
{
	if (httpd_set_header(req, HTTP_HDR_OK, HTTP_MIME_CSS, 0, 0, HTTPD_CACHE_OFF))
		return;
	httpd_printf(req, "%s", css_page);
}

void USER_FUNC httpd_init(void)
{
	if(hfthread_create((PHFTHREAD_START_ROUTINE) hfeasy_httpd,
		"hfhttp_server", HTTPD_STACK_SIZE / 4, NULL, HFTHREAD_PRIORITIES_MID, NULL, NULL) != HF_SUCCESS)
		log_printf(LOG_ERROR, "httpd", "error starting http server thread");

	httpd_add_page("/styles.css", styles_cbk, 1);
}
