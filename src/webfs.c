/* HFeasy

Copyright (c) 2026 Luis Alves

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

#if defined(__LPXX00__)
#define WEBFS_START_ADDR    0x180000 /* 512kb */
#define WEBFS_END_ADDR      0x200000
#else
#define WEBFS_START_ADDR  0x1809F000 /* 380Kb */
#define WEBFS_END_ADDR    0x180FE000
#endif

#define WEBFS_SECTOR_SIZE   0x1000
#define WEBFS_SECTOR_COUNT  ((WEBFS_END_ADDR - WEBFS_START_ADDR) / WEBFS_SECTOR_SIZE - 1)
#define WEBFS_UPLOAD_CHUNK_SIZE 2048u
#define WEBFS_UPLOAD_MAX_SIZE ((uint32_t)WEBFS_SECTOR_COUNT * WEBFS_SECTOR_SIZE)


static int rd(uint32_t off, void *buf, uint32_t len)
{
    return flash_read(WEBFS_START_ADDR + off, (unsigned char *)buf, len, 0) < 0;
}

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

#define WEBFS_NAME_BUF 32   /* max name length 31 + NUL, for files and volume */

int webfs_open(char *name, webfs_file_t *f)
{
    uint8_t  b[16 + WEBFS_NAME_BUF];
    char    *nm = (char *)b + 16;
    uint32_t fs_size, off, next, n;
    size_t   want;

    if (name == NULL || f == NULL)
        return -1;
    if (*name == '/')
        name++;
    if (*name == '\0')
        name = "index.html";
    want = strlen(name);
    if (want >= WEBFS_NAME_BUF)
        return -1;

    /* magic + total size + volume name */
    if (rd(0, b, sizeof b) || memcmp(b, "-rom1fs-", 8) != 0)
        return -1;
    fs_size = be32(b + 8);
    if (memchr(b + 16, '\0', WEBFS_NAME_BUF) == NULL)
        return -1;                          /* volume name too long */
    off = 16 + ((strlen((char *)b + 16) + 16) & ~0xfu);

    while (off != 0 && off + 32 <= fs_size) {
        n = fs_size - off;
        if (n > sizeof b)
            n = sizeof b;
        if (rd(off, b, n))                   /* header + name in one read */
            return -1;
        if (memchr(nm, '\0', n - 16) == NULL)
            return -1;                       /* name too long: unsupported image */

        next = be32(b);
        if ((next & 7) == 2 && strcmp(nm, name) == 0) {
            f->size     = be32(b + 8);
            f->data_off = off + 16 + ((strlen(nm) + 16) & ~0xfu);
            if (f->data_off > fs_size || f->size > fs_size - f->data_off)
                return -1;                   /* file exceeds the image */
            return 0;
        }
        next &= ~0xfu;
        if (next != 0 && next <= off)
            return -1;                       /* corrupt chain: avoid endless loop */
        off = next;
    }
    return -1;
}

int webfs_read(webfs_file_t *f, uint32_t pos, void *buf, uint32_t n)
{
    if (pos >= f->size) return 0;
    if (n > f->size - pos) n = f->size - pos;
    return rd(f->data_off + pos, buf, n) ? -1 : (int)n;
}

static int web_flash_erase(void)
{
    return flash_erase_page(WEBFS_START_ADDR, WEBFS_SECTOR_COUNT);
}

static int web_flash_write(unsigned int off, unsigned char *buf, unsigned int len)
{
    unsigned int range_size = WEBFS_END_ADDR - WEBFS_START_ADDR;

    if (off > range_size || len > range_size - off ||
            ((WEBFS_START_ADDR + off) & 0xFF) || (len & 3) || len == 0)
        return -1;

    return flash_write(WEBFS_START_ADDR + off, buf, len, 0);
}

static const char *webfs_upload_page =
    "<!DOCTYPE html><html><head><title>Web filesystem update</title>"
    "<link rel=\"stylesheet\" href=\"/styles.css\"></head><body>"
    "<h1>Web filesystem update</h1><hr><a href=\"/\">Go back</a><br><br>"
    "<p>Select <code>hfeasy.romfs</code> image. Keep power connected during upload.</p>"
    "<input id=\"file\" type=\"file\" accept=\".romfs\"> "
    "<button id=\"upload\" type=\"button\">Upload</button> <span id=\"status\"></span>"
    "<script>"
    "const f=document.getElementById('file'),b=document.getElementById('upload'),s=document.getElementById('status');"
    "const H={'X-Requested-With':'fw'};"
    "const post=(op,body)=>fetch('/webupdate?'+op,{method:'POST',headers:{...H,'Content-Type':'application/octet-stream'},body}).then(r=>r.text());"
    "b.onclick=async()=>{const file=f.files[0];if(!file){s.textContent='Select a file first.';return}"
    "if(!file.size){s.textContent='The selected file is empty.';return}b.disabled=true;"
    "try{let r=(await post('op=begin&size='+file.size,new Uint8Array(0))).trim();if(r!=='ok')throw r;"
    "for(let o=0;o<file.size;o+=2048){const raw=new Uint8Array(await file.slice(o,o+2048).arrayBuffer());"
    "const n=(raw.length+3)&~3;let chunk=raw;if(n!==raw.length){chunk=new Uint8Array(n);chunk.fill(255);chunk.set(raw)}"
    "r=(await post('op=write',chunk)).trim();if(r!=='ok')throw r;"
    "s.textContent='Uploading '+Math.min(o+raw.length,file.size)+' / '+file.size+' bytes';}"
    "r=(await post('op=end',new Uint8Array(0))).trim();if(r!=='ok')throw r;"
    "s.textContent='Web filesystem upload complete.';"
    "}catch(e){s.textContent='Upload failed: '+e}finally{b.disabled=false}};"
    "</script></body></html>";



static int      s_web_update_active;
static uint32_t s_web_update_padded_size;
static uint32_t s_web_update_written;

static void USER_FUNC webfs_update_cbk(httpd_request_t *req)
{
    char *op;

    int op_ret = httpd_arg_find(req, "op", &op);

    if (op_ret != 2) {
        /* no operation: only the page itself, and only via GET */
        if (req->method != HTTPD_METHOD_GET) {
            httpd_set_header(req, HTTP_HDR_METHOD_NOT_ALLOWED, HTTP_MIME_HTML, 0, 0, HTTPD_CACHE_OFF);
            return;
        }
        httpd_set_header(req, HTTP_HDR_OK, HTTP_MIME_HTML, 0, 0, HTTPD_CACHE_OFF);
        httpd_printf(req, "%s", webfs_upload_page);
        return;
    }

    /* every operation changes state: POST + custom header required */
    if (req->method != HTTPD_METHOD_POST || !(req->flags & HTTPD_REQ_XHR)) {
        httpd_set_header(req, HTTP_HDR_FORBIDDEN, HTTP_MIME_HTML, 0, 0, HTTPD_CACHE_OFF);
        return;
    }

    httpd_set_header(req, HTTP_HDR_OK, HTTP_MIME_HTML, 0, 0, HTTPD_CACHE_OFF);

    /* Chunked firmware upload: raw binary body */
    if (req->mime_type == HTTP_MIME_OCTET_STREAM) {

        if (strcmp(op, "begin") == 0) {
            uint32_t size;
            char *size_s, *end_s;

            if (httpd_arg_find(req, "size", &size_s) != 2) {
                httpd_printf(req, "error: missing file size");
                return;
            }

            size = (uint32_t)strtoul(size_s, &end_s, 10);

            if (req->body_len != 0 || *end_s != '\0' || size == 0) {
                httpd_printf(req, "error: invalid file size");
                return;
            }
            s_web_update_active = 0;
            if (web_flash_erase() != 0) {
                httpd_printf(req, "error: flash erase failed");
                return;
            }
            s_web_update_padded_size = (size + 3u) & ~3u;
            s_web_update_written = 0;
            s_web_update_active = 1;
            httpd_printf(req, "ok");
            return;
        }

        if (strcmp(op, "write") == 0) {
            if (!s_web_update_active || req->body_len == 0 ||
                    req->body_len > WEBFS_UPLOAD_CHUNK_SIZE || (req->body_len & 3u) != 0 ||
                    s_web_update_written > s_web_update_padded_size ||
                    req->body_len > s_web_update_padded_size - s_web_update_written ||
                    (s_web_update_written & 0xFFu) != 0 ||
                    (req->body_len != WEBFS_UPLOAD_CHUNK_SIZE &&
                    s_web_update_written + req->body_len != s_web_update_padded_size)) {
                httpd_printf(req, "error: invalid upload chunk");
                return;
            }
            if (web_flash_write(s_web_update_written, (unsigned char *)req->body, req->body_len) != 0) {
                s_web_update_active = 0;
                httpd_printf(req, "error: flash write failed");
                return;
            }
            s_web_update_written += req->body_len;
            httpd_printf(req, "ok");
            return;
        }

        if (strcmp(op, "end") == 0) {
            if (!s_web_update_active || req->body_len != 0 ||
                    s_web_update_written != s_web_update_padded_size) {
                httpd_printf(req, "error: upload incomplete");
                return;
            }
            s_web_update_active = 0;
            httpd_printf(req, "ok");
            return;
        }
        httpd_printf(req, "error: unknown operation");
        return;
    }
    httpd_printf(req, "error: unknown operation");
    return;
}


static const char *webfs_dump_page =
    "<!DOCTYPE html><html><head><title>Dump webfs</title>"
    "<link rel=\"stylesheet\" href=\"/styles.css\"></head><body>";

static const char *webfs_dump_page_end =
    "</body></html>";

static void webfs_dump(httpd_request_t *req)
{
    size_t len = 0x100;
    unsigned char dump_buf[0x100];
    unsigned int addr = WEBFS_START_ADDR;

    httpd_set_header(req, HTTP_HDR_OK, HTTP_MIME_HTML, 0, 0, HTTPD_CACHE_OFF);
    
    httpd_printf(req, "%s", webfs_dump_page);

    if (len > sizeof dump_buf) len = sizeof dump_buf;
    if (flash_read(addr, dump_buf, len, 0)) {
        log_printf(LOG_DEBUG, "webfs", "flash read failed @%08X\r\n", addr);
        return;
    }
    for (unsigned i = 0; i < len; i += 16) {
        httpd_printf(req, "<code>%08X  ", addr + i);
        for (unsigned j = 0; j < 16; j++) {
            if (i + j < len) httpd_printf(req, "%02X ", dump_buf[i + j]);
            else             httpd_printf(req, "   ");
            if (j == 7) httpd_printf(req, " ");
        }
        httpd_printf(req, " |");
        for (unsigned j = 0; j < 16 && i + j < len; j++) {
            unsigned char c = dump_buf[i + j];
            httpd_printf(req, "%c", (c >= 32 && c < 127) ? c : '.');
        }
        httpd_printf(req, "|</code><br>");
    }
    httpd_printf(req, "%s", webfs_dump_page_end);
}

static void webfs_www(httpd_request_t *req)
{
    char *file;
    webfs_file_t f;
    int read_size;

    if (httpd_arg_find(req, "file", &file) != 2 || file[0] == '\0')
        goto err;
    
    if (webfs_open(file, &f) != 0)
        goto err;
    
    httpd_set_header(req, HTTP_HDR_OK, HTTP_MIME_HTML, 0, 0, HTTPD_CACHE_OFF);

    read_size = webfs_read(&f, 0, req->wr_ptr, f.size);
    req->wr_ptr += read_size;
    return;
err:
    httpd_set_header(req, HTTP_HDR_NOT_FOUND, HTTP_MIME_HTML, 0, 0, HTTPD_CACHE_OFF);

}

void USER_FUNC webfs_init(void)
{
    httpd_add_page("/webupdate", webfs_update_cbk, 0);

    httpd_add_page("/dump", webfs_dump, 0);
    httpd_add_page("/w", webfs_www, 0);
}
