#include "config.h"
#include "json_util.h"
#include "logger.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

static pthread_mutex_t g_cfg_mu = PTHREAD_MUTEX_INITIALIZER;
static app_config_t    g_cfg;
static bool            g_cfg_loaded = false;

static void set_defaults(app_config_t *c) {
    memset(c, 0, sizeof(*c));
    c->http_port = 1717;
    c->elfldr_port = 9021;
    c->smp_port = 10101;
    c->tcp_timeout_sec = 8;
    c->http_timeout_sec = 5;
    c->auto_restore_after_rest = true;
    plug_base_dir(c->default_scan_dir, sizeof(c->default_scan_dir));
}

static char *read_file_text(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz < 0 || sz > 256 * 1024) {
        fclose(f);
        return NULL;
    }
    fseek(f, 0, SEEK_SET);
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t n = fread(buf, 1, (size_t)sz, f);
    buf[n] = '\0';
    fclose(f);
    return buf;
}

void config_to_json(const app_config_t *cfg, strbuf_t *sb) {
    char num[256];
    sb_append(sb, "{");
    snprintf(num, sizeof(num),
             "\"http_port\":%d,\"elfldr_port\":%d,\"smp_port\":%d,\"tcp_timeout_sec\":%d,\"http_timeout_sec\":%d,\"auto_restore_after_rest\":%s,\"default_scan_dir\":",
             cfg->http_port, cfg->elfldr_port, cfg->smp_port, cfg->tcp_timeout_sec, cfg->http_timeout_sec,
             cfg->auto_restore_after_rest ? "true" : "false");
    sb_append(sb, num);
    sb_append_json_str(sb, cfg->default_scan_dir);
    sb_append(sb, "}");
}

bool config_save(const app_config_t *cfg) {
    char path[MAX_PATH_LEN];
    char tmp[MAX_PATH_LEN + 8];
    plug_config_path(path, sizeof(path));
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);

    strbuf_t sb;
    sb_init(&sb, 256);
    config_to_json(cfg, &sb);

    FILE *f = fopen(tmp, "wb");
    if (!f) {
        sb_free(&sb);
        return false;
    }
    fwrite(sb.data, 1, sb.len, f);
    fwrite("\n", 1, 1, f);
    fclose(f);
    sb_free(&sb);

    rename(tmp, path);
    return true;
}

void config_load(app_config_t *out) {
    pthread_mutex_lock(&g_cfg_mu);
    set_defaults(&g_cfg);

    char path[MAX_PATH_LEN];
    plug_config_path(path, sizeof(path));
    char *txt = read_file_text(path);
    if (txt) {
        jval_t *root = jval_parse(txt);
        free(txt);
        if (root && root->type == JVAL_OBJECT) {
            int hp = (int)jval_int(jval_get(root, "http_port"), g_cfg.http_port);
            int ep = (int)jval_int(jval_get(root, "elfldr_port"), g_cfg.elfldr_port);
            int sp = (int)jval_int(jval_get(root, "smp_port"), g_cfg.smp_port);
            int tt = (int)jval_int(jval_get(root, "tcp_timeout_sec"), g_cfg.tcp_timeout_sec);
            int ht = (int)jval_int(jval_get(root, "http_timeout_sec"), g_cfg.http_timeout_sec);
            g_cfg.auto_restore_after_rest = jval_bool(jval_get(root, "auto_restore_after_rest"), g_cfg.auto_restore_after_rest);
            const char *sd = jval_str(jval_get(root, "default_scan_dir"), g_cfg.default_scan_dir);
            if (hp >= 1 && hp <= 65535) g_cfg.http_port = hp;
            /* Migrate old conflicting/drifted ports (8090, 8787, 1718..1725) back to 1717 */
            if (g_cfg.http_port == 8090 || g_cfg.http_port == 8787 ||
                (g_cfg.http_port >= 1718 && g_cfg.http_port <= 1725)) {
                g_cfg.http_port = 1717;
                config_save(&g_cfg);
            }
            if (ep >= 1 && ep <= 65535) g_cfg.elfldr_port = ep;
            if (sp >= 1 && sp <= 65535) g_cfg.smp_port = sp;
            if (tt >= 1 && tt <= 120) g_cfg.tcp_timeout_sec = tt;
            if (ht >= 1 && ht <= 60) g_cfg.http_timeout_sec = ht;
            if (sd && sd[0] == '/') strlcpy_s(g_cfg.default_scan_dir, sd, sizeof(g_cfg.default_scan_dir));
        }
        jval_free(root);
    } else {
        config_save(&g_cfg);
    }

    g_cfg_loaded = true;
    if (out) *out = g_cfg;
    pthread_mutex_unlock(&g_cfg_mu);
}

void config_get(app_config_t *out) {
    pthread_mutex_lock(&g_cfg_mu);
    if (!g_cfg_loaded) {
        pthread_mutex_unlock(&g_cfg_mu);
        config_load(out);
        return;
    }
    if (out) *out = g_cfg;
    pthread_mutex_unlock(&g_cfg_mu);
}

void config_set_http_port(int port) {
    if (port < 1 || port > 65535) return;
    pthread_mutex_lock(&g_cfg_mu);
    g_cfg.http_port = port;
    config_save(&g_cfg);
    pthread_mutex_unlock(&g_cfg_mu);
}

void config_set_auto_restore(bool enabled) {
    pthread_mutex_lock(&g_cfg_mu);
    if (!g_cfg_loaded) set_defaults(&g_cfg);
    g_cfg.auto_restore_after_rest = enabled;
    g_cfg_loaded = true;
    config_save(&g_cfg);
    pthread_mutex_unlock(&g_cfg_mu);
    logger_log("info", "settings", "Auto-restore after Rest Mode set to %s", enabled ? "ON" : "OFF");
}

bool config_update_from_json(const char *json_str, app_config_t *out_cfg) {
    jval_t *root = jval_parse(json_str);
    if (!root || root->type != JVAL_OBJECT) {
        jval_free(root);
        return false;
    }
    pthread_mutex_lock(&g_cfg_mu);
    if (!g_cfg_loaded) set_defaults(&g_cfg);

    int hp = (int)jval_int(jval_get(root, "http_port"), g_cfg.http_port);
    int ep = (int)jval_int(jval_get(root, "elfldr_port"), g_cfg.elfldr_port);
    int sp = (int)jval_int(jval_get(root, "smp_port"), g_cfg.smp_port);
    int tt = (int)jval_int(jval_get(root, "tcp_timeout_sec"), g_cfg.tcp_timeout_sec);
    int ht = (int)jval_int(jval_get(root, "http_timeout_sec"), g_cfg.http_timeout_sec);
    const jval_t *ar = jval_get(root, "auto_restore_after_rest");
    if (ar && ar->type == JVAL_BOOL) g_cfg.auto_restore_after_rest = ar->u.b;
    const char *sd = jval_str(jval_get(root, "default_scan_dir"), g_cfg.default_scan_dir);

    if (hp >= 1 && hp <= 65535) g_cfg.http_port = hp;
    if (ep >= 1 && ep <= 65535) g_cfg.elfldr_port = ep;
    if (sp >= 1 && sp <= 65535) g_cfg.smp_port = sp;
    if (tt >= 1 && tt <= 120) g_cfg.tcp_timeout_sec = tt;
    if (ht >= 1 && ht <= 60) g_cfg.http_timeout_sec = ht;
    if (sd && sd[0] == '/') strlcpy_s(g_cfg.default_scan_dir, sd, sizeof(g_cfg.default_scan_dir));

    g_cfg_loaded = true;
    bool ok = config_save(&g_cfg);
    if (out_cfg) *out_cfg = g_cfg;
    pthread_mutex_unlock(&g_cfg_mu);
    jval_free(root);

    if (ok) {
        logger_log("info", "settings", "Saved settings (elfldr=%d, smp=%d, timeout=%ds, scan=%s)",
                   g_cfg.elfldr_port, g_cfg.smp_port, g_cfg.tcp_timeout_sec, g_cfg.default_scan_dir);
    }
    return ok;
}
