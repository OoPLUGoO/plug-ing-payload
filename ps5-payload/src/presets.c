#include "presets.h"
#include "json_util.h"
#include "logger.h"
#include "proc_manager.h"

#include <ctype.h>
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

static pthread_mutex_t g_presets_mu = PTHREAD_MUTEX_INITIALIZER;

static bool ends_with_ci(const char *s, const char *suffix) {
    size_t sl = strlen(s), sufl = strlen(suffix);
    if (sl < sufl) return false;
    const char *p = s + (sl - sufl);
    for (size_t i = 0; i < sufl; ++i) {
        if (tolower((unsigned char)p[i]) != tolower((unsigned char)suffix[i])) return false;
    }
    return true;
}

void preset_sanitize_id(const char *src, char *dst, size_t cap) {
    if (!dst || cap < 2) return;
    size_t j = 0;
    bool prev_dash = false;
    if (src) {
        for (const unsigned char *p = (const unsigned char *)src; *p && j + 1 < cap; ++p) {
            if (isalnum(*p)) {
                dst[j++] = (char)tolower(*p);
                prev_dash = false;
            } else if (*p == '_' || *p == '-') {
                if (j > 0 && !prev_dash) {
                    dst[j++] = (char)*p;
                    prev_dash = true;
                }
            } else {
                if (j > 0 && !prev_dash) {
                    dst[j++] = '-';
                    prev_dash = true;
                }
            }
        }
    }
    while (j > 0 && (dst[j - 1] == '-' || dst[j - 1] == '_')) j--;
    if (j == 0) {
        strlcpy_s(dst, "preset", cap);
    } else {
        dst[j] = '\0';
    }
}

static void resolve_payload_path_default(const char *raw, char *out, size_t cap) {
    if (!raw || !raw[0]) {
        out[0] = '\0';
        return;
    }
    if (raw[0] == '/') {
        strlcpy_s(out, raw, cap);
    } else {
        char base[MAX_PATH_LEN];
        plug_base_dir(base, sizeof(base));
        snprintf(out, cap, "%s/%s", base, raw);
    }
}

static bool file_exists_path(const char *path) {
    if (!path || !path[0]) return false;
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

void preset_to_json(const game_preset_t *p, strbuf_t *sb) {
    char num[64];
    sb_append(sb, "{");
    snprintf(num, sizeof(num), "\"schema_version\":%d,", p->schema_version > 0 ? p->schema_version : 1);
    sb_append(sb, num);
    sb_append(sb, "\"id\":"); sb_append_json_str(sb, p->id);
    sb_append(sb, ",\"name\":"); sb_append_json_str(sb, p->name);
    sb_append(sb, ",\"subtitle\":"); sb_append_json_str(sb, p->subtitle);
    sb_append(sb, ",\"author\":"); sb_append_json_str(sb, p->author);
    sb_append(sb, ",\"badge\":"); sb_append_json_str(sb, p->badge);
    sb_append(sb, ",\"accent\":"); sb_append_json_str(sb, p->accent);
    sb_append(sb, ",\"title_id\":"); sb_append_json_str(sb, p->title_id);
    sb_append(sb, ",\"launch_mode\":"); sb_append_json_str(sb, p->launch_mode);
    sb_append(sb, ",\"smp_premount\":"); sb_append(sb, p->smp_premount ? "true" : "false");

    sb_append(sb, ",\"pre_launch_payloads\":[");
    for (size_t i = 0; i < p->pre_count; ++i) {
        if (i > 0) sb_append_char(sb, ',');
        sb_append(sb, "{\"path\":");
        sb_append_json_str(sb, p->pre_payloads[i].path);
        snprintf(num, sizeof(num), ",\"delay_after_ms\":%d,\"exists\":%s}",
                 p->pre_payloads[i].delay_after_ms,
                 file_exists_path(p->pre_payloads[i].path) ? "true" : "false");
        sb_append(sb, num);
    }
    sb_append(sb, "]");

    snprintf(num, sizeof(num), ",\"post_launch_delay_sec\":%d", p->post_launch_delay_sec);
    sb_append(sb, num);
    sb_append(sb, ",\"post_launch_payloads\":[");
    for (size_t i = 0; i < p->post_count; ++i) {
        if (i > 0) sb_append_char(sb, ',');
        sb_append(sb, "{\"path\":");
        sb_append_json_str(sb, p->post_payloads[i].path);
        snprintf(num, sizeof(num), ",\"delay_after_ms\":%d,\"exists\":%s}",
                 p->post_payloads[i].delay_after_ms,
                 file_exists_path(p->post_payloads[i].path) ? "true" : "false");
        sb_append(sb, num);
    }
    sb_append(sb, "]");
    sb_append(sb, ",\"post_launch_payload\":");
    sb_append_json_str(sb, p->post_launch_payload);
    sb_append(sb, ",\"post_launch_exists\":");
    sb_append(sb, file_exists_path(p->post_launch_payload) ? "true" : "false");
    sb_append(sb, ",\"restart_warning\":");
    sb_append(sb, p->restart_warning ? "true" : "false");
    sb_append(sb, ",\"notes\":");
    sb_append_json_str(sb, p->notes);
    sb_append(sb, "}");
}

/* Clean portable JSON without runtime exists booleans for sharing */
static void preset_to_share_json(const game_preset_t *p, strbuf_t *sb) {
    char num[64];
    sb_append(sb, "{\n");
    snprintf(num, sizeof(num), "  \"schema_version\": %d,\n", p->schema_version > 0 ? p->schema_version : 1);
    sb_append(sb, num);
    sb_append(sb, "  \"id\": "); sb_append_json_str(sb, p->id); sb_append(sb, ",\n");
    sb_append(sb, "  \"name\": "); sb_append_json_str(sb, p->name); sb_append(sb, ",\n");
    sb_append(sb, "  \"subtitle\": "); sb_append_json_str(sb, p->subtitle); sb_append(sb, ",\n");
    sb_append(sb, "  \"author\": "); sb_append_json_str(sb, p->author); sb_append(sb, ",\n");
    sb_append(sb, "  \"badge\": "); sb_append_json_str(sb, p->badge); sb_append(sb, ",\n");
    sb_append(sb, "  \"accent\": "); sb_append_json_str(sb, p->accent); sb_append(sb, ",\n");
    sb_append(sb, "  \"title_id\": "); sb_append_json_str(sb, p->title_id); sb_append(sb, ",\n");
    sb_append(sb, "  \"launch_mode\": "); sb_append_json_str(sb, p->launch_mode); sb_append(sb, ",\n");
    sb_append(sb, "  \"smp_premount\": "); sb_append(sb, p->smp_premount ? "true" : "false"); sb_append(sb, ",\n");
    sb_append(sb, "  \"pre_launch_payloads\": [\n");
    for (size_t i = 0; i < p->pre_count; ++i) {
        sb_append(sb, "    {\"path\": ");
        sb_append_json_str(sb, p->pre_payloads[i].path);
        snprintf(num, sizeof(num), ", \"delay_after_ms\": %d}%s\n",
                 p->pre_payloads[i].delay_after_ms, (i + 1 < p->pre_count) ? "," : "");
        sb_append(sb, num);
    }
    sb_append(sb, "  ],\n");
    snprintf(num, sizeof(num), "  \"post_launch_delay_sec\": %d,\n", p->post_launch_delay_sec);
    sb_append(sb, num);
    sb_append(sb, "  \"post_launch_payloads\": [\n");
    for (size_t i = 0; i < p->post_count; ++i) {
        sb_append(sb, "    {\"path\": ");
        sb_append_json_str(sb, p->post_payloads[i].path);
        snprintf(num, sizeof(num), ", \"delay_after_ms\": %d}%s\n",
                 p->post_payloads[i].delay_after_ms, (i + 1 < p->post_count) ? "," : "");
        sb_append(sb, num);
    }
    sb_append(sb, "  ],\n");
    sb_append(sb, "  \"post_launch_payload\": "); sb_append_json_str(sb, p->post_launch_payload); sb_append(sb, ",\n");
    sb_append(sb, "  \"restart_warning\": "); sb_append(sb, p->restart_warning ? "true" : "false"); sb_append(sb, ",\n");
    sb_append(sb, "  \"notes\": "); sb_append_json_str(sb, p->notes); sb_append(sb, "\n");
    sb_append(sb, "}\n");
}

static bool parse_preset_obj(const jval_t *root, const char *fallback_id, game_preset_t *p) {
    if (!root || root->type != JVAL_OBJECT) return false;
    memset(p, 0, sizeof(*p));
    p->schema_version = (int)jval_int(jval_get(root, "schema_version"), 1);

    const char *name = jval_str(jval_get(root, "name"), "");
    if (!name[0]) return false;
    strlcpy_s(p->name, name, sizeof(p->name));

    const char *raw_id = jval_str(jval_get(root, "id"), "");
    if (fallback_id && fallback_id[0]) {
        preset_sanitize_id(fallback_id, p->id, sizeof(p->id));
    } else if (raw_id[0]) {
        preset_sanitize_id(raw_id, p->id, sizeof(p->id));
    } else {
        preset_sanitize_id(name, p->id, sizeof(p->id));
    }

    strlcpy_s(p->subtitle, jval_str(jval_get(root, "subtitle"), ""), sizeof(p->subtitle));
    strlcpy_s(p->author, jval_str(jval_get(root, "author"), "[PLUG]"), sizeof(p->author));
    strlcpy_s(p->badge, jval_str(jval_get(root, "badge"), "PS5"), sizeof(p->badge));
    strlcpy_s(p->accent, jval_str(jval_get(root, "accent"), "#ff2a85"), sizeof(p->accent));
    strlcpy_s(p->title_id, jval_str(jval_get(root, "title_id"), ""), sizeof(p->title_id));

    const char *lm = jval_str(jval_get(root, "launch_mode"), "native");
    strlcpy_s(p->launch_mode, (strcmp(lm, "manual") == 0) ? "manual" : "native", sizeof(p->launch_mode));
    p->smp_premount = jval_bool(jval_get(root, "smp_premount"), true);

    const jval_t *pre = jval_get(root, "pre_launch_payloads");
    if (!pre || pre->type != JVAL_ARRAY) pre = jval_get(root, "pre_payloads");
    if (pre && pre->type == JVAL_ARRAY) {
        for (size_t i = 0; i < pre->u.arr.len && p->pre_count < MAX_PRE_PAYLOADS; ++i) {
            const jval_t *item = pre->u.arr.items[i];
            if (!item || item->type != JVAL_OBJECT) continue;
            const char *fp = jval_str(jval_get(item, "path"), "");
            if (!fp[0]) fp = jval_str(jval_get(item, "file"), "");
            if (!fp[0]) continue;
            resolve_payload_path_default(fp, p->pre_payloads[p->pre_count].path, MAX_PATH_LEN);
            int d = (int)jval_int(jval_get(item, "delay_after_ms"), 2000);
            if (d < 0) d = 0;
            if (d > 60000) d = 60000;
            p->pre_payloads[p->pre_count].delay_after_ms = d;
            proc_manager_register_name(p->pre_payloads[p->pre_count].path);
            p->pre_count++;
        }
    }

    int delay = (int)jval_int(jval_get(root, "post_launch_delay_sec"), 45);
    if (delay < 0) delay = 0;
    if (delay > 600) delay = 600;
    p->post_launch_delay_sec = delay;

    const jval_t *post_arr = jval_get(root, "post_launch_payloads");
    if (!post_arr || post_arr->type != JVAL_ARRAY) post_arr = jval_get(root, "post_payloads");
    if (post_arr && post_arr->type == JVAL_ARRAY) {
        for (size_t i = 0; i < post_arr->u.arr.len && p->post_count < MAX_POST_PAYLOADS; ++i) {
            const jval_t *item = post_arr->u.arr.items[i];
            if (!item) continue;
            const char *fp = "";
            int d = 2000;
            if (item->type == JVAL_STR) {
                fp = jval_str(item, "");
            } else if (item->type == JVAL_OBJECT) {
                fp = jval_str(jval_get(item, "path"), "");
                if (!fp[0]) fp = jval_str(jval_get(item, "file"), "");
                d = (int)jval_int(jval_get(item, "delay_after_ms"), 2000);
            }
            if (!fp[0]) continue;
            resolve_payload_path_default(fp, p->post_payloads[p->post_count].path, MAX_PATH_LEN);
            if (d < 0) d = 0;
            if (d > 60000) d = 60000;
            p->post_payloads[p->post_count].delay_after_ms = d;
            proc_manager_register_name(p->post_payloads[p->post_count].path);
            p->post_count++;
        }
    }

    /* Backward compatibility: single legacy "post_launch_payload" string */
    if (p->post_count == 0) {
        const char *post = jval_str(jval_get(root, "post_launch_payload"), "");
        if (post[0]) {
            resolve_payload_path_default(post, p->post_payloads[0].path, MAX_PATH_LEN);
            p->post_payloads[0].delay_after_ms = 2000;
            p->post_count = 1;
        }
    }
    if (p->post_count > 0) {
        strlcpy_s(p->post_launch_payload, p->post_payloads[0].path, sizeof(p->post_launch_payload));
    } else {
        p->post_launch_payload[0] = '\0';
    }

    p->restart_warning = jval_bool(jval_get(root, "restart_warning"), false);
    strlcpy_s(p->notes, jval_str(jval_get(root, "notes"), ""), sizeof(p->notes));
    return true;
}

static bool write_preset_file_locked(const game_preset_t *p) {
    char dir[MAX_PATH_LEN];
    char path[MAX_PATH_LEN + 80];
    char tmp[MAX_PATH_LEN + 90];
    plug_presets_dir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/%s.json", dir, p->id);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);

    strbuf_t sb;
    sb_init(&sb, 1024);
    preset_to_share_json(p, &sb);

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

static bool load_preset_file_locked(const char *path, const char *fallback_id, game_preset_t *out) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz <= 0 || sz > 256 * 1024) {
        fclose(f);
        return false;
    }
    fseek(f, 0, SEEK_SET);
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        return false;
    }
    size_t n = fread(buf, 1, (size_t)sz, f);
    buf[n] = '\0';
    fclose(f);

    jval_t *root = jval_parse(buf);
    free(buf);
    bool ok = parse_preset_obj(root, fallback_id, out);
    jval_free(root);
    return ok;
}

void presets_init_and_seed(void) {
    pthread_mutex_lock(&g_presets_mu);
    char dir[MAX_PATH_LEN];
    plug_presets_dir(dir, sizeof(dir));

    int found = 0;
    DIR *d = opendir(dir);
    if (d) {
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL) {
            if (ends_with_ci(ent->d_name, ".json")) {
                found++;
                break;
            }
        }
        closedir(d);
    }

    if (found == 0) {
        char base[MAX_PATH_LEN];
        plug_base_dir(base, sizeof(base));
        game_preset_t p;
        memset(&p, 0, sizeof(p));
        p.schema_version = 1;
        strlcpy_s(p.id, "gta-vi-vicefx-thai", sizeof(p.id));
        strlcpy_s(p.name, "GTA VI (ViceFX + Thai Mod)", sizeof(p.name));
        strlcpy_s(p.subtitle, "Standalone On-PS5 Auto-Launch + Thai Mod", sizeof(p.subtitle));
        strlcpy_s(p.author, "[PLUG]", sizeof(p.author));
        strlcpy_s(p.badge, "VI", sizeof(p.badge));
        strlcpy_s(p.accent, "#ff2a85", sizeof(p.accent));
        strlcpy_s(p.title_id, "PPSA38500", sizeof(p.title_id));
        strlcpy_s(p.launch_mode, "native", sizeof(p.launch_mode));
        p.smp_premount = true;
        p.pre_count = 3;
        snprintf(p.pre_payloads[0].path, MAX_PATH_LEN, "%s/kstuff.elf", base);
        p.pre_payloads[0].delay_after_ms = 2000;
        snprintf(p.pre_payloads[1].path, MAX_PATH_LEN, "%s/ShadowMountPlus.elf", base);
        p.pre_payloads[1].delay_after_ms = 2000;
        snprintf(p.pre_payloads[2].path, MAX_PATH_LEN, "%s/GTA6 [MOD THAI][PLUG].elf", base);
        p.pre_payloads[2].delay_after_ms = 2000;
        p.post_launch_delay_sec = 45;
        p.post_count = 1;
        snprintf(p.post_payloads[0].path, MAX_PATH_LEN, "%s/ps5-vicefx.elf", base);
        p.post_payloads[0].delay_after_ms = 2000;
        strlcpy_s(p.post_launch_payload, p.post_payloads[0].path, sizeof(p.post_launch_payload));
        p.restart_warning = true;
        strlcpy_s(p.notes, "Reboot PS5 before switching between different frame-gen / FPS payloads.", sizeof(p.notes));
        write_preset_file_locked(&p);
    }
    pthread_mutex_unlock(&g_presets_mu);
}

static int cmp_preset_name(const void *a, const void *b) {
    const game_preset_t *pa = (const game_preset_t *)a;
    const game_preset_t *pb = (const game_preset_t *)b;
    return strcmp(pa->name, pb->name);
}

void presets_list_to_json(strbuf_t *sb) {
    pthread_mutex_lock(&g_presets_mu);
    char dir[MAX_PATH_LEN];
    plug_presets_dir(dir, sizeof(dir));

    game_preset_t *list = (game_preset_t *)calloc(MAX_PRESETS, sizeof(game_preset_t));
    size_t count = 0;

    DIR *d = opendir(dir);
    if (d && list) {
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL && count < MAX_PRESETS) {
            if (!ends_with_ci(ent->d_name, ".json")) continue;
            char full[MAX_PATH_LEN + 260];
            snprintf(full, sizeof(full), "%s/%s", dir, ent->d_name);
            char stem[64];
            strlcpy_s(stem, ent->d_name, sizeof(stem));
            size_t sl = strlen(stem);
            if (sl > 5) stem[sl - 5] = '\0';
            if (load_preset_file_locked(full, stem, &list[count])) {
                count++;
            }
        }
        closedir(d);
    }

    if (count > 1) {
        qsort(list, count, sizeof(game_preset_t), cmp_preset_name);
    }

    sb_append_char(sb, '[');
    for (size_t i = 0; i < count; ++i) {
        if (i > 0) sb_append_char(sb, ',');
        preset_to_json(&list[i], sb);
    }
    sb_append_char(sb, ']');
    free(list);
    pthread_mutex_unlock(&g_presets_mu);
}

bool preset_load_by_id(const char *id, game_preset_t *out) {
    if (!id || !id[0] || !out) return false;
    char safe[64];
    preset_sanitize_id(id, safe, sizeof(safe));

    pthread_mutex_lock(&g_presets_mu);
    char dir[MAX_PATH_LEN];
    char path[MAX_PATH_LEN + 80];
    plug_presets_dir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/%s.json", dir, safe);
    bool ok = load_preset_file_locked(path, safe, out);
    pthread_mutex_unlock(&g_presets_mu);
    return ok;
}

bool preset_save_from_json(const char *forced_id, const char *json_str, game_preset_t *out, char *err, size_t err_cap) {
    jval_t *root = jval_parse(json_str);
    if (!root || root->type != JVAL_OBJECT) {
        jval_free(root);
        if (err) strlcpy_s(err, "Invalid JSON body", err_cap);
        return false;
    }

    game_preset_t p;
    if (!parse_preset_obj(root, forced_id, &p)) {
        jval_free(root);
        if (err) strlcpy_s(err, "Missing required field: name", err_cap);
        return false;
    }
    jval_free(root);

    pthread_mutex_lock(&g_presets_mu);
    /* Avoid colliding ID on brand-new creation when forced_id is NULL */
    if (!forced_id || !forced_id[0]) {
        char dir[MAX_PATH_LEN];
        plug_presets_dir(dir, sizeof(dir));
        char base_id[64];
        strlcpy_s(base_id, p.id, sizeof(base_id));
        for (int suffix = 2; suffix < 99; ++suffix) {
            char check[MAX_PATH_LEN + 80];
            snprintf(check, sizeof(check), "%s/%s.json", dir, p.id);
            if (!file_exists_path(check)) break;
            snprintf(p.id, sizeof(p.id), "%.55s-%d", base_id, suffix);
        }
    }
    bool ok = write_preset_file_locked(&p);
    pthread_mutex_unlock(&g_presets_mu);

    if (!ok) {
        if (err) strlcpy_s(err, "Failed to write preset file to /data/plug_payloads/presets/", err_cap);
        return false;
    }
    if (out) *out = p;
    logger_log("info", "presets", "Saved preset '%s' (%s.json)", p.name, p.id);
    return true;
}

bool preset_delete_by_id(const char *id) {
    if (!id || !id[0]) return false;
    char safe[64];
    preset_sanitize_id(id, safe, sizeof(safe));

    pthread_mutex_lock(&g_presets_mu);
    char dir[MAX_PATH_LEN];
    char path[MAX_PATH_LEN + 80];
    plug_presets_dir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/%s.json", dir, safe);
    int rc = unlink(path);
    pthread_mutex_unlock(&g_presets_mu);

    if (rc == 0) {
        logger_log("warn", "presets", "Deleted preset '%s'", safe);
        return true;
    }
    return false;
}

bool preset_export_text(const char *id, strbuf_t *sb) {
    game_preset_t p;
    if (!preset_load_by_id(id, &p)) return false;
    preset_to_share_json(&p, sb);
    return true;
}
