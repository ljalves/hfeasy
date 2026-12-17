#ifndef _HTTPD_H_
#define _HTTPD_H_

#include <hsf.h>

#define HTTPD_BUFFER_LEN  (1024*4)
#define HTTPD_MAX_ARGS    32
#define HTTPD_FILE_CHUNK 1024
#define HTTPD_CACHE_STATIC_MAX_AGE 3600
#define HTTPD_CACHE_OFF 0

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

enum httpd_req_flags {
	HTTPD_REQ_XHR = 0x01,
	HTTPD_REQ_CORS = 0x02,
	HTTPD_REQ_AUTH = 0x04,
	HTTPD_REQ_XNOSNIFF = 0x08,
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
	HTTP_MIME_PNG,
	HTTP_MIME_JPG,
	HTTP_MIME_JPEG,
	HTTP_MIME_GIF,
	HTTP_MIME_SVG,
	HTTP_MIME_ICO,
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
	size_t buf_size;
	int truncated;

	uint8_t method;
	uint8_t flags;
	uint8_t reply_flags;
	int reply_code;
	int reply_mime_type;
	size_t content_len;
	uint32_t cache_max_age; /* 0 = cache off */

	char *args, *body;
	size_t body_len;
	int mime_type;

	httpd_arg_t arg_list[HTTPD_MAX_ARGS];
	int arg_count;
} httpd_request_t;

typedef void (*httpd_callback_t)(httpd_request_t *req);

typedef struct httpd_page {
	const char *url;
	uint8_t is_public;
	httpd_callback_t callback;
} httpd_page_t;


void USER_FUNC httpd_init(void);
int USER_FUNC httpd_add_page(const char *url, httpd_callback_t callback, int is_public);
char USER_FUNC *httpd_find_mime_type(int mime);
int httpd_set_header(httpd_request_t *req, int code, int mime, uint8_t flags, int content_len, int cache_max_age);
int USER_FUNC httpd_arg_find(httpd_request_t *req, char *arg, char **val);
void httpd_printf(httpd_request_t *req, const char *fmt, ...);


#endif
