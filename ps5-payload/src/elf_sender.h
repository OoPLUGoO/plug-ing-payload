#pragma once

#include "common.h"

typedef struct {
    bool     ok;
    uint64_t bytes_sent;
    uint64_t total_bytes;
    int      elapsed_ms;
    char     error[256];
} elf_send_result_t;

bool elf_send_loopback(const char *path, int port, int timeout_sec, elf_send_result_t *res);
bool elf_ping_loopback(int port, int timeout_sec, int *elapsed_ms, char *msg, size_t msg_cap);
