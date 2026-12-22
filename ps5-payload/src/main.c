#include "app_launcher.h"
#include "autoload.h"
#include "common.h"
#include "config.h"
#include "http_server.h"
#include "logger.h"
#include "presets.h"
#include "sequence.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

#ifndef HOST_TEST
#include <ps5/kernel.h>
#endif

#ifdef HOST_TEST
static char g_host_data_root[MAX_PATH_LEN] = "/tmp/plug_data";
const char *plug_data_root(void) {
    const char *env = getenv("PLUG_DATA_ROOT");
    if (env && env[0]) return env;
    return g_host_data_root;
}
#endif

static void ensure_dir(const char *path) {
    if (mkdir(path, 0777) != 0 && errno != EEXIST) {
        /* ignore if parent exists */
    }
}

int main(int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    signal(SIGPIPE, SIG_IGN);
    signal(SIGHUP, SIG_IGN);

    char base_dir[MAX_PATH_LEN];
    char presets_dir[MAX_PATH_LEN];
    ensure_dir(plug_data_root());
    plug_base_dir(base_dir, sizeof(base_dir));
    plug_presets_dir(presets_dir, sizeof(presets_dir));
    ensure_dir(base_dir);
    ensure_dir(presets_dir);

    logger_init();
    sequence_init();

    app_config_t cfg;
    config_load(&cfg);
    presets_init_and_seed();
    autoload_init();

#ifndef HOST_TEST
    uint32_t fw = kernel_get_fw_version();
    logger_log("info", "boot", "%s %s started on PS5 FW 0x%08X", APP_NAME, APP_VERSION, fw);
#else
    const char *env_port = getenv("PLUG_HTTP_PORT");
    if (env_port && atoi(env_port) > 0) cfg.http_port = atoi(env_port);
    logger_log("info", "boot", "%s %s started in HOST_TEST mode (root=%s)",
               APP_NAME, APP_VERSION, plug_data_root());
#endif

    return http_server_run(cfg.http_port);
}
