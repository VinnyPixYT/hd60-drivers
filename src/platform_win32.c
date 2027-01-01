#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif

#include "platform.h"

#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static volatile sig_atomic_t *g_stop_flag;

static BOOL WINAPI console_ctrl_handler(DWORD ctrl_type)
{
    switch (ctrl_type) {
    case CTRL_C_EVENT:
    case CTRL_BREAK_EVENT:
    case CTRL_CLOSE_EVENT:
        if (g_stop_flag != NULL) {
            *g_stop_flag = 1;
        }
        return TRUE;
    default:
        return FALSE;
    }
}

int platform_install_stop_handlers(volatile sig_atomic_t *stop_flag)
{
    g_stop_flag = stop_flag;
    if (!SetConsoleCtrlHandler(console_ctrl_handler, TRUE)) {
        errno = EIO;
        return -1;
    }
    return 0;
}

void platform_sleep_ms(unsigned ms)
{
    Sleep((DWORD)ms);
}

uint64_t platform_now_ms(void)
{
    return (uint64_t)GetTickCount64();
}

void platform_set_binary_stdin(void)
{
    (void)_setmode(_fileno(stdin), _O_BINARY);
}

void platform_set_binary_stdout(void)
{
    (void)_setmode(_fileno(stdout), _O_BINARY);
}

const char *platform_access_hint(void)
{
    return "bind the HD60 (0fd9:005c) to WinUSB with Zadig and replug the card";
}

int platform_default_firmware_path(char *buf, size_t len)
{
    const char *base = getenv("LOCALAPPDATA");
    int n;

    if (base != NULL && base[0] != '\0') {
        n = snprintf(buf, len, "%s\\hd60\\hd60-bridge.bin", base);
    } else {
        base = getenv("USERPROFILE");
        if (base == NULL || base[0] == '\0') {
            return -1;
        }
        n = snprintf(buf, len, "%s\\AppData\\Local\\hd60\\hd60-bridge.bin", base);
    }
    return (n >= 0 && (size_t)n < len) ? 0 : -1;
}

static int is_separator(char c)
{
    return c == '\\' || c == '/';
}

int platform_make_parent_dirs(const char *path)
{
    char copy[4096];
    size_t len;
    size_t last = 0;
    size_t start = 1;
    size_t i;
    int have_last = 0;

    len = strlen(path);
    if (len == 0 || len >= sizeof(copy)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    memcpy(copy, path, len + 1);
    for (i = 0; i < len; i++) {
        if (is_separator(copy[i])) {
            last = i;
            have_last = 1;
        }
    }
    if (!have_last || last == 0) {
        return 0;
    }
    copy[last] = '\0';
    len = last;
    if (len == 0) {
        return 0;
    }

    /* Skip a leading drive ("C:") or a UNC prefix ("\\server\share"). */
    if (len >= 2 && copy[1] == ':') {
        start = 2;
    } else if (len >= 2 && is_separator(copy[0]) && is_separator(copy[1])) {
        size_t component = 0;
        i = 2;
        while (i < len) {
            if (is_separator(copy[i])) {
                component++;
                if (component == 2) {
                    start = i;
                    break;
                }
            }
            i++;
        }
    }

    for (i = start; i <= len; i++) {
        if (i == len || is_separator(copy[i])) {
            char saved = copy[i];
            size_t prefix_len;
            int is_root;

            copy[i] = '\0';
            prefix_len = strlen(copy);
            is_root = (prefix_len == 2 && copy[1] == ':') ||
                      (prefix_len == 1 && is_separator(copy[0]));
            if (prefix_len != 0 && !is_root) {
                if (!CreateDirectoryA(copy, NULL) &&
                    GetLastError() != ERROR_ALREADY_EXISTS) {
                    errno = EIO;
                    copy[i] = saved;
                    return -1;
                }
            }
            if (i < len) {
                copy[i] = saved;
            }
        }
    }
    return 0;
}

struct platform_mutex {
    CRITICAL_SECTION cs;
};

struct platform_cond {
    CONDITION_VARIABLE cv;
};

struct platform_thread {
    HANDLE handle;
    void (*entry)(void *);
    void *arg;
};

platform_mutex *platform_mutex_create(void)
{
    platform_mutex *mutex = malloc(sizeof(*mutex));

    if (mutex == NULL) {
        errno = ENOMEM;
        return NULL;
    }
    InitializeCriticalSection(&mutex->cs);
    return mutex;
}

void platform_mutex_destroy(platform_mutex *mutex)
{
    if (mutex == NULL) {
        return;
    }
    DeleteCriticalSection(&mutex->cs);
    free(mutex);
}

void platform_mutex_lock(platform_mutex *mutex)
{
    EnterCriticalSection(&mutex->cs);
}

void platform_mutex_unlock(platform_mutex *mutex)
{
    LeaveCriticalSection(&mutex->cs);
}

platform_cond *platform_cond_create(void)
{
    platform_cond *cond = malloc(sizeof(*cond));

    if (cond == NULL) {
        errno = ENOMEM;
        return NULL;
    }
    InitializeConditionVariable(&cond->cv);
    return cond;
}

void platform_cond_destroy(platform_cond *cond)
{
    free(cond);
}

void platform_cond_wait(platform_cond *cond, platform_mutex *mutex)
{
    (void)SleepConditionVariableCS(&cond->cv, &mutex->cs, INFINITE);
}

void platform_cond_signal(platform_cond *cond)
{
    WakeConditionVariable(&cond->cv);
}

void platform_cond_broadcast(platform_cond *cond)
{
    WakeAllConditionVariable(&cond->cv);
}

static DWORD WINAPI thread_trampoline(LPVOID arg)
{
    platform_thread *thread = arg;

    thread->entry(thread->arg);
    return 0;
}

int platform_thread_start(platform_thread **thread_out,
                          void (*entry)(void *), void *arg)
{
    platform_thread *thread = malloc(sizeof(*thread));

    if (thread == NULL) {
        errno = ENOMEM;
        return -1;
    }
    thread->entry = entry;
    thread->arg = arg;
    thread->handle = CreateThread(NULL, 0, thread_trampoline, thread, 0, NULL);
    if (thread->handle == NULL) {
        errno = EIO;
        free(thread);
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
    (void)WaitForSingleObject(thread->handle, INFINITE);
    (void)CloseHandle(thread->handle);
    free(thread);
}
