/* Fake-card transport adapted from the hd60-linux test model
 * (MIT, Copyright (c) 2026 adorabledev). See THIRD_PARTY/. */
#include "fake_card.h"
#include "test.h"

#include "protocol.h"

#include <stdlib.h>
#include <string.h>

static const uint8_t SHUTDOWN_PROBE[5] = {0xab, 0xa9, 0x0f, 0xa4, 0x55};
static const uint8_t SHUTDOWN_ACK[3] = {0x33, 0x44, 0x55};

void fake_init(fake_card *c)
{
    memset(c, 0, sizeof(*c));
    c->fail_at_call = -1;
    c->last_receiver_reg = -1;
}

void fake_free(fake_card *c)
{
    free(c->calls);
    free(c->i2c_reads);
    memset(c, 0, sizeof(*c));
    c->fail_at_call = -1;
    c->last_receiver_reg = -1;
}

void fake_add_reads(fake_card *c, const uint8_t *bytes, size_t n)
{
    uint8_t *grown;

    if (n == 0) {
        return;
    }
    grown = realloc(c->i2c_reads, c->read_count + n);
    CHECK(grown != NULL);
    memcpy(grown + c->read_count, bytes, n);
    c->i2c_reads = grown;
    c->read_count += n;
}

void fake_fill_reads(fake_card *c, uint8_t value, size_t n)
{
    uint8_t *grown;
    size_t i;

    grown = realloc(c->i2c_reads, c->read_count + n);
    CHECK(grown != NULL);
    for (i = 0; i < n; i++) {
        grown[c->read_count + i] = value;
    }
    c->i2c_reads = grown;
    c->read_count += n;
}

void fake_set_receiver(fake_card *c, uint8_t reg, uint8_t value)
{
    c->receiver[reg] = value;
    c->receiver_present[reg] = 1;
}

void fake_set_receiver_after(fake_card *c, int after_reads, uint8_t reg, uint8_t value)
{
    c->receiver_after_enabled = 1;
    c->receiver_after_at = after_reads;
    c->receiver_after[reg] = value;
    c->receiver_after_present[reg] = 1;
}

static int record_call(fake_card *c, const fake_call *call, hd60_usb_error *err)
{
    size_t n = c->count;

    if (c->count == c->capacity) {
        size_t new_capacity = c->capacity == 0 ? 1024 : c->capacity * 2;
        fake_call *grown = realloc(c->calls, new_capacity * sizeof(*grown));
        if (grown == NULL) {
            hd60_usb_error_set(err, HD60_USB_IO, 0, "out of memory in fake card");
            return -1;
        }
        c->calls = grown;
        c->capacity = new_capacity;
    }
    c->calls[c->count++] = *call;
    if (c->fail_at_call >= 0 && (size_t)c->fail_at_call == n) {
        hd60_usb_error_set(err, HD60_USB_IO, 0, "injected");
        return -1;
    }
    return 0;
}

static int fake_control_in(void *ctx, uint8_t req, uint16_t value, uint16_t index,
                           uint16_t len, uint8_t *buf, uint16_t *got,
                           hd60_usb_error *err)
{
    fake_card *c = ctx;
    fake_call call;
    size_t i;

    memset(&call, 0, sizeof(call));
    call.kind = FAKE_CTRL_IN;
    call.req = req;
    call.value = value;
    call.index = index;
    call.len = len;
    if (record_call(c, &call, err) != 0) {
        return -1;
    }
    memset(buf, 0, len);
    switch (req) {
    case HD60_REQ_ID:
        if (!c->booted) {
            hd60_usb_error_set(err, HD60_USB_STALL, 0, NULL);
            return -1;
        }
        if (len >= 1) {
            buf[0] = 0xd9;
        }
        if (len >= 2) {
            buf[1] = 0x0f;
        }
        if (len >= 3) {
            buf[2] = 0x5c;
        }
        if (len >= 4) {
            buf[3] = 0x00;
        }
        *got = len;
        return 0;
    case HD60_REQ_STATUS:
        if (len >= 1) {
            buf[0] = 0x00;
        }
        if (len >= 2) {
            buf[1] = 0x01;
        }
        *got = len;
        return 0;
    case HD60_REQ_I2C_R:
        if (c->last_receiver_reg >= 0 &&
            c->receiver_present[c->last_receiver_reg]) {
            uint8_t v = c->receiver[c->last_receiver_reg];
            c->receiver_reads++;
            if (c->receiver_after_enabled &&
                c->receiver_reads == c->receiver_after_at) {
                memcpy(c->receiver, c->receiver_after, sizeof(c->receiver));
                memcpy(c->receiver_present, c->receiver_after_present,
                       sizeof(c->receiver_present));
                c->receiver_after_enabled = 0;
            }
            for (i = 0; i < len; i++) {
                buf[i] = v;
            }
            *got = len;
            return 0;
        }
        if (c->last_write_was_probe) {
            int ack = c->probes >= c->shutdown_ok_after;
            if (ack) {
                for (i = 0; i < len && i < sizeof(SHUTDOWN_ACK); i++) {
                    buf[i] = SHUTDOWN_ACK[i];
                }
            }
            *got = len;
            return 0;
        }
        for (i = 0; i < len; i++) {
            if (c->read_head < c->read_count) {
                buf[i] = c->i2c_reads[c->read_head++];
            } else {
                buf[i] = 0;
            }
        }
        *got = len;
        return 0;
    default:
        *got = len;
        return 0;
    }
}

static int fake_control_out(void *ctx, uint8_t req, uint16_t value, uint16_t index,
                            const uint8_t *data, uint16_t len, hd60_usb_error *err)
{
    fake_card *c = ctx;
    fake_call call;
    size_t copy = len < sizeof(call.data) ? len : sizeof(call.data);

    memset(&call, 0, sizeof(call));
    call.kind = FAKE_CTRL_OUT;
    call.req = req;
    call.value = value;
    call.index = index;
    call.len = len;
    if (copy > 0) {
        memcpy(call.data, data, copy);
    }
    if (record_call(c, &call, err) != 0) {
        return -1;
    }
    if (req == HD60_REQ_I2C_W) {
        c->last_receiver_reg = -1;
        if (len >= 7 && data[4] == 0x9d && data[5] == 0xcd) {
            c->last_receiver_reg = data[6];
        }
        c->last_write_was_probe =
            (len == 4 + sizeof(SHUTDOWN_PROBE) &&
             memcmp(data + 4, SHUTDOWN_PROBE, sizeof(SHUTDOWN_PROBE)) == 0);
        if (c->last_write_was_probe) {
            c->probes++;
        }
    }
    return 0;
}

static int fake_bulk_out(void *ctx, uint8_t ep, const uint8_t *data, int len,
                         hd60_usb_error *err)
{
    fake_card *c = ctx;
    fake_call call;
    size_t copy = (size_t)len < sizeof(call.data) ? (size_t)len : sizeof(call.data);

    memset(&call, 0, sizeof(call));
    call.kind = FAKE_BULK_OUT;
    call.req = ep;
    call.len = (uint16_t)len;
    if (copy > 0) {
        memcpy(call.data, data, copy);
    }
    if (record_call(c, &call, err) != 0) {
        return -1;
    }
    if (len == (int)sizeof(HD60_FW_GO) &&
        memcmp(data, HD60_FW_GO, sizeof(HD60_FW_GO)) == 0) {
        c->booted = 1;
    }
    return 0;
}

void fake_transport(fake_card *c, hd60_transport *out)
{
    out->ctx = c;
    out->control_in = fake_control_in;
    out->control_out = fake_control_out;
    out->bulk_out = fake_bulk_out;
}

int fake_saw_shutdown_probe(const fake_card *c)
{
    size_t i;

    for (i = 0; i < c->count; i++) {
        const fake_call *call = &c->calls[i];
        if (call->kind == FAKE_CTRL_OUT && call->req == HD60_REQ_I2C_W &&
            call->len == 4 + sizeof(SHUTDOWN_PROBE) &&
            memcmp(call->data + 4, SHUTDOWN_PROBE, sizeof(SHUTDOWN_PROBE)) == 0) {
            return 1;
        }
    }
    return 0;
}
