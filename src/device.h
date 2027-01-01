/* Portions derived from hd60-linux (MIT, Copyright (c) 2026 adorabledev)
 * and hd60-macos (MIT, Copyright (c) 2026 Filipe Brito Ferreira).
 * See THIRD_PARTY/ for license texts. */
#ifndef HD60_DEVICE_H
#define HD60_DEVICE_H

#include "firmware.h"
#include "init_seq.h"
#include "protocol.h"
#include "transport.h"

#include <signal.h>

typedef enum {
    HD60_DEV_OK = 0,
    HD60_DEV_USB,
    HD60_DEV_BOOT_TIMEOUT,
    HD60_DEV_I2C_STUCK,
    HD60_DEV_POLL_TIMEOUT,
    HD60_DEV_NOT_FOUND,
    HD60_DEV_FULL_SPEED,
    HD60_DEV_ACCESS,
    HD60_DEV_BUSY,
    HD60_DEV_CONFIG,
    HD60_DEV_IO
} hd60_dev_error_kind;

typedef struct {
    hd60_dev_error_kind kind;
    int step; /* init step index, or -1 */
    hd60_usb_error usb;
    char detail[200];
} hd60_device_error;

typedef struct {
    hd60_transport t;
    unsigned ready_timeouts;
    int step;
} hd60_device;

void hd60_device_init(hd60_device *dev, hd60_transport transport);
void hd60_device_error_clear(hd60_device_error *err);
void hd60_device_error_set(hd60_device_error *err, hd60_dev_error_kind kind,
                           int step, const char *detail);
void hd60_device_error_text(const hd60_device_error *err, char *buf, size_t len);

/* True once the bridge firmware runs (request 0x02 answers instead of stalling). */
int hd60_device_is_booted(hd60_device *dev, int *booted, hd60_device_error *err);

/* Uploads the validated firmware records, sends the start command and waits. */
int hd60_device_boot(hd60_device *dev, const hd60_firmware *fw, int verbose,
                     hd60_device_error *err);

/* Replays seq. *finished is 0 when stopped early, 1 when the sequence completed. */
int hd60_device_run(hd60_device *dev, const hd60_seq *seq,
                    const hd60_encoder_settings *encoder,
                    volatile sig_atomic_t *stop, int verbose, int *finished,
                    hd60_device_error *err);

/* Replays the stop sequence and processor-off handshake. */
int hd60_device_shutdown(hd60_device *dev, int verbose, int *acked,
                         hd60_device_error *err);

/* Reads HDMI receiver registers 64:63 and 66:65 through the encoder bridge. */
int hd60_device_input_signature(hd60_device *dev, uint16_t *format,
                                uint16_t *rate, hd60_device_error *err);

#endif
