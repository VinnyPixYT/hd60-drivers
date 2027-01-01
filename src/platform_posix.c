#define _POSIX_C_SOURCE 200809L

#include "platform.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static volatile sig_atomic_t *g_stop_flag;

static void on_signal(int signo)
{
    (void)signo;
    if (g_stop_flag != NULL) {
        *g_stop_flag = 1;
    }
}

int platform_install_stop_handlers(volatile sig_atomic_t *stop_flag)
{
    struct sigaction sa;

    g_stop_flag = stop_flag;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGINT, &sa, NULL) != 0) {
        return -1;
    }
    if (sigaction(SIGTERM, &sa, NULL) != 0) {
        return -1;
    }
    return 0;
}

void platform_sleep_ms(unsigned ms)
{
    struct timespec req;

    req.tv_sec = (time_t)(ms / 1000u);
    req.tv_nsec = (long)(ms % 1000u) * 1000000L;
    while (nanosleep(&req, &req) != 0) {
        /* EINTR: return promptly so callers can observe the stop flag. */
        return;
    }
}

uint64_t platform_now_ms(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

void platform_set_binary_stdin(void)
{
}

void platform_set_binary_stdout(void)
{
}

const char *platform_access_hint(void)
{
#if defined(__APPLE__)
    return "check that your user can access the HD60 and replug the card";
#else
    return "install udev/70-elgato-hd60.rules and replug the card";
#endif
}

int platform_default_firmware_path(char *buf, size_t len)
{
    const char *xdg = getenv("XDG_DATA_HOME");
    const char *home;
    int n;

    if (xdg != NULL && xdg[0] != '\0') {
        n = snprintf(buf, len, "%s/hd60/hd60-bridge.bin", xdg);
    } else {
        home = getenv("HOME");
        if (home == NULL || home[0] == '\0') {
            return -1;
        }
        n = snprintf(buf, len, "%s/.local/share/hd60/hd60-bridge.bin", home);
    }
    return (n >= 0 && (size_t)n < len) ? 0 : -1;
}

int platform_make_parent_dirs(const char *path)
{
    char copy[4096];
    size_t i;
    size_t last_slash;
    size_t len;

    len = strlen(path);
    if (len == 0 || len >= sizeof(copy)) {
        return -1;
    }
    memcpy(copy, path, len + 1);
    last_slash = 0;
    for (i = 0; i < len; i++) {
        if (copy[i] == '/') {
            last_slash = i;
        }
    }
    if (last_slash == 0) {
        return 0;
    }
    copy[last_slash] = '\0';
    for (i = 1; copy[i] != '\0'; i++) {
        if (copy[i] == '/') {
            copy[i] = '\0';
            if (mkdir(copy, 0777) != 0 && errno != EEXIST) {
                return -1;
            }
            copy[i] = '/';
        }
    }
    if (mkdir(copy, 0777) != 0 && errno != EEXIST) {
        return -1;
    }
    return 0;
}
