#pragma once

#include "common.h"

void sequence_init(void);
void sequence_status_to_json(strbuf_t *sb);

bool sequence_start(const char *preset_id, char *err, size_t err_cap);
void sequence_pause(void);
void sequence_resume(void);
void sequence_add_time(int seconds);
bool sequence_send_post_now(char *err, size_t err_cap);
void sequence_cancel(void);
bool sequence_retry_post(const char *preset_id, strbuf_t *result_json, char *err, size_t err_cap);
