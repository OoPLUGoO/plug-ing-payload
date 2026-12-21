#include "sequence.h"
#include "app_launcher.h"
#include "config.h"
#include "elf_sender.h"
#include "http_server.h"
#include "logger.h"
#include "presets.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    int      index;
    char     path[MAX_PATH_LEN];
    int      delay_after_ms;
    char     status[16]; /* pending | sending | waiting | done | failed */
    uint64_t bytes_sent;
    uint64_t total_bytes;
    int      elapsed_ms;
    char     error[256];
} step_state_t;

typedef struct {
    bool         active;
    char         status[20]; /* idle | running_pre | launching | countdown | paused | running_post | completed | failed | cancelled */
    char         preset_id[64];
    char         preset_name[MAX_STR_LEN];
    char         title_id[32];
    int          elfldr_port;
    bool         restart_warning;
    char         current_step_label[256];
    step_state_t pre_steps[MAX_PRE_PAYLOADS];
    size_t       pre_count;
    char         launch_status[24];
    char         launch_message[256];
    bool         manual_launch_prompt;
    int          countdown_total_sec;
    double       countdown_remaining_sec;
    bool         paused;
    step_state_t post_steps[MAX_POST_PAYLOADS];
    size_t       post_count;
    bool         can_retry_post;
    char         error[256];
} seq_state_t;

static pthread_mutex_t g_seq_mu = PTHREAD_MUTEX_INITIALIZER;
static seq_state_t     g_seq;
static bool            g_cancel_req = false;
static bool            g_send_post_now_req = false;
static bool            g_paused_req = false;

static double mono_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static const char *basename_ptr(const char *p) {
    if (!p) return "";
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

void sequence_init(void) {
    pthread_mutex_lock(&g_seq_mu);
    memset(&g_seq, 0, sizeof(g_seq));
    strlcpy_s(g_seq.status, "idle", sizeof(g_seq.status));
    strlcpy_s(g_seq.current_step_label, "Ready", sizeof(g_seq.current_step_label));
    strlcpy_s(g_seq.launch_status, "pending", sizeof(g_seq.launch_status));
    g_seq.post_count = 0;
    pthread_mutex_unlock(&g_seq_mu);
}

static bool sleep_controllable_ms(int duration_ms) {
    double rem = (double)duration_ms / 1000.0;
    double last = mono_sec();
    while (rem > 0.0) {
        pthread_mutex_lock(&g_seq_mu);
        bool cancelled = g_cancel_req;
        bool paused = g_paused_req;
        pthread_mutex_unlock(&g_seq_mu);
        if (cancelled) return false;
        usleep(100000); /* 100ms */
        double now = mono_sec();
        if (!paused) rem -= (now - last);
        last = now;
    }
    pthread_mutex_lock(&g_seq_mu);
    bool cancelled = g_cancel_req;
    pthread_mutex_unlock(&g_seq_mu);
    return !cancelled;
}

static void finish_cancelled_locked(void) {
    g_seq.active = false;
    g_seq.paused = false;
    strlcpy_s(g_seq.status, "cancelled", sizeof(g_seq.status));
    strlcpy_s(g_seq.current_step_label, "Sequence cancelled.", sizeof(g_seq.current_step_label));
    if (g_seq.post_count > 0) g_seq.can_retry_post = true;
}

static void run_post_payloads(const pre_payload_t *posts, size_t count, int elfldr_port, int tcp_timeout, elf_send_result_t *last_res) {
    elf_send_result_t res;
    memset(&res, 0, sizeof(res));
    bool all_ok = true;

    for (size_t i = 0; i < count; ++i) {
        pthread_mutex_lock(&g_seq_mu);
        if (g_cancel_req) {
            finish_cancelled_locked();
            pthread_mutex_unlock(&g_seq_mu);
            logger_log("warn", "sequence", "Sequence cancelled during post-launch step.");
            if (last_res) *last_res = res;
            return;
        }
        strlcpy_s(g_seq.status, "running_post", sizeof(g_seq.status));
        g_seq.paused = false;
        strlcpy_s(g_seq.post_steps[i].path, posts[i].path, sizeof(g_seq.post_steps[i].path));
        strlcpy_s(g_seq.post_steps[i].status, "sending", sizeof(g_seq.post_steps[i].status));
        g_seq.post_steps[i].error[0] = '\0';
        snprintf(g_seq.current_step_label, sizeof(g_seq.current_step_label),
                 "Step 4 (%zu/%zu): Sending %s", i + 1, count, basename_ptr(posts[i].path));
        pthread_mutex_unlock(&g_seq_mu);

        logger_log("info", "tcp", "Step 4 [%zu/%zu]: Sending %s -> 127.0.0.1:%d...",
                   i + 1, count, posts[i].path, elfldr_port);
        elf_send_loopback(posts[i].path, elfldr_port, tcp_timeout, &res);

        pthread_mutex_lock(&g_seq_mu);
        g_seq.post_steps[i].bytes_sent = res.bytes_sent;
        g_seq.post_steps[i].total_bytes = res.total_bytes;
        g_seq.post_steps[i].elapsed_ms = res.elapsed_ms;
        if (!res.ok) {
            all_ok = false;
            strlcpy_s(g_seq.post_steps[i].status, "failed", sizeof(g_seq.post_steps[i].status));
            strlcpy_s(g_seq.post_steps[i].error, res.error, sizeof(g_seq.post_steps[i].error));
            strlcpy_s(g_seq.status, "failed", sizeof(g_seq.status));
            strlcpy_s(g_seq.error, res.error, sizeof(g_seq.error));
            snprintf(g_seq.current_step_label, sizeof(g_seq.current_step_label),
                     "Step 4 failed (%s) - Tap Retry", basename_ptr(posts[i].path));
            g_seq.can_retry_post = true;
            g_seq.active = false;
            pthread_mutex_unlock(&g_seq_mu);
            logger_log("error", "tcp", "Step 4 [%zu/%zu] FAILED: %s", i + 1, count, res.error);
            if (last_res) *last_res = res;
            return;
        }
        strlcpy_s(g_seq.post_steps[i].status, "done", sizeof(g_seq.post_steps[i].status));
        pthread_mutex_unlock(&g_seq_mu);

        logger_log("success", "tcp", "Step 4 [%zu/%zu] OK: Sent %s (%llu bytes in %d ms)",
                   i + 1, count, basename_ptr(posts[i].path),
                   (unsigned long long)res.bytes_sent, res.elapsed_ms);

        /* Delay between multiple post-launch payloads (skip after the very last one) */
        if (i + 1 < count && posts[i].delay_after_ms > 0) {
            pthread_mutex_lock(&g_seq_mu);
            strlcpy_s(g_seq.post_steps[i].status, "waiting", sizeof(g_seq.post_steps[i].status));
            snprintf(g_seq.current_step_label, sizeof(g_seq.current_step_label),
                     "Waiting %d ms before next post-launch payload...", posts[i].delay_after_ms);
            pthread_mutex_unlock(&g_seq_mu);
            bool ok_wait = sleep_controllable_ms(posts[i].delay_after_ms);
            pthread_mutex_lock(&g_seq_mu);
            strlcpy_s(g_seq.post_steps[i].status, "done", sizeof(g_seq.post_steps[i].status));
            if (!ok_wait) {
                finish_cancelled_locked();
                pthread_mutex_unlock(&g_seq_mu);
                if (last_res) *last_res = res;
                return;
            }
            pthread_mutex_unlock(&g_seq_mu);
        }
    }

    pthread_mutex_lock(&g_seq_mu);
    g_seq.can_retry_post = true;
    g_seq.active = false;
    if (all_ok) {
        strlcpy_s(g_seq.status, "completed", sizeof(g_seq.status));
        g_seq.error[0] = '\0';
        snprintf(g_seq.current_step_label, sizeof(g_seq.current_step_label),
                 "All payloads sent! (%zu post-launch OK)", count);
    }
    pthread_mutex_unlock(&g_seq_mu);

    if (all_ok) {
        ps5_notify_toast("[PLUG]-ing - Payload", "All post-launch payloads sent!");
    }
    if (last_res) *last_res = res;
}

typedef struct {
    game_preset_t preset;
    app_config_t  cfg;
} seq_job_t;

static void *sequence_worker(void *arg) {
    seq_job_t *job = (seq_job_t *)arg;
    game_preset_t p = job->preset;
    app_config_t cfg = job->cfg;
    free(job);

    logger_log("info", "sequence", "=== Sequence started: %s (127.0.0.1:%d) ===", p.name, cfg.elfldr_port);
    if (p.restart_warning) {
        logger_log("warn", "sequence", "Reminder: Reboot PS5 before switching between frame-gen payloads.");
    }

    /* STEP 1: Pre-launch payloads 1 -> N */
    for (size_t i = 0; i < p.pre_count; ++i) {
        pthread_mutex_lock(&g_seq_mu);
        if (g_cancel_req) {
            finish_cancelled_locked();
            pthread_mutex_unlock(&g_seq_mu);
            logger_log("warn", "sequence", "Sequence cancelled by user.");
            return NULL;
        }
        strlcpy_s(g_seq.status, "running_pre", sizeof(g_seq.status));
        strlcpy_s(g_seq.pre_steps[i].status, "sending", sizeof(g_seq.pre_steps[i].status));
        snprintf(g_seq.current_step_label, sizeof(g_seq.current_step_label),
                 "Step 1: Sending payload %zu/%zu (%s)", i + 1, p.pre_count, basename_ptr(p.pre_payloads[i].path));
        pthread_mutex_unlock(&g_seq_mu);

        logger_log("info", "tcp", "[%zu/%zu] Sending %s -> 127.0.0.1:%d...",
                   i + 1, p.pre_count, p.pre_payloads[i].path, cfg.elfldr_port);

        elf_send_result_t res;
        elf_send_loopback(p.pre_payloads[i].path, cfg.elfldr_port, cfg.tcp_timeout_sec, &res);

        pthread_mutex_lock(&g_seq_mu);
        g_seq.pre_steps[i].bytes_sent = res.bytes_sent;
        g_seq.pre_steps[i].total_bytes = res.total_bytes;
        g_seq.pre_steps[i].elapsed_ms = res.elapsed_ms;
        if (!res.ok) {
            strlcpy_s(g_seq.pre_steps[i].status, "failed", sizeof(g_seq.pre_steps[i].status));
            strlcpy_s(g_seq.pre_steps[i].error, res.error, sizeof(g_seq.pre_steps[i].error));
            strlcpy_s(g_seq.status, "failed", sizeof(g_seq.status));
            strlcpy_s(g_seq.error, res.error, sizeof(g_seq.error));
            snprintf(g_seq.current_step_label, sizeof(g_seq.current_step_label),
                     "Failed on %s", basename_ptr(p.pre_payloads[i].path));
            g_seq.active = false;
            pthread_mutex_unlock(&g_seq_mu);
            logger_log("error", "tcp", "[%zu/%zu] %s", i + 1, p.pre_count, res.error);
            return NULL;
        }
        strlcpy_s(g_seq.pre_steps[i].status, "done", sizeof(g_seq.pre_steps[i].status));
        pthread_mutex_unlock(&g_seq_mu);

        logger_log("success", "tcp", "[%zu/%zu] Sent %s (%llu bytes in %d ms)",
                   i + 1, p.pre_count, basename_ptr(p.pre_payloads[i].path),
                   (unsigned long long)res.bytes_sent, res.elapsed_ms);

        int delay_ms = p.pre_payloads[i].delay_after_ms;
        if (delay_ms > 0) {
            pthread_mutex_lock(&g_seq_mu);
            strlcpy_s(g_seq.pre_steps[i].status, "waiting", sizeof(g_seq.pre_steps[i].status));
            snprintf(g_seq.current_step_label, sizeof(g_seq.current_step_label),
                     "Waiting %d ms after %s...", delay_ms, basename_ptr(p.pre_payloads[i].path));
            pthread_mutex_unlock(&g_seq_mu);

            bool ok = sleep_controllable_ms(delay_ms);
            pthread_mutex_lock(&g_seq_mu);
            strlcpy_s(g_seq.pre_steps[i].status, "done", sizeof(g_seq.pre_steps[i].status));
            if (!ok) {
                finish_cancelled_locked();
                pthread_mutex_unlock(&g_seq_mu);
                logger_log("warn", "sequence", "Sequence cancelled by user.");
                return NULL;
            }
            pthread_mutex_unlock(&g_seq_mu);
        }
    }

    /* STEP 2: Auto-Launch Game on PS5 (Native or Manual Prompt) */
    pthread_mutex_lock(&g_seq_mu);
    if (g_cancel_req) {
        finish_cancelled_locked();
        pthread_mutex_unlock(&g_seq_mu);
        logger_log("warn", "sequence", "Sequence cancelled by user.");
        return NULL;
    }
    strlcpy_s(g_seq.status, "launching", sizeof(g_seq.status));
    pthread_mutex_unlock(&g_seq_mu);

    if (strcmp(p.launch_mode, "native") == 0 && p.title_id[0]) {
        pthread_mutex_lock(&g_seq_mu);
        strlcpy_s(g_seq.launch_status, "calling", sizeof(g_seq.launch_status));
        snprintf(g_seq.current_step_label, sizeof(g_seq.current_step_label),
                 "Step 2: Launching %s natively on PS5...", p.title_id);
        pthread_mutex_unlock(&g_seq_mu);

        launch_result_t lres;
        app_launcher_launch(p.title_id, p.smp_premount, cfg.smp_port, cfg.http_timeout_sec, &lres);

        pthread_mutex_lock(&g_seq_mu);
        if (lres.ok) {
            strlcpy_s(g_seq.launch_status, "auto_launched", sizeof(g_seq.launch_status));
            strlcpy_s(g_seq.launch_message, lres.message, sizeof(g_seq.launch_message));
            g_seq.manual_launch_prompt = false;
            pthread_mutex_unlock(&g_seq_mu);
            logger_log("success", "launch", "%s", lres.message);
        } else {
            strlcpy_s(g_seq.launch_status, "manual_prompt", sizeof(g_seq.launch_status));
            snprintf(g_seq.launch_message, sizeof(g_seq.launch_message),
                     "%s — Open the game on PS5 now!", lres.message);
            g_seq.manual_launch_prompt = true;
            pthread_mutex_unlock(&g_seq_mu);
            logger_log("warn", "launch", "%s -> Open the game on PS5 now!", lres.message);
        }
    } else {
        pthread_mutex_lock(&g_seq_mu);
        strlcpy_s(g_seq.launch_status, "manual_prompt", sizeof(g_seq.launch_status));
        strlcpy_s(g_seq.launch_message, "Open the game on PS5 now", sizeof(g_seq.launch_message));
        g_seq.manual_launch_prompt = true;
        pthread_mutex_unlock(&g_seq_mu);
        logger_log("warn", "launch", "Step 2: Manual launch mode -> Open the game on PS5 now!");
    }

    /* STEP 3: Countdown Timer */
    if (p.post_count == 0) {
        pthread_mutex_lock(&g_seq_mu);
        strlcpy_s(g_seq.status, "completed", sizeof(g_seq.status));
        g_seq.active = false;
        strlcpy_s(g_seq.current_step_label, "Sequence complete (no post-launch payload).", sizeof(g_seq.current_step_label));
        pthread_mutex_unlock(&g_seq_mu);
        logger_log("success", "sequence", "Sequence complete (no post-launch payload).");
        return NULL;
    }

    pthread_mutex_lock(&g_seq_mu);
    g_seq.countdown_total_sec = p.post_launch_delay_sec;
    g_seq.countdown_remaining_sec = (double)p.post_launch_delay_sec;
    strlcpy_s(g_seq.status, "countdown", sizeof(g_seq.status));
    snprintf(g_seq.current_step_label, sizeof(g_seq.current_step_label),
             "Step 3: Waiting %ds before sending %zu post-launch payload(s)", p.post_launch_delay_sec, p.post_count);
    pthread_mutex_unlock(&g_seq_mu);

    logger_log("info", "timer", "Step 3: Countdown started (%ds) for %zu post-launch payload(s)",
               p.post_launch_delay_sec, p.post_count);

    double last_t = mono_sec();
    for (;;) {
        pthread_mutex_lock(&g_seq_mu);
        if (g_cancel_req) {
            finish_cancelled_locked();
            pthread_mutex_unlock(&g_seq_mu);
            logger_log("warn", "sequence", "Sequence cancelled by user.");
            return NULL;
        }
        if (g_send_post_now_req) {
            g_seq.countdown_remaining_sec = 0.0;
            pthread_mutex_unlock(&g_seq_mu);
            logger_log("info", "timer", "User triggered 'Send #4 Now' - skipping countdown.");
            break;
        }
        if (g_seq.countdown_remaining_sec <= 0.0) {
            pthread_mutex_unlock(&g_seq_mu);
            break;
        }
        bool paused = g_paused_req;
        pthread_mutex_unlock(&g_seq_mu);

        usleep(100000); /* 100ms tick */
        double now = mono_sec();

        pthread_mutex_lock(&g_seq_mu);
        if (!paused) {
            g_seq.countdown_remaining_sec -= (now - last_t);
            if (g_seq.countdown_remaining_sec < 0.0) g_seq.countdown_remaining_sec = 0.0;
            g_seq.paused = false;
            strlcpy_s(g_seq.status, "countdown", sizeof(g_seq.status));
        } else {
            g_seq.paused = true;
            strlcpy_s(g_seq.status, "paused", sizeof(g_seq.status));
        }
        int whole = (int)(g_seq.countdown_remaining_sec + 0.999);
        if (paused) {
            snprintf(g_seq.current_step_label, sizeof(g_seq.current_step_label),
                     "Paused at %ds - %s", whole, basename_ptr(p.post_launch_payload));
        } else {
            snprintf(g_seq.current_step_label, sizeof(g_seq.current_step_label),
                     "Step 3: Sending %s in %ds...", basename_ptr(p.post_launch_payload), whole);
        }
        pthread_mutex_unlock(&g_seq_mu);
        last_t = now;
    }

    /* STEP 4: Send Post-Launch Payloads (1..N) — payload stays running persistently in background */
    elf_send_result_t post_res;
    memset(&post_res, 0, sizeof(post_res));
    run_post_payloads(p.post_payloads, p.post_count, cfg.elfldr_port, cfg.tcp_timeout_sec, &post_res);
    return NULL;
}

bool sequence_start(const char *preset_id, char *err, size_t err_cap) {
    game_preset_t p;
    if (!preset_load_by_id(preset_id, &p)) {
        if (err) snprintf(err, err_cap, "Preset '%s' not found", preset_id ? preset_id : "");
        return false;
    }

    app_config_t cfg;
    config_get(&cfg);

    pthread_mutex_lock(&g_seq_mu);
    if (g_seq.active) {
        pthread_mutex_unlock(&g_seq_mu);
        if (err) strlcpy_s(err, "A sequence is already running. Cancel it first.", err_cap);
        return false;
    }

    g_cancel_req = false;
    g_send_post_now_req = false;
    g_paused_req = false;

    memset(&g_seq, 0, sizeof(g_seq));
    g_seq.active = true;
    strlcpy_s(g_seq.status, "running_pre", sizeof(g_seq.status));
    strlcpy_s(g_seq.preset_id, p.id, sizeof(g_seq.preset_id));
    strlcpy_s(g_seq.preset_name, p.name, sizeof(g_seq.preset_name));
    strlcpy_s(g_seq.title_id, p.title_id, sizeof(g_seq.title_id));
    g_seq.elfldr_port = cfg.elfldr_port;
    g_seq.restart_warning = p.restart_warning;
    strlcpy_s(g_seq.current_step_label, "Starting payload sequence...", sizeof(g_seq.current_step_label));
    g_seq.pre_count = p.pre_count;
    for (size_t i = 0; i < p.pre_count; ++i) {
        g_seq.pre_steps[i].index = (int)(i + 1);
        strlcpy_s(g_seq.pre_steps[i].path, p.pre_payloads[i].path, MAX_PATH_LEN);
        g_seq.pre_steps[i].delay_after_ms = p.pre_payloads[i].delay_after_ms;
        strlcpy_s(g_seq.pre_steps[i].status, "pending", sizeof(g_seq.pre_steps[i].status));
    }
    strlcpy_s(g_seq.launch_status, "pending", sizeof(g_seq.launch_status));
    g_seq.countdown_total_sec = p.post_launch_delay_sec;
    g_seq.countdown_remaining_sec = (double)p.post_launch_delay_sec;
    g_seq.post_count = p.post_count;
    for (size_t i = 0; i < p.post_count; ++i) {
        g_seq.post_steps[i].index = (int)(p.pre_count + i + 1);
        strlcpy_s(g_seq.post_steps[i].path, p.post_payloads[i].path, MAX_PATH_LEN);
        g_seq.post_steps[i].delay_after_ms = p.post_payloads[i].delay_after_ms;
        strlcpy_s(g_seq.post_steps[i].status, "pending", sizeof(g_seq.post_steps[i].status));
    }
    pthread_mutex_unlock(&g_seq_mu);

    seq_job_t *job = (seq_job_t *)malloc(sizeof(seq_job_t));
    if (!job) {
        pthread_mutex_lock(&g_seq_mu);
        g_seq.active = false;
        pthread_mutex_unlock(&g_seq_mu);
        if (err) strlcpy_s(err, "Out of memory", err_cap);
        return false;
    }
    job->preset = p;
    job->cfg = cfg;

    pthread_t th;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, PLUG_THREAD_STACK);
    if (pthread_create(&th, &attr, sequence_worker, job) != 0) {
        pthread_attr_destroy(&attr);
        free(job);
        pthread_mutex_lock(&g_seq_mu);
        g_seq.active = false;
        pthread_mutex_unlock(&g_seq_mu);
        if (err) strlcpy_s(err, "Failed to spawn sequence thread", err_cap);
        return false;
    }
    pthread_attr_destroy(&attr);
    return true;
}

void sequence_pause(void) {
    pthread_mutex_lock(&g_seq_mu);
    if (g_seq.active) {
        g_paused_req = true;
        g_seq.paused = true;
        if (strcmp(g_seq.status, "countdown") == 0) strlcpy_s(g_seq.status, "paused", sizeof(g_seq.status));
    }
    pthread_mutex_unlock(&g_seq_mu);
    logger_log("info", "timer", "Countdown paused.");
}

void sequence_resume(void) {
    pthread_mutex_lock(&g_seq_mu);
    if (g_seq.active) {
        g_paused_req = false;
        g_seq.paused = false;
        if (strcmp(g_seq.status, "paused") == 0) strlcpy_s(g_seq.status, "countdown", sizeof(g_seq.status));
    }
    pthread_mutex_unlock(&g_seq_mu);
    logger_log("info", "timer", "Countdown resumed.");
}

void sequence_add_time(int seconds) {
    if (seconds < 1) seconds = 10;
    if (seconds > 120) seconds = 120;
    pthread_mutex_lock(&g_seq_mu);
    if (g_seq.active) {
        g_seq.countdown_remaining_sec += (double)seconds;
        int cur = (int)(g_seq.countdown_remaining_sec + 0.999);
        if (cur > g_seq.countdown_total_sec) g_seq.countdown_total_sec = cur;
    }
    pthread_mutex_unlock(&g_seq_mu);
    logger_log("info", "timer", "Added +%ds to countdown.", seconds);
}

bool sequence_send_post_now(char *err, size_t err_cap) {
    pthread_mutex_lock(&g_seq_mu);
    if (!g_seq.active) {
        pthread_mutex_unlock(&g_seq_mu);
        if (err) strlcpy_s(err, "No active sequence.", err_cap);
        return false;
    }
    g_paused_req = false;
    g_seq.paused = false;
    g_send_post_now_req = true;
    pthread_mutex_unlock(&g_seq_mu);
    return true;
}

void sequence_cancel(void) {
    pthread_mutex_lock(&g_seq_mu);
    if (g_seq.active) {
        g_cancel_req = true;
        g_paused_req = false;
    }
    pthread_mutex_unlock(&g_seq_mu);
}

bool sequence_retry_post(const char *preset_id, strbuf_t *result_json, char *err, size_t err_cap) {
    char pid[64] = "";
    pthread_mutex_lock(&g_seq_mu);
    if (g_seq.active) {
        pthread_mutex_unlock(&g_seq_mu);
        if (err) strlcpy_s(err, "Wait for or cancel the active sequence first.", err_cap);
        return false;
    }
    if (preset_id && preset_id[0]) strlcpy_s(pid, preset_id, sizeof(pid));
    else strlcpy_s(pid, g_seq.preset_id, sizeof(pid));
    pthread_mutex_unlock(&g_seq_mu);

    game_preset_t p;
    if (!preset_load_by_id(pid, &p)) {
        if (err) strlcpy_s(err, "Preset not found for Retry #4.", err_cap);
        return false;
    }
    if (p.post_count == 0) {
        if (err) strlcpy_s(err, "Preset has no post-launch payloads.", err_cap);
        return false;
    }

    app_config_t cfg;
    config_get(&cfg);

    pthread_mutex_lock(&g_seq_mu);
    strlcpy_s(g_seq.preset_id, p.id, sizeof(g_seq.preset_id));
    strlcpy_s(g_seq.preset_name, p.name, sizeof(g_seq.preset_name));
    g_seq.elfldr_port = cfg.elfldr_port;
    g_seq.post_count = p.post_count;
    for (size_t i = 0; i < p.post_count; ++i) {
        g_seq.post_steps[i].index = (int)(p.pre_count + i + 1);
        strlcpy_s(g_seq.post_steps[i].path, p.post_payloads[i].path, MAX_PATH_LEN);
        g_seq.post_steps[i].delay_after_ms = p.post_payloads[i].delay_after_ms;
        strlcpy_s(g_seq.post_steps[i].status, "pending", sizeof(g_seq.post_steps[i].status));
        g_seq.post_steps[i].error[0] = '\0';
    }
    g_seq.active = true;
    pthread_mutex_unlock(&g_seq_mu);

    logger_log("info", "sequence", "Retrying %zu post-launch payload(s)...", p.post_count);
    elf_send_result_t res;
    run_post_payloads(p.post_payloads, p.post_count, cfg.elfldr_port, cfg.tcp_timeout_sec, &res);

    if (result_json) {
        char num[128];
        sb_append(result_json, "{\"result\":{\"ok\":");
        sb_append(result_json, res.ok ? "true" : "false");
        snprintf(num, sizeof(num), ",\"bytes_sent\":%llu,\"total_bytes\":%llu,\"elapsed_ms\":%d,\"error\":",
                 (unsigned long long)res.bytes_sent, (unsigned long long)res.total_bytes, res.elapsed_ms);
        sb_append(result_json, num);
        sb_append_json_str(result_json, res.error);
        sb_append(result_json, "},\"state\":");
        sequence_status_to_json(result_json);
        sb_append(result_json, "}");
    }
    return true;
}

static void step_to_json(const step_state_t *st, strbuf_t *sb) {
    char num[128];
    sb_append(sb, "{");
    snprintf(num, sizeof(num), "\"index\":%d,\"delay_after_ms\":%d,\"bytes_sent\":%llu,\"total_bytes\":%llu,\"elapsed_ms\":%d,",
             st->index, st->delay_after_ms,
             (unsigned long long)st->bytes_sent, (unsigned long long)st->total_bytes, st->elapsed_ms);
    sb_append(sb, num);
    sb_append(sb, "\"path\":"); sb_append_json_str(sb, st->path);
    sb_append(sb, ",\"file\":"); sb_append_json_str(sb, basename_ptr(st->path));
    sb_append(sb, ",\"status\":"); sb_append_json_str(sb, st->status);
    sb_append(sb, ",\"error\":"); sb_append_json_str(sb, st->error);
    sb_append_char(sb, '}');
}

void sequence_status_to_json(strbuf_t *sb) {
    char num[128];
    pthread_mutex_lock(&g_seq_mu);
    sb_append(sb, "{\"active\":"); sb_append(sb, g_seq.active ? "true" : "false");
    sb_append(sb, ",\"status\":"); sb_append_json_str(sb, g_seq.status);
    sb_append(sb, ",\"preset_id\":"); sb_append_json_str(sb, g_seq.preset_id);
    sb_append(sb, ",\"preset_name\":"); sb_append_json_str(sb, g_seq.preset_name);
    sb_append(sb, ",\"title_id\":"); sb_append_json_str(sb, g_seq.title_id);
    snprintf(num, sizeof(num), ",\"elfldr_port\":%d,\"restart_warning\":%s,",
             g_seq.elfldr_port, g_seq.restart_warning ? "true" : "false");
    sb_append(sb, num);
    sb_append(sb, "\"current_step_label\":"); sb_append_json_str(sb, g_seq.current_step_label);
    sb_append(sb, ",\"pre_steps\":[");
    for (size_t i = 0; i < g_seq.pre_count; ++i) {
        if (i > 0) sb_append_char(sb, ',');
        step_to_json(&g_seq.pre_steps[i], sb);
    }
    sb_append(sb, "],\"launch_step\":{\"status\":");
    sb_append_json_str(sb, g_seq.launch_status);
    sb_append(sb, ",\"message\":");
    sb_append_json_str(sb, g_seq.launch_message);
    sb_append(sb, "},\"manual_launch_prompt\":");
    sb_append(sb, g_seq.manual_launch_prompt ? "true" : "false");
    snprintf(num, sizeof(num), ",\"countdown_total_sec\":%d,\"countdown_remaining_sec\":%.1f,\"paused\":%s,",
             g_seq.countdown_total_sec, g_seq.countdown_remaining_sec, g_seq.paused ? "true" : "false");
    sb_append(sb, num);
    sb_append(sb, "\"post_steps\":[");
    for (size_t i = 0; i < g_seq.post_count; ++i) {
        if (i > 0) sb_append_char(sb, ',');
        step_to_json(&g_seq.post_steps[i], sb);
    }
    sb_append(sb, "],\"post_step\":");
    if (g_seq.post_count > 0) {
        step_to_json(&g_seq.post_steps[0], sb);
    } else {
        step_state_t empty_post;
        memset(&empty_post, 0, sizeof(empty_post));
        strlcpy_s(empty_post.status, "skipped", sizeof(empty_post.status));
        step_to_json(&empty_post, sb);
    }
    sb_append(sb, ",\"can_retry_post\":");
    sb_append(sb, g_seq.can_retry_post ? "true" : "false");
    sb_append(sb, ",\"error\":");
    sb_append_json_str(sb, g_seq.error);
    sb_append_char(sb, '}');
    pthread_mutex_unlock(&g_seq_mu);
}
