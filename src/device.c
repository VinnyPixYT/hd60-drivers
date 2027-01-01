/* Portions derived from hd60-linux (MIT, Copyright (c) 2026 adorabledev)
 * and hd60-macos (MIT, Copyright (c) 2026 Filipe Brito Ferreira).
 * See THIRD_PARTY/ for license texts. */
#include "device.h"

#include "platform.h"

#include <stdio.h>
#include <string.h>

#define READY_POLLS 2500u
#define MAX_READY_TIMEOUTS 20u
#define MAX_POLL_TRIES 5000u
#define BOOT_CHECKS 100u
#define BOOT_CHECK_INTERVAL_MS 10u
#define SHUTDOWN_ROUNDS 50u
#define SHUTDOWN_INTERVAL_MS 100u
#define SHUTDOWN_ACK_0 0x33u
#define SHUTDOWN_ACK_1 0x44u
#define SHUTDOWN_ACK_2 0x55u
static const uint8_t SHUTDOWN_PROBE[5] = {0xab, 0xa9, 0x0f, 0xa4, 0x55};
static const uint8_t PROCESSOR_OFF[3] = {0x0c, 0x0b, 0x80};

void hd60_device_error_clear(hd60_device_error *err)
{
    memset(err, 0, sizeof(*err));
    err->step = -1;
}

void hd60_device_error_set(hd60_device_error *err, hd60_dev_error_kind kind,
                           int step, const char *detail)
{
    if (err == NULL) {
        return;
    }
    memset(err, 0, sizeof(*err));
    err->kind = kind;
    err->step = step;
    if (detail != NULL) {
        snprintf(err->detail, sizeof(err->detail), "%s", detail);
    }
}

static void set_usb_error(hd60_device *dev, hd60_device_error *err,
                          const hd60_usb_error *usb)
{
    hd60_device_error_set(err, HD60_DEV_USB, dev->step, NULL);
    err->usb = *usb;
}

void hd60_device_error_text(const hd60_device_error *err, char *buf, size_t len)
{
    char usb[200];

    if (err == NULL) {
        snprintf(buf, len, "unknown error");
        return;
    }
    switch (err->kind) {
    case HD60_DEV_USB:
        hd60_usb_error_text(&err->usb, usb, sizeof(usb));
        if (err->step >= 0) {
            snprintf(buf, len, "USB error at init step %d: %s", err->step, usb);
        } else {
            snprintf(buf, len, "USB error: %s", usb);
        }
        break;
    case HD60_DEV_BOOT_TIMEOUT:
        snprintf(buf, len, "the card did not start after the firmware upload");
        break;
    case HD60_DEV_I2C_STUCK:
        snprintf(buf, len, "the card's I2C engine stayed busy (init step %d)",
                 err->step >= 0 ? err->step : 0);
        break;
    case HD60_DEV_POLL_TIMEOUT:
        snprintf(buf, len, "a register never reached its expected value (init step %d)",
                 err->step >= 0 ? err->step : 0);
        break;
    case HD60_DEV_NOT_FOUND:
        snprintf(buf, len, "no HD60 (0fd9:005c) is plugged in");
        break;
    case HD60_DEV_FULL_SPEED:
        snprintf(buf, len,
                 "the HD60 is connected at USB full speed; unplug it and plug it back in");
        break;
    case HD60_DEV_ACCESS:
        if (err->detail[0] != '\0') {
            snprintf(buf, len,
                     "no permission to use the HD60 (%s); install udev/70-elgato-hd60.rules and replug the card",
                     err->detail);
        } else {
            snprintf(buf, len,
                     "no permission to use the HD60; install udev/70-elgato-hd60.rules and replug the card");
        }
        break;
    case HD60_DEV_BUSY:
        if (err->detail[0] != '\0') {
            snprintf(buf, len,
                     "another program is using the HD60 (%s); quit Elgato software or any other capture program",
                     err->detail);
        } else {
            snprintf(buf, len,
                     "another program is using the HD60 (quit Elgato software or any other capture program)");
        }
        break;
    case HD60_DEV_CONFIG:
        snprintf(buf, len, "invalid configuration");
        break;
    case HD60_DEV_IO:
        snprintf(buf, len, "%s", err->detail[0] != '\0' ? err->detail : "I/O error");
        break;
    default:
        snprintf(buf, len, "unknown error");
        break;
    }
}

void hd60_device_init(hd60_device *dev, hd60_transport transport)
{
    memset(dev, 0, sizeof(*dev));
    dev->t = transport;
    dev->ready_timeouts = 0;
    dev->step = -1;
}

static int is_booted_internal(hd60_device *dev, int *booted, int report_errors,
                              hd60_device_error *err)
{
    uint8_t buf[4] = {0};
    uint16_t got = 0;
    hd60_usb_error usb;

    hd60_usb_error_clear(&usb);
    if (dev->t.control_in(dev->t.ctx, HD60_REQ_ID, HD60_REQ_ID_VALUE, 0, 4,
                          buf, &got, &usb) != 0) {
        if (usb.status == HD60_USB_STALL) {
            *booted = 0;
            return 0;
        }
        if (report_errors) {
            set_usb_error(dev, err, &usb);
            return -1;
        }
        *booted = 0;
        return 0;
    }
    *booted = got == 4 ? 1 : 0;
    return 0;
}

int hd60_device_is_booted(hd60_device *dev, int *booted, hd60_device_error *err)
{
    hd60_device_error_clear(err);
    return is_booted_internal(dev, booted, 1, err);
}

int hd60_device_boot(hd60_device *dev, const hd60_firmware *fw, int verbose,
                     hd60_device_error *err)
{
    size_t i;
    hd60_usb_error usb;
    int prev_step = dev->step;

    hd60_device_error_clear(err);
    dev->step = -1;
    for (i = 0; i < fw->count; i++) {
        hd60_usb_error_clear(&usb);
        if (dev->t.bulk_out(dev->t.ctx, HD60_EP_FW_OUT,
                            fw->records[i].bytes, fw->records[i].len, &usb) != 0) {
            set_usb_error(dev, err, &usb);
            dev->step = prev_step;
            return -1;
        }
    }
    hd60_usb_error_clear(&usb);
    if (dev->t.bulk_out(dev->t.ctx, HD60_EP_FW_OUT, HD60_FW_GO,
                        (int)sizeof(HD60_FW_GO), &usb) != 0) {
        set_usb_error(dev, err, &usb);
        dev->step = prev_step;
        return -1;
    }
    if (verbose) {
        fprintf(stderr, "hd60: uploaded %zu firmware records\n", fw->count);
    }
    /* The bridge restarts as the firmware takes over; treat errors during this
     * window as "not up yet" rather than failures. */
    for (i = 0; i < BOOT_CHECKS; i++) {
        int booted = 0;
        if (is_booted_internal(dev, &booted, 0, err) == 0 && booted) {
            dev->step = prev_step;
            return 0;
        }
        platform_sleep_ms(BOOT_CHECK_INTERVAL_MS);
    }
    hd60_device_error_set(err, HD60_DEV_BOOT_TIMEOUT, -1, NULL);
    dev->step = prev_step;
    return -1;
}

static int wait_ready(hd60_device *dev, hd60_device_error *err)
{
    unsigned i;

    for (i = 0; i < READY_POLLS; i++) {
        uint8_t status[2] = {0};
        uint16_t got = 0;
        hd60_usb_error usb;

        hd60_usb_error_clear(&usb);
        if (dev->t.control_in(dev->t.ctx, HD60_REQ_STATUS, 0, 0, 2,
                              status, &got, &usb) != 0) {
            set_usb_error(dev, err, &usb);
            return -1;
        }
        if (got == 2 && (status[1] & 1u) != 0) {
            dev->ready_timeouts = 0;
            return 0;
        }
    }
    dev->ready_timeouts++;
    if (dev->ready_timeouts > MAX_READY_TIMEOUTS) {
        hd60_device_error_set(err, HD60_DEV_I2C_STUCK, dev->step, NULL);
        return -1;
    }
    return 0;
}

static int i2c_write(hd60_device *dev, uint8_t addr, const uint8_t *data,
                     size_t len, hd60_device_error *err)
{
    uint8_t payload[4 + HD60_I2C_MAX_WRITE];
    size_t payload_len = 0;
    hd60_usb_error usb;

    if (len > HD60_I2C_MAX_WRITE) {
        hd60_device_error_set(err, HD60_DEV_CONFIG, dev->step,
                              "I2C write payload too large");
        return -1;
    }
    hd60_i2c_write_payload(addr, data, len, payload, &payload_len);
    if (wait_ready(dev, err) != 0) {
        return -1;
    }
    hd60_usb_error_clear(&usb);
    if (dev->t.control_out(dev->t.ctx, HD60_REQ_I2C_W, 0, 0, payload,
                           (uint16_t)payload_len, &usb) != 0) {
        set_usb_error(dev, err, &usb);
        return -1;
    }
    return 0;
}

static int i2c_read(hd60_device *dev, uint8_t addr, uint8_t *out, size_t len,
                    hd60_device_error *err)
{
    uint16_t got = 0;
    hd60_usb_error usb;

    if (len == 0 || len > 255) {
        hd60_device_error_set(err, HD60_DEV_CONFIG, dev->step, "invalid I2C read length");
        return -1;
    }
    if (wait_ready(dev, err) != 0) {
        return -1;
    }
    hd60_usb_error_clear(&usb);
    if (dev->t.control_in(dev->t.ctx, HD60_REQ_I2C_R,
                          hd60_i2c_read_value(addr, (uint8_t)len),
                          HD60_I2C_READ_INDEX, (uint16_t)len, out, &got, &usb) != 0) {
        set_usb_error(dev, err, &usb);
        return -1;
    }
    if (got != len) {
        hd60_usb_error_set(&usb, HD60_USB_IO, 0, "short I2C read");
        set_usb_error(dev, err, &usb);
        return -1;
    }
    return 0;
}

static int exec_op(hd60_device *dev, const hd60_op *op,
                   const hd60_encoder_settings *encoder, hd60_device_error *err)
{
    switch (op->kind) {
    case HD60_OP_I2C_W: {
        uint8_t rewritten[8];
        if (op->addr == HD60_I2C_ENCODER &&
            hd60_encoder_rewrite(encoder, op->data, op->len, rewritten)) {
            return i2c_write(dev, op->addr, rewritten, 8, err);
        }
        return i2c_write(dev, op->addr, op->data, op->len, err);
    }
    case HD60_OP_I2C_R: {
        uint8_t buf[256];
        return i2c_read(dev, op->addr, buf, op->len, err);
    }
    case HD60_OP_I2C_POLL: {
        unsigned tries;
        for (tries = 0; tries < MAX_POLL_TRIES; tries++) {
            uint8_t value = 0;
            if (i2c_write(dev, op->addr, op->data, op->len, err) != 0) {
                return -1;
            }
            if (i2c_read(dev, op->addr, &value, 1, err) != 0) {
                return -1;
            }
            if ((value & op->mask) == op->expect) {
                return 0;
            }
        }
        hd60_device_error_set(err, HD60_DEV_POLL_TIMEOUT, dev->step, NULL);
        return -1;
    }
    case HD60_OP_CTRL_OUT: {
        hd60_usb_error usb;
        hd60_usb_error_clear(&usb);
        if (dev->t.control_out(dev->t.ctx, op->addr, op->value, op->index,
                               op->data, op->len, &usb) != 0) {
            set_usb_error(dev, err, &usb);
            return -1;
        }
        return 0;
    }
    case HD60_OP_CTRL_IN: {
        uint8_t buf[256];
        uint16_t got = 0;
        hd60_usb_error usb;
        hd60_usb_error_clear(&usb);
        if (dev->t.control_in(dev->t.ctx, op->addr, op->value, op->index,
                              op->len, buf, &got, &usb) != 0) {
            set_usb_error(dev, err, &usb);
            return -1;
        }
        return 0;
    }
    default:
        hd60_device_error_set(err, HD60_DEV_CONFIG, dev->step, "unknown init op");
        return -1;
    }
}

static int replay(hd60_device *dev, const hd60_seq *seq,
                  const hd60_encoder_settings *encoder,
                  volatile sig_atomic_t *stop, int track, int verbose,
                  int *finished, hd60_device_error *err)
{
    size_t i;

    if (finished != NULL) {
        *finished = 0;
    }
    for (i = 0; i < seq->len; i++) {
        if (stop != NULL && *stop != 0) {
            if (finished != NULL) {
                *finished = 0;
            }
            return 0;
        }
        if (track) {
            dev->step = (int)i;
        }
        if (verbose && i % 500 == 0) {
            fprintf(stderr, "hd60: step %zu/%zu\n", i, seq->len);
        }
        if (exec_op(dev, &seq->ops[i], encoder, err) != 0) {
            if (finished != NULL) {
                *finished = 0;
            }
            return -1;
        }
    }
    if (finished != NULL) {
        *finished = 1;
    }
    return 0;
}

int hd60_device_run(hd60_device *dev, const hd60_seq *seq,
                    const hd60_encoder_settings *encoder,
                    volatile sig_atomic_t *stop, int verbose, int *finished,
                    hd60_device_error *err)
{
    int result;

    hd60_device_error_clear(err);
    dev->step = -1;
    result = replay(dev, seq, encoder, stop, 1, verbose, finished, err);
    dev->step = -1;
    return result;
}

int hd60_device_shutdown(hd60_device *dev, int verbose, int *acked,
                         hd60_device_error *err)
{
    hd60_encoder_settings empty;
    unsigned round;
    int finished = 0;

    hd60_device_error_clear(err);
    *acked = 0;
    dev->step = -1;
    hd60_encoder_settings_init(&empty);
    if (replay(dev, &hd60_stop_seq, &empty, NULL, 0, 0, &finished, err) != 0) {
        return -1;
    }
    for (round = 0; round < SHUTDOWN_ROUNDS; round++) {
        uint8_t reply[3] = {0};
        hd60_usb_error usb;

        if (i2c_write(dev, HD60_I2C_ENCODER, SHUTDOWN_PROBE,
                      sizeof(SHUTDOWN_PROBE), err) != 0) {
            return -1;
        }
        if (i2c_read(dev, HD60_I2C_ENCODER, reply, sizeof(reply), err) != 0) {
            return -1;
        }
        /* Elgato's app ignores the result of this request; so do we. */
        hd60_usb_error_clear(&usb);
        (void)dev->t.control_out(dev->t.ctx, 0x0c, 0, 0, PROCESSOR_OFF,
                                 sizeof(PROCESSOR_OFF), &usb);
        if (reply[0] == SHUTDOWN_ACK_0 && reply[1] == SHUTDOWN_ACK_1 &&
            reply[2] == SHUTDOWN_ACK_2) {
            *acked = 1;
            if (verbose) {
                fprintf(stderr, "hd60: card shut down\n");
            }
            return 0;
        }
        platform_sleep_ms(SHUTDOWN_INTERVAL_MS);
    }
    if (verbose) {
        fprintf(stderr, "hd60: shutdown handshake did not complete\n");
    }
    return 0;
}

int hd60_device_input_signature(hd60_device *dev, uint16_t *format,
                                uint16_t *rate, hd60_device_error *err)
{
    const uint8_t bank0[2] = {0x00, 0xcc};
    uint8_t regs[4] = {0}; /* 0x64, 0x63, 0x66, 0x65 */
    static const uint8_t order[4] = {0x64, 0x63, 0x66, 0x65};
    size_t i;

    hd60_device_error_clear(err);
    dev->step = -1;
    if (i2c_write(dev, 0x9c, bank0, sizeof(bank0), err) != 0) {
        return -1;
    }
    for (i = 0; i < 4; i++) {
        uint8_t probe[3] = {0x9d, 0xcd, order[i]};
        if (i2c_write(dev, HD60_I2C_ENCODER, probe, sizeof(probe), err) != 0) {
            return -1;
        }
        if (i2c_read(dev, HD60_I2C_ENCODER, &regs[i], 1, err) != 0) {
            return -1;
        }
    }
    *format = (uint16_t)(((uint16_t)regs[0] << 8) | regs[1]);
    *rate = (uint16_t)(((uint16_t)regs[2] << 8) | regs[3]);
    return 0;
}
