#include "http_server.h"
#include "app_launcher.h"
#include "autoload.h"
#include "common.h"
#include "config.h"
#include "elf_sender.h"
#include "json_util.h"
#include "logger.h"
#include "media_shortcut.h"
#include "presets.h"
#include "proc_manager.h"
#include "scanner.h"
#include "sequence.h"
#include "web_assets.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define MAX_REQ_BODY (64 * 1024)

static volatile int g_server_stop = 0;
static int          g_listen_fd   = -1;

static void request_old_instance_shutdown(int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return;
    struct timeval tv = { 1, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
        const char *req =
            "POST /api/shutdown HTTP/1.1\r\n"
            "Host: 127.0.0.1\r\n"
            "Content-Length: 0\r\n"
            "Connection: close\r\n\r\n";
        (void)send(fd, req, strlen(req), 0);
        char tmp[128];
        (void)recv(fd, tmp, sizeof(tmp), 0);
    }
    close(fd);
}

void http_server_get_local_ip(char *out, size_t cap) {
    strlcpy_s(out, "127.0.0.1", cap);
    struct ifaddrs *ifaddr = NULL;
    if (getifaddrs(&ifaddr) == 0 && ifaddr) {
        for (struct ifaddrs *ifa = ifaddr; ifa != NULL; ifa = ifa->ifa_next) {
            if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
            struct sockaddr_in *sin = (struct sockaddr_in *)ifa->ifa_addr;
            char ip[INET_ADDRSTRLEN] = {0};
            inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof(ip));
            if (strncmp(ip, "127.", 4) != 0 && strncmp(ip, "0.", 2) != 0 && strncmp(ip, "169.254.", 8) != 0) {
                strlcpy_s(out, ip, cap);
                break;
            }
        }
        freeifaddrs(ifaddr);
    }
}

static void send_all(int fd, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    size_t sent = 0;
    while (sent < len) {
        ssize_t w = send(fd, p + sent, len - sent, 0);
        if (w <= 0) break;
        sent += (size_t)w;
    }
}

static void send_response(int fd, int status, const char *status_text,
                          const char *content_type, const char *extra_headers,
                          const void *body, size_t body_len) {
    char hdr[1024];
    int n = snprintf(hdr, sizeof(hdr),
                     "HTTP/1.1 %d %s\r\n"
                     "Content-Type: %s\r\n"
                     "Content-Length: %zu\r\n"
                     "Access-Control-Allow-Origin: *\r\n"
                     "Access-Control-Allow-Methods: GET, POST, PUT, DELETE, OPTIONS\r\n"
                     "Access-Control-Allow-Headers: Content-Type\r\n"
                     "Connection: close\r\n"
                     "%s\r\n",
                     status, status_text, content_type, body_len,
                     extra_headers ? extra_headers : "");
    if (n > 0) send_all(fd, hdr, (size_t)n);
    if (body && body_len > 0) send_all(fd, body, body_len);
}

static void send_json(int fd, int status, const char *json) {
    const char *st = (status == 200) ? "OK" :
                     (status == 400) ? "Bad Request" :
                     (status == 404) ? "Not Found" :
                     (status == 409) ? "Conflict" : "Internal Server Error";
    send_response(fd, status, st, "application/json; charset=utf-8",
                  "Cache-Control: no-store\r\n", json, strlen(json));
}

static void send_json_error(int fd, int status, const char *msg) {
    strbuf_t sb;
    sb_init(&sb, 128);
    sb_append(&sb, "{\"ok\":false,\"detail\":");
    sb_append_json_str(&sb, msg);
    sb_append(&sb, "}");
    send_json(fd, status, sb.data);
    sb_free(&sb);
}

static void url_decode(const char *src, char *dst, size_t cap) {
    size_t j = 0;
    for (size_t i = 0; src[i] && j + 1 < cap; ++i) {
        if (src[i] == '%' && isxdigit((unsigned char)src[i + 1]) && isxdigit((unsigned char)src[i + 2])) {
            char hex[3] = { src[i + 1], src[i + 2], '\0' };
            dst[j++] = (char)strtol(hex, NULL, 16);
            i += 2;
        } else if (src[i] == '+') {
            dst[j++] = ' ';
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = '\0';
}

static bool query_get(const char *query, const char *key, char *out, size_t cap) {
    if (!query || !key || !out || cap == 0) return false;
    out[0] = '\0';
    size_t kl = strlen(key);
    const char *p = query;
    while (*p) {
        const char *amp = strchr(p, '&');
        size_t seg_len = amp ? (size_t)(amp - p) : strlen(p);
        if (seg_len > kl && strncmp(p, key, kl) == 0 && p[kl] == '=') {
            char raw[MAX_PATH_LEN];
            size_t vlen = seg_len - kl - 1;
            if (vlen >= sizeof(raw)) vlen = sizeof(raw) - 1;
            memcpy(raw, p + kl + 1, vlen);
            raw[vlen] = '\0';
            url_decode(raw, out, cap);
            return true;
        }
        if (!amp) break;
        p = amp + 1;
    }
    return false;
}

static bool serve_embedded_asset(int fd, const char *path) {
    for (size_t i = 0; i < WEB_ASSET_COUNT; ++i) {
        if (strcmp(WEB_ASSETS[i].route, path) == 0) {
            char extra[256] = "";
            if (WEB_ASSETS[i].gzipped) {
                strlcpy_s(extra, "Content-Encoding: gzip\r\n", sizeof(extra));
            }
            if (strcmp(path, "/") == 0) {
                strncat(extra, "Cache-Control: no-store, no-cache, must-revalidate\r\n",
                        sizeof(extra) - strlen(extra) - 1);
            } else if (strcmp(path, "/sw.js") == 0) {
                strncat(extra, "Service-Worker-Allowed: /\r\nCache-Control: no-store, no-cache\r\n",
                        sizeof(extra) - strlen(extra) - 1);
            } else if (strcmp(path, "/manifest.json") == 0) {
                strncat(extra, "Cache-Control: no-cache\r\n", sizeof(extra) - strlen(extra) - 1);
            } else if (strncmp(path, "/static/icons/", 14) == 0 || strcmp(path, "/icon0.png") == 0) {
                strncat(extra, "Cache-Control: public, max-age=86400\r\n", sizeof(extra) - strlen(extra) - 1);
            }
            send_response(fd, 200, "OK", WEB_ASSETS[i].mime, extra,
                          WEB_ASSETS[i].data, WEB_ASSETS[i].len);
            return true;
        }
    }
    return false;
}

static bool sanitize_title_id(const char *src, char *dst, size_t cap) {
    if (!src || !src[0] || !dst || cap < 2) return false;
    size_t j = 0;
    for (size_t i = 0; src[i] && j + 1 < cap; ++i) {
        unsigned char c = (unsigned char)src[i];
        if (isalnum(c) || c == '_' || c == '-') {
            dst[j++] = (char)toupper(c);
        }
    }
    dst[j] = '\0';
    return j >= 4 && j <= 24;
}

static bool decode_chunked_body(const uint8_t *in, size_t in_len, uint8_t **out_buf, size_t *out_len) {
    uint8_t *res = (uint8_t *)malloc(in_len + 1);
    if (!res) return false;
    size_t pos = 0, w = 0;
    while (pos < in_len) {
        size_t line_end = pos;
        while (line_end + 1 < in_len && !(in[line_end] == '\r' && in[line_end + 1] == '\n')) {
            line_end++;
        }
        if (line_end + 1 >= in_len) break;
        char hex[32];
        size_t hl = line_end - pos;
        if (hl >= sizeof(hex)) hl = sizeof(hex) - 1;
        memcpy(hex, in + pos, hl);
        hex[hl] = '\0';
        unsigned long chunk_sz = strtoul(hex, NULL, 16);
        pos = line_end + 2;
        if (chunk_sz == 0) break;
        if (pos + chunk_sz > in_len) chunk_sz = in_len - pos;
        memcpy(res + w, in + pos, chunk_sz);
        w += chunk_sz;
        pos += chunk_sz;
        if (pos + 1 < in_len && in[pos] == '\r' && in[pos + 1] == '\n') pos += 2;
    }
    res[w] = '\0';
    *out_buf = res;
    *out_len = w;
    return true;
}

static bool smp_http_fetch(int smp_port, int timeout_sec,
                           const char *method, const char *req_path, const char *req_body,
                           int *out_status, char *out_ct, size_t out_ct_cap,
                           uint8_t **out_body, size_t *out_len) {
    if (out_status) *out_status = 0;
    if (out_ct && out_ct_cap) strlcpy_s(out_ct, "application/octet-stream", out_ct_cap);
    if (out_body) *out_body = NULL;
    if (out_len) *out_len = 0;

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;

    if (timeout_sec < 1) timeout_sec = 3;
    if (timeout_sec > 15) timeout_sec = 15;
    struct timeval tv = { timeout_sec, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)smp_port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(fd);
        return false;
    }

    size_t blen = req_body ? strlen(req_body) : 0;
    char req_hdr[1024];
    int n = 0;
    if (blen > 0) {
        n = snprintf(req_hdr, sizeof(req_hdr),
                     "%s %s HTTP/1.1\r\n"
                     "Host: 127.0.0.1:%d\r\n"
                     "Content-Type: application/json\r\n"
                     "Content-Length: %zu\r\n"
                     "Connection: close\r\n\r\n",
                     method, req_path, smp_port, blen);
    } else {
        n = snprintf(req_hdr, sizeof(req_hdr),
                     "%s %s HTTP/1.1\r\n"
                     "Host: 127.0.0.1:%d\r\n"
                     "Connection: close\r\n\r\n",
                     method, req_path, smp_port);
    }
    if (n <= 0) {
        close(fd);
        return false;
    }
    send_all(fd, req_hdr, (size_t)n);
    if (blen > 0) send_all(fd, req_body, blen);

    size_t cap = 16384;
    size_t used = 0;
    const size_t max_resp = 1024 * 1024;
    uint8_t *raw = (uint8_t *)malloc(cap);
    if (!raw) {
        close(fd);
        return false;
    }

    for (;;) {
        if (used + 8192 + 1 > cap) {
            if (cap >= max_resp) break;
            size_t ncap = cap * 2;
            if (ncap > max_resp) ncap = max_resp;
            uint8_t *nr = (uint8_t *)realloc(raw, ncap);
            if (!nr) break;
            raw = nr;
            cap = ncap;
        }
        size_t avail = cap - used - 1;
        if (avail == 0) break;
        ssize_t r = recv(fd, raw + used, avail, 0);
        if (r <= 0) break;
        used += (size_t)r;
    }
    close(fd);
    raw[used] = '\0';

    /* Locate header/body separator */
    uint8_t *sep = NULL;
    for (size_t i = 0; i + 3 < used; ++i) {
        if (raw[i] == '\r' && raw[i + 1] == '\n' && raw[i + 2] == '\r' && raw[i + 3] == '\n') {
            sep = raw + i;
            break;
        }
    }
    if (!sep) {
        free(raw);
        return false;
    }

    int status = 0;
    sscanf((const char *)raw, "HTTP/%*d.%*d %d", &status);
    if (out_status) *out_status = status;

    bool is_chunked = false;
    for (char *line = (char *)raw; line < (char *)sep; ) {
        char *eol = strstr(line, "\r\n");
        if (!eol || eol > (char *)sep) break;
        if (strncasecmp(line, "Content-Type:", 13) == 0 && out_ct && out_ct_cap) {
            const char *v = line + 13;
            while (v < eol && (*v == ' ' || *v == '\t')) v++;
            size_t vl = (size_t)(eol - v);
            if (vl >= out_ct_cap) vl = out_ct_cap - 1;
            memcpy(out_ct, v, vl);
            out_ct[vl] = '\0';
        } else if (strncasecmp(line, "Transfer-Encoding:", 18) == 0) {
            if (strstr(line, "chunked") && strstr(line, "chunked") < eol) {
                is_chunked = true;
            }
        }
        line = eol + 2;
    }

    size_t hdr_len = (size_t)(sep - raw) + 4;
    size_t body_len = used - hdr_len;
    uint8_t *final_body = NULL;
    size_t final_len = 0;

    if (is_chunked) {
        if (!decode_chunked_body(raw + hdr_len, body_len, &final_body, &final_len)) {
            free(raw);
            return false;
        }
        free(raw);
    } else {
        /* Shift in-place to avoid allocating a second copy of 400KB+ game cover PNGs */
        if (body_len > 0) memmove(raw, raw + hdr_len, body_len);
        raw[body_len] = '\0';
        final_body = raw;
        final_len = body_len;
    }

    if (out_body) *out_body = final_body;
    else free(final_body);
    if (out_len) *out_len = final_len;
    return status >= 200 && status < 300;
}

static void handle_request(int fd, const char *method, const char *full_path, const char *body) {
    char path[512];
    char query[512] = "";
    const char *q = strchr(full_path, '?');
    if (q) {
        size_t pl = (size_t)(q - full_path);
        if (pl >= sizeof(path)) pl = sizeof(path) - 1;
        memcpy(path, full_path, pl);
        path[pl] = '\0';
        strlcpy_s(query, q + 1, sizeof(query));
    } else {
        strlcpy_s(path, full_path, sizeof(path));
    }

    if (strcmp(method, "OPTIONS") == 0) {
        send_response(fd, 204, "No Content", "text/plain", NULL, NULL, 0);
        return;
    }

    /* Static embedded PWA assets */
    if (strcmp(method, "GET") == 0 && serve_embedded_asset(fd, path)) {
        return;
    }

    /* Full config + presets + sequence state */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/config") == 0) {
        app_config_t cfg;
        config_get(&cfg);
        char ip[64];
        http_server_get_local_ip(ip, sizeof(ip));
        strbuf_t sb;
        sb_init(&sb, 2048);
        sb_append(&sb, "{\"settings\":");
        config_to_json(&cfg, &sb);
        sb_append(&sb, ",\"ps5_ip\":");
        sb_append_json_str(&sb, ip);
        sb_append(&sb, ",\"data_root\":");
        sb_append_json_str(&sb, plug_data_root());
        sb_append(&sb, ",\"presets\":");
        presets_list_to_json(&sb);
        sb_append(&sb, ",\"sequence\":");
        sequence_status_to_json(&sb);
        sb_append(&sb, "}");
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    /* Update settings */
    if (strcmp(method, "PUT") == 0 && strcmp(path, "/api/settings") == 0) {
        app_config_t cfg;
        if (!config_update_from_json(body, &cfg)) {
            send_json_error(fd, 400, "Invalid settings JSON");
            return;
        }
        strbuf_t sb;
        sb_init(&sb, 256);
        sb_append(&sb, "{\"ok\":true,\"settings\":");
        config_to_json(&cfg, &sb);
        sb_append(&sb, "}");
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    /* /data Folder Browser */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/fs/browse") == 0) {
        char dir[MAX_PATH_LEN] = "";
        query_get(query, "dir", dir, sizeof(dir));
        strbuf_t sb;
        sb_init(&sb, 2048);
        if (!scanner_browse_dir_json(dir, &sb)) {
            sb_free(&sb);
            send_json_error(fd, 400, "Unable to browse requested /data directory");
            return;
        }
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    /* Payload Scanner */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/payloads") == 0) {
        app_config_t cfg;
        config_get(&cfg);
        char dir[MAX_PATH_LEN] = "";
        if (!query_get(query, "dir", dir, sizeof(dir)) || !dir[0]) {
            strlcpy_s(dir, cfg.default_scan_dir, sizeof(dir));
        }

        strbuf_t sb;
        sb_init(&sb, 1024);
        scanner_list_payloads_json(dir, &sb);
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    /* Presets create / import */
    if (strcmp(method, "POST") == 0 && (strcmp(path, "/api/presets") == 0 || strcmp(path, "/api/presets/import") == 0)) {
        game_preset_t p;
        char err[256] = "";
        if (!preset_save_from_json(NULL, body, &p, err, sizeof(err))) {
            send_json_error(fd, 400, err);
            return;
        }
        strbuf_t sb;
        sb_init(&sb, 1024);
        sb_append(&sb, "{\"ok\":true,\"preset\":");
        preset_to_json(&p, &sb);
        sb_append(&sb, "}");
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    /* Preset by ID: /api/presets/<id> and /api/presets/<id>/export */
    if (strncmp(path, "/api/presets/", 13) == 0) {
        char id_part[128];
        strlcpy_s(id_part, path + 13, sizeof(id_part));
        char *slash = strchr(id_part, '/');
        bool is_export = false;
        if (slash) {
            if (strcmp(slash, "/export") == 0) {
                is_export = true;
                *slash = '\0';
            } else {
                send_json_error(fd, 404, "Unknown preset action");
                return;
            }
        }
        char decoded_id[64];
        url_decode(id_part, decoded_id, sizeof(decoded_id));

        if (strcmp(method, "GET") == 0 && is_export) {
            strbuf_t sb;
            sb_init(&sb, 1024);
            if (!preset_export_text(decoded_id, &sb)) {
                sb_free(&sb);
                send_json_error(fd, 404, "Preset not found");
                return;
            }
            char safe_id[64];
            preset_sanitize_id(decoded_id, safe_id, sizeof(safe_id));
            char hdr[160];
            snprintf(hdr, sizeof(hdr), "Content-Disposition: attachment; filename=\"%s.json\"\r\n", safe_id);
            send_response(fd, 200, "OK", "application/json; charset=utf-8", hdr, sb.data, sb.len);
            sb_free(&sb);
            return;
        }

        if (strcmp(method, "PUT") == 0 && !is_export) {
            game_preset_t p;
            char err[256] = "";
            if (!preset_save_from_json(decoded_id, body, &p, err, sizeof(err))) {
                send_json_error(fd, 400, err);
                return;
            }
            strbuf_t sb;
            sb_init(&sb, 1024);
            sb_append(&sb, "{\"ok\":true,\"preset\":");
            preset_to_json(&p, &sb);
            sb_append(&sb, "}");
            send_json(fd, 200, sb.data);
            sb_free(&sb);
            return;
        }

        if (strcmp(method, "DELETE") == 0 && !is_export) {
            if (!preset_delete_by_id(decoded_id)) {
                send_json_error(fd, 404, "Preset not found");
                return;
            }
            send_json(fd, 200, "{\"ok\":true}");
            return;
        }
    }

    /* Loopback diagnostics: test 127.0.0.1:9021 + ShadowMountPlus 127.0.0.1:10101 */
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/ps5/test") == 0) {
        app_config_t cfg;
        config_get(&cfg);
        int elapsed_ms = 0;
        char elf_msg[256] = "";
        char smp_msg[256] = "";
        bool elf_ok = elf_ping_loopback(cfg.elfldr_port, 3, &elapsed_ms, elf_msg, sizeof(elf_msg));
        bool smp_ok = smp_ping_loopback(cfg.smp_port, 2, smp_msg, sizeof(smp_msg));

        logger_log(elf_ok ? "success" : "warn", "ping", "%s", elf_msg);
        logger_log(smp_ok ? "success" : "info", "smp", "%s", smp_msg);

        strbuf_t sb;
        sb_init(&sb, 512);
        char num[64];
        snprintf(num, sizeof(num), "{\"ok\":%s,\"elapsed_ms\":%d,\"message\":", elf_ok ? "true" : "false", elapsed_ms);
        sb_append(&sb, num);
        sb_append_json_str(&sb, elf_msg);
        sb_append(&sb, ",\"smp\":{\"ok\":");
        sb_append(&sb, smp_ok ? "true" : "false");
        sb_append(&sb, ",\"message\":");
        sb_append_json_str(&sb, smp_msg);
        sb_append(&sb, "}}");
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    /* ShadowMountPlus Game Library Proxy (avoids CORS / separate port on PS5 WebView & phones) */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/smp/games") == 0) {
        app_config_t cfg;
        config_get(&cfg);
        int status = 0;
        char ct[128] = "";
        uint8_t *resp_body = NULL;
        size_t resp_len = 0;
        if (smp_http_fetch(cfg.smp_port, 3, "POST", "/api/v1/games", "{\"include_size\":false}",
                           &status, ct, sizeof(ct), &resp_body, &resp_len) && resp_body && resp_len > 0) {
            send_response(fd, 200, "OK", "application/json; charset=utf-8",
                          "Cache-Control: no-store\r\n", resp_body, resp_len);
            free(resp_body);
        } else {
            free(resp_body);
            send_json(fd, 200, "{\"status\":1,\"offline\":true,\"games\":[]}");
        }
        return;
    }

    /* ShadowMountPlus Game Cover Icon Proxy */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/smp/icon") == 0) {
        char raw_tid[64] = "";
        char tid[32] = "";
        if (!query_get(query, "title_id", raw_tid, sizeof(raw_tid)) ||
            !sanitize_title_id(raw_tid, tid, sizeof(tid))) {
            send_json_error(fd, 400, "Invalid title_id");
            return;
        }
        app_config_t cfg;
        config_get(&cfg);
        char req_p[128];
        snprintf(req_p, sizeof(req_p), "/api/v1/games/icon?title_id=%s", tid);
        int status = 0;
        char ct[128] = "";
        uint8_t *img = NULL;
        size_t img_len = 0;
        if (smp_http_fetch(cfg.smp_port, 3, "GET", req_p, NULL,
                           &status, ct, sizeof(ct), &img, &img_len) && img && img_len > 0) {
            send_response(fd, 200, "OK", ct[0] ? ct : "image/png",
                          "Cache-Control: public, max-age=86400\r\n", img, img_len);
            free(img);
        } else {
            free(img);
            send_response(fd, 404, "Not Found", "text/plain", NULL, "Icon not found", 14);
        }
        return;
    }

    /* Re-install / refresh PS5 Media-tab web app tile */
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/ps5/install-shortcut") == 0) {
        app_config_t cfg;
        config_get(&cfg);
        char msg[256] = "";
        bool ok = media_shortcut_install(cfg.http_port, true, msg, sizeof(msg));
        strbuf_t sb;
        sb_init(&sb, 384);
        sb_append(&sb, "{\"ok\":");
        sb_append(&sb, ok ? "true" : "false");
        sb_append(&sb, ",\"title_id\":");
        sb_append_json_str(&sb, PLUG_SHORTCUT_TITLE_ID);
        sb_append(&sb, ",\"message\":");
        sb_append_json_str(&sb, msg);
        sb_append(&sb, "}");
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    /* Direct Native Game Launch Test */
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/ps5/launch-title") == 0) {
        jval_t *root = jval_parse(body);
        const char *tid = jval_str(jval_get(root, "title_id"), "");
        bool smp_pre = jval_bool(jval_get(root, "smp_premount"), true);
        if (!tid[0]) {
            jval_free(root);
            send_json_error(fd, 400, "title_id is required");
            return;
        }
        char tid_copy[32];
        strlcpy_s(tid_copy, tid, sizeof(tid_copy));
        jval_free(root);

        app_config_t cfg;
        config_get(&cfg);
        launch_result_t lres;
        app_launcher_launch(tid_copy, smp_pre, cfg.smp_port, cfg.http_timeout_sec, &lres);
        logger_log(lres.ok ? "success" : "error", "launch", "%s", lres.message);

        strbuf_t sb;
        sb_init(&sb, 512);
        char num[128];
        sb_append(&sb, "{\"ok\":");
        sb_append(&sb, lres.ok ? "true" : "false");
        sb_append(&sb, ",\"smp_mounted\":");
        sb_append(&sb, lres.smp_mounted ? "true" : "false");
        sb_append(&sb, ",\"strategy\":");
        sb_append_json_str(&sb, lres.strategy);
        snprintf(num, sizeof(num), ",\"app_id\":%u,\"error_code\":%u,\"message\":", lres.app_id, lres.error_code);
        sb_append(&sb, num);
        sb_append_json_str(&sb, lres.message);
        sb_append(&sb, "}");
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    /* Single Payload Send */
    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/payload/send") == 0) {
        jval_t *root = jval_parse(body);
        const char *fp = jval_str(jval_get(root, "path"), "");
        if (!fp[0]) fp = jval_str(jval_get(root, "file"), "");
        if (!fp[0]) {
            jval_free(root);
            send_json_error(fd, 400, "path is required");
            return;
        }
        char path_copy[MAX_PATH_LEN];
        strlcpy_s(path_copy, fp, sizeof(path_copy));
        jval_free(root);

        app_config_t cfg;
        config_get(&cfg);
        logger_log("info", "tcp", "Manual send: %s -> 127.0.0.1:%d", path_copy, cfg.elfldr_port);
        elf_send_result_t res;
        elf_send_loopback(path_copy, cfg.elfldr_port, cfg.tcp_timeout_sec, &res);
        if (res.ok) {
            logger_log("success", "tcp", "Manual send OK: %s (%llu bytes in %d ms)",
                       path_copy, (unsigned long long)res.bytes_sent, res.elapsed_ms);
        } else {
            logger_log("error", "tcp", "Manual send FAILED: %s", res.error);
        }

        strbuf_t sb;
        sb_init(&sb, 512);
        char num[128];
        sb_append(&sb, "{\"ok\":");
        sb_append(&sb, res.ok ? "true" : "false");
        snprintf(num, sizeof(num), ",\"bytes_sent\":%llu,\"total_bytes\":%llu,\"elapsed_ms\":%d,\"error\":",
                 (unsigned long long)res.bytes_sent, (unsigned long long)res.total_bytes, res.elapsed_ms);
        sb_append(&sb, num);
        sb_append_json_str(&sb, res.error);
        sb_append(&sb, "}");
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    /* Sequence endpoints */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/sequence/status") == 0) {
        strbuf_t sb;
        sb_init(&sb, 1024);
        sequence_status_to_json(&sb);
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/sequence/start") == 0) {
        jval_t *root = jval_parse(body);
        const char *pid = jval_str(jval_get(root, "preset_id"), "");
        if (!pid[0]) pid = jval_str(jval_get(root, "profile_id"), "");
        char pid_copy[64];
        strlcpy_s(pid_copy, pid, sizeof(pid_copy));
        jval_free(root);

        char err[256] = "";
        if (!sequence_start(pid_copy, err, sizeof(err))) {
            send_json_error(fd, 409, err);
            return;
        }
        strbuf_t sb;
        sb_init(&sb, 1024);
        sequence_status_to_json(&sb);
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/sequence/pause") == 0) {
        sequence_pause();
        strbuf_t sb;
        sb_init(&sb, 1024);
        sequence_status_to_json(&sb);
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/sequence/resume") == 0) {
        sequence_resume();
        strbuf_t sb;
        sb_init(&sb, 1024);
        sequence_status_to_json(&sb);
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/sequence/add-time") == 0) {
        jval_t *root = jval_parse(body);
        int secs = (int)jval_int(jval_get(root, "seconds"), 10);
        jval_free(root);
        sequence_add_time(secs);
        strbuf_t sb;
        sb_init(&sb, 1024);
        sequence_status_to_json(&sb);
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/sequence/send-post-now") == 0) {
        char err[256] = "";
        if (!sequence_send_post_now(err, sizeof(err))) {
            send_json_error(fd, 400, err);
            return;
        }
        strbuf_t sb;
        sb_init(&sb, 1024);
        sequence_status_to_json(&sb);
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/sequence/cancel") == 0) {
        sequence_cancel();
        strbuf_t sb;
        sb_init(&sb, 1024);
        sequence_status_to_json(&sb);
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/sequence/retry-post") == 0) {
        jval_t *root = jval_parse(body);
        const char *pid = jval_str(jval_get(root, "preset_id"), "");
        if (!pid[0]) pid = jval_str(jval_get(root, "profile_id"), "");
        char pid_copy[64];
        strlcpy_s(pid_copy, pid, sizeof(pid_copy));
        jval_free(root);

        strbuf_t sb;
        sb_init(&sb, 1024);
        char err[256] = "";
        if (!sequence_retry_post(pid_copy, &sb, err, sizeof(err))) {
            sb_free(&sb);
            send_json_error(fd, 400, err);
            return;
        }
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    /* Auto-Boot / Payload Manager endpoints */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/autoload") == 0) {
        strbuf_t sb;
        sb_init(&sb, 1024);
        autoload_to_json(&sb);
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    if (strcmp(method, "PUT") == 0 && strcmp(path, "/api/autoload") == 0) {
        char err[256] = "";
        if (!autoload_update_from_json(body, err, sizeof(err))) {
            send_json_error(fd, 400, err);
            return;
        }
        strbuf_t sb;
        sb_init(&sb, 1024);
        autoload_to_json(&sb);
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/autoload/run") == 0) {
        char err[256] = "";
        if (!autoload_run_now(err, sizeof(err))) {
            send_json_error(fd, 409, err);
            return;
        }
        send_json(fd, 200, "{\"ok\":true}");
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/autoload/install-litejb") == 0) {
        jval_t *root = jval_parse(body);
        const char *mode = jval_str(jval_get(root, "mode"), "replace");
        bool append_mode = (strcmp(mode, "append") == 0);
        jval_free(root);

        char msg[256] = "";
        bool ok = autoload_install_litejb(append_mode, msg, sizeof(msg));
        strbuf_t sb;
        sb_init(&sb, 384);
        sb_append(&sb, "{\"ok\":");
        sb_append(&sb, ok ? "true" : "false");
        sb_append(&sb, ",\"message\":");
        sb_append_json_str(&sb, msg);
        sb_append(&sb, "}");
        send_json(fd, ok ? 200 : 500, sb.data);
        sb_free(&sb);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/autoload/restore-litejb") == 0) {
        char msg[256] = "";
        bool ok = autoload_restore_litejb(msg, sizeof(msg));
        strbuf_t sb;
        sb_init(&sb, 384);
        sb_append(&sb, "{\"ok\":");
        sb_append(&sb, ok ? "true" : "false");
        sb_append(&sb, ",\"message\":");
        sb_append_json_str(&sb, msg);
        sb_append(&sb, "}");
        send_json(fd, ok ? 200 : 500, sb.data);
        sb_free(&sb);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/autoload/copy-elf") == 0) {
        jval_t *root = jval_parse(body);
        const char *fp = jval_str(jval_get(root, "path"), "");
        bool run_now = jval_bool(jval_get(root, "run"), false);
        char fp_copy[MAX_PATH_LEN];
        strlcpy_s(fp_copy, fp, sizeof(fp_copy));
        jval_free(root);

        if (!fp_copy[0]) {
            send_json_error(fd, 400, "path is required");
            return;
        }
        uint64_t sz = 0;
        char msg[256] = "";
        bool ok = autoload_copy_elf_from_data(fp_copy, run_now, &sz, msg, sizeof(msg));
        strbuf_t sb;
        sb_init(&sb, 384);
        char num[128];
        snprintf(num, sizeof(num), "{\"ok\":%s,\"size\":%llu,\"restarting\":%s,\"message\":",
                 ok ? "true" : "false", (unsigned long long)sz, (ok && run_now) ? "true" : "false");
        sb_append(&sb, num);
        sb_append_json_str(&sb, msg);
        sb_append(&sb, "}");
        send_json(fd, ok ? 200 : 400, sb.data);
        sb_free(&sb);
        return;
    }

    /* Running Payloads & RAM Monitor endpoints */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/procs") == 0) {
        char all_v[16] = "";
        bool include_sys = query_get(query, "all", all_v, sizeof(all_v)) &&
                           (strcmp(all_v, "1") == 0 || strcmp(all_v, "true") == 0);
        strbuf_t sb;
        sb_init(&sb, 2048);
        proc_manager_list_json(include_sys, &sb);
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/procs/kill") == 0) {
        jval_t *root = jval_parse(body);
        int pid = (int)jval_int(jval_get(root, "pid"), -1);
        jval_free(root);
        if (pid <= 1) {
            send_json_error(fd, 400, "Valid pid is required");
            return;
        }
        char msg[256] = "";
        bool ok = proc_manager_kill_pid((pid_t)pid, msg, sizeof(msg));
        strbuf_t sb;
        sb_init(&sb, 384);
        sb_append(&sb, "{\"ok\":");
        sb_append(&sb, ok ? "true" : "false");
        sb_append(&sb, ",\"message\":");
        sb_append_json_str(&sb, msg);
        sb_append(&sb, "}");
        send_json(fd, ok ? 200 : 400, sb.data);
        sb_free(&sb);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/procs/kill-restmode") == 0) {
        jval_t *root = jval_parse(body);
        bool enter_standby = jval_bool(jval_get(root, "enter_standby"), false);
        jval_free(root);

        uint64_t freed = 0;
        char msg[256] = "";
        int killed = proc_manager_kill_non_essential(&freed, msg, sizeof(msg));
        if (enter_standby) {
            /* Give killed daemons (ShadowMount+, tailscale, ps5upload) 3.5s to release kernel mounts/sockets */
            proc_manager_schedule_rest_mode(3500);
        }
        strbuf_t sb;
        sb_init(&sb, 384);
        char num[160];
        snprintf(num, sizeof(num), "{\"ok\":true,\"killed\":%d,\"freed_bytes\":%llu,\"entering_standby\":%s,\"message\":",
                 killed, (unsigned long long)freed, enter_standby ? "true" : "false");
        sb_append(&sb, num);
        sb_append_json_str(&sb, msg);
        sb_append(&sb, "}");
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/procs/rest-config") == 0) {
        jval_t *root = jval_parse(body);
        const jval_t *v = jval_get(root, "auto_restore_after_rest");
        bool enabled = (v && v->type == JVAL_BOOL) ? v->u.b : true;
        jval_free(root);
        config_set_auto_restore(enabled);
        char resp[96];
        snprintf(resp, sizeof(resp), "{\"ok\":true,\"auto_restore_after_rest\":%s}", enabled ? "true" : "false");
        send_json(fd, 200, resp);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/procs/restore-now") == 0) {
        char msg[256] = "";
        bool ok = proc_manager_restore_saved_now(msg, sizeof(msg));
        strbuf_t sb;
        sb_init(&sb, 384);
        sb_append(&sb, "{\"ok\":");
        sb_append(&sb, ok ? "true" : "false");
        sb_append(&sb, ",\"message\":");
        sb_append_json_str(&sb, msg);
        sb_append(&sb, "}");
        send_json(fd, ok ? 200 : 400, sb.data);
        sb_free(&sb);
        return;
    }

    /* Logs */
    if (strcmp(method, "GET") == 0 && strcmp(path, "/api/logs") == 0) {
        char sid[32] = "";
        uint64_t since_id = query_get(query, "since_id", sid, sizeof(sid)) ? strtoull(sid, NULL, 10) : 0;
        strbuf_t sb;
        sb_init(&sb, 4096);
        logger_to_json(&sb, since_id);
        send_json(fd, 200, sb.data);
        sb_free(&sb);
        return;
    }

    if (strcmp(method, "DELETE") == 0 && strcmp(path, "/api/logs") == 0) {
        logger_clear();
        send_json(fd, 200, "{\"ok\":true}");
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/api/shutdown") == 0) {
        logger_log("warn", "server", "Shutdown requested (replacing with new instance).");
        send_json(fd, 200, "{\"ok\":true,\"shutting_down\":true}");
        g_server_stop = 1;
        if (g_listen_fd >= 0) {
            shutdown(g_listen_fd, SHUT_RDWR);
            close(g_listen_fd);
            g_listen_fd = -1;
        }
        return;
    }

    send_json_error(fd, 404, "Endpoint not found");
}

static void *client_thread(void *arg) {
    int fd = *(int *)arg;
    free(arg);

    struct timeval tv;
    tv.tv_sec = 10;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    /* Read headers into small 4KB stack buffer (0 heap allocation for GET requests & icon proxies!) */
    char hdr_buf[4096];
    size_t used = 0;
    size_t hdr_end = 0;
    size_t content_len = 0;
    size_t raw_content_len = 0;

    while (used + 1 < sizeof(hdr_buf)) {
        ssize_t r = recv(fd, hdr_buf + used, sizeof(hdr_buf) - 1 - used, 0);
        if (r <= 0) break;
        used += (size_t)r;
        hdr_buf[used] = '\0';
        char *sep = strstr(hdr_buf, "\r\n\r\n");
        if (sep) {
            hdr_end = (size_t)(sep - hdr_buf) + 4;
            for (char *line = hdr_buf; line < sep; ) {
                char *eol = strstr(line, "\r\n");
                if (!eol) break;
                if (strncasecmp(line, "Content-Length:", 15) == 0) {
                    long cl = strtol(line + 15, NULL, 10);
                    if (cl > 0) {
                        raw_content_len = (size_t)cl;
                        if (cl <= MAX_REQ_BODY) content_len = (size_t)cl;
                    }
                }
                line = eol + 2;
            }
            break;
        }
    }

    if (hdr_end == 0) {
        close(fd);
        return NULL;
    }

    char method[16] = "";
    char full_path[512] = "";
    if (sscanf(hdr_buf, "%15s %511s", method, full_path) != 2) {
        close(fd);
        return NULL;
    }

    /* Streamed binary .elf upload directly to /data/ps5_autoloader/[PLUG]-ing - Payload.elf (max 16 MB, 32 KB buffer) */
    if (strcmp(method, "POST") == 0 && strncmp(full_path, "/api/autoload/upload-elf", 24) == 0) {
        const size_t MAX_ELF_UPLOAD = 16 * 1024 * 1024;
        if (raw_content_len < 64 || raw_content_len > MAX_ELF_UPLOAD) {
            send_json_error(fd, 400, "Invalid ELF size (must be 64B - 16MB)");
            close(fd);
            return NULL;
        }
        char dir[MAX_PATH_LEN];
        char dst[MAX_PATH_LEN + 64];
        char tmp[MAX_PATH_LEN + 72];
        snprintf(dir, sizeof(dir), "%s/ps5_autoloader", plug_data_root());
        snprintf(dst, sizeof(dst), "%s/[PLUG]-ing - Payload.elf", dir);
        snprintf(tmp, sizeof(tmp), "%s.tmp", dst);
        (void)mkdir(dir, 0777);

        FILE *out = fopen(tmp, "wb");
        if (!out) {
            send_json_error(fd, 500, "Cannot open /data/ps5_autoloader/ for writing");
            close(fd);
            return NULL;
        }

        uint8_t magic[4] = {0, 0, 0, 0};
        size_t written = 0;
        bool ok = true;

        size_t already = (used > hdr_end) ? (used - hdr_end) : 0;
        if (already > raw_content_len) already = raw_content_len;
        if (already > 0) {
            size_t mc = already < 4 ? already : 4;
            memcpy(magic, hdr_buf + hdr_end, mc);
            if (fwrite(hdr_buf + hdr_end, 1, already, out) != already) ok = false;
            written += already;
        }

        uint8_t *chunk = (uint8_t *)malloc(32768);
        if (!chunk) ok = false;
        while (ok && written < raw_content_len) {
            size_t want = raw_content_len - written;
            if (want > 32768) want = 32768;
            ssize_t r = recv(fd, chunk, want, 0);
            if (r <= 0) {
                ok = false;
                break;
            }
            if (written < 4) {
                size_t need = 4 - written;
                size_t mc = (size_t)r < need ? (size_t)r : need;
                memcpy(magic + written, chunk, mc);
            }
            if (fwrite(chunk, 1, (size_t)r, out) != (size_t)r) {
                ok = false;
                break;
            }
            written += (size_t)r;
        }
        free(chunk);
        if (fclose(out) != 0) ok = false;

        if (!ok || written != raw_content_len) {
            remove(tmp);
            send_json_error(fd, 400, "Upload interrupted or write failed");
            close(fd);
            return NULL;
        }
        if (magic[0] != 0x7f || magic[1] != 'E' || magic[2] != 'L' || magic[3] != 'F') {
            remove(tmp);
            send_json_error(fd, 400, "File is not a valid PS5 .elf binary");
            close(fd);
            return NULL;
        }
        if (rename(tmp, dst) != 0) {
            remove(tmp);
            send_json_error(fd, 500, "Failed replacing target .elf in /data/ps5_autoloader/");
            close(fd);
            return NULL;
        }

        bool run_now = (strstr(full_path, "run=1") != NULL);
        logger_log("success", "update", "Uploaded %s (%zu bytes, run_now=%d)", dst, written, run_now ? 1 : 0);

        char resp[320];
        snprintf(resp, sizeof(resp),
                 "{\"ok\":true,\"size\":%zu,\"restarting\":%s,\"path\":\"/data/ps5_autoloader/[PLUG]-ing - Payload.elf\",\"message\":\"Saved %zu bytes to /data/ps5_autoloader/[PLUG]-ing - Payload.elf\"}",
                 written, run_now ? "true" : "false", written);
        send_json(fd, 200, resp);
        close(fd);

        if (run_now) {
            autoload_schedule_self_reload(900);
        }
        return NULL;
    }

    char *body_alloc = NULL;
    const char *body_ptr = "";
    if (content_len > 0) {
        size_t already = (used > hdr_end) ? (used - hdr_end) : 0;
        if (already > content_len) already = content_len;
        body_alloc = (char *)malloc(content_len + 1);
        if (!body_alloc) {
            close(fd);
            return NULL;
        }
        if (already > 0) memcpy(body_alloc, hdr_buf + hdr_end, already);
        size_t got = already;
        while (got < content_len) {
            ssize_t r = recv(fd, body_alloc + got, content_len - got, 0);
            if (r <= 0) break;
            got += (size_t)r;
        }
        body_alloc[got] = '\0';
        body_ptr = body_alloc;
    }

    handle_request(fd, method, full_path, body_ptr);

    free(body_alloc);
    close(fd);
    return NULL;
}

static void *media_shortcut_thread(void *arg) {
    int port = *(int *)arg;
    free(arg);
    char sc_msg[256] = "";
    if (!media_shortcut_install(port, false, sc_msg, sizeof(sc_msg))) {
        logger_log("warn", "media", "PS5 Media shortcut setup note: %s", sc_msg);
    }
    return NULL;
}

static int open_listen_socket(int target_port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#ifdef SO_REUSEPORT
    setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));
#endif

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)target_port);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0 && listen(fd, 16) == 0) {
        return fd;
    }
    close(fd);
    return -1;
}

static int rebind_after_resume(int old_srv, int target_port, const char *reason, bool is_true_wake) {
    if (old_srv >= 0) close(old_srv);
    g_listen_fd = -1;
    logger_log("warn", "http", "Re-binding HTTP listener on :%d (%s)...", target_port, reason);

    /* Wait for PS5 network stack to finish coming back up after Rest Mode */
    for (int attempt = 0; attempt < 15 && !g_server_stop; ++attempt) {
        usleep(attempt == 0 ? 1500000 : 1000000);
        int nfd = open_listen_socket(target_port);
        if (nfd >= 0) {
            g_listen_fd = nfd;
            char ip[64];
            http_server_get_local_ip(ip, sizeof(ip));
            logger_log("success", "http", "HTTP listener recovered on http://%s:%d", ip, target_port);
            if (is_true_wake) {
                char msg[128];
                snprintf(msg, sizeof(msg), "Rest Mode Ready: http://%s:%d", ip, target_port);
                ps5_notify_toast("[PLUG]-ing - Payload", msg);
                /* ONLY restore payloads on confirmed wall-clock jump wake (never during standby entry!) */
                proc_manager_on_rest_resume();
            }
            return nfd;
        }
    }
    return -1;
}

int http_server_run(int port) {
    int target_port = (port >= 1 && port <= 65535 && port != 8090) ? port : 1717;
    int srv = -1;
    g_server_stop = 0;

    for (int attempt = 0; attempt < 6; ++attempt) {
        srv = open_listen_socket(target_port);
        if (srv >= 0) break;

        if (attempt == 0) {
            logger_log("info", "http", "Port %d in use - asking previous instance to stop...", target_port);
            request_old_instance_shutdown(target_port);
        }
        usleep(250000); /* wait 250ms for old instance to release port */
    }

    char ip[64];
    http_server_get_local_ip(ip, sizeof(ip));

    if (srv < 0) {
        logger_log("warn", "http", "Port %d is already running/occupied; exiting duplicate instance.", target_port);
        char msg[128];
        snprintf(msg, sizeof(msg), "Already running at http://%s:%d", ip, target_port);
        ps5_notify_toast("[PLUG]-ing - Payload", msg);
        return 0;
    }

    g_listen_fd = srv;
    config_set_http_port(target_port);

    logger_log("success", "server", "%s listening on http://%s:%d (0.0.0.0:%d)", APP_NAME, ip, target_port, target_port);

    char toast_body[128];
    snprintf(toast_body, sizeof(toast_body), "Media Tab + http://%s:%d", ip, target_port);
    ps5_notify_toast("[PLUG]-ing - Payload Ready!", toast_body);

    /* Register PS5 Media tab app in background so HTTP server starts immediately */
    int *sc_port = (int *)malloc(sizeof(int));
    if (sc_port) {
        *sc_port = target_port;
        pthread_t scth;
        pthread_attr_t scattr;
        pthread_attr_init(&scattr);
        pthread_attr_setdetachstate(&scattr, PTHREAD_CREATE_DETACHED);
        pthread_attr_setstacksize(&scattr, PLUG_THREAD_STACK);
        if (pthread_create(&scth, &scattr, media_shortcut_thread, sc_port) != 0) {
            free(sc_port);
        }
        pthread_attr_destroy(&scattr);
    }

    /* Trigger Auto-Boot queue + optional PS5 WebView launch in background */
    autoload_trigger_on_boot(target_port);

    time_t last_tick = time(NULL);
    int consecutive_errs = 0;

    while (!g_server_stop) {
        time_t now = time(NULL);
        /* Confirmed Rest Mode wake: CPU slept so wall-clock jumped >= 12s since last 2s tick */
        if (last_tick > 0 && now > last_tick && (now - last_tick) >= 12) {
            int nfd = rebind_after_resume(srv, target_port, "Rest Mode wake detected", true);
            if (nfd >= 0) {
                srv = nfd;
                consecutive_errs = 0;
            }
            last_tick = time(NULL);
            continue;
        }
        last_tick = time(NULL);

        /* Stay completely quiet if socket dropped while PS5 is transitioning into Rest Mode */
        if (srv < 0) {
            if (proc_manager_is_entering_standby()) {
                usleep(1000000);
                continue;
            }
            int nfd = rebind_after_resume(-1, target_port, "socket closed", false);
            if (nfd < 0) {
                usleep(1000000);
                continue;
            }
            srv = nfd;
            last_tick = time(NULL);
        }

        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(srv, &rfds);
        struct timeval tv;
        tv.tv_sec = 2;
        tv.tv_usec = 0;
        int sel = select(srv + 1, &rfds, NULL, NULL, &tv);
        if (sel == 0) {
            /* Normal 2s idle tick; loop back to check Rest Mode wake */
            continue;
        }
        if (sel < 0) {
            if (g_server_stop) break;
            if (errno == EINTR) continue;
            if (proc_manager_is_entering_standby()) {
                if (srv >= 0) { close(srv); srv = -1; g_listen_fd = -1; }
                usleep(1000000);
                continue;
            }
            consecutive_errs++;
            if (errno == EBADF || errno == EINVAL || consecutive_errs >= 3) {
                time_t wake_now = time(NULL);
                bool true_wake = (last_tick > 0 && wake_now > last_tick && (wake_now - last_tick) >= 12);
                srv = rebind_after_resume(srv, target_port, "select error after suspend", true_wake);
                last_tick = time(NULL);
                consecutive_errs = 0;
            } else {
                usleep(100000);
            }
            continue;
        }

        struct sockaddr_in cli;
        socklen_t clen = sizeof(cli);
        int cfd = accept(srv, (struct sockaddr *)&cli, &clen);
        if (cfd < 0) {
            if (g_server_stop) break;
            if (errno == EINTR) continue;
            if (proc_manager_is_entering_standby()) {
                if (srv >= 0) { close(srv); srv = -1; g_listen_fd = -1; }
                usleep(1000000);
                continue;
            }
            consecutive_errs++;
            if (errno == EBADF || errno == EINVAL || errno == ENETDOWN || errno == ENETRESET || consecutive_errs >= 3) {
                time_t wake_now = time(NULL);
                bool true_wake = (last_tick > 0 && wake_now > last_tick && (wake_now - last_tick) >= 12);
                srv = rebind_after_resume(srv, target_port, "accept error after suspend", true_wake);
                last_tick = time(NULL);
                consecutive_errs = 0;
            } else {
                usleep(50000);
            }
            continue;
        }
        consecutive_errs = 0;

        int *pfd = (int *)malloc(sizeof(int));
        if (!pfd) {
            close(cfd);
            continue;
        }
        *pfd = cfd;
        pthread_t th;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        pthread_attr_setstacksize(&attr, PLUG_THREAD_STACK);
        if (pthread_create(&th, &attr, client_thread, pfd) != 0) {
            free(pfd);
            close(cfd);
        }
        pthread_attr_destroy(&attr);
    }

    if (srv >= 0) close(srv);
    g_listen_fd = -1;
    return 0;
}
