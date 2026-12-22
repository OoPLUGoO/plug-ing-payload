#pragma once

#include "common.h"

typedef struct {
    int  http_port;
    int  elfldr_port;
    int  smp_port;
    int  tcp_timeout_sec;
    int  http_timeout_sec;
    bool auto_restore_after_rest;
    char default_scan_dir[MAX_PATH_LEN];
} app_config_t;

void config_load(app_config_t *out);
bool config_save(const app_config_t *cfg);
void config_get(app_config_t *out);
void config_set_http_port(int port);
void config_set_auto_restore(bool enabled);
void config_to_json(const app_config_t *cfg, strbuf_t *sb);
bool config_update_from_json(const char *json_str, app_config_t *out_cfg);
