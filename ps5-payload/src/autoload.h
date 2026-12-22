#pragma once

#include "common.h"

#define MAX_AUTOLOAD_ITEMS 16

typedef struct {
    char path[MAX_PATH_LEN];
    char label[MAX_STR_LEN];
    int  delay_after_ms;
    bool enabled;
} autoload_item_t;

typedef struct {
    bool            auto_run_on_boot;
    bool            auto_open_ui;
    autoload_item_t items[MAX_AUTOLOAD_ITEMS];
    size_t          count;
} autoload_config_t;

void autoload_init(void);
void autoload_to_json(strbuf_t *sb);
bool autoload_update_from_json(const char *json_str, char *err, size_t err_cap);

/* Spawn background boot runner after HTTP server binds (auto-runs enabled payloads + optional WebView launch) */
void autoload_trigger_on_boot(int http_port);

/* Manually run all enabled Auto-Start items right now */
bool autoload_run_now(char *err, size_t err_cap);

/* Write or append /data/ps5_autoloader/autoload.txt pointing to [PLUG]-ing - Payload.elf for Lite JB */
bool autoload_install_litejb(bool append_mode, char *msg_out, size_t msg_cap);

/* Restore /data/ps5_autoloader/autoload.txt back to .bak backup or pldmgr.elf (Payload Manager) */
bool autoload_restore_litejb(char *msg_out, size_t msg_cap);

/* Copy an existing .elf from /data/... into /data/ps5_autoloader/[PLUG]-ing - Payload.elf */
bool autoload_copy_elf_from_data(const char *src_path, bool run_now, uint64_t *size_out, char *msg_out, size_t msg_cap);

/* Schedule self-update: send /data/ps5_autoloader/[PLUG]-ing - Payload.elf to elfldr after delay_ms */
void autoload_schedule_self_reload(int delay_ms);
