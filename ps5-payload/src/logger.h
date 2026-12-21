#pragma once

#include "common.h"
#include <stdint.h>

void logger_init(void);
void logger_log(const char *level, const char *source, const char *fmt, ...);
void logger_clear(void);
void logger_to_json(strbuf_t *sb, uint64_t since_id);
