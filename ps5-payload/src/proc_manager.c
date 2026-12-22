#include "proc_manager.h"
#include "config.h"
#include "elf_sender.h"
#include "logger.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef HOST_TEST
#include <ps5/kernel.h>
#include <sys/sysctl.h>
#include <sys/user.h>
extern int sceSystemStateMgrEnterStandby(int mode);
#endif
#include "app_launcher.h"

#define MAX_KNOWN_NAMES 64
#define MAX_PROC_ROWS   128
#define MAX_REST_SAVED  16

typedef struct {
    char name[128];
    char path[MAX_PATH_LEN];
} known_entry_t;

typedef struct {
    char name[128];
    char path[MAX_PATH_LEN];
    bool restored;
} rest_saved_item_t;

static pthread_mutex_t   g_known_mu = PTHREAD_MUTEX_INITIALIZER;
static known_entry_t     g_known[MAX_KNOWN_NAMES];
static size_t            g_known_count = 0;

static pthread_mutex_t   g_rest_mu = PTHREAD_MUTEX_INITIALIZER;
static rest_saved_item_t g_rest_saved[MAX_REST_SAVED];
static size_t            g_rest_saved_count = 0;
static bool              g_rest_pending = false;
static bool              g_rest_restoring = false;
static time_t            g_rest_last_run = 0;
static time_t            g_standby_guard_until = 0;
static char              g_rest_status[160] = "";

static const char *base_name(const char *p) {
    if (!p) return "";
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

static bool ci_contains(const char *hay, const char *needle) {
    if (!hay || !needle || !needle[0]) return false;
    size_t nl = strlen(needle);
    for (const char *p = hay; *p; ++p) {
        size_t i = 0;
        while (i < nl && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nl) return true;
    }
    return false;
}

static bool ci_starts_with(const char *s, const char *prefix) {
    if (!s || !prefix) return false;
    while (*prefix) {
        if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) return false;
        s++;
        prefix++;
    }
    return true;
}

void proc_manager_register_name(const char *path_or_name) {
    if (!path_or_name || !path_or_name[0]) return;
    const char *bn = base_name(path_or_name);
    if (!bn || !bn[0]) return;
    bool has_full_path = (path_or_name[0] == '/');

    pthread_mutex_lock(&g_known_mu);
    for (size_t i = 0; i < g_known_count; ++i) {
        if (strcasecmp(g_known[i].name, bn) == 0) {
            if (has_full_path) {
                strlcpy_s(g_known[i].path, path_or_name, sizeof(g_known[i].path));
            }
            pthread_mutex_unlock(&g_known_mu);
            return;
        }
    }
    known_entry_t *dst = NULL;
    if (g_known_count < MAX_KNOWN_NAMES) {
        dst = &g_known[g_known_count++];
    } else {
        memmove(&g_known[0], &g_known[1], (MAX_KNOWN_NAMES - 1) * sizeof(g_known[0]));
        dst = &g_known[MAX_KNOWN_NAMES - 1];
    }
    memset(dst, 0, sizeof(*dst));
    strlcpy_s(dst->name, bn, sizeof(dst->name));
    if (has_full_path) {
        strlcpy_s(dst->path, path_or_name, sizeof(dst->path));
    }
    pthread_mutex_unlock(&g_known_mu);
}

static void resolve_display_name(const char *comm, bool is_self, char *out, size_t cap) {
    if (is_self) {
        strlcpy_s(out, "[PLUG]-ing - Payload.elf", cap);
        return;
    }
    size_t cl = strlen(comm);
    if (cl >= 4) {
        pthread_mutex_lock(&g_known_mu);
        for (size_t i = 0; i < g_known_count; ++i) {
            /* FreeBSD ki_comm truncates at 19 chars; match prefix or exact */
            if (strncasecmp(g_known[i].name, comm, cl) == 0) {
                strlcpy_s(out, g_known[i].name, cap);
                pthread_mutex_unlock(&g_known_mu);
                return;
            }
        }
        pthread_mutex_unlock(&g_known_mu);
    }
    strlcpy_s(out, comm, cap);
}

static bool file_is_regular(const char *p) {
    if (!p || !p[0]) return false;
    struct stat st;
    return stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static void strip_elf_ext(const char *src, char *dst, size_t cap) {
    strlcpy_s(dst, src ? src : "", cap);
    size_t l = strlen(dst);
    if (l > 4 && (strcasecmp(dst + l - 4, ".elf") == 0 || strcasecmp(dst + l - 4, ".bin") == 0)) {
        dst[l - 4] = '\0';
    }
}

static int score_elf_match(const char *fn, const char *parent_dir,
                           const char *display_name, const char *comm) {
    if (!fn || !fn[0]) return 0;
    size_t fl = strlen(fn);
    if (fl <= 4) return 0;
    if (strcasecmp(fn + fl - 4, ".elf") != 0 && strcasecmp(fn + fl - 4, ".bin") != 0) return 0;

    if (display_name && display_name[0] && strcasecmp(fn, display_name) == 0) return 100;
    if (comm && comm[0] && strcasecmp(fn, comm) == 0) return 98;

    char fn_stem[128], dn_stem[128], cm_stem[128];
    strip_elf_ext(fn, fn_stem, sizeof(fn_stem));
    strip_elf_ext(display_name, dn_stem, sizeof(dn_stem));
    strip_elf_ext(comm, cm_stem, sizeof(cm_stem));

    if (dn_stem[0] && strcasecmp(fn_stem, dn_stem) == 0) return 92;
    if (cm_stem[0] && strcasecmp(fn_stem, cm_stem) == 0) return 90;

    if (comm && comm[0]) {
        size_t cl = strlen(comm);
        if (cl >= 5 && strncasecmp(fn, comm, cl) == 0) return 82;
    }

    /* Versioned or prefixed ELF names (e.g. ShadowMountPlus-v1.5.elf, ps5-tailscale.elf) */
    if (strlen(dn_stem) >= 4 && ci_contains(fn_stem, dn_stem)) return 72;
    if (strlen(cm_stem) >= 4 && ci_contains(fn_stem, cm_stem)) return 68;

    /* Folder-based match (e.g. /data/pldmgr/payloads/repo/tailscale/payload.elf) */
    if (parent_dir && parent_dir[0]) {
        const char *pbase = base_name(parent_dir);
        if (strlen(dn_stem) >= 4 && (strcasecmp(pbase, dn_stem) == 0 || ci_contains(pbase, dn_stem))) return 60;
        if (strlen(cm_stem) >= 4 && (strcasecmp(pbase, cm_stem) == 0 || ci_contains(pbase, cm_stem))) return 55;
    }
    return 0;
}

static bool skip_heavy_dir(const char *name) {
    if (!name || name[0] == '.') return true;
    if (strcasecmp(name, "games") == 0 || strcasecmp(name, "pkg") == 0 ||
        strcasecmp(name, "pfs") == 0 || strcasecmp(name, "savedata") == 0 ||
        strcasecmp(name, "sce_sys") == 0 || strcasecmp(name, "user") == 0 ||
        strcasecmp(name, "app") == 0 || strcasecmp(name, "tmp") == 0 ||
        strcasecmp(name, "cache") == 0 || strcasecmp(name, "logs") == 0 ||
        strcasecmp(name, "icons") == 0 || strcasecmp(name, "images") == 0 ||
        strcasecmp(name, "assets") == 0 || strcasecmp(name, "backups") == 0 ||
        ci_starts_with(name, "PPSA") || ci_starts_with(name, "CUSA") ||
        ci_starts_with(name, "NPXS")) {
        return true;
    }
    return false;
}

typedef struct {
    const char *display_name;
    const char *comm;
    char        best_path[MAX_PATH_LEN];
    int         best_score;
    int         dirs_visited;
} elf_search_t;

static void scan_dir_recursive(const char *dir, int depth, int max_depth, elf_search_t *ctx) {
    if (!dir || !dir[0] || depth > max_depth || ctx->best_score >= 100 || ctx->dirs_visited >= 400) return;
    DIR *d = opendir(dir);
    if (!d) return;
    ctx->dirs_visited++;

    char (*subdirs)[MAX_PATH_LEN] = (depth < max_depth) ? (char (*)[MAX_PATH_LEN])malloc(32 * MAX_PATH_LEN) : NULL;
    int sub_cnt = 0;
    struct dirent *ent;

    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char full[MAX_PATH_LEN];
        snprintf(full, sizeof(full), "%s/%s", dir, ent->d_name);

        struct stat st;
        if (stat(full, &st) != 0) continue;

        if (S_ISREG(st.st_mode)) {
            int sc = score_elf_match(ent->d_name, dir, ctx->display_name, ctx->comm);
            if (sc > ctx->best_score) {
                ctx->best_score = sc;
                strlcpy_s(ctx->best_path, full, sizeof(ctx->best_path));
                if (sc >= 100) break;
            }
        } else if (S_ISDIR(st.st_mode) && subdirs && sub_cnt < 32) {
            if (!skip_heavy_dir(ent->d_name)) {
                strlcpy_s(subdirs[sub_cnt++], full, MAX_PATH_LEN);
            }
        }
    }
    closedir(d);

    if (subdirs) {
        for (int i = 0; i < sub_cnt && ctx->best_score < 100 && ctx->dirs_visited < 400; ++i) {
            scan_dir_recursive(subdirs[i], depth + 1, max_depth, ctx);
        }
        free(subdirs);
    }
}

static bool resolve_elf_path(const char *display_name, const char *comm, char *out_path, size_t cap) {
    out_path[0] = '\0';

    /* 1. Fast path: check registered full paths (from sent payloads, presets, auto-boot) */
    pthread_mutex_lock(&g_known_mu);
    for (size_t i = 0; i < g_known_count; ++i) {
        if (g_known[i].path[0] == '/' &&
            score_elf_match(g_known[i].name, NULL, display_name, comm) >= 82 &&
            file_is_regular(g_known[i].path)) {
            strlcpy_s(out_path, g_known[i].path, cap);
            pthread_mutex_unlock(&g_known_mu);
            return true;
        }
    }
    pthread_mutex_unlock(&g_known_mu);

    elf_search_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.display_name = display_name;
    ctx.comm = comm;

    /* 2. Priority recursive search in Payload Manager (pldmgr) & common PS5 payload folders */
    app_config_t cfg;
    config_get(&cfg);
    const char *root = plug_data_root();
    char roots[9][MAX_PATH_LEN];
    int rc = 0;
    snprintf(roots[rc++], sizeof(roots[0]), "%s/pldmgr/payloads", root);
    snprintf(roots[rc++], sizeof(roots[0]), "%s/pldmgr", root);
    strlcpy_s(roots[rc++], cfg.default_scan_dir, sizeof(roots[0]));
    snprintf(roots[rc++], sizeof(roots[0]), "%s/ps5_autoloader", root);
    snprintf(roots[rc++], sizeof(roots[0]), "%s/OnionHEN/payloads", root);
    snprintf(roots[rc++], sizeof(roots[0]), "%s/payloads", root);
    snprintf(roots[rc++], sizeof(roots[0]), "%s/etaHEN/payloads", root);
    snprintf(roots[rc++], sizeof(roots[0]), "%s/homebrew", root);
    snprintf(roots[rc++], sizeof(roots[0]), "%s/ps5-payload-manager", root);

    for (int i = 0; i < rc && ctx.best_score < 100; ++i) {
        scan_dir_recursive(roots[i], 0, 5, &ctx);
    }

    /* 3. Fallback: scan /data recursively up to depth 4 (skipping heavy game/system dirs) */
    if (ctx.best_score < 82) {
        ctx.dirs_visited = 0;
        scan_dir_recursive(root, 0, 4, &ctx);
    }

    if (ctx.best_score > 0 && ctx.best_path[0]) {
        strlcpy_s(out_path, ctx.best_path, cap);
        proc_manager_register_name(out_path);
        return true;
    }

    return false;
}

static bool ends_with_ci(const char *s, const char *suf) {
    size_t sl = strlen(s), fl = strlen(suf);
    if (sl < fl) return false;
    return strcasecmp(s + sl - fl, suf) == 0;
}

static bool is_system_proc(pid_t pid, vm_size_t ki_size, long ki_flag, const char *comm) {
    if (pid <= 1) return true;
    /* All FreeBSD/PS5 kernel threads have VSZ == 0 or P_KPROC (0x4): intr, idle, usb, geom, cam, pagedaemon, etc. */
    if (ki_size == 0 || (ki_flag & 0x4L) != 0) return true;
    if (!comm || !comm[0]) return true;
    /* Any Sony signed .self binary is a PS5 OS/system process (e.g. webrtc_daemon.self, WebProcess.self) */
    if (ends_with_ci(comm, ".self")) return true;
    if (strncmp(comm, "Sce", 3) == 0 || strncmp(comm, "sce", 3) == 0) return true;
    if (strncmp(comm, "Agc", 3) == 0 || strncmp(comm, "agc", 3) == 0) return true; /* AgcCompositor.elf */
    if (ci_starts_with(comm, "fs_cleaner")) return true;                            /* fs_cleaner.elf */
    if (strncmp(comm, "NPXS", 4) == 0 || strncmp(comm, "PPSA", 4) == 0 || strncmp(comm, "CUSA", 4) == 0) return true;
    if (ci_starts_with(comm, "Orbis") || ci_starts_with(comm, "Prospero") || ci_starts_with(comm, "Rnps")) return true;
    if (strcmp(comm, "kernel") == 0 || strcmp(comm, "init") == 0 || strcmp(comm, "sh") == 0 ||
        strcmp(comm, "eboot.bin") == 0 || strcmp(comm, "mini-syscore.elf") == 0 ||
        strcmp(comm, "elfldr") == 0 || strcmp(comm, "elfldr.elf") == 0 ||
        ci_starts_with(comm, "webrtc") || ci_starts_with(comm, "redis") ||
        ci_starts_with(comm, "fsck") || ci_starts_with(comm, "mount") || ci_starts_with(comm, "decid")) {
        return true;
    }
    return false;
}

static bool is_helper_child_proc(const char *comm) {
    if (!comm || !comm[0]) return false;
    /* Internal child/worker processes spawned by parent payloads (e.g. ps5upload -> ps5u-inst-conn) */
    if (ci_starts_with(comm, "ps5u-")) return true;
    return false;
}

static bool is_essential_payload(bool is_self, bool is_sys, const char *name) {
    if (is_self || is_sys) return true;
    /* Keep core HEN/kstuff, Payload Manager (pldmgr), and [PLUG]-ing alive across Rest Mode */
    if (ci_contains(name, "kstuff") || ci_contains(name, "elfldr") ||
        ci_contains(name, "pldmgr") || ci_contains(name, "payload-manager") ||
        ci_contains(name, "etahen") || ci_contains(name, "onionhen") ||
        ci_contains(name, "nexhen") || ci_contains(name, "plug")) {
        return true;
    }
    return false;
}

typedef struct {
    pid_t    pid;
    char     name[128];
    char     comm[32];
    uint64_t rss_bytes;
    uint64_t vsz_bytes;
    int64_t  uptime_sec;
    int      threads;
    bool     is_self;
    bool     is_sys;
    bool     is_helper;
    bool     essential;
} proc_row_t;

static int cmp_proc_row(const void *a, const void *b) {
    const proc_row_t *pa = (const proc_row_t *)a;
    const proc_row_t *pb = (const proc_row_t *)b;
    if (pa->is_sys != pb->is_sys) return pa->is_sys ? 1 : -1;
    if (pa->is_self != pb->is_self) return pa->is_self ? -1 : 1;
    if (pb->rss_bytes != pa->rss_bytes) return (pb->rss_bytes > pa->rss_bytes) ? 1 : -1;
    return (int)(pa->pid - pb->pid);
}

static size_t snapshot_procs(proc_row_t *rows, size_t cap, bool include_system) {
    size_t count = 0;
#ifdef HOST_TEST
    if (count < cap) {
        proc_row_t *r = &rows[count++];
        memset(r, 0, sizeof(*r));
        r->pid = getpid();
        strlcpy_s(r->name, "[PLUG]-ing - Payload.elf", sizeof(r->name));
        strlcpy_s(r->comm, "[PLUG]-ing - Paylo", sizeof(r->comm));
        r->rss_bytes = 920 * 1024;
        r->vsz_bytes = 8 * 1024 * 1024;
        r->uptime_sec = 120;
        r->threads = 3;
        r->is_self = true;
        r->is_sys = false;
        r->essential = true;
    }
    (void)include_system;
    return count;
#else
    int mib[3] = { CTL_KERN, KERN_PROC, KERN_PROC_PROC };
    size_t len = 0;
    if (sysctl(mib, 3, NULL, &len, NULL, 0) != 0 || len == 0 || len > 4 * 1024 * 1024) {
        return 0;
    }
    /* Add small headroom in case a new process spawns between calls */
    len += len / 8 + 4096;
    unsigned char *buf = (unsigned char *)malloc(len);
    if (!buf) return 0;

    if (sysctl(mib, 3, buf, &len, NULL, 0) != 0) {
        free(buf);
        return 0;
    }

    pid_t mypid = getpid();
    long pg = getpagesize();
    uint64_t page_sz = (pg > 0) ? (uint64_t)pg : 16384ULL;
    time_t now = time(NULL);

    size_t off = 0;
    while (off + sizeof(struct kinfo_proc) <= len && count < cap) {
        struct kinfo_proc *kp = (struct kinfo_proc *)(buf + off);
        if (kp->ki_structsize <= 0) break;

        bool is_self = (kp->ki_pid == mypid);
        bool is_sys = !is_self && is_system_proc(kp->ki_pid, kp->ki_size, kp->ki_flag, kp->ki_comm);
        bool is_helper = !is_self && !is_sys && is_helper_child_proc(kp->ki_comm);

        if (include_system || (!is_sys && !is_helper)) {
            proc_row_t *r = &rows[count++];
            memset(r, 0, sizeof(*r));
            r->pid = kp->ki_pid;
            strlcpy_s(r->comm, kp->ki_comm, sizeof(r->comm));
            resolve_display_name(kp->ki_comm, is_self, r->name, sizeof(r->name));
            r->rss_bytes = (kp->ki_rssize > 0) ? ((uint64_t)kp->ki_rssize * page_sz) : 0;
            r->vsz_bytes = (uint64_t)kp->ki_size;
            if (kp->ki_start.tv_sec > 0 && now >= kp->ki_start.tv_sec) {
                r->uptime_sec = (int64_t)(now - kp->ki_start.tv_sec);
            } else {
                r->uptime_sec = 0;
            }
            r->threads = kp->ki_numthreads > 0 ? kp->ki_numthreads : 1;
            r->is_self = is_self;
            r->is_sys = is_sys;
            r->is_helper = is_helper;
            r->essential = is_essential_payload(is_self, is_sys, r->name);
        }

        off += (size_t)kp->ki_structsize;
    }

    free(buf);
    if (count > 1) {
        qsort(rows, count, sizeof(proc_row_t), cmp_proc_row);
    }
    return count;
#endif
}

bool proc_manager_is_running_name(const char *path_or_name) {
    const char *bn = base_name(path_or_name);
    if (!bn || !bn[0]) return false;

    /* Prepare stem (without .elf/.bin) and base token before '_' or '-' (e.g. kstuff-ng_v1.05 -> kstuff) */
    char stem[128];
    strip_elf_ext(bn, stem, sizeof(stem));
    size_t sl = strlen(stem);

    char base_tok[128];
    strlcpy_s(base_tok, stem, sizeof(base_tok));
    for (char *q = base_tok; *q; ++q) {
        if (*q == '_' || *q == '-') {
            *q = '\0';
            break;
        }
    }
    size_t bl = strlen(base_tok);

    proc_row_t *rows = (proc_row_t *)calloc(MAX_PROC_ROWS, sizeof(proc_row_t));
    if (!rows) return false;
    size_t n = snapshot_procs(rows, MAX_PROC_ROWS, true);

    bool found = false;
    for (size_t i = 0; i < n; ++i) {
        if (rows[i].is_sys) continue;
        char cstem[64];
        strip_elf_ext(rows[i].comm, cstem, sizeof(cstem));
        size_t cl = strlen(rows[i].comm);
        size_t csl = strlen(cstem);
        if (strcasecmp(rows[i].name, bn) == 0 ||
            strcasecmp(rows[i].comm, bn) == 0 ||
            (cl >= 4 && strncasecmp(bn, rows[i].comm, cl) == 0) ||
            (sl >= 4 && strcasecmp(cstem, stem) == 0) ||
            (sl >= 6 && csl >= 6 && strncasecmp(stem, cstem, (sl < csl ? sl : csl)) == 0) ||
            (bl >= 4 && csl >= 4 && strcasecmp(base_tok, cstem) == 0)) {
            found = true;
            break;
        }
    }
    free(rows);
    return found;
}

void proc_manager_list_json(bool include_system, strbuf_t *sb) {
    proc_row_t *rows = (proc_row_t *)calloc(MAX_PROC_ROWS, sizeof(proc_row_t));
    if (!rows) {
        sb_append(sb, "{\"ok\":false,\"payload_count\":0,\"total_payload_rss_bytes\":0,\"processes\":[]}");
        return;
    }

    size_t n = snapshot_procs(rows, MAX_PROC_ROWS, include_system);
    size_t payload_cnt = 0;
    uint64_t total_payload_rss = 0;
    for (size_t i = 0; i < n; ++i) {
        if (!rows[i].is_sys && !rows[i].is_helper) {
            payload_cnt++;
            total_payload_rss += rows[i].rss_bytes;
        }
    }

    char num[256];
    snprintf(num, sizeof(num),
             "{\"ok\":true,\"payload_count\":%zu,\"total_payload_rss_bytes\":%llu,\"processes\":[",
             payload_cnt, (unsigned long long)total_payload_rss);
    sb_append(sb, num);

    for (size_t i = 0; i < n; ++i) {
        if (i > 0) sb_append_char(sb, ',');
        const proc_row_t *r = &rows[i];
        snprintf(num, sizeof(num), "{\"pid\":%d,\"name\":", (int)r->pid);
        sb_append(sb, num);
        sb_append_json_str(sb, r->name);
        sb_append(sb, ",\"comm\":");
        sb_append_json_str(sb, r->comm);
        snprintf(num, sizeof(num),
                 ",\"rss_bytes\":%llu,\"vsz_bytes\":%llu,\"uptime_sec\":%lld,\"threads\":%d,\"is_self\":%s,\"is_sys\":%s,\"essential\":%s}",
                 (unsigned long long)r->rss_bytes,
                 (unsigned long long)r->vsz_bytes,
                 (long long)r->uptime_sec,
                 r->threads,
                 r->is_self ? "true" : "false",
                 r->is_sys ? "true" : "false",
                 r->essential ? "true" : "false");
        sb_append(sb, num);
    }
    sb_append(sb, "],\"rest_resume\":{");

    app_config_t cfg;
    config_get(&cfg);
    pthread_mutex_lock(&g_rest_mu);
    sb_append(sb, "\"auto_restore\":");
    sb_append(sb, cfg.auto_restore_after_rest ? "true" : "false");
    sb_append(sb, ",\"pending\":");
    sb_append(sb, g_rest_pending ? "true" : "false");
    sb_append(sb, ",\"restoring\":");
    sb_append(sb, g_rest_restoring ? "true" : "false");
    sb_append(sb, ",\"status\":");
    sb_append_json_str(sb, g_rest_status);
    sb_append(sb, ",\"items\":[");
    for (size_t i = 0; i < g_rest_saved_count; ++i) {
        if (i > 0) sb_append_char(sb, ',');
        sb_append(sb, "{\"name\":");
        sb_append_json_str(sb, g_rest_saved[i].name);
        sb_append(sb, ",\"path\":");
        sb_append_json_str(sb, g_rest_saved[i].path);
        sb_append(sb, ",\"found\":");
        sb_append(sb, g_rest_saved[i].path[0] ? "true" : "false");
        sb_append(sb, ",\"restored\":");
        sb_append(sb, g_rest_saved[i].restored ? "true" : "false");
        sb_append(sb, "}");
    }
    pthread_mutex_unlock(&g_rest_mu);

    sb_append(sb, "]}}");
    free(rows);
}

bool proc_manager_kill_pid(pid_t pid, char *msg_out, size_t msg_cap) {
    if (pid <= 1) {
        snprintf(msg_out, msg_cap, "Refused to kill invalid PID %d", (int)pid);
        return false;
    }
    if (pid == getpid()) {
        strlcpy_s(msg_out, "Refused to kill [PLUG]-ing - Payload itself", msg_cap);
        return false;
    }

    /* Verify target is NOT a protected PS5 system process */
    proc_row_t *rows = (proc_row_t *)calloc(MAX_PROC_ROWS, sizeof(proc_row_t));
    if (!rows) {
        strlcpy_s(msg_out, "Out of memory", msg_cap);
        return false;
    }
    size_t n = snapshot_procs(rows, MAX_PROC_ROWS, true);
    bool found = false;
    bool is_sys = false;
    char pname[128] = "";
    uint64_t rss = 0;
    for (size_t i = 0; i < n; ++i) {
        if (rows[i].pid == pid) {
            found = true;
            is_sys = rows[i].is_sys;
            strlcpy_s(pname, rows[i].name, sizeof(pname));
            rss = rows[i].rss_bytes;
            break;
        }
    }
    free(rows);

    if (!found) {
        snprintf(msg_out, msg_cap, "Process PID %d is no longer running", (int)pid);
        return false;
    }
    if (is_sys) {
        snprintf(msg_out, msg_cap, "Blocked: %s (PID %d) is a protected PS5 system process", pname, (int)pid);
        return false;
    }

#ifdef HOST_TEST
    snprintf(msg_out, msg_cap, "HOST_TEST: Killed %s (PID %d)", pname, (int)pid);
    return true;
#else
    /* Graceful SIGTERM first, then wait up to 800ms before SIGKILL */
    if (kill(pid, SIGTERM) != 0 && errno != ESRCH) {
        snprintf(msg_out, msg_cap, "SIGTERM failed for %s (PID %d): %s", pname, (int)pid, strerror(errno));
        return false;
    }

    bool exited = false;
    for (int i = 0; i < 8; ++i) {
        usleep(100000);
        if (kill(pid, 0) != 0 && errno == ESRCH) {
            exited = true;
            break;
        }
    }

    if (!exited) {
        (void)kill(pid, SIGKILL);
        usleep(150000);
    }

    double mb = (double)rss / (1024.0 * 1024.0);
    snprintf(msg_out, msg_cap, "Closed %s (PID %d, %.1f MB freed)", pname, (int)pid, mb);
    logger_log("warn", "procs", "%s", msg_out);
    return true;
#endif
}

int proc_manager_kill_non_essential(uint64_t *freed_rss_out, char *msg_out, size_t msg_cap) {
    proc_row_t *rows = (proc_row_t *)calloc(MAX_PROC_ROWS, sizeof(proc_row_t));
    if (!rows) {
        if (freed_rss_out) *freed_rss_out = 0;
        strlcpy_s(msg_out, "Out of memory", msg_cap);
        return 0;
    }
    size_t n = snapshot_procs(rows, MAX_PROC_ROWS, true);
    int killed = 0;
    uint64_t freed = 0;

    rest_saved_item_t saved_tmp[MAX_REST_SAVED];
    size_t saved_cnt = 0;
    size_t resolvable_cnt = 0;

    for (size_t i = 0; i < n; ++i) {
        if (rows[i].is_self || rows[i].is_sys || rows[i].essential) continue;
        char resolved[MAX_PATH_LEN];
        resolved[0] = '\0';
        bool has_elf = (!rows[i].is_helper) &&
                       resolve_elf_path(rows[i].name, rows[i].comm, resolved, sizeof(resolved));

        char tmp[160];
        if (proc_manager_kill_pid(rows[i].pid, tmp, sizeof(tmp))) {
            killed++;
            freed += rows[i].rss_bytes;

            /* Skip helper child processes (like ps5u-inst-conn) from the wake-restore queue */
            if (!rows[i].is_helper && saved_cnt < MAX_REST_SAVED) {
                bool dup = false;
                for (size_t j = 0; j < saved_cnt; ++j) {
                    if (strcasecmp(saved_tmp[j].name, rows[i].name) == 0) {
                        dup = true;
                        break;
                    }
                }
                if (!dup) {
                    memset(&saved_tmp[saved_cnt], 0, sizeof(saved_tmp[saved_cnt]));
                    strlcpy_s(saved_tmp[saved_cnt].name, rows[i].name, sizeof(saved_tmp[saved_cnt].name));
                    if (has_elf) {
                        strlcpy_s(saved_tmp[saved_cnt].path, resolved, sizeof(saved_tmp[saved_cnt].path));
                        resolvable_cnt++;
                    }
                    saved_cnt++;
                }
            }
        }
    }
    free(rows);

    if (saved_cnt > 0) {
        pthread_mutex_lock(&g_rest_mu);
        memcpy(g_rest_saved, saved_tmp, saved_cnt * sizeof(rest_saved_item_t));
        g_rest_saved_count = saved_cnt;
        g_rest_pending = (resolvable_cnt > 0);
        snprintf(g_rest_status, sizeof(g_rest_status),
                 "Queued %zu/%zu payload(s) for Rest Mode wake restore", resolvable_cnt, saved_cnt);
        pthread_mutex_unlock(&g_rest_mu);
        logger_log("info", "procs", "Rest Mode restore queue saved: %zu/%zu resolvable .elf file(s)",
                   resolvable_cnt, saved_cnt);
    }

    if (freed_rss_out) *freed_rss_out = freed;
    if (killed > 0) {
        snprintf(msg_out, msg_cap, "Closed %d add-on(s) (%.1f MB freed) • %zu queued for wake restore",
                 killed, (double)freed / (1024.0 * 1024.0), resolvable_cnt);
    } else {
        strlcpy_s(msg_out, "No non-essential payloads running", msg_cap);
    }
    return killed;
}

static void *rest_restore_worker(void *arg) {
    bool is_auto_wake = (*(int *)arg != 0);
    free(arg);

    app_config_t cfg;
    config_get(&cfg);

    if (is_auto_wake) {
        /* Wait 15s after confirmed Rest Mode wake so SceShellUI, kstuff & elfldr fully stabilize (prevents KP!) */
        char wait_toast[128];
        snprintf(wait_toast, sizeof(wait_toast), "Rest Mode Wake: Restoring %zu payload(s) in 15s...",
                 g_rest_saved_count);
        ps5_notify_toast("[PLUG]-ing - Payload", wait_toast);
        logger_log("info", "procs", "Rest Mode wake confirmed; waiting 15s before restoring payloads...");
        usleep(15000000);

        char pmsg[128];
        int pms = 0;
        for (int attempt = 0; attempt < 12; ++attempt) {
            if (elf_ping_loopback(cfg.elfldr_port, 2, &pms, pmsg, sizeof(pmsg))) {
                break;
            }
            usleep(1500000);
        }
    }

    rest_saved_item_t snap[MAX_REST_SAVED];
    size_t cnt = 0;
    size_t to_run = 0;
    pthread_mutex_lock(&g_rest_mu);
    cnt = g_rest_saved_count;
    if (cnt > 0) memcpy(snap, g_rest_saved, cnt * sizeof(rest_saved_item_t));
    for (size_t i = 0; i < cnt; ++i) {
        if (snap[i].path[0]) to_run++;
    }
    snprintf(g_rest_status, sizeof(g_rest_status), "Restoring %zu payload(s)...", to_run);
    pthread_mutex_unlock(&g_rest_mu);

    if (to_run == 0) {
        pthread_mutex_lock(&g_rest_mu);
        g_rest_restoring = false;
        g_rest_pending = false;
        pthread_mutex_unlock(&g_rest_mu);
        return NULL;
    }

    char toast[128];
    snprintf(toast, sizeof(toast), "%s: Restoring %zu payload(s)...",
             is_auto_wake ? "Rest Mode Wake" : "Rest Mode Restore", to_run);
    ps5_notify_toast("[PLUG]-ing - Payload", toast);

    int sent = 0;
    int skipped = 0;
    int failed = 0;

    for (size_t i = 0; i < cnt; ++i) {
        if (!snap[i].path[0]) continue;
        if (proc_manager_is_running_name(snap[i].path)) {
            snap[i].restored = true;
            skipped++;
            logger_log("info", "procs", "Wake restore skipped %s (already running)", snap[i].name);
            continue;
        }

        elf_send_result_t res;
        elf_send_loopback(snap[i].path, cfg.elfldr_port, cfg.tcp_timeout_sec, &res);
        if (!res.ok && is_auto_wake) {
            usleep(2000000);
            elf_send_loopback(snap[i].path, cfg.elfldr_port, cfg.tcp_timeout_sec, &res);
        }
        if (res.ok) {
            snap[i].restored = true;
            sent++;
            logger_log("success", "procs", "Restored %s after Rest Mode (%llu bytes in %d ms)",
                       snap[i].name, (unsigned long long)res.bytes_sent, res.elapsed_ms);
            usleep(2500000);
        } else {
            failed++;
            logger_log("error", "procs", "Wake restore failed for %s: %s", snap[i].name, res.error);
        }
    }

    pthread_mutex_lock(&g_rest_mu);
    for (size_t i = 0; i < cnt && i < g_rest_saved_count; ++i) {
        if (strcasecmp(g_rest_saved[i].name, snap[i].name) == 0) {
            g_rest_saved[i].restored = snap[i].restored;
        }
    }
    g_rest_restoring = false;
    g_rest_pending = (failed > 0);
    g_rest_last_run = time(NULL);
    snprintf(g_rest_status, sizeof(g_rest_status),
             "Restored %d payload(s)%s%s", sent + skipped,
             failed > 0 ? " (some failed)" : "",
             skipped > 0 ? " • ready" : "");
    pthread_mutex_unlock(&g_rest_mu);

    snprintf(toast, sizeof(toast), "Restored %d/%zu payload(s)%s",
             sent + skipped, to_run, failed > 0 ? " (check logs)" : " - Ready!");
    ps5_notify_toast("[PLUG]-ing - Payload", toast);
    return NULL;
}

static bool spawn_rest_restore(bool is_auto_wake) {
    int *flag = (int *)malloc(sizeof(int));
    if (!flag) return false;
    *flag = is_auto_wake ? 1 : 0;

    pthread_t th;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, PLUG_THREAD_STACK);
    bool ok = (pthread_create(&th, &attr, rest_restore_worker, flag) == 0);
    pthread_attr_destroy(&attr);
    if (!ok) free(flag);
    return ok;
}

bool proc_manager_is_entering_standby(void) {
    time_t now = time(NULL);
    pthread_mutex_lock(&g_rest_mu);
    bool active = (g_standby_guard_until > 0 && now < g_standby_guard_until);
    pthread_mutex_unlock(&g_rest_mu);
    return active;
}

void proc_manager_on_rest_resume(void) {
    app_config_t cfg;
    config_get(&cfg);
    if (!cfg.auto_restore_after_rest) return;

    time_t now = time(NULL);
    pthread_mutex_lock(&g_rest_mu);
    /* Never fire during standby entry transition */
    if (g_standby_guard_until > 0 && now < g_standby_guard_until) {
        pthread_mutex_unlock(&g_rest_mu);
        return;
    }
    if (!g_rest_pending || g_rest_restoring || g_rest_saved_count == 0) {
        pthread_mutex_unlock(&g_rest_mu);
        return;
    }
    if (g_rest_last_run > 0 && now > g_rest_last_run && (now - g_rest_last_run) < 20) {
        pthread_mutex_unlock(&g_rest_mu);
        return;
    }
    g_rest_restoring = true;
    pthread_mutex_unlock(&g_rest_mu);

    if (!spawn_rest_restore(true)) {
        pthread_mutex_lock(&g_rest_mu);
        g_rest_restoring = false;
        pthread_mutex_unlock(&g_rest_mu);
    }
}

bool proc_manager_restore_saved_now(char *msg_out, size_t msg_cap) {
    pthread_mutex_lock(&g_rest_mu);
    if (g_rest_restoring) {
        pthread_mutex_unlock(&g_rest_mu);
        strlcpy_s(msg_out, "Already restoring payloads...", msg_cap);
        return false;
    }
    size_t resolvable = 0;
    for (size_t i = 0; i < g_rest_saved_count; ++i) {
        if (g_rest_saved[i].path[0]) resolvable++;
    }
    if (resolvable == 0) {
        pthread_mutex_unlock(&g_rest_mu);
        strlcpy_s(msg_out, "No saved payloads available to restore", msg_cap);
        return false;
    }
    g_rest_restoring = true;
    pthread_mutex_unlock(&g_rest_mu);

    if (!spawn_rest_restore(false)) {
        pthread_mutex_lock(&g_rest_mu);
        g_rest_restoring = false;
        pthread_mutex_unlock(&g_rest_mu);
        strlcpy_s(msg_out, "Failed to start restore thread", msg_cap);
        return false;
    }
    snprintf(msg_out, msg_cap, "Restoring %zu saved payload(s)...", resolvable);
    return true;
}

static void *rest_mode_thread(void *arg) {
    int delay_ms = *(int *)arg;
    free(arg);
    if (delay_ms < 500) delay_ms = 1500;

    ps5_notify_toast("[PLUG]-ing - Payload", "Entering PS5 Rest Mode...");
    usleep((useconds_t)delay_ms * 1000u);

#ifdef HOST_TEST
    logger_log("info", "power", "HOST_TEST: sceSystemStateMgrEnterStandby(0)");
#else
    pid_t mypid = getpid();
    uint64_t orig_authid = kernel_get_ucred_authid(mypid);
    const uint64_t authids[2] = { 0x380000000000000FULL, 0x4800000000010003ULL };

    int rc = sceSystemStateMgrEnterStandby(0);
    if (rc < 0 && orig_authid != 0) {
        for (int i = 0; i < 2; ++i) {
            if (kernel_set_ucred_authid(mypid, authids[i]) == 0) {
                rc = sceSystemStateMgrEnterStandby(0);
                kernel_set_ucred_authid(mypid, orig_authid);
                if (rc >= 0) break;
            }
        }
    }
    logger_log(rc >= 0 ? "success" : "error", "power", "sceSystemStateMgrEnterStandby(0) -> rc=0x%08X", (unsigned)rc);
#endif
    return NULL;
}

void proc_manager_schedule_rest_mode(int delay_ms) {
    pthread_mutex_lock(&g_rest_mu);
    /* Keep http_server & auto-restore completely quiet for 15s while PS5 transitions into standby */
    g_standby_guard_until = time(NULL) + 15;
    pthread_mutex_unlock(&g_rest_mu);

    int *p = (int *)malloc(sizeof(int));
    if (!p) return;
    *p = delay_ms;
    pthread_t th;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, PLUG_THREAD_STACK);
    if (pthread_create(&th, &attr, rest_mode_thread, p) != 0) {
        free(p);
    }
    pthread_attr_destroy(&attr);
}
