#include "elf_sender.h"
#include "proc_manager.h"
#include "scanner.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static uint64_t monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

static int connect_loopback_timeout(int port, int timeout_sec, int *out_errno) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        if (out_errno) *out_errno = errno;
        return -1;
    }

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
            if (out_errno) *out_errno = errno;
            close(fd);
            return -1;
        }
        fd_set wfds;
        FD_ZERO(&wfds);
        FD_SET(fd, &wfds);
        struct timeval tv;
        tv.tv_sec = timeout_sec > 0 ? timeout_sec : 5;
        tv.tv_usec = 0;
        rc = select(fd + 1, NULL, &wfds, NULL, &tv);
        if (rc <= 0) {
            if (out_errno) *out_errno = (rc == 0) ? ETIMEDOUT : errno;
            close(fd);
            return -1;
        }
        int so_err = 0;
        socklen_t slen = sizeof(so_err);
        getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_err, &slen);
        if (so_err != 0) {
            if (out_errno) *out_errno = so_err;
            close(fd);
            return -1;
        }
    }

    if (flags >= 0) fcntl(fd, F_SETFL, flags);
    struct timeval io_tv;
    io_tv.tv_sec = timeout_sec > 0 ? timeout_sec : 8;
    io_tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &io_tv, sizeof(io_tv));
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &io_tv, sizeof(io_tv));
    return fd;
}

bool elf_ping_loopback(int port, int timeout_sec, int *elapsed_ms, char *msg, size_t msg_cap) {
    uint64_t t0 = monotonic_ms();
    int err = 0;
    int fd = connect_loopback_timeout(port, timeout_sec, &err);
    int dt = (int)(monotonic_ms() - t0);
    if (elapsed_ms) *elapsed_ms = dt;

    if (fd >= 0) {
        close(fd);
        snprintf(msg, msg_cap, "Loopback elfldr 127.0.0.1:%d reachable (%d ms)", port, dt);
        return true;
    }
    if (err == ECONNREFUSED) {
        snprintf(msg, msg_cap, "Connection refused on 127.0.0.1:%d (is elfldr running?)", port);
    } else if (err == ETIMEDOUT) {
        snprintf(msg, msg_cap, "Timed out connecting to 127.0.0.1:%d", port);
    } else {
        snprintf(msg, msg_cap, "Loopback error 127.0.0.1:%d: %s", port, strerror(err));
    }
    return false;
}

bool elf_send_loopback(const char *path, int port, int timeout_sec, elf_send_result_t *res) {
    memset(res, 0, sizeof(*res));
    uint64_t t0 = monotonic_ms();

    char safe_path[MAX_PATH_LEN];
    if (!scanner_resolve_safe(path, safe_path, sizeof(safe_path))) {
        res->elapsed_ms = (int)(monotonic_ms() - t0);
        snprintf(res->error, sizeof(res->error), "File not found or outside /data: %s", path ? path : "");
        return false;
    }

    struct stat st;
    if (stat(safe_path, &st) != 0 || !S_ISREG(st.st_mode)) {
        res->elapsed_ms = (int)(monotonic_ms() - t0);
        snprintf(res->error, sizeof(res->error), "Cannot access payload file: %s", safe_path);
        return false;
    }
    res->total_bytes = (uint64_t)st.st_size;

    FILE *f = fopen(safe_path, "rb");
    if (!f) {
        res->elapsed_ms = (int)(monotonic_ms() - t0);
        snprintf(res->error, sizeof(res->error), "Failed to open %s: %s", safe_path, strerror(errno));
        return false;
    }

    int err = 0;
    int fd = connect_loopback_timeout(port, timeout_sec, &err);
    if (fd < 0) {
        fclose(f);
        res->elapsed_ms = (int)(monotonic_ms() - t0);
        if (err == ECONNREFUSED) {
            snprintf(res->error, sizeof(res->error), "Connection refused by 127.0.0.1:%d (elfldr not listening)", port);
        } else if (err == ETIMEDOUT) {
            snprintf(res->error, sizeof(res->error), "Connection timed out after %ds to 127.0.0.1:%d", timeout_sec, port);
        } else {
            snprintf(res->error, sizeof(res->error), "Socket connect failed to 127.0.0.1:%d: %s", port, strerror(err));
        }
        return false;
    }

    uint8_t *buf = (uint8_t *)malloc(65536);
    if (!buf) {
        close(fd);
        fclose(f);
        res->elapsed_ms = (int)(monotonic_ms() - t0);
        strlcpy_s(res->error, "Out of memory allocating transfer buffer", sizeof(res->error));
        return false;
    }

    bool ok = true;
    for (;;) {
        size_t n = fread(buf, 1, 65536, f);
        if (n == 0) {
            if (ferror(f)) {
                ok = false;
                snprintf(res->error, sizeof(res->error), "Read error on %s", safe_path);
            }
            break;
        }
        size_t off = 0;
        while (off < n) {
            ssize_t w = send(fd, buf + off, n - off, 0);
            if (w <= 0) {
                ok = false;
                int se = errno;
                if (se == EAGAIN || se == EWOULDBLOCK || se == ETIMEDOUT) {
                    snprintf(res->error, sizeof(res->error), "Send timed out after %llu/%llu bytes",
                             (unsigned long long)res->bytes_sent, (unsigned long long)res->total_bytes);
                } else {
                    snprintf(res->error, sizeof(res->error), "Send failed after %llu/%llu bytes: %s",
                             (unsigned long long)res->bytes_sent, (unsigned long long)res->total_bytes, strerror(se));
                }
                break;
            }
            off += (size_t)w;
            res->bytes_sent += (uint64_t)w;
        }
        if (!ok) break;
    }

    free(buf);
    close(fd);
    fclose(f);
    res->elapsed_ms = (int)(monotonic_ms() - t0);
    res->ok = ok;
    if (ok) proc_manager_register_name(safe_path);
    return ok;
}
