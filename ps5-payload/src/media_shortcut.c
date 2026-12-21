#include "media_shortcut.h"
#include "common.h"
#include "logger.h"

#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifndef HOST_TEST
#include <ps5/kernel.h>
int sceAppInstUtilInitialize(void);
int sceAppInstUtilAppInstallAll(void *);
#endif

/* Provided by generated src/media_assets.h (packed by tools/pack_assets.py) */
#include "media_assets.h"

static pthread_mutex_t g_inst_mu = PTHREAD_MUTEX_INITIALIZER;
static int             g_inst_inited = 0;

static bool write_file_atomic(const char *path, const uint8_t *data, size_t size) {
    char tmp[MAX_PATH_LEN];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = (size == 0) || (fwrite(data, 1, size, f) == size);
    if (fclose(f) != 0) ok = false;
    if (!ok) {
        remove(tmp);
        return false;
    }
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return false;
    }
    return true;
}

static void build_param_json(int port, char *out, size_t cap) {
    snprintf(out, cap,
             "{\n"
             "  \"applicationCategoryType\": 65536,\n"
             "  \"titleId\": \"%s\",\n"
             "  \"deeplinkUri\": \"http://127.0.0.1:%d/\",\n"
             "  \"localizedParameters\": {\n"
             "    \"defaultLanguage\": \"en-US\",\n"
             "    \"en-US\": {\n"
             "      \"titleName\": \"%s\"\n"
             "    },\n"
             "    \"th-TH\": {\n"
             "      \"titleName\": \"%s\"\n"
             "    }\n"
             "  }\n"
             "}\n",
             PLUG_SHORTCUT_TITLE_ID, port, APP_NAME, APP_NAME);
}

static bool file_matches_bytes(const char *path, const uint8_t *data, size_t size) {
    struct stat st;
    if (stat(path, &st) != 0 || (size_t)st.st_size != size) return false;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint8_t *buf = (uint8_t *)malloc(size ? size : 1);
    if (!buf) {
        fclose(f);
        return false;
    }
    bool same = (fread(buf, 1, size, f) == size) && (memcmp(buf, data, size) == 0);
    free(buf);
    fclose(f);
    return same;
}

#ifndef HOST_TEST
static int invoke_install_title_dir(const char *title_id, const char *base_parent) {
    int (*fn_install_title_dir)(const char *, const char *, void *) = NULL;
    uint32_t handle = 0;

    if (kernel_dynlib_handle(-1, "libSceAppInstUtil.sprx", &handle) == 0) {
        fn_install_title_dir = (int (*)(const char *, const char *, void *))
            kernel_dynlib_resolve(-1, handle, "Wudg3Xe3heE");
    }

    if (fn_install_title_dir) {
        return fn_install_title_dir(title_id, base_parent, NULL);
    }
    return sceAppInstUtilAppInstallAll(NULL);
}
#endif

bool media_shortcut_install(int port, bool force_reinstall, char *msg_out, size_t msg_cap) {
    if (port < 1 || port > 65535) port = 1717;

#ifdef HOST_TEST
    if (msg_out && msg_cap) {
        snprintf(msg_out, msg_cap, "HOST_TEST: skipped PS5 Media shortcut (%s -> 127.0.0.1:%d)",
                 PLUG_SHORTCUT_TITLE_ID, port);
    }
    return true;
#else
    char base_dir[256];
    char sce_sys_dir[256];
    char param_path[256];
    char icon_path[256];
    snprintf(base_dir, sizeof(base_dir), "/user/app/%s", PLUG_SHORTCUT_TITLE_ID);
    snprintf(sce_sys_dir, sizeof(sce_sys_dir), "/user/app/%s/sce_sys", PLUG_SHORTCUT_TITLE_ID);
    snprintf(param_path, sizeof(param_path), "%s/param.json", sce_sys_dir);
    snprintf(icon_path, sizeof(icon_path), "%s/icon0.png", sce_sys_dir);

    char param_buf[1024];
    build_param_json(port, param_buf, sizeof(param_buf));
    size_t param_len = strlen(param_buf);

    bool param_same = file_matches_bytes(param_path, (const uint8_t *)param_buf, param_len);
    bool icon_same  = file_matches_bytes(icon_path, MEDIA_ICON0_PNG, MEDIA_ICON0_PNG_SIZE);

    if (!force_reinstall && param_same && icon_same) {
        if (msg_out && msg_cap) {
            snprintf(msg_out, msg_cap, "PS5 Media shortcut %s already up to date (127.0.0.1:%d)",
                     PLUG_SHORTCUT_TITLE_ID, port);
        }
        return true;
    }

    pthread_mutex_lock(&g_inst_mu);

    if (!g_inst_inited) {
        int rc_init = sceAppInstUtilInitialize();
        if (rc_init != 0) {
            pthread_mutex_unlock(&g_inst_mu);
            logger_log("warn", "media", "sceAppInstUtilInitialize failed: 0x%08X", (unsigned)rc_init);
            if (msg_out && msg_cap) {
                snprintf(msg_out, msg_cap, "sceAppInstUtilInitialize error 0x%08X", (unsigned)rc_init);
            }
            return false;
        }
        g_inst_inited = 1;
    }

    if (mkdir("/user/app", 0700) != 0 && errno != EEXIST) {
        pthread_mutex_unlock(&g_inst_mu);
        if (msg_out && msg_cap) snprintf(msg_out, msg_cap, "mkdir /user/app failed: %s", strerror(errno));
        return false;
    }
    if (mkdir(base_dir, 0755) != 0 && errno != EEXIST) {
        pthread_mutex_unlock(&g_inst_mu);
        if (msg_out && msg_cap) snprintf(msg_out, msg_cap, "mkdir %s failed: %s", base_dir, strerror(errno));
        return false;
    }
    if (mkdir(sce_sys_dir, 0755) != 0 && errno != EEXIST) {
        pthread_mutex_unlock(&g_inst_mu);
        if (msg_out && msg_cap) snprintf(msg_out, msg_cap, "mkdir %s failed: %s", sce_sys_dir, strerror(errno));
        return false;
    }

    if (!write_file_atomic(param_path, (const uint8_t *)param_buf, param_len)) {
        pthread_mutex_unlock(&g_inst_mu);
        if (msg_out && msg_cap) snprintf(msg_out, msg_cap, "Failed writing %s", param_path);
        return false;
    }
    if (!write_file_atomic(icon_path, MEDIA_ICON0_PNG, MEDIA_ICON0_PNG_SIZE)) {
        pthread_mutex_unlock(&g_inst_mu);
        if (msg_out && msg_cap) snprintf(msg_out, msg_cap, "Failed writing %s", icon_path);
        return false;
    }

    int rc = invoke_install_title_dir(PLUG_SHORTCUT_TITLE_ID, "/user/app/");
    pthread_mutex_unlock(&g_inst_mu);

    if (rc != 0) {
        logger_log("warn", "media", "PS5 Media shortcut registration returned 0x%08X", (unsigned)rc);
        if (msg_out && msg_cap) {
            snprintf(msg_out, msg_cap, "install_title_dir returned 0x%08X", (unsigned)rc);
        }
        return false;
    }

    logger_log("success", "media", "Installed PS5 Media tab app %s -> http://127.0.0.1:%d/",
               PLUG_SHORTCUT_TITLE_ID, port);
    if (msg_out && msg_cap) {
        snprintf(msg_out, msg_cap, "Installed %s in PS5 Media tab (http://127.0.0.1:%d/)",
                 PLUG_SHORTCUT_TITLE_ID, port);
    }
    return true;
#endif
}
