#include "scanner.h"

#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef struct {
    char     name[MAX_STR_LEN];
    char     path[MAX_PATH_LEN];
    uint64_t size_bytes;
} scan_entry_t;

static bool is_payload_ext(const char *name) {
    size_t n = strlen(name);
    if (n < 4) return false;
    const char *ext = name + n - 4;
    char low[5] = {
        (char)tolower((unsigned char)ext[0]),
        (char)tolower((unsigned char)ext[1]),
        (char)tolower((unsigned char)ext[2]),
        (char)tolower((unsigned char)ext[3]),
        '\0'
    };
    return strcmp(low, ".elf") == 0 || strcmp(low, ".bin") == 0;
}

static bool has_prefix_dir(const char *path, const char *root) {
    size_t rl = strlen(root);
    if (strncmp(path, root, rl) != 0) return false;
    return path[rl] == '\0' || path[rl] == '/';
}

bool scanner_resolve_safe(const char *input_path, char *resolved_out, size_t cap) {
    if (!input_path || !input_path[0] || !resolved_out || cap < 8) return false;
    if (strstr(input_path, "..") != NULL) return false;

    char root_real[PATH_MAX];
    const char *root_cfg = plug_data_root();
    if (!realpath(root_cfg, root_real)) {
        strlcpy_s(root_real, root_cfg, sizeof(root_real));
    }

    char cand_real[PATH_MAX];
    if (!realpath(input_path, cand_real)) {
        return false;
    }
    if (!has_prefix_dir(cand_real, root_real)) {
        return false;
    }
    strlcpy_s(resolved_out, cand_real, cap);
    return true;
}

static int cmp_entry_name(const void *a, const void *b) {
    const scan_entry_t *ea = (const scan_entry_t *)a;
    const scan_entry_t *eb = (const scan_entry_t *)b;
    return strcasecmp(ea->name, eb->name);
}

static int cmp_entry_path(const void *a, const void *b) {
    const scan_entry_t *ea = (const scan_entry_t *)a;
    const scan_entry_t *eb = (const scan_entry_t *)b;
    return strcasecmp(ea->path, eb->path);
}

bool scanner_browse_dir_json(const char *dir_path, strbuf_t *sb) {
    char safe_dir[MAX_PATH_LEN];
    const char *target = (dir_path && dir_path[0]) ? dir_path : plug_data_root();
    if (!scanner_resolve_safe(target, safe_dir, sizeof(safe_dir))) {
        if (!scanner_resolve_safe(plug_data_root(), safe_dir, sizeof(safe_dir))) {
            return false;
        }
    }

    char root_real[PATH_MAX];
    if (!realpath(plug_data_root(), root_real)) {
        strlcpy_s(root_real, plug_data_root(), sizeof(root_real));
    }

    char parent[MAX_PATH_LEN] = "";
    if (strcmp(safe_dir, root_real) != 0) {
        strlcpy_s(parent, safe_dir, sizeof(parent));
        char *slash = strrchr(parent, '/');
        if (slash && slash != parent) *slash = '\0';
        if (!has_prefix_dir(parent, root_real)) {
            strlcpy_s(parent, root_real, sizeof(parent));
        }
    }

    const size_t MAX_ITEMS = 128;
    scan_entry_t *dirs = (scan_entry_t *)calloc(MAX_ITEMS, sizeof(scan_entry_t));
    scan_entry_t *files = (scan_entry_t *)calloc(MAX_ITEMS, sizeof(scan_entry_t));
    size_t d_cnt = 0, f_cnt = 0;

    DIR *d = opendir(safe_dir);
    if (d && dirs && files) {
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL) {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
            char full[MAX_PATH_LEN];
            snprintf(full, sizeof(full), "%s/%s", safe_dir, ent->d_name);
            struct stat st;
            if (stat(full, &st) != 0) continue;
            if (S_ISDIR(st.st_mode)) {
                if (d_cnt < MAX_ITEMS) {
                    strlcpy_s(dirs[d_cnt].name, ent->d_name, MAX_STR_LEN);
                    strlcpy_s(dirs[d_cnt].path, full, MAX_PATH_LEN);
                    d_cnt++;
                }
            } else if (S_ISREG(st.st_mode) && is_payload_ext(ent->d_name)) {
                if (f_cnt < MAX_ITEMS) {
                    strlcpy_s(files[f_cnt].name, ent->d_name, MAX_STR_LEN);
                    strlcpy_s(files[f_cnt].path, full, MAX_PATH_LEN);
                    files[f_cnt].size_bytes = (uint64_t)st.st_size;
                    f_cnt++;
                }
            }
        }
        closedir(d);
    }

    if (d_cnt > 1) qsort(dirs, d_cnt, sizeof(scan_entry_t), cmp_entry_name);
    if (f_cnt > 1) qsort(files, f_cnt, sizeof(scan_entry_t), cmp_entry_name);

    sb_append(sb, "{\"dir\":");
    sb_append_json_str(sb, safe_dir);
    sb_append(sb, ",\"root\":");
    sb_append_json_str(sb, root_real);
    sb_append(sb, ",\"parent\":");
    sb_append_json_str(sb, parent);

    sb_append(sb, ",\"dirs\":[");
    for (size_t i = 0; i < d_cnt; ++i) {
        if (i > 0) sb_append_char(sb, ',');
        sb_append(sb, "{\"name\":");
        sb_append_json_str(sb, dirs[i].name);
        sb_append(sb, ",\"path\":");
        sb_append_json_str(sb, dirs[i].path);
        sb_append_char(sb, '}');
    }
    sb_append(sb, "],\"files\":[");
    for (size_t i = 0; i < f_cnt; ++i) {
        if (i > 0) sb_append_char(sb, ',');
        char szbuf[32];
        snprintf(szbuf, sizeof(szbuf), "%llu", (unsigned long long)files[i].size_bytes);
        sb_append(sb, "{\"name\":");
        sb_append_json_str(sb, files[i].name);
        sb_append(sb, ",\"path\":");
        sb_append_json_str(sb, files[i].path);
        sb_append(sb, ",\"size_bytes\":");
        sb_append(sb, szbuf);
        sb_append_char(sb, '}');
    }
    sb_append(sb, "]}");

    free(dirs);
    free(files);
    return true;
}

static bool skip_scan_subdir(const char *name) {
    if (!name || name[0] == '.') return true;
    if (strcasecmp(name, "games") == 0 || strcasecmp(name, "pkg") == 0 ||
        strcasecmp(name, "pfs") == 0 || strcasecmp(name, "savedata") == 0 ||
        strcasecmp(name, "sce_sys") == 0 || strcasecmp(name, "cache") == 0 ||
        strcasecmp(name, "logs") == 0 || strcasecmp(name, "icons") == 0 ||
        strcasecmp(name, "images") == 0 || strcasecmp(name, "assets") == 0 ||
        strncasecmp(name, "PPSA", 4) == 0 || strncasecmp(name, "CUSA", 4) == 0 ||
        strncasecmp(name, "NPXS", 4) == 0) {
        return true;
    }
    return false;
}

static void collect_payloads_rec(const char *dir, int depth, int max_depth,
                                 scan_entry_t *items, size_t *cnt, size_t cap, int *dirs_visited) {
    if (!dir || !dir[0] || depth > max_depth || *cnt >= cap || *dirs_visited >= 256) return;
    DIR *d = opendir(dir);
    if (!d) return;
    (*dirs_visited)++;

    char (*subdirs)[MAX_PATH_LEN] = (depth < max_depth) ? (char (*)[MAX_PATH_LEN])malloc(32 * MAX_PATH_LEN) : NULL;
    int sub_cnt = 0;

    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && *cnt < cap) {
        if (ent->d_name[0] == '.') continue;
        char full[MAX_PATH_LEN];
        snprintf(full, sizeof(full), "%s/%s", dir, ent->d_name);
        struct stat st;
        if (stat(full, &st) != 0) continue;
        if (S_ISREG(st.st_mode)) {
            if (!is_payload_ext(ent->d_name)) continue;
            strlcpy_s(items[*cnt].name, ent->d_name, MAX_STR_LEN);
            strlcpy_s(items[*cnt].path, full, MAX_PATH_LEN);
            items[*cnt].size_bytes = (uint64_t)st.st_size;
            (*cnt)++;
        } else if (S_ISDIR(st.st_mode) && subdirs && sub_cnt < 32) {
            if (!skip_scan_subdir(ent->d_name)) {
                strlcpy_s(subdirs[sub_cnt++], full, MAX_PATH_LEN);
            }
        }
    }
    closedir(d);

    if (subdirs) {
        for (int i = 0; i < sub_cnt && *cnt < cap && *dirs_visited < 256; ++i) {
            collect_payloads_rec(subdirs[i], depth + 1, max_depth, items, cnt, cap, dirs_visited);
        }
        free(subdirs);
    }
}

void scanner_list_payloads_json(const char *root_dir, strbuf_t *sb) {
    char safe_dir[MAX_PATH_LEN];
    char def_dir[MAX_PATH_LEN];
    plug_base_dir(def_dir, sizeof(def_dir));

    const char *req = (root_dir && root_dir[0]) ? root_dir : def_dir;
    if (!scanner_resolve_safe(req, safe_dir, sizeof(safe_dir))) {
        if (!scanner_resolve_safe(plug_data_root(), safe_dir, sizeof(safe_dir))) {
            sb_append(sb, "{\"root\":\"\",\"payloads\":[]}");
            return;
        }
    }

    const size_t CAP = 128;
    scan_entry_t *items = (scan_entry_t *)calloc(CAP, sizeof(scan_entry_t));
    size_t cnt = 0;
    int dirs_visited = 0;
    if (items) {
        /* Scan nested subfolders (up to depth 4) so /data/pldmgr/payloads/{local,repo}/... lists all .elf files */
        int max_d = (strcmp(safe_dir, plug_data_root()) == 0) ? 2 : 4;
        collect_payloads_rec(safe_dir, 0, max_d, items, &cnt, CAP, &dirs_visited);
        if (cnt > 1) qsort(items, cnt, sizeof(scan_entry_t), cmp_entry_path);
    }

    sb_append(sb, "{\"root\":");
    sb_append_json_str(sb, safe_dir);
    sb_append(sb, ",\"payloads\":[");
    for (size_t i = 0; i < cnt; ++i) {
        if (i > 0) sb_append_char(sb, ',');
        char szbuf[32];
        snprintf(szbuf, sizeof(szbuf), "%llu", (unsigned long long)items[i].size_bytes);
        sb_append(sb, "{\"name\":");
        sb_append_json_str(sb, items[i].name);
        sb_append(sb, ",\"path\":");
        sb_append_json_str(sb, items[i].path);
        sb_append(sb, ",\"size_bytes\":");
        sb_append(sb, szbuf);
        sb_append_char(sb, '}');
    }
    sb_append(sb, "]}");
    free(items);
}
