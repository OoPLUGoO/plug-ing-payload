#pragma once

#include <stdbool.h>
#include <stddef.h>

int  http_server_run(int port);
void http_server_get_local_ip(char *out, size_t cap);
