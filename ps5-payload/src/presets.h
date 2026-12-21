#pragma once

#include "common.h"

typedef struct {
    char path[MAX_PATH_LEN];
    int  delay_after_ms;
} pre_payload_t;

typedef struct {
    int           schema_version;
    char          id[64];
    char          name[MAX_STR_LEN];
    char          subtitle[MAX_STR_LEN];
    char          author[64];
    char          badge[12];
    char          accent[24];
    char          title_id[32];
    char          launch_mode[16]; /* "native" | "manual" */
    bool          smp_premount;
    pre_payload_t pre_payloads[MAX_PRE_PAYLOADS];
    size_t        pre_count;
    int           post_launch_delay_sec;
    pre_payload_t post_payloads[MAX_POST_PAYLOADS];
    size_t        post_count;
    char          post_launch_payload[MAX_PATH_LEN]; /* legacy mirror of post_payloads[0].path */
    bool          restart_warning;
    char          notes[MAX_NOTES_LEN];
} game_preset_t;

void presets_init_and_seed(void);
void presets_list_to_json(strbuf_t *sb);
void preset_to_json(const game_preset_t *p, strbuf_t *sb);
bool preset_load_by_id(const char *id, game_preset_t *out);
bool preset_save_from_json(const char *forced_id, const char *json_str, game_preset_t *out, char *err, size_t err_cap);
bool preset_delete_by_id(const char *id);
bool preset_export_text(const char *id, strbuf_t *sb);
void preset_sanitize_id(const char *src, char *dst, size_t cap);
