#pragma once

#include "common.h"

typedef struct {
    bool     ok;
    bool     smp_mounted;
    char     strategy[48];
    uint32_t app_id;
    uint32_t error_code;
    char     message[256];
} launch_result_t;

/* Optional ShadowMountPlus loopback pre-mount (127.0.0.1:smp_port /api/v1/games/mount) */
bool smp_premount_title(const char *title_id, int smp_port, int timeout_sec, char *msg, size_t msg_cap);

/* Ping ShadowMountPlus loopback API (127.0.0.1:smp_port) */
bool smp_ping_loopback(int smp_port, int timeout_sec, char *msg, size_t msg_cap);

/* Direct native PS5 launch (optional SMP pre-mount + sceLncUtilLaunchApp -> sceSystemServiceLaunchApp) */
bool app_launcher_launch(const char *title_id, bool smp_premount, int smp_port, int http_timeout_sec, launch_result_t *out);

/* Show native PS5 toast notification */
void ps5_notify_toast(const char *title, const char *body);
