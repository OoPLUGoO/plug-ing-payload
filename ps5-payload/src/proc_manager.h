#pragma once

#include "common.h"
#include <sys/types.h>

/* Remember full filename of a payload we sent/know so 19-char ki_comm can display full name */
void proc_manager_register_name(const char *path_or_name);

/* Check if a payload (.elf/.bin path or filename) is currently running */
bool proc_manager_is_running_name(const char *path_or_name);

/* Serialize running payload processes (and optionally PS5 system procs) with RSS/VSZ RAM to JSON */
void proc_manager_list_json(bool include_system, strbuf_t *sb);

/* Safely terminate a running payload process (SIGTERM -> wait -> SIGKILL) */
bool proc_manager_kill_pid(pid_t pid, char *msg_out, size_t msg_cap);

/* Terminate all running non-essential user payloads before entering Rest Mode */
int proc_manager_kill_non_essential(uint64_t *freed_rss_out, char *msg_out, size_t msg_cap);

/* Schedule PS5 native Rest Mode (sceSystemStateMgrEnterStandby) after delay_ms */
void proc_manager_schedule_rest_mode(int delay_ms);

/* True during the standby entry window so http_server stays quiet while PS5 suspends */
bool proc_manager_is_entering_standby(void);

/* Called automatically by http_server ONLY after a confirmed wall-clock jump wake from Rest Mode */
void proc_manager_on_rest_resume(void);

/* Manually re-launch saved payloads that were closed before Rest Mode */
bool proc_manager_restore_saved_now(char *msg_out, size_t msg_cap);
