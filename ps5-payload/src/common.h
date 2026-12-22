#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define APP_NAME            "[PLUG]-ing - Payload"
#define APP_VERSION         "1.1.0-ps5"

#define MAX_PATH_LEN        512
#define MAX_STR_LEN         160
#define MAX_NOTES_LEN       256
#define MAX_PRE_PAYLOADS    8
#define MAX_POST_PAYLOADS   8
#define MAX_PRESETS         32
#define MAX_LOG_ENTRIES     80
#define MAX_LOG_MSG         256
#define PLUG_THREAD_STACK   (128 * 1024)

#ifdef HOST_TEST
const char *plug_data_root(void);
#else
static inline const char *plug_data_root(void) { return "/data"; }
#endif

static inline void plug_base_dir(char *out, size_t cap) {
    snprintf(out, cap, "%s/plug_payloads", plug_data_root());
}

static inline void plug_presets_dir(char *out, size_t cap) {
    snprintf(out, cap, "%s/plug_payloads/presets", plug_data_root());
}

static inline void plug_config_path(char *out, size_t cap) {
    snprintf(out, cap, "%s/plug_payloads/config.json", plug_data_root());
}

static inline void plug_log_path(char *out, size_t cap) {
    snprintf(out, cap, "%s/plug_payloads/session.log", plug_data_root());
}

static inline void plug_autoload_path(char *out, size_t cap) {
    snprintf(out, cap, "%s/plug_payloads/autoload.json", plug_data_root());
}

static inline void strlcpy_s(char *dst, const char *src, size_t cap) {
    if (!dst || cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* Dynamic growable string buffer */
typedef struct {
    char  *data;
    size_t len;
    size_t cap;
} strbuf_t;

static inline void sb_init(strbuf_t *sb, size_t initial_cap) {
    if (initial_cap < 128) initial_cap = 128;
    sb->data = (char *)malloc(initial_cap);
    sb->len = 0;
    sb->cap = sb->data ? initial_cap : 0;
    if (sb->data) sb->data[0] = '\0';
}

static inline void sb_free(strbuf_t *sb) {
    free(sb->data);
    sb->data = NULL;
    sb->len = 0;
    sb->cap = 0;
}

static inline bool sb_reserve(strbuf_t *sb, size_t extra) {
    if (sb->len + extra + 1 <= sb->cap) return true;
    size_t new_cap = sb->cap ? sb->cap * 2 : 256;
    while (new_cap < sb->len + extra + 1) new_cap *= 2;
    char *p = (char *)realloc(sb->data, new_cap);
    if (!p) return false;
    sb->data = p;
    sb->cap = new_cap;
    return true;
}

static inline void sb_append_n(strbuf_t *sb, const char *s, size_t n) {
    if (!s || n == 0) return;
    if (!sb_reserve(sb, n)) return;
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
}

static inline void sb_append(strbuf_t *sb, const char *s) {
    if (!s) return;
    sb_append_n(sb, s, strlen(s));
}

static inline void sb_append_char(strbuf_t *sb, char c) {
    sb_append_n(sb, &c, 1);
}

void sb_append_json_str(strbuf_t *sb, const char *s);
