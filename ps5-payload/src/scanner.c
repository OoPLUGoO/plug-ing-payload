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
    DIR *d = opendir(safe_dir);
    if (d && items) {
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL && cnt < CAP) {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
            if (!is_payload_ext(ent->d_name)) continue;
            char full[MAX_PATH_LEN];
            snprintf(full, sizeof(full), "%s/%s", safe_dir, ent->d_name);
            struct stat st;
            if (lstat(full, &st) != 0 || !S_ISREG(st.st_mode)) continue;
            strlcpy_s(items[cnt].name, ent->d_name, MAX_STR_LEN);
            strlcpy_s(items[cnt].path, full, MAX_PATH_LEN);
            items[cnt].size_bytes = (uint64_t)st.st_size;
            cnt++;
        }
        closedir(d);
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
