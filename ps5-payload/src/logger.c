#include "logger.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>

#ifndef HOST_TEST
#include <ps5/klog.h>
#endif

typedef struct {
    uint64_t id;
    char     ts[24];
    char     level[12];
    char     source[24];
    char     message[MAX_LOG_MSG];
} log_entry_t;

static pthread_mutex_t g_log_mu = PTHREAD_MUTEX_INITIALIZER;
static log_entry_t     g_logs[MAX_LOG_ENTRIES];
static size_t          g_log_count = 0;
static size_t          g_log_head = 0;
static uint64_t        g_next_id = 1;

static void rotate_log_if_large(const char *path) {
    struct stat st;
    if (stat(path, &st) == 0 && st.st_size > 512 * 1024) {
        FILE *f = fopen(path, "w");
        if (f) {
            fprintf(f, "[LOG ROTATED >512KB]\n");
            fclose(f);
        }
    }
}

void logger_init(void) {
    pthread_mutex_lock(&g_log_mu);
    g_log_count = 0;
    g_log_head = 0;
    g_next_id = 1;
    pthread_mutex_unlock(&g_log_mu);
}

void logger_log(const char *level, const char *source, const char *fmt, ...) {
    char msg[MAX_LOG_MSG];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);
    char ts[24];
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tmv);

    pthread_mutex_lock(&g_log_mu);
    size_t idx = (g_log_head + g_log_count) % MAX_LOG_ENTRIES;
    if (g_log_count == MAX_LOG_ENTRIES) {
        g_log_head = (g_log_head + 1) % MAX_LOG_ENTRIES;
    } else {
        g_log_count++;
    }

    log_entry_t *e = &g_logs[idx];
    e->id = g_next_id++;
    strlcpy_s(e->ts, ts, sizeof(e->ts));
    strlcpy_s(e->level, level ? level : "info", sizeof(e->level));
    strlcpy_s(e->source, source ? source : "system", sizeof(e->source));
    strlcpy_s(e->message, msg, sizeof(e->message));

    char path[MAX_PATH_LEN];
    plug_log_path(path, sizeof(path));
    rotate_log_if_large(path);
    FILE *f = fopen(path, "a");
    if (f) {
        fprintf(f, "[%s] [%s] [%s] %s\n", e->ts, e->level, e->source, e->message);
        fclose(f);
    }
    pthread_mutex_unlock(&g_log_mu);

#ifndef HOST_TEST
    klog_printf("[PLUG-Payload][%s][%s] %s\n", level ? level : "info", source ? source : "sys", msg);
#else
    fprintf(stderr, "[%s] [%s] [%s] %s\n", ts, level ? level : "info", source ? source : "sys", msg);
#endif
}

void logger_clear(void) {
    pthread_mutex_lock(&g_log_mu);
    g_log_count = 0;
    g_log_head = 0;
    pthread_mutex_unlock(&g_log_mu);
    logger_log("info", "system", "Log view cleared by user.");
}

void logger_to_json(strbuf_t *sb, uint64_t since_id) {
    char path[MAX_PATH_LEN];
    plug_log_path(path, sizeof(path));

    pthread_mutex_lock(&g_log_mu);
    sb_append(sb, "{\"log_file\":");
    sb_append_json_str(sb, path);
    sb_append(sb, ",\"logs\":[");
    bool first = true;
    for (size_t i = 0; i < g_log_count; ++i) {
        const log_entry_t *e = &g_logs[(g_log_head + i) % MAX_LOG_ENTRIES];
        if (e->id <= since_id) continue;
        if (!first) sb_append_char(sb, ',');
        first = false;

        char idbuf[32];
        snprintf(idbuf, sizeof(idbuf), "%llu", (unsigned long long)e->id);
        sb_append(sb, "{\"id\":");
        sb_append(sb, idbuf);
        sb_append(sb, ",\"ts\":");
        sb_append_json_str(sb, e->ts);
        sb_append(sb, ",\"level\":");
        sb_append_json_str(sb, e->level);
        sb_append(sb, ",\"source\":");
        sb_append_json_str(sb, e->source);
        sb_append(sb, ",\"message\":");
        sb_append_json_str(sb, e->message);
        sb_append_char(sb, '}');
    }
    sb_append(sb, "]}");
    pthread_mutex_unlock(&g_log_mu);
}
