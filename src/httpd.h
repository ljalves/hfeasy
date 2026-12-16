#ifndef _HTTPD_H_
#define _HTTPD_H_

#include <hsf.h>

#define HTTPD_BUFFER_LEN  (1024*4)
#define HTTPD_MAX_ARGS    32
#define HTTPD_REQ_XHR     0x01   /* request carried an X-Requested-With header */


enum httpd_hdr {
	HTTP_HDR_OK = 200,
	HTTP_HDR_SEE_OTHER = 303,
	HTTP_HDR_BAD_REQUEST = 400,
	HTTP_HDR_UNAUTHORIZED = 401,
	HTTP_HDR_FORBIDDEN = 403,
	HTTP_HDR_NOT_FOUND = 404,
	HTTP_HDR_METHOD_NOT_ALLOWED = 405,
	HTTP_HDR_LENGTH_REQUIRED = 411,
	HTTP_HDR_PAYLOAD_TOO_LARGE = 413,
	HTTP_HDR_URI_TOO_LONG = 414,
	HTTP_HDR_INTERNAL_SERVER_ERROR = 500
};

enum httpd_mime {
	HTTP_MIME_HTML = 0,
	HTTP_MIME_CSS,
	HTTP_MIME_JS,
	HTTP_MIME_JSON,
	HTTP_MIME_OCTET_STREAM,
	HTTP_MIME_TEXT,
	HTTP_MIME_FORM_URLENCODED,
	HTTP_MIME_FORM_MULTIPART,
	HTTP_MIME_NONE,
	HTTP_MIME_END
};

enum httpd_method {
	HTTPD_METHOD_UNKNOWN = 0,
	HTTPD_METHOD_GET,
	HTTPD_METHOD_POST,
};

typedef struct httpd_arg {
	char *name;
	char *value;
} httpd_arg_t;

typedef struct httpd_request {
	const char *url;
	int socket_fd;

	char *buffer;
	char *wr_ptr;
	size_t buf_len;
	int truncated;

	uint8_t method;
	uint8_t flags;

	char *args, *body;
	size_t body_len;
	int mime_type;

	httpd_arg_t arg_list[HTTPD_MAX_ARGS];
	int arg_count;
} httpd_request_t;

typedef void (*httpd_callback_t)(httpd_request_t *req);

typedef struct httpd_page {
	const char *url;
	httpd_callback_t callback;
} httpd_page_t;


void USER_FUNC httpd_init(void);
int USER_FUNC httpd_add_page(const char *url, httpd_callback_t callback);
char USER_FUNC *httpd_find_mime_type(int mime);
size_t httpd_send_header(httpd_request_t *req, int code, int mime, int content_len, int cache_off);
int USER_FUNC httpd_arg_find(httpd_request_t *req, char *arg, char **val);
int httpd_snprintf(httpd_request_t *req, size_t max_len,const char *fmt, ...);


#endif
