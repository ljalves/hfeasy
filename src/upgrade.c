#include "hfeasy.h"
#if defined(__LPXX00__)
#include <md5.h>
#endif

#define FW_UPG_TYPE   HFUPDATE_SW
#define OTA_BUF_SIZE 512

#if defined(__LPXX00__)
/* LPXX00 web file: 32 zero bytes, u32 image length, u32 image CRC,
 * then the raw image, then a few 0xFF padding bytes. */
#define FW_HDR_LEN            40u
#define FW_MAX_TOTAL_MARGIN   64u
#else
/* LPB130 web file: 256 byte header ("HF-LPBX300 Image", compressed
 * length at +16, compression flag at +24, image length at +28),
 * then the LZMA-compressed image. */
#define FW_HDR_LEN            256u
#endif

static int      s_started;
static uint32_t s_offset;
static int      s_url_update_ready_to_reset;
static uint32_t s_expect_total;
static const char *s_fw_reject_reason;
static int      s_hdr_checked;

static uint32_t fw_u32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Validate the header of a web ("*_UPGRADE.bin") file before any flash
 * erase. A serial/UART image (raw vector table, no header) uploaded
 * through the web page used to be written and "completed" fine, then
 * rejected by the bootloader at reboot, so the device silently came
 * back with the old firmware. Sets s_expect_total on success. */
static int fw_header_check(const uint8_t *hdr)
{
#if defined(__LPXX00__)
    uint32_t image_len;
    int i;

    for (i = 0; i < 32; i++) {
        if (hdr[i] != 0) {
            s_fw_reject_reason = "not a web upgrade file (bad header); upload the *_UPGRADE.bin web image, not the UART/serial image";
            return -1;
        }
    }
    image_len = fw_u32le(hdr + 32);
    if (image_len == 0 || image_len > MAX_SOFTWARE_CODE_SIZE) {
        s_fw_reject_reason = "not a web upgrade file (bad image length); upload the *_UPGRADE.bin web image, not the UART/serial image";
        return -1;
    }
    s_expect_total = FW_HDR_LEN + image_len;
#else
    uint32_t compressed_len;
    uint32_t image_len;

    if (memcmp(hdr, "HF-LPBX300 Image", 16) != 0) {
        s_fw_reject_reason = "not a web upgrade file (missing HF-LPBX300 header); upload the LPB130_UPGRADE.bin web image, not the UART/serial image";
        return -1;
    }
    compressed_len = fw_u32le(hdr + 16);
    image_len = fw_u32le(hdr + 28);
    if (hdr[24] != 1 || compressed_len == 0 || image_len == 0 ||
        image_len > MAX_SOFTWARE_CODE_SIZE ||
        compressed_len + FW_HDR_LEN > MAX_UPGRADE_FILE_SIZE) {
        s_fw_reject_reason = "not a valid LPB130 web upgrade file (bad header or size); upload LPB130_UPGRADE.bin, not the UART/serial image";
        return -1;
    }
    s_expect_total = FW_HDR_LEN + compressed_len;
#endif
    return 0;
}

static int fw_total_check(uint32_t total)
{
#if defined(__LPXX00__)
    if (total < s_expect_total) {
#else
    if (total != s_expect_total) {
#endif
        s_fw_reject_reason = "truncated web upgrade file (size does not match its header)";
        return -1;
    }
    return 0;
}

static int fw_write_exceeds(uint32_t total, uint32_t len)
{
#if defined(__LPXX00__)
    if (total + len > s_expect_total + FW_MAX_TOTAL_MARGIN) {
#else
    if (total + len > s_expect_total) {
#endif
        s_fw_reject_reason = "web upgrade file is larger than the size in its header";
        return 1;
    }
    return 0;
}


#if defined(__LPXX00__)
/* type: HFUPDATE_SW (application) or HFUPDATE_WIFIFW (Wi-Fi driver)
 * expect_md5: 32-char hex string, or NULL to skip the check.
 * Returns HF_SUCCESS or a negative error. Does NOT reboot. */
int USER_FUNC ota_http_update(char *url, HFUPDATE_TYPE_E type,
                              const char *expect_md5)
{
    httpc_req_t     req;
    parsed_url_t    purl = {0};
    http_session_t  hhttp = 0;
    struct MD5Context md5;
    uint8_t         digest[16];
    uint8_t         hdr[FW_HDR_LEN];
    uint32_t        hdr_have = 0;
    int             started = 0, pend_len = 0, pend_pos = 0;
    char            hex[33];
    char           *url_buf = NULL;
    char           *buf = NULL;
    int             total = 0, i, rv, take, len;

    bzero(&req, sizeof(req));
    req.type    = HTTP_GET;
    req.version = HTTP_VER_1_1;

    url_buf = (char *)hfeasy_malloc(256);
    buf     = (char *)hfeasy_malloc(OTA_BUF_SIZE);
    if (!url_buf || !buf) { rv = -HF_E_NOMEM; goto exit; }
    bzero(url_buf, 256);

    /* purl points into url_buf, so keep url_buf alive until the end */
    rv = hfhttp_parse_URL(url, url_buf, 256, &purl);
    if (rv != HF_SUCCESS) goto exit;

    rv = hfhttp_open_session(&hhttp, url, 0, NULL, 3);   /* NULL = no TLS */
    if (rv != HF_SUCCESS) { u_printf("http open fail\n"); goto exit; }

    req.resource = purl.resource;
    hfhttp_prepare_req(hhttp, &req, HDR_ADD_CONN_CLOSE);

    rv = hfhttp_send_request(hhttp, &req);
    if (rv != HF_SUCCESS) { u_printf("http request fail\n"); goto exit; }

    hfsys_disable_all_soft_watchdogs();

    /* Validate the web-upgrade header before erasing anything, so a
     * UART/serial image served over HTTP is rejected up front. */
    s_fw_reject_reason = NULL;
    MD5Init(&md5);
    while (1) {
        if (pend_pos >= pend_len) {
            pend_len = hfhttp_read_content(hhttp, buf, OTA_BUF_SIZE);
            pend_pos = 0;
            if (pend_len <= 0)
                break;
        }
        if (!started) {
            take = FW_HDR_LEN - (int)hdr_have;
            if (take > pend_len - pend_pos)
                take = pend_len - pend_pos;
            memcpy(hdr + hdr_have, buf + pend_pos, take);
            hdr_have += take;
            pend_pos += take;
            if (hdr_have < FW_HDR_LEN)
                continue;
            if (fw_header_check(hdr) != 0) {
                u_printf("%s\n", s_fw_reject_reason);
                rv = -1;
                goto exit;
            }
            rv = hfupdate_start(type);
            if (rv != HF_SUCCESS) { u_printf("update start fail\n"); goto exit; }
            started = 1;
            if (hfupdate_write_file(type, 0, (char *)hdr, FW_HDR_LEN) < 0) {
                u_printf("write fail at 0\n");
                rv = -1;
                goto exit;
            }
            MD5Update(&md5, hdr, FW_HDR_LEN);
            total = FW_HDR_LEN;
            continue;
        }
        len = pend_len - pend_pos;
        if (fw_write_exceeds((uint32_t)total, (uint32_t)len)) {
            u_printf("%s\n", s_fw_reject_reason);
            rv = -1;
            goto exit;
        }
        if (hfupdate_write_file(type, total, buf + pend_pos, len) < 0) {
            u_printf("write fail at %d\n", total);
            rv = -1;
            goto exit;
        }
        MD5Update(&md5, (uint8_t *)buf + pend_pos, len);
        total += len;
        pend_pos = pend_len;
    }
    MD5Final(digest, &md5);

    if (total == 0 || !started) { rv = -1; goto exit; }
    if (fw_total_check((uint32_t)total) != 0) {
        u_printf("%s\n", s_fw_reject_reason);
        rv = -1;
        goto exit;
    }

    for (i = 0; i < 16; i++)
        sprintf(hex + i * 2, "%02x", digest[i]);
    u_printf("downloaded %d bytes, md5 %s\n", total, hex);

    if (expect_md5 && strcasecmp(hex, expect_md5) != 0) {
        u_printf("md5 mismatch, not completing\n");
        rv = -1;
        goto exit;
    }

    rv = hfupdate_complete(type, total);
    if (rv != HF_SUCCESS) u_printf("update complete fail\n");

exit:
    if (hhttp)   hfhttp_close_session(&hhttp);
    if (buf)     hfeasy_free(buf);
    if (url_buf) hfeasy_free(url_buf);
    hfsys_enable_all_soft_watchdogs();
    return rv;
}
#else
int USER_FUNC ota_http_update(char *url, HFUPDATE_TYPE_E type,
                              const char *expect_md5)
{
    (void)type;
    (void)expect_md5;
    return hfupdate_fw_as_http(url);
}
#endif


/* Call once before the first chunk. Flash is only erased once the
 * first chunk(s) have been validated as a web upgrade file (see
 * fw_header_check), so a wrong file cannot start an update. */
int USER_FUNC fw_update_begin(void)
{
    s_started        = 1;
    s_hdr_checked    = 0;
    s_offset         = 0;
    s_expect_total   = 0;
    s_fw_reject_reason = NULL;
    return 0;
}

/* Call for every received chunk, in order.
   Minimum received chuck is controlled by HTTPD_BUFFER_LEN
   This guarantees that we'll always receive the header in the
   first chuck making the code simpler.
   A compiler pre-processor was also added as safeguard */
int USER_FUNC fw_update_write(const uint8_t *data, int len)
{
    int ret;

    if (!s_started || len == 0)
        return -1;

    if (!s_hdr_checked) {
        if (len < (int)FW_HDR_LEN) {
            s_fw_reject_reason = "error receiving first data chunch";
            return -1;
        }
        if (fw_header_check(data) != 0) {
            log_printf(LOG_ERROR, "upgrade", "%s", s_fw_reject_reason);
            s_started = 0;
            return -1;
        }
        if (hfupdate_start(FW_UPG_TYPE) != HF_SUCCESS) {
#ifdef HFEASY_LOG_UART
            u_printf("hfupdate_start failed\n");
#endif
            s_fw_reject_reason = "failed to start flashing process";
            s_started = 0;
            return -1;
        }
        s_hdr_checked = 1;
    }

    if (fw_write_exceeds(s_offset, len)) {
        log_printf(LOG_ERROR, "upgrade", "%s", s_fw_reject_reason);
        s_started = 0;
        s_hdr_checked = 0;
        return -1;
    }

    ret = hfupdate_write_file(FW_UPG_TYPE, s_offset, (void *)data, len);
    if (ret != len) {
#ifdef HFEASY_LOG_UART
        u_printf("write failed at offset %u\n", (unsigned)s_offset);
#endif
        s_fw_reject_reason = "failed to write flash";
        s_started = 0;
        s_hdr_checked = 0;
        return -1;
    }

    s_offset += len;
    return 0;
}

/* Call after the last chunk. */
int USER_FUNC fw_update_end(void)
{
    if (!s_started)
        return -1;

    s_started = 0;

    if (!s_hdr_checked || s_offset == 0) {
        if (!s_fw_reject_reason)
            s_fw_reject_reason = "not a web upgrade file (bad header); upload the *_UPGRADE.bin web image, not the UART/serial image";
        log_printf(LOG_ERROR, "upgrade", "%s", s_fw_reject_reason);
        return -1;
    }
    s_hdr_checked = 0;

    if (fw_total_check(s_offset) != 0) {
        log_printf(LOG_ERROR, "upgrade", "%s (%u bytes)", s_fw_reject_reason,
                   (unsigned)s_offset);
        return -1;
    }

    if (hfupdate_complete(FW_UPG_TYPE, s_offset) != HF_SUCCESS) {
#ifdef HFEASY_LOG_UART
        log_printf(LOG_ERROR, "upgrade", "hfupdate_complete failed (%u bytes)\n", (unsigned)s_offset);
#endif
        return -1;
    }

#ifdef HFEASY_LOG_UART
    log_printf(LOG_INFO, "upgrade", "update OK, %u bytes\n", (unsigned)s_offset);
#endif
    reboot();
    return 0;
}

static const char upgrade_upload_page[] =
    "<!DOCTYPE html><html><head><title>Firmware upgrade</title>"
    "<link rel=\"stylesheet\" href=\"/styles.css\"></head><body>"
    "<h1>Firmware upgrade</h1><hr><a href=\"/\">Go back</a><br><br>"
    "<p>Select the <code>*_UPGRADE.bin</code> web image. Do not use "
    "<code>*_UART_*.bin</code> or <code>*_SERIAL_*.bin</code>; those are for "
    "the serial bootloader. Keep power connected during update.</p>"
    "<input id=\"file\" type=\"file\" accept=\".bin\"> "
    "<button id=\"upload\">Upload firmware</button> <span id=\"status\"></span>"
    "<h2>Update from URL</h2>"
    "<p>Download a compatible <code>*_UPGRADE.bin</code> over plain HTTP. "
    "HTTPS is not supported."
#if defined(__LPXX00__)
    " An expected MD5 is optional."
#endif
    "</p>"
    "<form id=\"url-form\">"
    "<label>Firmware URL<br><input id=\"url-value\" type=\"url\" maxlength=\"255\" required></label><br>"
#if defined(__LPXX00__)
    "<label>Expected MD5 (optional)<br><input id=\"url-md5\" type=\"text\" maxlength=\"32\"></label><br>"
#endif
    "<button id=\"url-upload\" type=\"submit\">Download and update</button> "
    "<span id=\"url-status\"></span></form>"
    "<script>"
    "const f=document.getElementById('file'),b=document.getElementById('upload'),s=document.getElementById('status');"
    /* every request carries the custom header the server requires */
    "const H={'X-Requested-With':'fw'};"
    "const post=(op,body=new Uint8Array(0))=>fetch('/upgrade?op='+op,{method:'POST',headers:{...H,'Content-Type':'application/octet-stream'},body}).then(r=>r.text());"
    "const act=async x=>(await fetch('/upgrade?'+x,{method:'POST',headers:H})).text();"
    "const redirectHome=()=>setTimeout(()=>{window.location.href='/'},30000);"
    "b.onclick=async()=>{const file=f.files[0];if(!file){s.textContent='Select a firmware file first.';return}"
    "if(!file.size){s.textContent='The selected file is empty.';return}"
    "const nm=(file.name||'').toUpperCase();"
    "if(nm.includes('UART')||nm.includes('SERIAL')){s.textContent='Select the *_UPGRADE.bin web image; UART/serial images cannot be used here.';return}"
#if !defined(__LPXX00__)
    "if(file.size>372*1024){s.textContent='File is larger than the 372K upgrade area. Select the compressed web upgrade file (LPB130_UPGRADE.bin), not the UART/serial image.';return}"
#endif
    "b.disabled=true;"
    "try{let r=(await post('begin')).trim();if(r!=='ok')throw r;"
    "for(let o=0;o<file.size;o+=2048){const chunk=await file.slice(o,o+2048).arrayBuffer();"
    "r=(await post('write',chunk)).trim();if(r!=='ok')throw r;"
    "s.textContent='Uploading '+Math.min(o+chunk.byteLength,file.size)+' / '+file.size+' bytes';}"
    "s.textContent='Finalizing update; the device may restart now.';"
    "try{r=(await post('end')).trim()}catch(e){s.textContent='Device restarting; returning home in 30 seconds.';redirectHome();return}"
    "if(r==='ok'){s.textContent='Update complete; returning home in 30 seconds.';redirectHome()}"
    "else if(r.startsWith('error:'))throw r;else{s.textContent='Device restarting; returning home in 30 seconds.';redirectHome()}"
    "}catch(e){s.textContent='Upload failed or connection lost: '+e}finally{b.disabled=false}};"
    "const uf=document.getElementById('url-form'),ui=document.getElementById('url-value'),ub=document.getElementById('url-upload'),us=document.getElementById('url-status');"
#if defined(__LPXX00__)
    "const mi=document.getElementById('url-md5');"
#endif
    "uf.onsubmit=async e=>{e.preventDefault();const u=ui.value.trim();"
    "if(!/^http:\\/\\//i.test(u)){us.textContent='Use a plain HTTP URL; HTTPS is not supported.';return}"
#if defined(__LPXX00__)
    "const m=mi.value.trim();"
    "if(m&&!/^[0-9a-fA-F]{32}$/.test(m)){us.textContent='MD5 must be 32 hexadecimal characters.';return}"
#endif
    "ub.disabled=true;us.textContent='Downloading and validating firmware; this may take a while.';"
#if defined(__LPXX00__)
    "try{let r=(await act('op=url&url='+encodeURIComponent(u)+'&md5='+encodeURIComponent(m))).trim();if(r!=='ok')throw r;"
#else
    "try{let r=(await act('op=url&url='+encodeURIComponent(u))).trim();if(r!=='ok')throw r;"
#endif
    "us.textContent='Update complete; returning home in 30 seconds.';redirectHome();"
    "try{await act('op=reboot')}catch(e){}"
    "}catch(e){us.textContent='URL update failed or connection lost: '+e}finally{ub.disabled=false}};"
    "</script></body></html>";


static int upgrade_valid_http_url(const char *url)
{
    const unsigned char *p = (const unsigned char *)url;
    const char *host;

    if (strncasecmp(url, "http://", 7) != 0)
        return 0;

    host = url + 7;
    if (*host == '\0' || *host == '/' || *host == '?' || *host == '#')
        return 0;

    while (*p != '\0') {
        if (*p <= 0x20 || *p >= 0x7f || *p == '#')
            return 0;
        p++;
    }

    return 1;
}

#if defined(__LPXX00__)
static int upgrade_valid_md5(const char *md5)
{
    size_t i;

    if (strlen(md5) != 32)
        return 0;

    for (i = 0; i < 32; i++) {
        if (!isxdigit((unsigned char)md5[i]))
            return 0;
    }

    return 1;
}
#endif

static void USER_FUNC upgrade_page_cbk(httpd_request_t *req)
{
    char *op;
    char *ota_arg;
    const char *expect_md5 = NULL;
    size_t len = HTTPD_BUFFER_LEN;
    int op_ret;
#if defined(__LPXX00__)
    static char ota_md5[33];
    int i;
    int md5_found;
#endif

    op_ret = httpd_arg_find(req, "op", &op);

    //log_printf(LOG_INFO, "upgrade", "mime_type: %d", req->mime_type);

    if (op_ret != 2) {
        /* no operation: only the page itself, and only via GET */
        if (req->method != HTTPD_METHOD_GET) {
            httpd_send_header(req, HTTP_HDR_METHOD_NOT_ALLOWED, HTTP_MIME_HTML, 0, 1);
            return;
        }
        len -= httpd_send_header(req, HTTP_HDR_OK, HTTP_MIME_HTML, 0, 1);
        httpd_snprintf(req, len, "%s", upgrade_upload_page);
        return;
    }

    /* every operation changes state: POST + custom header required */
    if (req->method != HTTPD_METHOD_POST || !(req->flags & HTTPD_REQ_XHR)) {
        httpd_send_header(req, HTTP_HDR_FORBIDDEN, HTTP_MIME_HTML, 0, 1);
        return;
    }

    len -= httpd_send_header(req, HTTP_HDR_OK, HTTP_MIME_HTML, 0, 1);

    /* URL / reboot operations: POST without body (or form-encoded) */
    if (req->mime_type == HTTP_MIME_FORM_URLENCODED ||
            req->mime_type == HTTP_MIME_NONE) {

        if (strcmp(op, "url") == 0) {
            if (s_started || s_url_update_ready_to_reset) {
                httpd_snprintf(req, len, "error: another update is in progress");
                return;
            }
#if defined(__LPXX00__)
            md5_found = httpd_arg_find(req, "md5", &ota_arg);
            if (md5_found == 2 && ota_arg[0] != '\0') {
                if (!upgrade_valid_md5(ota_arg)) {
                    httpd_snprintf(req, len,
                            "error: MD5 must contain exactly 32 hexadecimal characters");
                    return;
                }
                for (i = 0; i < 32; i++)
                    ota_md5[i] = ota_arg[i];
                ota_md5[32] = '\0';
                expect_md5 = ota_md5;
            }
#endif
            if (httpd_arg_find(req, "url", &ota_arg) != 2 ||
                    strlen(ota_arg) == 0) {
                httpd_snprintf(req, len, "error: invalid firmware URL");
                return;
            }
            if (!upgrade_valid_http_url(ota_arg)) {
                httpd_snprintf(req, len, "error: enter a valid plain HTTP URL (HTTPS is unsupported)");
                return;
            }

            if (ota_http_update(ota_arg, FW_UPG_TYPE, expect_md5) != HF_SUCCESS) {
                httpd_snprintf(req, len, "%s",
                        s_fw_reject_reason ? s_fw_reject_reason :
                        "error: HTTP firmware update failed");
                return;
            }

            s_url_update_ready_to_reset = 1;
            httpd_snprintf(req, len, "ok");
            return;
        }

        if (strcmp(op, "reboot") == 0) {
            if (!s_url_update_ready_to_reset) {
                httpd_snprintf(req, len,
                        "error: no completed URL update");
                return;
            }
            s_url_update_ready_to_reset = 0;
            httpd_snprintf(req, len, "ok");
            reboot();
            return;
        }

        httpd_snprintf(req, len, "error: unknown operation");
        return;

    /* Chunked firmware upload: raw binary body */
    } else if (req->mime_type == HTTP_MIME_OCTET_STREAM) {

        if (strcmp(op, "begin") == 0) {
            if (req->body_len != 0 || s_started || s_url_update_ready_to_reset) {
                httpd_snprintf(req, len, "error: unable to begin firmware update");
                return;
            }
            httpd_snprintf(req, len, "%s",
                    fw_update_begin() == 0 ? "ok" :
                    "error: unable to begin firmware update");
            return;
        }

        if (strcmp(op, "write") == 0) {
            if (!s_started || req->body_len == 0) {
                httpd_snprintf(req, len, "error: invalid firmware data chunk");
                return;
            }
            if (fw_update_write((uint8_t *)req->body, (int)req->body_len) == 0) {
                httpd_snprintf(req, len, "ok");
            } else {
                httpd_snprintf(req, len, "error: %s",
                        s_fw_reject_reason ? s_fw_reject_reason :
                        "unable to write firmware chunk");
            }
            return;
        }

        if (strcmp(op, "end") == 0) {
            if (req->body_len != 0) {
                httpd_snprintf(req, len, "error: invalid end request");
                return;
            }
            if (fw_update_end() == 0) {
                httpd_snprintf(req, len, "ok");
            } else {
                httpd_snprintf(req, len, "error: %s",
                        s_fw_reject_reason ? s_fw_reject_reason :
                        "unable to complete firmware update");
            }
            return;
        }

        httpd_snprintf(req, len, "error: unknown operation");
        return;
    }
    httpd_snprintf(req, len, "error: unknown operation");
    return;
}


void USER_FUNC upgrade_init(void)
{
    httpd_add_page("/upgrade", upgrade_page_cbk);
}
