#include "autoload.h"
#include "app_launcher.h"
#include "config.h"
#include "elf_sender.h"
#include "json_util.h"
#include "logger.h"
#include "proc_manager.h"
#include "scanner.h"

#include <errno.h>
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef HOST_TEST
extern int sceUserServiceInitialize(void *params);
extern int sceSystemServiceLaunchWebBrowser(const char *uri, void *opt);
#endif

static pthread_mutex_t  g_al_mu = PTHREAD_MUTEX_INITIALIZER;
static autoload_config_t g_al;
static bool             g_al_loaded = false;
static bool             g_al_running = false;
static char             g_al_status[160] = "idle";

static const char *base_name(const char *p) {
    if (!p) return "";
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

static void register_all_names_locked(void) {
    for (size_t i = 0; i < g_al.count; ++i) {
        proc_manager_register_name(g_al.items[i].path);
    }
}

static bool save_locked(void) {
    char path[MAX_PATH_LEN];
    char tmp[MAX_PATH_LEN + 8];
    plug_autoload_path(path, sizeof(path));
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);

    strbuf_t sb;
    sb_init(&sb, 1024);
    sb_append(&sb, "{\n  \"auto_run_on_boot\": ");
    sb_append(&sb, g_al.auto_run_on_boot ? "true" : "false");
    sb_append(&sb, ",\n  \"auto_open_ui\": ");
    sb_append(&sb, g_al.auto_open_ui ? "true" : "false");
    sb_append(&sb, ",\n  \"items\": [\n");
    for (size_t i = 0; i < g_al.count; ++i) {
        char num[160];
        sb_append(&sb, "    {\"path\": ");
        sb_append_json_str(&sb, g_al.items[i].path);
        sb_append(&sb, ", \"label\": ");
        sb_append_json_str(&sb, g_al.items[i].label);
        snprintf(num, sizeof(num), ", \"delay_after_ms\": %d, \"enabled\": %s}%s\n",
                 g_al.items[i].delay_after_ms,
                 g_al.items[i].enabled ? "true" : "false",
                 (i + 1 < g_al.count) ? "," : "");
        sb_append(&sb, num);
    }
    sb_append(&sb, "  ]\n}\n");

    FILE *f = fopen(tmp, "wb");
    if (!f) {
        sb_free(&sb);
        return false;
    }
    fwrite(sb.data, 1, sb.len, f);
    fclose(f);
    sb_free(&sb);
    rename(tmp, path);
    return true;
}

static void load_locked(void) {
    memset(&g_al, 0, sizeof(g_al));
    g_al.auto_run_on_boot = false;
    g_al.auto_open_ui = false;

    char path[MAX_PATH_LEN];
    plug_autoload_path(path, sizeof(path));
    FILE *f = fopen(path, "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        if (sz > 0 && sz <= 128 * 1024) {
            fseek(f, 0, SEEK_SET);
            char *buf = (char *)malloc((size_t)sz + 1);
            if (buf) {
                size_t n = fread(buf, 1, (size_t)sz, f);
                buf[n] = '\0';
                jval_t *root = jval_parse(buf);
                free(buf);
                if (root && root->type == JVAL_OBJECT) {
                    g_al.auto_run_on_boot = jval_bool(jval_get(root, "auto_run_on_boot"), false);
                    g_al.auto_open_ui = jval_bool(jval_get(root, "auto_open_ui"), false);
                    const jval_t *arr = jval_get(root, "items");
                    if (arr && arr->type == JVAL_ARRAY) {
                        for (size_t i = 0; i < arr->u.arr.len && g_al.count < MAX_AUTOLOAD_ITEMS; ++i) {
                            const jval_t *it = arr->u.arr.items[i];
                            if (!it || it->type != JVAL_OBJECT) continue;
                            const char *fp = jval_str(jval_get(it, "path"), "");
                            if (!fp[0]) continue;
                            autoload_item_t *dst = &g_al.items[g_al.count++];
                            strlcpy_s(dst->path, fp, sizeof(dst->path));
                            const char *lbl = jval_str(jval_get(it, "label"), "");
                            strlcpy_s(dst->label, lbl[0] ? lbl : base_name(fp), sizeof(dst->label));
                            int d = (int)jval_int(jval_get(it, "delay_after_ms"), 1500);
                            if (d < 0) d = 0;
                            if (d > 60000) d = 60000;
                            dst->delay_after_ms = d;
                            dst->enabled = jval_bool(jval_get(it, "enabled"), true);
                        }
                    }
                }
                jval_free(root);
            }
        }
        fclose(f);
    } else {
        save_locked();
    }
    register_all_names_locked();
    g_al_loaded = true;
}

void autoload_init(void) {
    pthread_mutex_lock(&g_al_mu);
    if (!g_al_loaded) load_locked();
    pthread_mutex_unlock(&g_al_mu);
}

static void read_litejb_text(char *out, size_t cap) {
    out[0] = '\0';
    char txt_path[MAX_PATH_LEN];
    snprintf(txt_path, sizeof(txt_path), "%s/ps5_autoloader/autoload.txt", plug_data_root());
    FILE *f = fopen(txt_path, "rb");
    if (!f) return;
    size_t n = fread(out, 1, cap - 1, f);
    fclose(f);
    out[n] = '\0';
}

static bool litejb_is_configured(void) {
    char buf[512];
    read_litejb_text(buf, sizeof(buf));
    return strstr(buf, "[PLUG]-ing - Payload.elf") != NULL;
}

static bool line_contains_ci(const char *hay, const char *needle) {
    if (!hay || !needle || !needle[0]) return false;
    size_t nl = strlen(needle);
    for (const char *p = hay; *p; ++p) {
        size_t i = 0;
        while (i < nl && p[i]) {
            char a = p[i];
            char b = needle[i];
            if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
            if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
            if (a != b) break;
            i++;
        }
        if (i == nl) return true;
    }
    return false;
}

/* Detect elfldr-ps5.elf or elfldr.elf (or any *elfldr*.elf) inside /data/ps5_autoloader/ */
static bool find_elfldr_in_autoloader(char *name_out, size_t cap) {
    name_out[0] = '\0';
    char dir[MAX_PATH_LEN];
    snprintf(dir, sizeof(dir), "%s/ps5_autoloader", plug_data_root());

    /* Prefer exact common names first */
    const char *pref[2] = { "elfldr-ps5.elf", "elfldr.elf" };
    struct stat st;
    for (int i = 0; i < 2; ++i) {
        char full[MAX_PATH_LEN + 48];
        snprintf(full, sizeof(full), "%s/%s", dir, pref[i]);
        if (stat(full, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) {
            strlcpy_s(name_out, pref[i], cap);
            return true;
        }
    }

    /* Fallback: any *elfldr*.elf in /data/ps5_autoloader/ */
    DIR *d = opendir(dir);
    if (!d) return false;
    struct dirent *ent;
    bool found = false;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        size_t l = strlen(ent->d_name);
        if (l > 4 && strcasecmp(ent->d_name + l - 4, ".elf") == 0 && line_contains_ci(ent->d_name, "elfldr")) {
            char full[MAX_PATH_LEN + 64];
            snprintf(full, sizeof(full), "%s/%s", dir, ent->d_name);
            if (stat(full, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) {
                strlcpy_s(name_out, ent->d_name, cap);
                found = true;
                break;
            }
        }
    }
    closedir(d);
    return found;
}

static bool litejb_has_backup(void) {
    char bak_path[MAX_PATH_LEN];
    snprintf(bak_path, sizeof(bak_path), "%s/ps5_autoloader/autoload.txt.bak", plug_data_root());
    struct stat st;
    return (stat(bak_path, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0);
}

void autoload_to_json(strbuf_t *sb) {
    pthread_mutex_lock(&g_al_mu);
    if (!g_al_loaded) load_locked();
    autoload_config_t snap = g_al;
    bool running = g_al_running;
    char st_copy[160];
    strlcpy_s(st_copy, g_al_status, sizeof(st_copy));
    pthread_mutex_unlock(&g_al_mu);

    bool litejb_ok = litejb_is_configured();
    bool has_bak = litejb_has_backup();
    char cur_txt[512];
    read_litejb_text(cur_txt, sizeof(cur_txt));

    char elf_dst[MAX_PATH_LEN + 48];
    snprintf(elf_dst, sizeof(elf_dst), "%s/ps5_autoloader/[PLUG]-ing - Payload.elf", plug_data_root());
    struct stat est;
    bool elf_exists = (stat(elf_dst, &est) == 0 && S_ISREG(est.st_mode) && est.st_size > 0);
    uint64_t elf_size = elf_exists ? (uint64_t)est.st_size : 0;

    char elfldr_name[64];
    bool elfldr_exists = find_elfldr_in_autoloader(elfldr_name, sizeof(elfldr_name));

    sb_append(sb, "{\"auto_run_on_boot\":");
    sb_append(sb, snap.auto_run_on_boot ? "true" : "false");
    sb_append(sb, ",\"auto_open_ui\":");
    sb_append(sb, snap.auto_open_ui ? "true" : "false");
    sb_append(sb, ",\"running\":");
    sb_append(sb, running ? "true" : "false");
    sb_append(sb, ",\"status\":");
    sb_append_json_str(sb, st_copy);
    sb_append(sb, ",\"litejb_configured\":");
    sb_append(sb, litejb_ok ? "true" : "false");
    sb_append(sb, ",\"litejb_has_backup\":");
    sb_append(sb, has_bak ? "true" : "false");
    sb_append(sb, ",\"litejb_elf_exists\":");
    sb_append(sb, elf_exists ? "true" : "false");
    {
        char esz[64];
        snprintf(esz, sizeof(esz), ",\"litejb_elf_size\":%llu", (unsigned long long)elf_size);
        sb_append(sb, esz);
    }
    sb_append(sb, ",\"litejb_elfldr_exists\":");
    sb_append(sb, elfldr_exists ? "true" : "false");
    sb_append(sb, ",\"litejb_elfldr_name\":");
    sb_append_json_str(sb, elfldr_name);
    sb_append(sb, ",\"litejb_current\":");
    sb_append_json_str(sb, cur_txt);
    sb_append(sb, ",\"items\":[");

    for (size_t i = 0; i < snap.count; ++i) {
        if (i > 0) sb_append_char(sb, ',');
        const autoload_item_t *it = &snap.items[i];
        struct stat st;
        bool exists = (stat(it->path, &st) == 0 && S_ISREG(st.st_mode));
        bool alive = proc_manager_is_running_name(it->path);
        char num[160];
        sb_append(sb, "{\"path\":");
        sb_append_json_str(sb, it->path);
        sb_append(sb, ",\"label\":");
        sb_append_json_str(sb, it->label);
        sb_append(sb, ",\"file\":");
        sb_append_json_str(sb, base_name(it->path));
        snprintf(num, sizeof(num), ",\"delay_after_ms\":%d,\"enabled\":%s,\"exists\":%s,\"running\":%s}",
                 it->delay_after_ms,
                 it->enabled ? "true" : "false",
                 exists ? "true" : "false",
                 alive ? "true" : "false");
        sb_append(sb, num);
    }
    sb_append(sb, "]}");
}

bool autoload_update_from_json(const char *json_str, char *err, size_t err_cap) {
    jval_t *root = jval_parse(json_str);
    if (!root || root->type != JVAL_OBJECT) {
        jval_free(root);
        if (err) strlcpy_s(err, "Invalid autoload JSON", err_cap);
        return false;
    }

    pthread_mutex_lock(&g_al_mu);
    if (!g_al_loaded) load_locked();

    const jval_t *v_run = jval_get(root, "auto_run_on_boot");
    if (v_run && v_run->type == JVAL_BOOL) g_al.auto_run_on_boot = v_run->u.b;

    const jval_t *v_ui = jval_get(root, "auto_open_ui");
    if (v_ui && v_ui->type == JVAL_BOOL) g_al.auto_open_ui = v_ui->u.b;

    const jval_t *arr = jval_get(root, "items");
    if (arr && arr->type == JVAL_ARRAY) {
        g_al.count = 0;
        for (size_t i = 0; i < arr->u.arr.len && g_al.count < MAX_AUTOLOAD_ITEMS; ++i) {
            const jval_t *it = arr->u.arr.items[i];
            if (!it || it->type != JVAL_OBJECT) continue;
            const char *fp = jval_str(jval_get(it, "path"), "");
            if (!fp[0]) continue;
            autoload_item_t *dst = &g_al.items[g_al.count++];
            strlcpy_s(dst->path, fp, sizeof(dst->path));
            const char *lbl = jval_str(jval_get(it, "label"), "");
            strlcpy_s(dst->label, lbl[0] ? lbl : base_name(fp), sizeof(dst->label));
            int d = (int)jval_int(jval_get(it, "delay_after_ms"), 1500);
            if (d < 0) d = 0;
            if (d > 60000) d = 60000;
            dst->delay_after_ms = d;
            dst->enabled = jval_bool(jval_get(it, "enabled"), true);
        }
    }

    register_all_names_locked();
    bool ok = save_locked();
    pthread_mutex_unlock(&g_al_mu);
    jval_free(root);

    if (!ok && err) strlcpy_s(err, "Failed saving autoload.json", err_cap);
    if (ok) logger_log("info", "autoload", "Saved Auto-Boot config (%zu items, boot=%d, open_ui=%d)",
                       g_al.count, g_al.auto_run_on_boot ? 1 : 0, g_al.auto_open_ui ? 1 : 0);
    return ok;
}

typedef struct {
    bool is_boot;
    int  http_port;
} autoload_job_t;

static void open_ps5_browser_ui(int http_port) {
#ifdef HOST_TEST
    logger_log("info", "autoload", "HOST_TEST: would open PS5 browser http://127.0.0.1:%d/", http_port);
#else
    char url[96];
    snprintf(url, sizeof(url), "http://127.0.0.1:%d/", http_port > 0 ? http_port : 1717);
    (void)sceUserServiceInitialize(NULL);
    int rc = sceSystemServiceLaunchWebBrowser(url, NULL);
    logger_log(rc == 0 ? "success" : "warn", "autoload", "Auto-open PS5 WebView (%s) rc=0x%08X", url, (unsigned)rc);
#endif
}

static void *autoload_worker(void *arg) {
    autoload_job_t *job = (autoload_job_t *)arg;
    bool is_boot = job->is_boot;
    int http_port = job->http_port;
    free(job);

    if (is_boot) {
        /* Give HTTP server and elfldr 1.5s to settle after Lite JB */
        usleep(1500000);
    }

    pthread_mutex_lock(&g_al_mu);
    if (!g_al_loaded) load_locked();
    autoload_config_t snap = g_al;
    if (is_boot && !snap.auto_run_on_boot && !snap.auto_open_ui) {
        pthread_mutex_unlock(&g_al_mu);
        return NULL;
    }
    if (g_al_running) {
        pthread_mutex_unlock(&g_al_mu);
        return NULL;
    }
    g_al_running = true;
    strlcpy_s(g_al_status, "Running Auto-Boot queue...", sizeof(g_al_status));
    pthread_mutex_unlock(&g_al_mu);

    app_config_t cfg;
    config_get(&cfg);

    int sent_cnt = 0;
    int skip_cnt = 0;
    int fail_cnt = 0;

    if (!is_boot || snap.auto_run_on_boot) {
        for (size_t i = 0; i < snap.count; ++i) {
            const autoload_item_t *it = &snap.items[i];
            if (!it->enabled) continue;

            if (proc_manager_is_running_name(it->path)) {
                skip_cnt++;
                logger_log("info", "autoload", "Skipped %s (already running)", base_name(it->path));
                continue;
            }

            pthread_mutex_lock(&g_al_mu);
            snprintf(g_al_status, sizeof(g_al_status), "Sending %s...", base_name(it->path));
            pthread_mutex_unlock(&g_al_mu);

            elf_send_result_t res;
            elf_send_loopback(it->path, cfg.elfldr_port, cfg.tcp_timeout_sec, &res);
            if (res.ok) {
                sent_cnt++;
                proc_manager_register_name(it->path);
                logger_log("success", "autoload", "Auto-started %s (%llu bytes in %d ms)",
                           base_name(it->path), (unsigned long long)res.bytes_sent, res.elapsed_ms);
            } else {
                fail_cnt++;
                logger_log("error", "autoload", "Auto-start failed %s: %s", base_name(it->path), res.error);
            }

            if (it->delay_after_ms > 0) {
                usleep((useconds_t)it->delay_after_ms * 1000u);
            }
        }

        if (sent_cnt > 0 || fail_cnt > 0) {
            char toast[128];
            snprintf(toast, sizeof(toast), "Auto-Boot: %d sent, %d skipped, %d failed",
                     sent_cnt, skip_cnt, fail_cnt);
            ps5_notify_toast("[PLUG]-ing - Payload", toast);
        }
    }

    pthread_mutex_lock(&g_al_mu);
    g_al_running = false;
    snprintf(g_al_status, sizeof(g_al_status), "Done (%d sent, %d skipped, %d failed)",
             sent_cnt, skip_cnt, fail_cnt);
    pthread_mutex_unlock(&g_al_mu);

    if (is_boot && snap.auto_open_ui) {
        usleep(500000);
        open_ps5_browser_ui(http_port);
    }

    return NULL;
}

static bool spawn_autoload(bool is_boot, int http_port) {
    autoload_job_t *job = (autoload_job_t *)malloc(sizeof(*job));
    if (!job) return false;
    job->is_boot = is_boot;
    job->http_port = http_port;

    pthread_t th;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, PLUG_THREAD_STACK);
    bool ok = (pthread_create(&th, &attr, autoload_worker, job) == 0);
    pthread_attr_destroy(&attr);
    if (!ok) free(job);
    return ok;
}

void autoload_trigger_on_boot(int http_port) {
    autoload_init();
    pthread_mutex_lock(&g_al_mu);
    bool need = g_al.auto_run_on_boot || g_al.auto_open_ui;
    pthread_mutex_unlock(&g_al_mu);
    if (need) {
        (void)spawn_autoload(true, http_port);
    }
}

bool autoload_run_now(char *err, size_t err_cap) {
    autoload_init();
    pthread_mutex_lock(&g_al_mu);
    if (g_al_running) {
        pthread_mutex_unlock(&g_al_mu);
        if (err) strlcpy_s(err, "Auto-Boot sequence is already running", err_cap);
        return false;
    }
    pthread_mutex_unlock(&g_al_mu);

    app_config_t cfg;
    config_get(&cfg);
    if (!spawn_autoload(false, cfg.http_port)) {
        if (err) strlcpy_s(err, "Failed to start Auto-Boot thread", err_cap);
        return false;
    }
    return true;
}

static bool copy_file_bytes(const char *src, const char *dst) {
    FILE *in = fopen(src, "rb");
    if (!in) return false;
    char tmp[MAX_PATH_LEN + 8];
    snprintf(tmp, sizeof(tmp), "%s.tmp", dst);
    FILE *out = fopen(tmp, "wb");
    if (!out) {
        fclose(in);
        return false;
    }
    uint8_t *buf = (uint8_t *)malloc(32768);
    if (!buf) {
        fclose(in);
        fclose(out);
        remove(tmp);
        return false;
    }
    bool ok = true;
    size_t n;
    while ((n = fread(buf, 1, 32768, in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            ok = false;
            break;
        }
    }
    free(buf);
    fclose(in);
    if (fclose(out) != 0) ok = false;
    if (!ok) {
        remove(tmp);
        return false;
    }
    return rename(tmp, dst) == 0;
}

static bool is_pldmgr_line(const char *line) {
    return line_contains_ci(line, "pldmgr") ||
           line_contains_ci(line, "payload-manager") ||
           line_contains_ci(line, "payload_manager");
}

static bool is_plug_line(const char *line) {
    return line_contains_ci(line, "[plug]-ing - payload.elf");
}

bool autoload_install_litejb(bool append_mode, char *msg_out, size_t msg_cap) {
    char dir[MAX_PATH_LEN];
    char txt[MAX_PATH_LEN + 32];
    char bak[MAX_PATH_LEN + 40];
    char elf_dst[MAX_PATH_LEN + 48];
    snprintf(dir, sizeof(dir), "%s/ps5_autoloader", plug_data_root());
    snprintf(txt, sizeof(txt), "%s/autoload.txt", dir);
    snprintf(bak, sizeof(bak), "%s/autoload.txt.bak", dir);
    snprintf(elf_dst, sizeof(elf_dst), "%s/[PLUG]-ing - Payload.elf", dir);

    if (mkdir(dir, 0777) != 0 && errno != EEXIST) {
        snprintf(msg_out, msg_cap, "Cannot create %s: %s", dir, strerror(errno));
        return false;
    }

    /* First verify/try copying [PLUG]-ing - Payload.elf into /data/ps5_autoloader/ BEFORE modifying autoload.txt */
    struct stat st;
    bool elf_ready = (stat(elf_dst, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0);
    if (!elf_ready) {
        const char *candidates[9] = {
            "/data/ps5_autoloader/plug-ing-payload.elf",
            "/data/ps5_autoloader/PLUG.-ing.-.Payload.elf",
            "/data/OnionHEN/payloads/[PLUG]-ing - Payload.elf",
            "/data/OnionHEN/payloads/plug-ing-payload.elf",
            "/data/pldmgr/payloads/local/[PLUG]-ing - Payload.elf",
            "/data/pldmgr/payloads/[PLUG]-ing - Payload.elf",
            "/data/payloads/[PLUG]-ing - Payload.elf",
            "/data/plug_payloads/[PLUG]-ing - Payload.elf",
            "/data/homebrew/[PLUG]-ing - Payload.elf"
        };
        for (int i = 0; i < 9; ++i) {
            if (stat(candidates[i], &st) == 0 && S_ISREG(st.st_mode)) {
                if (copy_file_bytes(candidates[i], elf_dst)) {
                    elf_ready = true;
                    break;
                }
            }
        }
    }

    if (!elf_ready) {
        snprintf(msg_out, msg_cap,
                 "Upload [PLUG]-ing - Payload.elf to %s first before linking Lite JB!",
                 dir);
        logger_log("warn", "autoload", "%s", msg_out);
        return false;
    }

    /* Backup existing autoload.txt once if it doesn't already contain [PLUG]-ing */
    char existing[1024];
    read_litejb_text(existing, sizeof(existing));
    if (stat(txt, &st) == 0 && existing[0] && !is_plug_line(existing)) {
        (void)copy_file_bytes(txt, bak);
    }

    /* Rebuild autoload.txt preserving ALL existing entries (elfldr.elf, ftpsrv, delays, etc.) */
    strbuf_t out;
    sb_init(&out, 512);
    bool inserted_plug = false;
    bool saw_elfldr = false;

    const char *p = existing;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        char line[256];
        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, p, len);
        line[len] = '\0';
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == ' ' || line[len - 1] == '\t')) {
            line[--len] = '\0';
        }
        p = nl ? (nl + 1) : (p + strlen(p));
        if (len == 0) continue;

        if (line_contains_ci(line, "elfldr")) saw_elfldr = true;

        if (is_plug_line(line)) {
            if (!inserted_plug) {
                sb_append(&out, "[PLUG]-ing - Payload.elf\n");
                inserted_plug = true;
            }
            continue;
        }

        if (!append_mode && is_pldmgr_line(line)) {
            /* Replace ONLY Payload Manager line with [PLUG]-ing, keeping everything else intact */
            if (!inserted_plug) {
                sb_append(&out, "[PLUG]-ing - Payload.elf\n");
                inserted_plug = true;
            }
            continue;
        }

        sb_append(&out, line);
        sb_append_char(&out, '\n');
    }

    /* Detect elfldr-ps5.elf / elfldr.elf inside /data/ps5_autoloader/ (or copy from common folders if missing) */
    char elfldr_name[64];
    bool have_elfldr_file = find_elfldr_in_autoloader(elfldr_name, sizeof(elfldr_name));
    if (!have_elfldr_file) {
        const char *elf_srcs[8] = {
            "/data/pldmgr/payloads/local/elfldr-ps5.elf",
            "/data/pldmgr/payloads/local/elfldr.elf",
            "/data/pldmgr/payloads/elfldr-ps5.elf",
            "/data/pldmgr/payloads/elfldr.elf",
            "/data/OnionHEN/payloads/elfldr-ps5.elf",
            "/data/OnionHEN/payloads/elfldr.elf",
            "/data/payloads/elfldr-ps5.elf",
            "/data/payloads/elfldr.elf"
        };
        for (int i = 0; i < 8; ++i) {
            if (stat(elf_srcs[i], &st) == 0 && S_ISREG(st.st_mode)) {
                const char *bn = base_name(elf_srcs[i]);
                char elfldr_dst[MAX_PATH_LEN + 64];
                snprintf(elfldr_dst, sizeof(elfldr_dst), "%s/%s", dir, bn);
                if (copy_file_bytes(elf_srcs[i], elfldr_dst)) {
                    strlcpy_s(elfldr_name, bn, sizeof(elfldr_name));
                    have_elfldr_file = true;
                    break;
                }
            }
        }
    }

    if (!inserted_plug) {
        sb_append(&out, "[PLUG]-ing - Payload.elf\n");
    }
    if (!saw_elfldr && have_elfldr_file && elfldr_name[0]) {
        sb_append(&out, elfldr_name);
        sb_append_char(&out, '\n');
    }

    FILE *f = fopen(txt, "wb");
    if (!f) {
        sb_free(&out);
        snprintf(msg_out, msg_cap, "Cannot write %s: %s", txt, strerror(errno));
        return false;
    }
    fwrite(out.data, 1, out.len, f);
    fclose(f);
    sb_free(&out);

    if (have_elfldr_file) {
        snprintf(msg_out, msg_cap,
                 append_mode ? "Appended [PLUG]-ing to %s (verified %s!)"
                             : "Updated %s with [PLUG]-ing + %s (port 9021 ready!)",
                 txt, elfldr_name);
    } else {
        snprintf(msg_out, msg_cap,
                 "Updated %s — Warning: elfldr-ps5.elf not found in %s/ (copy elfldr-ps5.elf for LAN port 9021)",
                 txt, dir);
    }
    logger_log(have_elfldr_file ? "success" : "warn", "autoload", "%s", msg_out);
    return true;
}

bool autoload_restore_litejb(char *msg_out, size_t msg_cap) {
    char dir[MAX_PATH_LEN];
    char txt[MAX_PATH_LEN + 32];
    char bak[MAX_PATH_LEN + 40];
    snprintf(dir, sizeof(dir), "%s/ps5_autoloader", plug_data_root());
    snprintf(txt, sizeof(txt), "%s/autoload.txt", dir);
    snprintf(bak, sizeof(bak), "%s/autoload.txt.bak", dir);

    struct stat st;
    if (stat(bak, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) {
        if (copy_file_bytes(bak, txt)) {
            remove(bak);
            snprintf(msg_out, msg_cap, "Restored original %s from autoload.txt.bak!", txt);
            logger_log("success", "autoload", "%s", msg_out);
            return true;
        }
    }

    /* No .bak existed = Lite JB originally had NO autoload.txt (built-in Payload Manager fallback)!
     * Removing autoload.txt cleanly restores Lite JB's built-in elfldr + Payload Manager! */
    if (remove(txt) == 0 || errno == ENOENT) {
        snprintf(msg_out, msg_cap, "Removed %s — Lite JB reverted to built-in Payload Manager!", txt);
        logger_log("success", "autoload", "%s", msg_out);
        return true;
    }

    snprintf(msg_out, msg_cap, "Failed removing %s: %s", txt, strerror(errno));
    return false;
}

bool autoload_copy_elf_from_data(const char *src_path, bool run_now, uint64_t *size_out, char *msg_out, size_t msg_cap) {
    if (size_out) *size_out = 0;
    char safe_src[MAX_PATH_LEN];
    if (!scanner_resolve_safe(src_path, safe_src, sizeof(safe_src))) {
        strlcpy_s(msg_out, "File not found or outside /data", msg_cap);
        return false;
    }

    FILE *chk = fopen(safe_src, "rb");
    if (!chk) {
        snprintf(msg_out, msg_cap, "Cannot open %s", safe_src);
        return false;
    }
    uint8_t magic[4] = {0, 0, 0, 0};
    size_t nr = fread(magic, 1, 4, chk);
    fclose(chk);
    if (nr < 4 || magic[0] != 0x7f || magic[1] != 'E' || magic[2] != 'L' || magic[3] != 'F') {
        strlcpy_s(msg_out, "Selected file is not a valid PS5 .elf binary", msg_cap);
        return false;
    }

    char dir[MAX_PATH_LEN];
    char dst[MAX_PATH_LEN + 64];
    snprintf(dir, sizeof(dir), "%s/ps5_autoloader", plug_data_root());
    snprintf(dst, sizeof(dst), "%s/[PLUG]-ing - Payload.elf", dir);
    (void)mkdir(dir, 0777);

    if (strcmp(safe_src, dst) != 0) {
        if (!copy_file_bytes(safe_src, dst)) {
            snprintf(msg_out, msg_cap, "Failed copying to %s", dst);
            return false;
        }
    }

    struct stat st;
    uint64_t sz = (stat(dst, &st) == 0) ? (uint64_t)st.st_size : 0;
    if (size_out) *size_out = sz;

    snprintf(msg_out, msg_cap, "Copied %s (%llu bytes) to /data/ps5_autoloader/[PLUG]-ing - Payload.elf",
             base_name(safe_src), (unsigned long long)sz);
    logger_log("success", "update", "%s (run_now=%d)", msg_out, run_now ? 1 : 0);

    if (run_now) {
        autoload_schedule_self_reload(900);
    }
    return true;
}

static void *self_reload_thread(void *arg) {
    int delay_ms = *(int *)arg;
    free(arg);
    if (delay_ms < 200) delay_ms = 800;
    usleep((useconds_t)delay_ms * 1000u);

    app_config_t cfg;
    config_get(&cfg);
    char elf_dst[MAX_PATH_LEN + 48];
    snprintf(elf_dst, sizeof(elf_dst), "%s/ps5_autoloader/[PLUG]-ing - Payload.elf", plug_data_root());
    logger_log("info", "update", "Self-updating: launching %s via 127.0.0.1:%d...", elf_dst, cfg.elfldr_port);
    ps5_notify_toast("[PLUG]-ing - Payload", "Updating to new version...");
    elf_send_result_t res;
    elf_send_loopback(elf_dst, cfg.elfldr_port, cfg.tcp_timeout_sec, &res);
    if (!res.ok) {
        logger_log("error", "update", "Self-update launch failed: %s", res.error);
    }
    return NULL;
}

void autoload_schedule_self_reload(int delay_ms) {
    int *p = (int *)malloc(sizeof(int));
    if (!p) return;
    *p = delay_ms;
    pthread_t th;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, PLUG_THREAD_STACK);
    if (pthread_create(&th, &attr, self_reload_thread, p) != 0) {
        free(p);
    }
    pthread_attr_destroy(&attr);
}
