#define _POSIX_C_SOURCE 200809L

#include "platform.h"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

struct platform_mutex {
    pthread_mutex_t mutex;
};

struct platform_cond {
    pthread_cond_t cond;
};

struct platform_thread {
    pthread_t thread;
    void (*entry)(void *);
    void *arg;
};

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

platform_mutex *platform_mutex_create(void)
{
    platform_mutex *mutex = malloc(sizeof(*mutex));

    if (mutex == NULL) {
        return NULL;
    }
    if (pthread_mutex_init(&mutex->mutex, NULL) != 0) {
        free(mutex);
        return NULL;
    }
    return mutex;
}

void platform_mutex_destroy(platform_mutex *mutex)
{
    if (mutex == NULL) {
        return;
    }
    (void)pthread_mutex_destroy(&mutex->mutex);
    free(mutex);
}

void platform_mutex_lock(platform_mutex *mutex)
{
    (void)pthread_mutex_lock(&mutex->mutex);
}

void platform_mutex_unlock(platform_mutex *mutex)
{
    (void)pthread_mutex_unlock(&mutex->mutex);
}

platform_cond *platform_cond_create(void)
{
    platform_cond *cond = malloc(sizeof(*cond));

    if (cond == NULL) {
        return NULL;
    }
    if (pthread_cond_init(&cond->cond, NULL) != 0) {
        free(cond);
        return NULL;
    }
    return cond;
}

void platform_cond_destroy(platform_cond *cond)
{
    if (cond == NULL) {
        return;
    }
    (void)pthread_cond_destroy(&cond->cond);
    free(cond);
}

void platform_cond_wait(platform_cond *cond, platform_mutex *mutex)
{
    (void)pthread_cond_wait(&cond->cond, &mutex->mutex);
}

void platform_cond_signal(platform_cond *cond)
{
    (void)pthread_cond_signal(&cond->cond);
}

void platform_cond_broadcast(platform_cond *cond)
{
    (void)pthread_cond_broadcast(&cond->cond);
}

static void *thread_trampoline(void *arg)
{
    platform_thread *thread = arg;
    sigset_t blocked;

    /* Keep Ctrl+C handling on the main thread. */
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGINT);
    sigaddset(&blocked, SIGTERM);
    (void)pthread_sigmask(SIG_BLOCK, &blocked, NULL);
    thread->entry(thread->arg);
    return NULL;
}

int platform_thread_start(platform_thread **thread_out,
                          void (*entry)(void *), void *arg)
{
    platform_thread *thread = malloc(sizeof(*thread));
    int rc;

    if (thread == NULL) {
        errno = ENOMEM;
        return -1;
    }
    thread->entry = entry;
    thread->arg = arg;
    rc = pthread_create(&thread->thread, NULL, thread_trampoline, thread);
    if (rc != 0) {
        free(thread);
        errno = rc;
        return -1;
    }
    *thread_out = thread;
    return 0;
}

void platform_thread_join(platform_thread *thread)
{
    if (thread == NULL) {
        return;
    }
    (void)pthread_join(thread->thread, NULL);
    free(thread);
}
