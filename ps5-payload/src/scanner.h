#pragma once

#include "common.h"

/* Verify path stays strictly inside plug_data_root() ("/data") */
bool scanner_resolve_safe(const char *input_path, char *resolved_out, size_t cap);

/* Browse single folder under /data (subdirs + .elf/.bin files) */
bool scanner_browse_dir_json(const char *dir_path, strbuf_t *sb);

/* List payloads in a single folder under /data */
void scanner_list_payloads_json(const char *root_dir, strbuf_t *sb);
