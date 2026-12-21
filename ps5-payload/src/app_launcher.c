#include "app_launcher.h"
#include "logger.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#ifndef HOST_TEST
#include <ps5/kernel.h>

/* Verified symbols exported by libSceUserService.so, libSceSystemService.so, libSceNotification.so */
extern int sceUserServiceInitialize(void *params);
extern int sceUserServiceGetForegroundUser(int32_t *userId);
extern int sceUserServiceGetInitialUser(int32_t *userId);

typedef struct {
    uint32_t sz;
    uint32_t user_id;
    uint32_t app_opt;
    uint64_t crash_report;
    uint32_t check_flag;
} LncAppParam;

typedef struct {
    uint32_t size;
    int32_t  user_id;
    uint32_t app_opt;
    uint32_t reserved[5];
} SceSystemServiceLaunchAppParam;

extern int      sceLncUtilInitialize(void);
extern uint32_t sceLncUtilLaunchApp(const char *title_id, const char *argv[], LncAppParam *param);
extern uint32_t sceLncUtilGetAppId(const char *title_id);
extern uint32_t sceLncUtilGetAppIdOfRunningBigApp(void);
extern int      sceLncUtilSetAppFocus(uint32_t app_id, void *opt);
extern int      sceLncUtilSetControllerFocus(uint32_t app_id);
extern int      sceSystemServiceLaunchApp(const char *title_id, char *const argv[], SceSystemServiceLaunchAppParam *param);

static void handoff_focus_to_game(uint32_t target_id) {
    pid_t mypid = getpid();
    uint64_t orig_authid = kernel_get_ucred_authid(mypid);
    const uint64_t authids[2] = { 0x380000000000000FULL, 0x4800000000010003ULL };

    int frc1 = -1, cfrc1 = -1, frc2 = -1, cfrc2 = -1;
    uint64_t focus_auth = authids[0];
    for (int a = 0; a < 2; ++a) {
        if (orig_authid != 0) kernel_set_ucred_authid(mypid, authids[a]);
        frc1 = sceLncUtilSetAppFocus(target_id, NULL);
        cfrc1 = sceLncUtilSetControllerFocus(target_id);
        if (frc1 >= 0) {
            focus_auth = authids[a];
            break;
        }
    }
    usleep(300000);
    if (orig_authid != 0) kernel_set_ucred_authid(mypid, focus_auth);
    frc2 = sceLncUtilSetAppFocus(target_id, NULL);
    cfrc2 = sceLncUtilSetControllerFocus(target_id);

    if (orig_authid != 0) {
        kernel_set_ucred_authid(mypid, orig_authid);
    }

    logger_log("info", "launch", "Foreground handoff: app=0x%08X focus=(0x%08X,0x%08X) ctrl=(0x%08X,0x%08X)",
               target_id, (unsigned)frc1, (unsigned)frc2, (unsigned)cfrc1, (unsigned)cfrc2);
}

typedef struct {
    char useless1[45];
    char message[3075];
} ps5_notify_request_t;

extern int sceKernelSendNotificationRequest(int device, ps5_notify_request_t *req, size_t size, int blocking);
#endif

static int connect_local_http(int port, int timeout_sec) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    int rc = connect(fd, (struct sockaddr *)&addr, sizeof(addr));
    if (rc < 0) {
        if (errno != EINPROGRESS) {
            close(fd);
            return -1;
        }
        fd_set wfds;
        FD_ZERO(&wfds);
        FD_SET(fd, &wfds);
        struct timeval tv;
        tv.tv_sec = timeout_sec > 0 ? timeout_sec : 3;
        tv.tv_usec = 0;
        if (select(fd + 1, NULL, &wfds, NULL, &tv) <= 0) {
            close(fd);
            return -1;
        }
        int so_err = 0;
        socklen_t slen = sizeof(so_err);
        getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &slen);
        if (so_err != 0) {
            close(fd);
            return -1;
        }
    }

    if (flags >= 0) fcntl(fd, F_SETFL, flags);
    struct timeval io_tv;
    io_tv.tv_sec = timeout_sec > 0 ? timeout_sec : 3;
    io_tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &io_tv, sizeof(io_tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &io_tv, sizeof(io_tv));
    return fd;
}

static int local_http_post_json(int port, const char *path, const char *json_body, int timeout_sec,
                                char *resp_buf, size_t resp_cap) {
    int fd = connect_local_http(port, timeout_sec);
    if (fd < 0) return -1;

    char req[1024];
    int n = snprintf(req, sizeof(req),
                     "POST %s HTTP/1.1\r\n"
                     "Host: 127.0.0.1:%d\r\n"
                     "Content-Type: application/json\r\n"
                     "Content-Length: %zu\r\n"
                     "Connection: close\r\n\r\n%s",
                     path, port, strlen(json_body), json_body);

    if (n <= 0 || send(fd, req, (size_t)n, 0) < 0) {
        close(fd);
        return -1;
    }

    size_t total = 0;
    if (resp_buf && resp_cap > 1) {
        while (total + 1 < resp_cap) {
            ssize_t r = recv(fd, resp_buf + total, resp_cap - 1 - total, 0);
            if (r <= 0) break;
            total += (size_t)r;
        }
        resp_buf[total] = '\0';
    }
    close(fd);

    int status = 0;
    if (resp_buf && strncmp(resp_buf, "HTTP/", 5) == 0) {
        const char *sp = strchr(resp_buf, ' ');
        if (sp) status = atoi(sp + 1);
    }
    return status;
}

bool smp_ping_loopback(int smp_port, int timeout_sec, char *msg, size_t msg_cap) {
    char resp[512] = {0};
    int status = local_http_post_json(smp_port, "/api/v1/version", "{}", timeout_sec, resp, sizeof(resp));
    if (status >= 200 && status < 300) {
        snprintf(msg, msg_cap, "ShadowMountPlus API reachable on 127.0.0.1:%d (HTTP %d)", smp_port, status);
        return true;
    }
    if (status < 0) {
        snprintf(msg, msg_cap, "ShadowMountPlus API not listening on 127.0.0.1:%d", smp_port);
    } else {
        snprintf(msg, msg_cap, "ShadowMountPlus API on 127.0.0.1:%d returned HTTP %d", smp_port, status);
    }
    return false;
}

bool smp_premount_title(const char *title_id, int smp_port, int timeout_sec, char *msg, size_t msg_cap) {
    if (!title_id || !title_id[0]) {
        strlcpy_s(msg, "Skipped SMP pre-mount (no title_id)", msg_cap);
        return false;
    }
    char body[160];
    snprintf(body, sizeof(body), "{\"title_id\":\"%s\",\"mode\":\"ro\"}", title_id);
    char resp[512] = {0};
    int status = local_http_post_json(smp_port, "/api/v1/games/mount", body, timeout_sec, resp, sizeof(resp));
    if (status >= 200 && status < 300) {
        snprintf(msg, msg_cap, "ShadowMountPlus pre-mounted %s (HTTP %d)", title_id, status);
        return true;
    }
    if (status < 0) {
        snprintf(msg, msg_cap, "ShadowMountPlus API offline on 127.0.0.1:%d (continuing to native launch)", smp_port);
    } else {
        snprintf(msg, msg_cap, "ShadowMountPlus /mount returned HTTP %d for %s (continuing to native launch)", status, title_id);
    }
    return false;
}

bool app_launcher_launch(const char *title_id, bool smp_premount, int smp_port, int http_timeout_sec, launch_result_t *out) {
    memset(out, 0, sizeof(*out));
    if (!title_id || !title_id[0]) {
        strlcpy_s(out->strategy, "none", sizeof(out->strategy));
        strlcpy_s(out->message, "No Title ID configured for native launch", sizeof(out->message));
        return false;
    }

    if (smp_premount) {
        char smp_msg[256];
        out->smp_mounted = smp_premount_title(title_id, smp_port, http_timeout_sec > 0 ? http_timeout_sec : 3,
                                              smp_msg, sizeof(smp_msg));
        logger_log(out->smp_mounted ? "success" : "info", "smp", "%s", smp_msg);
        if (out->smp_mounted) {
            usleep(400000); /* 400ms settle after mount */
        }
    }

#ifdef HOST_TEST
    /* Host simulation mode for automated testing */
    const char *sim_fail = getenv("PLUG_MOCK_LAUNCH_FAIL");
    if (sim_fail && strcmp(sim_fail, "1") == 0) {
        strlcpy_s(out->strategy, "mock_failed", sizeof(out->strategy));
        out->error_code = 0x8094000F;
        snprintf(out->message, sizeof(out->message), "Mock native launch failed for %s (0x%08X)", title_id, out->error_code);
        return false;
    }
    out->ok = true;
    out->app_id = 0x60000001;
    strlcpy_s(out->strategy, "mock_native", sizeof(out->strategy));
    snprintf(out->message, sizeof(out->message), "Mock native launch OK for %s (app_id=0x%08X)", title_id, out->app_id);
    return true;
#else
    /* 1. Resolve foreground user ID */
    int32_t user_id = -1;
    int urc = sceUserServiceInitialize(NULL);
    (void)urc; /* 0x80960003 = already initialized, safe to ignore */

    if (sceUserServiceGetForegroundUser(&user_id) < 0 || user_id <= 0) {
        if (sceUserServiceGetInitialUser(&user_id) < 0 || user_id <= 0) {
            user_id = 1;
        }
    }
    logger_log("info", "launch", "Native launch target=%s foreground_user=0x%08X", title_id, (unsigned)user_id);

    /* 2. Helper to invoke sceLncUtilLaunchApp (with optional elevated authid) */
    (void)sceLncUtilInitialize();
    LncAppParam lnc;
    memset(&lnc, 0, sizeof(lnc));
    lnc.sz = sizeof(LncAppParam);
    lnc.user_id = (uint32_t)user_id;
    lnc.app_opt = 0;
    lnc.crash_report = 0;
    lnc.check_flag = 0; /* 0 = normal foreground game launch */

    pid_t mypid = getpid();
    uint64_t orig_authid = kernel_get_ucred_authid(mypid);
    const uint64_t authids[2] = { 0x380000000000000FULL, 0x4800000000010003ULL };

    uint32_t app_id = 0;
    uint32_t last_err = 0;

    /* Up to 2 passes: Pass 1 may be intercepted by ShadowMountPlus to mount the game;
     * if the game is not running as BigApp after Pass 1, Pass 2 actually enters the game! */
    for (int pass = 1; pass <= 2; ++pass) {
        app_id = sceLncUtilLaunchApp(title_id, NULL, &lnc);
        if ((app_id == 0 || (int32_t)app_id < 0) && orig_authid != 0) {
            last_err = app_id;
            for (int i = 0; i < 2; ++i) {
                if (kernel_set_ucred_authid(mypid, authids[i]) == 0) {
                    app_id = sceLncUtilLaunchApp(title_id, NULL, &lnc);
                    kernel_set_ucred_authid(mypid, orig_authid);
                    if (app_id != 0 && (int32_t)app_id > 0) break;
                    last_err = app_id;
                }
            }
        }

        if (app_id != 0 && (int32_t)app_id > 0) {
            logger_log("info", "launch", "Pass %d: sceLncUtilLaunchApp(%s) -> app_id=0x%08X", pass, title_id, app_id);
            usleep(1200000); /* wait 1.2s for mount/spawn transition */

            uint32_t big_id = sceLncUtilGetAppIdOfRunningBigApp();
            uint32_t tid_id = sceLncUtilGetAppId(title_id);
            logger_log("info", "launch", "Pass %d check: running_big_app=0x%08X, title_app_id=0x%08X", pass, big_id, tid_id);

            if ((big_id != 0 && (big_id == app_id || big_id == tid_id)) ||
                (tid_id != 0 && (int32_t)tid_id > 0)) {
                uint32_t target_id = (tid_id != 0 && (int32_t)tid_id > 0) ? tid_id : app_id;
                handoff_focus_to_game(target_id);
                out->ok = true;
                out->app_id = target_id;
                snprintf(out->strategy, sizeof(out->strategy), "sceLncUtilLaunchApp(pass%d)", pass);
                snprintf(out->message, sizeof(out->message),
                         "Launched %s on screen (app_id=0x%08X, pass %d)", title_id, target_id, pass);
                return true;
            }

            if (pass == 1) {
                logger_log("info", "launch", "Game mounted/not yet active after pass 1 — retrying launch pass 2...");
                usleep(1000000); /* give ShadowMountPlus 1s to finish mount */
                continue;
            }
        } else {
            last_err = app_id;
            logger_log("warn", "launch", "Pass %d: sceLncUtilLaunchApp rc=0x%08X", pass, last_err);
            break;
        }
    }

    /* 3. Strategy B: sceSystemServiceLaunchApp (32-byte param struct) */
    SceSystemServiceLaunchAppParam sp;
    memset(&sp, 0, sizeof(sp));
    sp.size = sizeof(SceSystemServiceLaunchAppParam);
    sp.user_id = user_id;
    sp.app_opt = 0;

    int src = sceSystemServiceLaunchApp(title_id, NULL, &sp);
    if (src >= 0) {
        logger_log("info", "launch", "Fallback sceSystemServiceLaunchApp(%s) rc=0x%08X", title_id, (unsigned)src);
        usleep(800000);
        uint32_t tid_id = sceLncUtilGetAppId(title_id);
        if (tid_id != 0 && (int32_t)tid_id > 0) {
            handoff_focus_to_game(tid_id);
        }
        out->ok = true;
        out->app_id = (tid_id > 0) ? tid_id : (uint32_t)src;
        strlcpy_s(out->strategy, "sceSystemServiceLaunchApp", sizeof(out->strategy));
        snprintf(out->message, sizeof(out->message),
                 "Launched %s via sceSystemServiceLaunchApp (app_id=0x%08X)", title_id, out->app_id);
        return true;
    }

    /* If Pass 2 returned an app_id earlier even though BigApp check was inconclusive, report ok */
    if (app_id != 0 && (int32_t)app_id > 0) {
        handoff_focus_to_game(app_id);
        out->ok = true;
        out->app_id = app_id;
        strlcpy_s(out->strategy, "sceLncUtilLaunchApp(pass2)", sizeof(out->strategy));
        snprintf(out->message, sizeof(out->message),
                 "Launched %s via sceLncUtilLaunchApp (app_id=0x%08X)", title_id, app_id);
        return true;
    }

    out->ok = false;
    out->error_code = (uint32_t)src;
    strlcpy_s(out->strategy, "failed", sizeof(out->strategy));
    snprintf(out->message, sizeof(out->message),
             "Native launch failed for %s (LncUtil=0x%08X, SysSvc=0x%08X)",
             title_id, last_err, (unsigned)src);
    return false;
#endif
}

void ps5_notify_toast(const char *title, const char *body) {
#ifdef HOST_TEST
    logger_log("info", "toast", "%s: %s", title ? title : "", body ? body : "");
#else
    ps5_notify_request_t req;
    memset(&req, 0, sizeof(req));
    if (title && title[0] && body && body[0]) {
        snprintf(req.message, sizeof(req.message), "%s\n%s", title, body);
    } else {
        snprintf(req.message, sizeof(req.message), "%s", (title && title[0]) ? title : (body ? body : "[PLUG]-ing - Payload"));
    }
    (void)sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
#endif
}
