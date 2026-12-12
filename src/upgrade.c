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
 * then the LZMA-compressed image. The lengths are the same limits
 * checked by boards/lpb130/tools/build.sh. */
#define FW_HDR_LEN            256u
#define FW_MAX_CODE_LEN       (588u * 1024u)
#define FW_MAX_FILE_LEN       (372u * 1024u)
#endif

static int      s_started;
static uint32_t s_offset;
static int      s_url_update_ready_to_reset;
static uint32_t s_expect_total;
static const char *s_fw_reject_reason;
static uint8_t  s_hdr[FW_HDR_LEN];
static uint32_t s_hdr_have;
static int      s_flash_started;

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
    if (image_len == 0 || image_len > (0x800000u - 255u * 1024u)) {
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
        image_len > FW_MAX_CODE_LEN ||
        compressed_len + FW_HDR_LEN > FW_MAX_FILE_LEN) {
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
    s_flash_started  = 0;
    s_hdr_have       = 0;
    s_offset         = 0;
    s_expect_total   = 0;
    s_fw_reject_reason = NULL;
    return 0;
}

/* Call for every received chunk, in order. */
int USER_FUNC fw_update_write(const uint8_t *data, uint32_t len)
{
    int ret;
    uint32_t take;

    if (!s_started || len == 0)
        return -1;

    if (!s_flash_started) {
        take = FW_HDR_LEN - s_hdr_have;
        if (take > len)
            take = len;
        memcpy(s_hdr + s_hdr_have, data, take);
        s_hdr_have += take;
        if (s_hdr_have < FW_HDR_LEN)
            return 0;
        if (fw_header_check(s_hdr) != 0) {
            log_printf(LOG_ERROR, "upgrade", "%s", s_fw_reject_reason);
            s_started = 0;
            return -1;
        }
        if (hfupdate_start(FW_UPG_TYPE) != HF_SUCCESS) {
#ifdef HFEASY_LOG_UART
            u_printf("hfupdate_start failed\n");
#endif
            s_started = 0;
            return -1;
        }
        s_flash_started = 1;
        ret = hfupdate_write_file(FW_UPG_TYPE, 0, (void *)s_hdr, FW_HDR_LEN);
        if (ret != (int)FW_HDR_LEN) {
            s_started = 0;
            return -1;
        }
        s_offset = FW_HDR_LEN;
        data += take;
        len  -= take;
        if (len == 0)
            return 0;
    }

    if (fw_write_exceeds(s_offset, len)) {
        log_printf(LOG_ERROR, "upgrade", "%s", s_fw_reject_reason);
        s_started = 0;
        return -1;
    }

    ret = hfupdate_write_file(FW_UPG_TYPE, s_offset, (void *)data, len);
    if (ret != (int)len) {
#ifdef HFEASY_LOG_UART
        u_printf("write failed at offset %u\n", (unsigned)s_offset);
#endif
        s_started = 0;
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

    if (!s_flash_started || s_offset == 0) {
        if (!s_fw_reject_reason)
            s_fw_reject_reason = "not a web upgrade file (bad header); upload the *_UPGRADE.bin web image, not the UART/serial image";
        log_printf(LOG_ERROR, "upgrade", "%s", s_fw_reject_reason);
        return -1;
    }

    if (fw_total_check(s_offset) != 0) {
        log_printf(LOG_ERROR, "upgrade", "%s (%u bytes)", s_fw_reject_reason,
                   (unsigned)s_offset);
        return -1;
    }

    if (hfupdate_complete(FW_UPG_TYPE, s_offset) != HF_SUCCESS) {
#ifdef HFEASY_LOG_UART
        u_printf("hfupdate_complete failed (%u bytes)\n", (unsigned)s_offset);
#endif
        return -1;
    }

#ifdef HFEASY_LOG_UART
    u_printf("update OK, %u bytes\n", (unsigned)s_offset);
#endif
    reboot();
    return 0;
}

static const char *upgrade_upload_page =
    "<!DOCTYPE html><html><head><title>Firmware upgrade</title>"
    "<link rel=\"stylesheet\" href=\"/styles.css\"></head><body>"
    "<h1>Firmware upgrade</h1><hr><a href=\"/\">Go back</a><br><br>"
    "<p>Select the device's <code>*_UPGRADE.bin</code> firmware file "
    "(for example <code>LPB130_UPGRADE.bin</code> or <code>LPXX00_UPGRADE.bin</code>). "
    "Do not upload the UART/serial file "
    "(<code>*_UART_*.bin</code> or <code>*_SERIAL_*.bin</code>): that file is for the "
    "serial bootloader only, the device will reject it here. "
    "Do not disconnect power while the update is in progress.</p>"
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
    "const post=async x=>(await fetch('/upgrade',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:x})).text();"
    "const redirectHome=()=>setTimeout(()=>{window.location.href='/'},30000);"
    "b.onclick=async()=>{const file=f.files[0];if(!file){s.textContent='Select a firmware file first.';return}"
    "if(!file.size){s.textContent='The selected file is empty.';return}"
    "const nm=(file.name||'').toUpperCase();"
    "if(nm.includes('UART')||nm.includes('SERIAL')){s.textContent='That is a UART/serial image, for the serial bootloader only. Select the web upgrade file instead (LPB130_UPGRADE.bin or LPXX00_UPGRADE.bin).';return}"
#if !defined(__LPXX00__)
    "if(file.size>372*1024){s.textContent='File is larger than the 372K upgrade area. Select the compressed web upgrade file (LPB130_UPGRADE.bin), not the UART/serial image.';return}"
#endif
    "b.disabled=true;"
    "try{let r=(await post('op=begin')).trim();if(r!=='ok')throw r;"
    "for(let o=0;o<file.size;o+=2200){const a=new Uint8Array(await file.slice(o,o+2200).arrayBuffer());"
    "let t='';for(const c of a)t+=String.fromCharCode(c);const d=btoa(t).replace(/\\+/g,'-').replace(/\\//g,'_').replace(/=+$/,'');"
    "r=(await post('op=write&data='+d)).trim();if(r!=='ok')throw r;"
    "s.textContent='Uploading '+Math.min(o+a.length,file.size)+' / '+file.size+' bytes';}"
    "s.textContent='Finalizing update; the device may restart now.';"
    "try{r=(await post('op=end')).trim()}catch(e){s.textContent='Connection lost while restarting; returning to the main page in 30 seconds.';redirectHome();return}"
    "if(r==='ok'){s.textContent='Update complete. The device is restarting; returning to the main page in 30 seconds.';redirectHome()}"
    "else if(r.startsWith('error:'))throw r;else{s.textContent='Connection lost while restarting; returning to the main page in 30 seconds.';redirectHome()}"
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
    "const bytes=new TextEncoder().encode(u);let t='';for(const c of bytes)t+=String.fromCharCode(c);"
    "const u64=btoa(t).replace(/\\+/g,'-').replace(/\\//g,'_').replace(/=+$/,'');"
    "ub.disabled=true;us.textContent='Downloading and validating firmware; this may take a while.';"
#if defined(__LPXX00__)
    "try{let r=(await post('op=url&url64='+u64+'&md5='+encodeURIComponent(m))).trim();if(r!=='ok')throw r;"
#else
    "try{let r=(await post('op=url&url64='+u64)).trim();if(r!=='ok')throw r;"
#endif
    "us.textContent='Download complete. Restarting device; returning to the main page in 30 seconds.';redirectHome();"
    "try{await post('op=reboot')}catch(e){}"
    "}catch(e){us.textContent='URL update failed or connection lost: '+e}finally{ub.disabled=false}};"
    "</script></body></html>";

static int fw_update_decode(char *buffer, uint32_t capacity, uint32_t *length)
{
    uint32_t accumulator = 0;
    uint32_t written = 0;
    size_t read_pos;
    size_t src_len = strlen(buffer);
    int bits = 0;
    int value;

    for (read_pos = 0; read_pos < src_len; read_pos++) {
        unsigned char c = (unsigned char)buffer[read_pos];

        if (c >= 'A' && c <= 'Z')
            value = c - 'A';
        else if (c >= 'a' && c <= 'z')
            value = c - 'a' + 26;
        else if (c >= '0' && c <= '9')
            value = c - '0' + 52;
        else if (c == '-')
            value = 62;
        else if (c == '_')
            value = 63;
        else
            return -1;

        accumulator = (accumulator << 6) | (uint32_t)value;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (written >= capacity)
                return -1;
            buffer[written++] = (char)(accumulator >> bits);
            accumulator &= (1u << bits) - 1u;
        }
    }

    if (bits == 6 || (bits != 0 && accumulator != 0) || written == 0)
        return -1;

    *length = written;
    return 0;
}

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

static void USER_FUNC upgrade_page_cbk(char *url, char *rsp)
{
    char op[20];
    char *encoded = NULL;
    uint32_t len;
    char *ota_arg;
    char *ota_url;
    uint32_t ota_url_len;
    const char *expect_md5 = NULL;
#if defined(__LPXX00__)
    static char ota_md5[33];
    int i;
#endif


    if (httpd_arg_find(url, "op", op) != 1) {
        snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "%s", upgrade_upload_page);
        return;
    }

    if (strcmp(op, "url") == 0) {

        if (s_started || s_url_update_ready_to_reset) {
            snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "error: another update is in progress");
            return;
        }

        ota_arg = hfeasy_malloc(HTTPD_URL_LEN + 256);
        ota_url = ota_arg + HTTPD_URL_LEN;
        if (ota_arg == NULL) {
            snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "error: unable to allocate URL buffer");
            return;
        }

        if (httpd_arg_find(url, "url64", ota_arg) != 1 ||
            fw_update_decode(ota_arg, 256 - 1, &ota_url_len) != 0 ||
            ota_url_len == 0 ||
            memchr(ota_arg, '\0', ota_url_len) != NULL) {
            snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "error: invalid firmware URL");
            hfeasy_free(ota_arg);
            return;
        }
        memcpy(ota_url, ota_arg, ota_url_len);
        ota_url[ota_url_len] = '\0';
        if (!upgrade_valid_http_url(ota_url)) {
            snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200,
                     "error: enter a valid plain HTTP URL (HTTPS is unsupported)");
            hfeasy_free(ota_arg);
            return;
        }

#if defined(__LPXX00__)
        if (httpd_arg_find(url, "md5", ota_arg) == 1 && ota_arg[0] != '\0') {
            if (!upgrade_valid_md5(ota_arg)) {
                snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200,
                         "error: MD5 must contain exactly 32 hexadecimal characters");
                hfeasy_free(ota_arg);
                return;
            }
            for (i = 0; i < 32; i++)
                ota_md5[i] = ota_arg[i];
            ota_md5[32] = '\0';
            expect_md5 = ota_md5;
        }
#endif

        if (ota_http_update(ota_url, FW_UPG_TYPE, expect_md5) != HF_SUCCESS) {
            snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "error: HTTP firmware update failed");
            hfeasy_free(ota_arg);
            return;
        }

        s_url_update_ready_to_reset = 1;
        snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "ok");
        hfeasy_free(ota_arg);
        return;
    }

    if (strcmp(op, "reboot") == 0) {
        if (!s_url_update_ready_to_reset) {
            snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "error: no completed URL update");
            return;
        }
        s_url_update_ready_to_reset = 0;
        snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "ok");
        reboot();
        return;
    }
    
    if (strcmp(op, "begin") == 0) {
        snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "%s",
                 fw_update_begin() == 0 ? "ok" : "error: unable to begin firmware update");
        return;
    }


    if (strcmp(op, "write") == 0) {

        encoded = hfeasy_malloc(HTTPD_URL_LEN);
        if (encoded == NULL) {
            log_printf(LOG_ERROR, "upgrade", "encoded@upgrade_page_cbk malloc fail (free=%u)", hfsys_get_memory());
            goto err;
        }

        if (httpd_arg_find(url, "data", encoded) != 1) {
            log_printf(LOG_ERROR, "upgrade", "firmware data field missing (URL length %u)",
                       (unsigned)strlen(url));
            snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "error: firmware data field missing");
            goto err;
        }
        if (fw_update_decode(encoded, HTTPD_URL_LEN, &len) != 0) {
            log_printf(LOG_ERROR, "upgrade", "invalid firmware encoding (%u chars)",
                       (unsigned)strlen(encoded));
            snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "error: invalid firmware encoding (%u chars)",
                     (unsigned)strlen(encoded));
            goto err;
        }
        if (fw_update_write((uint8_t *)encoded, len) == 0) {
            snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "ok");
        } else {
            snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "error: %s",
                     s_fw_reject_reason ? s_fw_reject_reason : "unable to write firmware chunk");
        }
        hfeasy_free(encoded);
        return;
    }

    if (strcmp(op, "end") == 0) {
        if (fw_update_end() == 0) {
            snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "ok");
        } else {
            snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "error: %s",
                     s_fw_reject_reason ? s_fw_reject_reason : "unable to complete firmware update");
        }
        return;
    }

    snprintf(rsp, HTTPD_MAX_PAGE_SIZE - 200, "error: unknown operation");
    return;

err:
    if (encoded != NULL)
        hfeasy_free(encoded);
    return;
}


void USER_FUNC upgrade_init(void)
{
	httpd_add_page("/upgrade", upgrade_page_cbk, "html");
}
