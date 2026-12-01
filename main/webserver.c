#include "webserver.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "config_store.h"
#include "esp_app_desc.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include "ota.h"
#include "sdcard.h"
#include "ui.h"

static const char *TAG = "webserver";

static QueueHandle_t s_evt_q;
static httpd_handle_t s_server;

/* ------------------------------ helpers ------------------------------ */

static void html_escape(const char *src, char *dst, size_t dst_size)
{
    size_t j = 0;
    for (const char *p = src; *p && j + 7 < dst_size; p++) {
        switch (*p) {
        case '&':  j += snprintf(dst + j, dst_size - j, "&amp;");  break;
        case '<':  j += snprintf(dst + j, dst_size - j, "&lt;");   break;
        case '>':  j += snprintf(dst + j, dst_size - j, "&gt;");   break;
        case '"':  j += snprintf(dst + j, dst_size - j, "&quot;"); break;
        case '\'': j += snprintf(dst + j, dst_size - j, "&#39;");  break;
        default:   dst[j++] = *p; break;
        }
    }
    dst[j] = '\0';
}

static void url_decode(char *s)
{
    char *w = s;
    for (char *r = s; *r; r++) {
        if (*r == '+') {
            *w++ = ' ';
        } else if (*r == '%' && isxdigit((unsigned char)r[1]) && isxdigit((unsigned char)r[2])) {
            char hex[3] = { r[1], r[2], '\0' };
            *w++ = (char)strtol(hex, NULL, 16);
            r += 2;
        } else {
            *w++ = *r;
        }
    }
    *w = '\0';
}

static bool form_get_field(const char *body, const char *name, char *out, size_t out_size)
{
    size_t nlen = strlen(name);
    const char *p = body;

    while (p && *p) {
        const char *amp = strchr(p, '&');
        size_t plen = amp ? (size_t)(amp - p) : strlen(p);
        const char *eq = memchr(p, '=', plen);
        if (eq && (size_t)(eq - p) == nlen && strncmp(p, name, nlen) == 0) {
            size_t vlen = plen - (size_t)(eq + 1 - p);
            if (vlen >= out_size) {
                vlen = out_size - 1;
            }
            memcpy(out, eq + 1, vlen);
            out[vlen] = '\0';
            url_decode(out);
            return true;
        }
        p = amp ? amp + 1 : NULL;
    }
    return false;
}

static void trim_inplace(char *s)
{
    char *start = s;
    while (*start && isspace((unsigned char)*start)) {
        start++;
    }
    if (start != s) {
        memmove(s, start, strlen(start) + 1);
    }
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
}

/* ------------------------------ pages ------------------------------ */

static const char PAGE_HEAD[] =
    "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
    "<title>DeepSeek Balance Setup</title><style>"
    "body{font-family:-apple-system,'Segoe UI',Roboto,sans-serif;background:#EFF6FF;color:#1E293B;margin:0;padding:24px;}"
    ".card{max-width:420px;margin:0 auto;background:#FFFFFF;border-radius:14px;padding:22px;"
    "box-shadow:0 8px 28px rgba(37,99,235,.14);}"
    "h2{margin:0 0 4px;font-size:20px;color:#2563EB;}"
    ".sub{font-size:13px;color:#64748B;margin-bottom:16px;}"
    "label{display:block;margin:14px 0 6px;font-size:14px;color:#475569;}"
    "input{width:100%;box-sizing:border-box;padding:10px;border-radius:8px;border:1px solid #BFDBFE;"
    "background:#FFFFFF;color:#1E293B;font-size:16px;}"
    "button{width:100%;margin-top:20px;padding:12px;border:0;border-radius:8px;background:#2563EB;"
    "color:#FFFFFF;font-size:16px;font-weight:600;}"
    "button:disabled{opacity:.6;}"
    ".progress{display:none;width:100%;height:10px;background:#DBEAFE;border-radius:6px;overflow:hidden;margin-top:12px;}"
    ".progress>div{height:100%;width:0;background:#0EA5E9;transition:width .12s linear;}"
    "a{color:#2563EB;}"
    ".err{color:#DC2626;font-size:15px;line-height:1.6;}"
    "</style></head><body><div class=\"card\">";

static esp_err_t send_page(httpd_req_t *req, const char *html)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t root_get_handler(httpd_req_t *req)
{
    static char page[12288];
    char ssid[64] = {0};
    char ssid_html[128] = {0};
    char saved_key[160] = {0};
    char fw_html[192] = {0};
    bool has_wifi = config_store_has_wifi();
    bool has_key = config_store_get_api_key(saved_key, sizeof(saved_key)) == ESP_OK && saved_key[0] != '\0';

    if (has_wifi) {
        config_store_get_wifi(ssid, sizeof(ssid), NULL, 0);
    }
    html_escape(ssid, ssid_html, sizeof(ssid_html));

    const esp_app_desc_t *app = esp_app_get_description();
    snprintf(fw_html, sizeof(fw_html),
             "<div class=\"sub\" style=\"margin-top:-8px\">Firmware %s &middot; %s %s</div>",
             app->version, app->date, app->time);

    const char *saved_hint = (has_wifi || has_key)
        ? "<div class=\"sub\" style=\"color:#0F766E\">Saved configuration found. Leave the Wi-Fi name, password, or API key empty to keep the saved value.</div>"
        : "";
    const char *req_hint = "";
    if (!has_wifi && !has_key) {
        req_hint = "<div class=\"sub\" style=\"color:#DC2626\">Wi-Fi name and API key are required on first setup.</div>";
    } else if (!has_wifi) {
        req_hint = "<div class=\"sub\" style=\"color:#DC2626\">Wi-Fi name is required on first setup.</div>";
    } else if (!has_key) {
        req_hint = "<div class=\"sub\" style=\"color:#DC2626\">API key is required on first setup.</div>";
    }
    const char *pass_ph = has_wifi ? "leave empty to keep the saved password"
                                   : "leave empty if open network";
    const char *key_ph = has_key ? "leave empty to keep the saved key" : "sk-...";

    snprintf(page, sizeof(page),
             "%s<h2>DeepSeek Balance</h2>"
             "<div class=\"sub\">The device will connect to Wi-Fi and show your balance</div>"
             "%s"
             "%s%s"
             "<form method=\"POST\" action=\"/save\">"
             "<label>Wi-Fi name (SSID)</label>"
             "<input name=\"ssid\" maxlength=\"32\" value=\"%s\" placeholder=\"leave empty to keep saved\">"
             "<label>Wi-Fi password</label>"
             "<input name=\"pass\" type=\"password\" maxlength=\"64\" placeholder=\"%s\">"
             "<label>DeepSeek API key</label>"
             "<input name=\"key\" maxlength=\"128\" placeholder=\"%s\">"
             "<button type=\"submit\">Save Configuration</button></form>"
             "<form method=\"POST\" action=\"/reset\">"
             "<button type=\"submit\" style=\"background:#DC2626;margin-top:10px\">Factory Reset</button></form>"
             "<div class=\"sub\" style=\"margin-top:16px\">The setup URL is shown at the bottom of the "
             "device screen. Factory reset clears the Wi-Fi settings and the API key.</div>"
             "<h2 style=\"margin-top:26px\">Animated GIFs (optional)</h2>"
             "<div class=\"sub\">Stored on the TF card. Each folder keeps one GIF; uploading replaces it. "
             "If a file is missing, the corresponding animation is skipped. Recommended sizes: 132x132 for "
             "the mascot GIFs, 240-360 px for the full-screen GIFs (smaller files play faster).</div>"
             "<label>Normal (idle)</label><input type=\"file\" id=\"gif-normal\" accept=\"image/gif\">"
             "<label>Balance decreased - full screen</label><input type=\"file\" id=\"gif-decrease-big\" accept=\"image/gif\">"
             "<label>Balance decreased - mascot</label><input type=\"file\" id=\"gif-decrease\" accept=\"image/gif\">"
             "<label>Balance increased - full screen</label><input type=\"file\" id=\"gif-increase-big\" accept=\"image/gif\">"
             "<label>Balance increased - mascot</label><input type=\"file\" id=\"gif-increase\" accept=\"image/gif\">"
             "<button type=\"button\" id=\"gif-upload-btn\" onclick=\"uploadGifs()\" style=\"background:#0EA5E9\">Upload selected GIFs</button>"
             "<div id=\"gif-progress-wrap\" class=\"progress\"><div id=\"gif-progress\"></div></div>"
             "<div id=\"gif-status\" class=\"sub\" style=\"margin-top:10px\"></div>"
             "<script>"
             "function uploadOne(item,onProgress){"
             "return new Promise(function(resolve,reject){"
             "const xhr=new XMLHttpRequest();"
             "xhr.open(\"POST\",\"/upload?slot=\"+encodeURIComponent(item.slot));"
             "xhr.setRequestHeader(\"Content-Type\",\"image/gif\");"
             "xhr.upload.onprogress=function(ev){if(ev.lengthComputable)onProgress(ev.loaded/ev.total);};"
             "xhr.onload=function(){if(xhr.status>=200&&xhr.status<300)resolve(xhr.responseText);"
             "else reject(new Error(xhr.responseText||(\"HTTP \"+xhr.status)));};"
             "xhr.onerror=function(){reject(new Error(\"network error\"));};"
             "xhr.send(item.file);"
             "});"
             "}"
             "async function uploadGifs(){"
             "const slots=[[\"normal\",\"Normal\"],[\"decrease-big\",\"Decrease full\"],[\"decrease\",\"Decrease mascot\"],"
             "[\"increase-big\",\"Increase full\"],[\"increase\",\"Increase mascot\"]];"
             "const status=document.getElementById(\"gif-status\");"
             "const wrap=document.getElementById(\"gif-progress-wrap\");"
             "const bar=document.getElementById(\"gif-progress\");"
             "const btn=document.getElementById(\"gif-upload-btn\");"
             "const selected=[];"
             "for(const [slot,label] of slots){"
             "const input=document.getElementById(\"gif-\"+slot);"
             "if(input&&input.files&&input.files.length)selected.push({slot:slot,label:label,file:input.files[0]});"
             "}"
             "if(!selected.length){status.textContent=\"No GIF files selected\";status.style.color=\"#64748B\";return;}"
             "btn.disabled=true;btn.textContent=\"Uploading...\";"
             "wrap.style.display=\"block\";bar.style.width=\"0%%\";status.style.color=\"#0F766E\";"
             "const results=[];let ok=0,fail=0;"
             "for(let i=0;i<selected.length;i++){"
             "const item=selected[i];"
             "status.textContent=\"Uploading \"+item.label+\" (0%%, \"+(i+1)+\"/\"+selected.length+\")\";"
             "try{"
             "await uploadOne(item,function(frac){"
             "const pct=Math.round(frac*100);"
             "const overall=((i+frac)/selected.length)*100;"
             "bar.style.width=overall.toFixed(1)+\"%%\";"
             "status.textContent=(frac>=1?\"Processing \":\"Uploading \")+item.label+\" (\"+pct+\"%%, \"+(i+1)+\"/\"+selected.length+\")\";"
             "});"
             "ok++;results.push(item.label+\": OK\");"
             "}catch(e){fail++;results.push(item.label+\": FAIL \"+(e.message||\"error\"));}"
             "bar.style.width=(((i+1)/selected.length)*100).toFixed(1)+\"%%\";"
             "}"
             "status.textContent=(fail?\"Upload finished: \"+ok+\" OK, \"+fail+\" failed. \":\"Upload complete: \"+ok+\" file(s). \")+results.join(\" | \");"
             "status.style.color=fail?\"#DC2626\":\"#0F766E\";"
             "btn.disabled=false;btn.textContent=\"Upload selected GIFs\";"
             "setTimeout(function(){wrap.style.display=\"none\";bar.style.width=\"0%%\";},900);"
             "}"
             "</script>"
             "<h2 style=\"margin-top:26px\">Firmware Update</h2>"
             "<div class=\"sub\">Upload a compiled ds-balance firmware image (.bin, max 7 MB). "
             "The device verifies the image, switches the boot partition and restarts. "
             "Do not power off while the update is running.</div>"
             "<label>Firmware image</label>"
             "<input type=\"file\" id=\"fw-file\" accept=\".bin,application/octet-stream\">"
             "<button type=\"button\" id=\"fw-upload-btn\" onclick=\"uploadFirmware()\" "
             "style=\"background:#7C3AED\">Update Firmware</button>"
             "<div id=\"fw-progress-wrap\" class=\"progress\"><div id=\"fw-progress\"></div></div>"
             "<div id=\"fw-status\" class=\"sub\" style=\"margin-top:10px\"></div>"
             "<script>"
             "function fwErrorText(xhr){try{return JSON.parse(xhr.responseText).error||xhr.responseText;}"
             "catch(e){return xhr.responseText||(\"HTTP \"+xhr.status);}}"
             "function uploadFirmware(){"
             "const input=document.getElementById(\"fw-file\");"
             "const status=document.getElementById(\"fw-status\");"
             "const wrap=document.getElementById(\"fw-progress-wrap\");"
             "const bar=document.getElementById(\"fw-progress\");"
             "const btn=document.getElementById(\"fw-upload-btn\");"
             "if(!input.files||!input.files.length){status.textContent=\"No firmware file selected\";"
             "status.style.color=\"#DC2626\";return;}"
             "const f=input.files[0];"
             "if(f.size>7*1024*1024){status.textContent=\"File is too large (max 7 MB)\";"
             "status.style.color=\"#DC2626\";return;}"
             "if(!confirm(\"Upload \"+f.name+\" (\"+Math.round(f.size/1024)+\" KB)? "
             "The device restarts after the update.\"))return;"
             "btn.disabled=true;btn.textContent=\"Updating...\";wrap.style.display=\"block\";"
             "bar.style.width=\"0%%\";status.style.color=\"#0F766E\";"
             "status.textContent=\"Uploading firmware (0%%)...\";"
             "const xhr=new XMLHttpRequest();"
             "xhr.open(\"POST\",\"/ota\");"
             "xhr.setRequestHeader(\"Content-Type\",\"application/octet-stream\");"
             "xhr.upload.onprogress=function(ev){if(ev.lengthComputable){"
             "const p=Math.round(ev.loaded/ev.total*100);bar.style.width=p+\"%%\";"
             "status.textContent=\"Uploading firmware (\"+p+\"%%)...\";}};"
             "xhr.onload=function(){if(xhr.status>=200&&xhr.status<300){bar.style.width=\"100%%\";"
             "status.style.color=\"#0F766E\";"
             "status.textContent=\"Update accepted. The device is restarting; reload this page in about 15 seconds.\";}"
             "else{status.style.color=\"#DC2626\";status.textContent=\"Update failed: \"+fwErrorText(xhr);"
             "btn.disabled=false;btn.textContent=\"Update Firmware\";wrap.style.display=\"none\";}};"
             "xhr.onerror=function(){status.style.color=\"#DC2626\";"
             "status.textContent=\"Upload failed: network error\";btn.disabled=false;"
             "btn.textContent=\"Update Firmware\";wrap.style.display=\"none\";};"
             "xhr.send(f);"
             "}"
             "</script>"
             "</div></body></html>",
             PAGE_HEAD, fw_html, saved_hint, req_hint, ssid_html, pass_ph, key_ph);
    return send_page(req, page);
}

static esp_err_t send_result(httpd_req_t *req, const char *title, const char *body)
{
    static char page[2048];
    snprintf(page, sizeof(page),
             "%s<h2>%s</h2><div class=\"sub\" style=\"font-size:15px;line-height:1.6\">%s</div>"
             "<div style=\"margin-top:16px\"><a href=\"/\">Back to setup page</a></div>"
             "</div></body></html>",
             PAGE_HEAD, title, body);
    return send_page(req, page);
}

static void post_event(app_event_t type, const char *msg)
{
    app_msg_t m = { .type = type };
    if (msg) {
        strlcpy(m.msg, msg, sizeof(m.msg));
    }
    xQueueSend(s_evt_q, &m, 0);
}

static esp_err_t save_post_handler(httpd_req_t *req)
{
    char body[512];
    int total = req->content_len;
    if (total > (int)sizeof(body) - 1) {
        total = sizeof(body) - 1;
    }
    int received = 0;
    while (received < total) {
        int r = httpd_req_recv(req, body + received, total - received);
        if (r <= 0) {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "recv failed");
            return ESP_FAIL;
        }
        received += r;
    }
    body[received] = '\0';

    char ssid[64] = {0};
    char pass[96] = {0};
    char key[160] = {0};
    form_get_field(body, "ssid", ssid, sizeof(ssid));
    form_get_field(body, "pass", pass, sizeof(pass));
    form_get_field(body, "key", key, sizeof(key));

    char saved_ssid[64] = {0};
    char saved_pass[96] = {0};
    char saved_key[160] = {0};
    bool has_wifi = config_store_has_wifi();
    bool has_key = config_store_get_api_key(saved_key, sizeof(saved_key)) == ESP_OK && saved_key[0] != '\0';
    if (has_wifi) {
        config_store_get_wifi(saved_ssid, sizeof(saved_ssid), saved_pass, sizeof(saved_pass));
    }

    char err[128];
    char final_ssid[64] = {0};
    char final_pass[96] = {0};
    bool wifi_change = false;

    /* Empty SSID: keep the saved Wi-Fi. An empty password with the same
     * saved SSID also keeps the saved password instead of switching to an
     * open network by accident. */
    if (ssid[0] == '\0') {
        if (!has_wifi) {
            snprintf(err, sizeof(err), "Wi-Fi name required on first setup");
            ESP_LOGW(TAG, "rejected: no saved Wi-Fi");
            post_event(APP_EVT_WIFI_CREDS_INVALID, err);
            return send_result(req, "Configuration rejected", err);
        }
        strlcpy(final_ssid, saved_ssid, sizeof(final_ssid));
        if (pass[0] != '\0') {
            if (!config_validate_creds(saved_ssid, pass, err, sizeof(err))) {
                ESP_LOGW(TAG, "rejected credentials: %s", err);
                post_event(APP_EVT_WIFI_CREDS_INVALID, err);
                return send_result(req, "Configuration rejected", err);
            }
            strlcpy(final_pass, pass, sizeof(final_pass));
            wifi_change = strcmp(final_pass, saved_pass) != 0;
        } else {
            strlcpy(final_pass, saved_pass, sizeof(final_pass));
        }
    } else {
        if (!config_validate_creds(ssid, pass, err, sizeof(err))) {
            ESP_LOGW(TAG, "rejected credentials: %s", err);
            post_event(APP_EVT_WIFI_CREDS_INVALID, err);
            return send_result(req, "Configuration rejected", err);
        }
        strlcpy(final_ssid, ssid, sizeof(final_ssid));
        if (pass[0] == '\0' && has_wifi && strcmp(ssid, saved_ssid) == 0) {
            strlcpy(final_pass, saved_pass, sizeof(final_pass));
        } else {
            strlcpy(final_pass, pass, sizeof(final_pass));
        }
        wifi_change = !has_wifi || strcmp(final_ssid, saved_ssid) != 0 ||
                      strcmp(final_pass, saved_pass) != 0;
    }

    trim_inplace(key);
    bool key_provided = key[0] != '\0';
    if (!key_provided && !has_key) {
        snprintf(err, sizeof(err), "API key required (at least 8 characters)");
        ESP_LOGW(TAG, "rejected api key");
        post_event(APP_EVT_WIFI_CREDS_INVALID, err);
        return send_result(req, "Configuration rejected", err);
    }
    if (key_provided) {
        if (strlen(key) < 8) {
            snprintf(err, sizeof(err), "API key required (at least 8 characters)");
            ESP_LOGW(TAG, "rejected api key");
            post_event(APP_EVT_WIFI_CREDS_INVALID, err);
            return send_result(req, "Configuration rejected", err);
        }
        if (strpbrk(key, " \t\r\n") != NULL) {
            snprintf(err, sizeof(err), "API key must not contain spaces");
            ESP_LOGW(TAG, "rejected api key (whitespace)");
            post_event(APP_EVT_WIFI_CREDS_INVALID, err);
            return send_result(req, "Configuration rejected", err);
        }
    }

    if (!wifi_change && !key_provided) {
        ESP_LOGI(TAG, "configuration unchanged (empty fields, saved values kept)");
        return send_result(req, "Configuration unchanged",
                           "No new values were submitted; the saved Wi-Fi settings and API key were kept.");
    }

    if (wifi_change) {
        config_store_set_wifi(final_ssid, final_pass);
        ESP_LOGI(TAG, "configuration stored (ssid=%s)", final_ssid);
    }
    if (key_provided) {
        config_store_set_api_key(key);
    }

    if (wifi_change) {
        post_event(APP_EVT_WIFI_CREDS_SAVED, NULL);
        return send_result(req, "Configuration saved",
                           "The device is connecting to Wi-Fi, watch the progress on its screen. "
                           "The balance refreshes automatically once connected.");
    }

    post_event(APP_EVT_BUTTON, NULL);
    return send_result(req, "Configuration saved",
                       "The API key was updated. The saved Wi-Fi settings were kept and the "
                       "balance refreshes automatically.");
}

static esp_err_t reset_post_handler(httpd_req_t *req)
{
    ESP_LOGW(TAG, "factory reset requested from the web page");
    post_event(APP_EVT_FACTORY_RESET, NULL);
    return send_result(req, "Factory reset",
                       "The stored Wi-Fi settings and API key were cleared. "
                       "The device restarts in setup mode.");
}

/* --------------------------- GIF file upload --------------------------- */

#define GIF_UPLOAD_MAX_BYTES (8 * 1024 * 1024)

static esp_err_t upload_error(httpd_req_t *req, const char *status, const char *msg)
{
    char body[160];
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    snprintf(body, sizeof(body), "{\"error\":\"%s\"}", msg);
    return httpd_resp_sendstr(req, body);
}

static bool has_gif_ext(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot != NULL && strcasecmp(dot, ".gif") == 0;
}

/* Basic structural validation: GIF header, global color table, at least one
 * image descriptor, balanced data sub-blocks and the trailer. The LZW stream
 * itself is not decoded, but truncated or non-GIF uploads are rejected. */
static bool gif_file_valid(const char *path, size_t file_size)
{
    if (file_size < 14) {
        return false;
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return false;
    }

    bool ok = false;
    unsigned char hdr[13];
    if (fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr)) {
        goto out;
    }
    if (memcmp(hdr, "GIF87a", 6) != 0 && memcmp(hdr, "GIF89a", 6) != 0) {
        goto out;
    }

    if (hdr[10] & 0x80) {
        size_t gct = 3u * (1u << ((hdr[10] & 0x07) + 1));
        if (fseek(f, (long)gct, SEEK_CUR) != 0) {
            goto out;
        }
    }

    bool image = false;
    while (true) {
        int c = fgetc(f);
        if (c == 0x3B) { /* trailer */
            ok = image;
            break;
        }
        if (c == 0x2C) { /* image descriptor */
            unsigned char d[9];
            if (fread(d, 1, sizeof(d), f) != sizeof(d)) {
                break;
            }
            if (d[8] & 0x80) {
                size_t lct = 3u * (1u << ((d[8] & 0x07) + 1));
                if (fseek(f, (long)lct, SEEK_CUR) != 0) {
                    break;
                }
            }
            if (fgetc(f) == EOF) { /* LZW minimum code size */
                break;
            }
            bool blocks_ok = true;
            while (true) {
                int n = fgetc(f);
                if (n == 0) {
                    break;
                }
                if (n < 0 || fseek(f, n, SEEK_CUR) != 0) {
                    blocks_ok = false;
                    break;
                }
            }
            if (!blocks_ok) {
                break;
            }
            image = true;
        } else if (c == 0x21) { /* extension */
            if (fgetc(f) == EOF) {
                break;
            }
            bool blocks_ok = true;
            while (true) {
                int n = fgetc(f);
                if (n == 0) {
                    break;
                }
                if (n < 0 || fseek(f, n, SEEK_CUR) != 0) {
                    blocks_ok = false;
                    break;
                }
            }
            if (!blocks_ok) {
                break;
            }
        } else {
            break;
        }
    }

out:
    fclose(f);
    return ok;
}

static bool find_first_gif(const char *dir, char *out, size_t out_size)
{
    DIR *d = opendir(dir);
    if (d == NULL) {
        return false;
    }

    bool found = false;
    struct dirent *entry;
    while ((entry = readdir(d)) != NULL) {
        if (entry->d_name[0] == '.' || !has_gif_ext(entry->d_name)) {
            continue;
        }
        char native[512];
        snprintf(native, sizeof(native), "%s/%s", dir, entry->d_name);
        struct stat st;
        if (stat(native, &st) == 0 && S_ISREG(st.st_mode)) {
            snprintf(out, out_size, "%s", native);
            found = true;
            break;
        }
    }
    closedir(d);
    return found;
}

static void delete_gifs_in_dir(const char *dir)
{
    DIR *d = opendir(dir);
    if (d == NULL) {
        return;
    }
    struct dirent *entry;
    while ((entry = readdir(d)) != NULL) {
        if (entry->d_name[0] == '.' || !has_gif_ext(entry->d_name)) {
            continue;
        }
        char path[512];
        snprintf(path, sizeof(path), "%s/%s", dir, entry->d_name);
        if (remove(path) != 0) {
            ESP_LOGW(TAG, "cannot remove %s (errno=%d)", path, errno);
        }
    }
    closedir(d);
}

static esp_err_t upload_post_handler(httpd_req_t *req)
{
    char query[64];
    char slot[24];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "slot", slot, sizeof(slot)) != ESP_OK) {
        return upload_error(req, "400 Bad Request", "missing slot");
    }
    if (!sdcard_slot_valid(slot)) {
        return upload_error(req, "400 Bad Request", "invalid slot");
    }
    if (!sdcard_mounted()) {
        /* The card may have been inserted after boot. */
        ESP_LOGW(TAG, "SD card not mounted, retrying before upload");
        sdcard_remount();
    }
    if (!sdcard_mounted()) {
        return upload_error(req, "503 Service Unavailable", "SD card not mounted");
    }
    if (req->content_len <= 0 || req->content_len > GIF_UPLOAD_MAX_BYTES) {
        return upload_error(req, "400 Bad Request", "invalid file size");
    }

    char dir[80];
    char tmp[96];
    char final[96];
    char backup[96];
    snprintf(dir, sizeof(dir), SDCARD_MOUNT_POINT "/%s", slot);
    if (mkdir(dir, 0777) != 0 && errno != EEXIST) {
        return upload_error(req, "500 Internal Server Error", "cannot create folder");
    }
    snprintf(tmp, sizeof(tmp), "%s/upload.tmp", dir);
    snprintf(final, sizeof(final), "%s/animation.gif", dir);
    snprintf(backup, sizeof(backup), "%s/.backup.gif", dir);

    /* Close the GIF files before replacing them on the card. */
    ui_gifs_suspend();
    remove(tmp);

    FILE *f = fopen(tmp, "wb");
    if (f == NULL) {
        ui_gifs_reload();
        return upload_error(req, "500 Internal Server Error", "cannot open file");
    }

    static uint8_t buf[4096];
    size_t remaining = (size_t)req->content_len;
    esp_err_t err = ESP_OK;
    unsigned timeouts = 0;
    while (remaining > 0) {
        size_t chunk = remaining > sizeof(buf) ? sizeof(buf) : remaining;
        int r = httpd_req_recv(req, (char *)buf, chunk);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            if (++timeouts >= 3) {
                ESP_LOGW(TAG, "GIF receive timeout, aborting");
                err = ESP_ERR_TIMEOUT;
                break;
            }
            continue;
        }
        timeouts = 0;
        if (r <= 0 || fwrite(buf, 1, r, f) != (size_t)r) {
            err = ESP_FAIL;
            break;
        }
        remaining -= (size_t)r;
    }

    bool flush_ok = (fflush(f) == 0);
    if (flush_ok) {
        (void)fsync(fileno(f)); /* make sure the card sees the whole file */
    }
    if (fclose(f) != 0) {
        flush_ok = false;
    }
    if (err != ESP_OK || remaining != 0 || !flush_ok) {
        remove(tmp);
        ui_gifs_reload();
        return upload_error(req, "500 Internal Server Error", "receive failed");
    }

    if (!gif_file_valid(tmp, (size_t)req->content_len)) {
        remove(tmp);
        ui_gifs_reload();
        return upload_error(req, "400 Bad Request", "not a valid GIF file");
    }

    /* Replace the slot atomically: keep the old file as a hidden backup until
     * the new file has been renamed into place. A failure restores it. */
    char existing[512] = {0};
    bool have_existing = find_first_gif(dir, existing, sizeof(existing));
    remove(backup);
    if (have_existing && rename(existing, backup) != 0) {
        remove(tmp);
        ui_gifs_reload();
        return upload_error(req, "500 Internal Server Error", "cannot replace old GIF");
    }
    delete_gifs_in_dir(dir);
    if (rename(tmp, final) != 0) {
        if (have_existing && rename(backup, existing) != 0) {
            ESP_LOGE(TAG, "cannot restore %s from %s", existing, backup);
        }
        remove(tmp);
        ui_gifs_reload();
        return upload_error(req, "500 Internal Server Error", "save failed");
    }
    if (have_existing) {
        remove(backup);
    }

    ESP_LOGI(TAG, "GIF uploaded: %s (%d bytes)", final, (int)req->content_len);
    ui_gifs_reload();

    char body[96];
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    snprintf(body, sizeof(body), "{\"result\":\"ok\",\"slot\":\"%s\"}", slot);
    return httpd_resp_sendstr(req, body);
}

/* --------------------------- firmware update --------------------------- */

#define OTA_HTTP_MAX_BYTES OTA_IMAGE_MAX_BYTES

static esp_err_t ota_failed(httpd_req_t *req, esp_err_t err, const char *detail)
{
    ota_apply_abort();
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    ESP_LOGE(TAG, "firmware update failed: %s (%s)", detail, esp_err_to_name(err));
    ui_ota_status("Update failed.\nRestarting...");
    ota_schedule_failure_restart(4000);

    char msg[128];
    snprintf(msg, sizeof(msg), "%s (%s)", detail, esp_err_to_name(err));
    return upload_error(req, "500 Internal Server Error", msg);
}

static esp_err_t ota_post_handler(httpd_req_t *req)
{
    if (ota_apply_in_progress()) {
        return upload_error(req, "409 Conflict", "update already in progress");
    }
    if (req->content_len <= 0 || req->content_len > OTA_HTTP_MAX_BYTES) {
        return upload_error(req, "400 Bad Request", "invalid firmware size");
    }

    ESP_LOGW(TAG, "firmware upload started: %d bytes", (int)req->content_len);
    ui_show_ota();
    ui_ota_status("Preparing update...");

    /* Power save adds up to a DTIM interval of latency per burst; disable it
     * while streaming the image, and restore it if the update fails. */
    esp_err_t ps_err = esp_wifi_set_ps(WIFI_PS_NONE);
    if (ps_err != ESP_OK) {
        ESP_LOGW(TAG, "cannot disable Wi-Fi power save: %s", esp_err_to_name(ps_err));
    }

    esp_err_t err = ota_apply_begin((size_t)req->content_len);
    if (err != ESP_OK) {
        return ota_failed(req, err, "cannot start firmware update");
    }

    static uint8_t buf[16384];
    size_t total = (size_t)req->content_len;
    size_t remaining = total;
    bool first_chunk = true;
    unsigned last_pct = 0;
    unsigned timeouts = 0;

    ESP_LOGI(TAG, "OTA receiving %u bytes", (unsigned)total);
    while (remaining > 0) {
        size_t chunk = remaining > sizeof(buf) ? sizeof(buf) : remaining;
        int r = httpd_req_recv(req, (char *)buf, chunk);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            if (++timeouts >= 3) {
                ESP_LOGW(TAG, "OTA receive timeout after %u/%u bytes",
                         (unsigned)(total - remaining), (unsigned)total);
                err = ESP_ERR_TIMEOUT;
                break;
            }
            ESP_LOGW(TAG, "OTA receive timeout %u/3, still waiting", timeouts);
            continue;
        }
        timeouts = 0;
        if (r <= 0) {
            ESP_LOGW(TAG, "OTA receive failed at %u/%u: %d",
                     (unsigned)(total - remaining), (unsigned)total, r);
            err = ESP_FAIL;
            break;
        }
        /* ESP32 firmware images start with the 0xE9 magic byte. */
        if (first_chunk) {
            first_chunk = false;
            if (buf[0] != 0xE9) {
                ESP_LOGW(TAG, "OTA rejected: first byte 0x%02x", buf[0]);
                err = ESP_ERR_INVALID_ARG;
                break;
            }
        }
        err = ota_apply_write(buf, (size_t)r);
        if (err != ESP_OK) {
            break;
        }
        remaining -= (size_t)r;

        unsigned pct = (unsigned)(((total - remaining) * 100) / total);
        if (pct >= last_pct + 5 || remaining == 0) {
            last_pct = pct;
            ESP_LOGI(TAG, "OTA progress: %u%% (%u/%u)", pct,
                     (unsigned)(total - remaining), (unsigned)total);
            ui_ota_status("Writing firmware...\n%u%%", pct);
        }
    }

    if (err != ESP_OK || remaining != 0) {
        return ota_failed(req, err != ESP_OK ? err : ESP_ERR_INVALID_SIZE, "firmware upload failed");
    }

    ui_ota_status("Verifying firmware...");
    err = ota_apply_finish();
    if (err != ESP_OK) {
        return ota_failed(req, err, "firmware image rejected");
    }

    ui_ota_status("Update complete.\nRestarting...");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t sent = httpd_resp_sendstr(req, "{\"result\":\"ok\"}");
    ota_schedule_restart(1500);
    return sent;
}

/* Any unknown path (captive portal probes, favicon, ...) redirects to the
 * configuration page, which triggers the "sign in to network" popup on
 * Android/iOS. */
static esp_err_t captive_redirect_handler(httpd_req_t *req, httpd_err_code_t err)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "/");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

esp_err_t webserver_start(QueueHandle_t event_queue)
{
    s_evt_q = event_queue;

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 8192;
    cfg.max_uri_handlers = 8;
    cfg.lru_purge_enable = true;

    ESP_ERROR_CHECK(httpd_start(&s_server, &cfg));

    const httpd_uri_t uri_root = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = root_get_handler,
        .user_ctx = NULL,
    };
    const httpd_uri_t uri_save = {
        .uri = "/save",
        .method = HTTP_POST,
        .handler = save_post_handler,
        .user_ctx = NULL,
    };
    const httpd_uri_t uri_reset = {
        .uri = "/reset",
        .method = HTTP_POST,
        .handler = reset_post_handler,
        .user_ctx = NULL,
    };
    const httpd_uri_t uri_upload = {
        .uri = "/upload",
        .method = HTTP_POST,
        .handler = upload_post_handler,
        .user_ctx = NULL,
    };
    const httpd_uri_t uri_ota = {
        .uri = "/ota",
        .method = HTTP_POST,
        .handler = ota_post_handler,
        .user_ctx = NULL,
    };
    ESP_ERROR_CHECK(httpd_register_uri_handler(s_server, &uri_root));
    ESP_ERROR_CHECK(httpd_register_uri_handler(s_server, &uri_save));
    ESP_ERROR_CHECK(httpd_register_uri_handler(s_server, &uri_reset));
    ESP_ERROR_CHECK(httpd_register_uri_handler(s_server, &uri_upload));
    ESP_ERROR_CHECK(httpd_register_uri_handler(s_server, &uri_ota));
    ESP_ERROR_CHECK(httpd_register_err_handler(s_server, HTTPD_404_NOT_FOUND, captive_redirect_handler));

    ESP_LOGI(TAG, "web server started");
    return ESP_OK;
}

/* --------------------------- captive portal DNS --------------------------- */

static volatile bool s_dns_run;
static int s_dns_sock = -1;
static TaskHandle_t s_dns_task;
static uint32_t s_dns_ip;

static void dns_task(void *arg)
{
    struct sockaddr_in bind_addr = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = htonl(INADDR_ANY),
        .sin_port = htons(53),
    };

    s_dns_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s_dns_sock < 0) {
        ESP_LOGE(TAG, "dns socket failed: %d", errno);
        s_dns_task = NULL;
        vTaskDelete(NULL);
        return;
    }
    if (bind(s_dns_sock, (struct sockaddr *)&bind_addr, sizeof(bind_addr)) < 0) {
        ESP_LOGE(TAG, "dns bind failed: %d", errno);
        close(s_dns_sock);
        s_dns_sock = -1;
        s_dns_task = NULL;
        vTaskDelete(NULL);
        return;
    }
    struct timeval tv = { .tv_sec = 0, .tv_usec = 500 * 1000 };
    setsockopt(s_dns_sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ESP_LOGI(TAG, "captive portal dns started");

    /* Keep the packet buffers off the task stack: the DNS task runs with a
     * modest stack and the S3 port uses more of it than the S2 did. */
    static uint8_t req[512];
    static uint8_t resp[640];

    while (s_dns_run) {
        struct sockaddr_storage src;
        socklen_t slen = sizeof(src);
        int len = recvfrom(s_dns_sock, req, sizeof(req), 0, (struct sockaddr *)&src, &slen);
        if (len < 12) {
            continue;
        }

        /* parse the question section: skip labels, then qtype/qclass */
        int p = 12;
        while (p < len && req[p] != 0) {
            if ((req[p] & 0xC0) != 0) { /* compression not expected in a question */
                p = len;
                break;
            }
            p += req[p] + 1;
        }
        if (p + 5 > len) {
            continue;
        }
        uint16_t qtype = (uint16_t)((req[p + 1] << 8) | req[p + 2]);
        int question_end = p + 5;

        uint8_t answer[16] = {
            0xC0, 0x0C,             /* name pointer to the question */
            0x00, 0x01,             /* type A */
            0x00, 0x01,             /* class IN */
            0x00, 0x00, 0x00, 0x3C, /* ttl 60s */
            0x00, 0x04,             /* rdlength */
            0, 0, 0, 0,             /* ip placeholder */
        };
        int answer_len = (qtype == 1) ? (int)sizeof(answer) : 0;
        if (question_end + answer_len > (int)sizeof(resp)) {
            continue; /* cannot happen for valid queries, defensive */
        }

        memcpy(resp, req, question_end);
        resp[2] = 0x81; /* QR=1, RD=1 */
        resp[3] = 0x80; /* RA=1, RCODE=0 */
        resp[6] = 0; resp[7] = 0;
        resp[8] = 0; resp[9] = 0;
        resp[10] = 0; resp[11] = 0;

        if (answer_len > 0) {
            resp[7] = 1;
            memcpy(answer + 12, &s_dns_ip, 4);
            memcpy(resp + question_end, answer, answer_len);
        }

        sendto(s_dns_sock, resp, question_end + answer_len, 0, (struct sockaddr *)&src, slen);
    }

    close(s_dns_sock);
    s_dns_sock = -1;
    s_dns_task = NULL;
    ESP_LOGI(TAG, "captive portal dns stopped");
    vTaskDelete(NULL);
}

esp_err_t captive_portal_start(const char *ap_ip)
{
    if (s_dns_task != NULL) {
        return ESP_OK;
    }
    s_dns_ip = inet_addr(ap_ip);
    s_dns_run = true;
    xTaskCreate(dns_task, "captive_dns", 4096, NULL, 5, &s_dns_task);
    return ESP_OK;
}

void captive_portal_stop(void)
{
    if (s_dns_task == NULL) {
        return;
    }
    s_dns_run = false;
    while (s_dns_sock >= 0) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}
