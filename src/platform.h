#ifndef HD60_PLATFORM_H
#define HD60_PLATFORM_H

#include <signal.h>
#include <stddef.h>
#include <stdint.h>

/* OS-specific process hooks. Implemented by platform_posix.c (and later a Win32 one). */

/* Installs SIGINT/SIGTERM handlers that set *stop_flag to 1. Returns 0 on success. */
int platform_install_stop_handlers(volatile sig_atomic_t *stop_flag);

/* Sleeps for at least ms milliseconds unless interrupted by a signal. */
void platform_sleep_ms(unsigned ms);

/* Monotonic clock in milliseconds; only differences are meaningful. */
uint64_t platform_now_ms(void);

/* Default firmware location ($XDG_DATA_HOME/hd60/hd60-bridge.bin or
 * ~/.local/share/hd60/hd60-bridge.bin). Returns 0 on success. */
int platform_default_firmware_path(char *buf, size_t len);

/* Creates parent directories for path as needed. Returns 0 on success. */
int platform_make_parent_dirs(const char *path);

/* Puts stdin/stdout into binary mode where the OS distinguishes text/binary
 * (no-op on POSIX). */
void platform_set_binary_stdin(void);
void platform_set_binary_stdout(void);

/* Guidance shown when the card cannot be opened because of permissions. */
const char *platform_access_hint(void);

/* Minimal mutex/condition-variable/thread primitives for worker threads.
 * POSIX uses pthreads; Win32 uses native critical sections and threads. */
typedef struct platform_mutex platform_mutex;
typedef struct platform_cond platform_cond;
typedef struct platform_thread platform_thread;

platform_mutex *platform_mutex_create(void);
void platform_mutex_destroy(platform_mutex *mutex);
void platform_mutex_lock(platform_mutex *mutex);
void platform_mutex_unlock(platform_mutex *mutex);

platform_cond *platform_cond_create(void);
void platform_cond_destroy(platform_cond *cond);
void platform_cond_wait(platform_cond *cond, platform_mutex *mutex);
void platform_cond_signal(platform_cond *cond);
void platform_cond_broadcast(platform_cond *cond);

int platform_thread_start(platform_thread **thread,
                          void (*entry)(void *), void *arg);
void platform_thread_join(platform_thread *thread);

#endif
