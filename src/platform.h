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

#endif
