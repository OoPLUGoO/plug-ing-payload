#pragma once

#include <stdbool.h>
#include <stddef.h>

#define PLUG_SHORTCUT_TITLE_ID "PLUG01717"

/* Install or update the PS5 Media-tab web app tile pointing to http://127.0.0.1:<port>/ */
bool media_shortcut_install(int port, bool force_reinstall, char *msg_out, size_t msg_cap);
