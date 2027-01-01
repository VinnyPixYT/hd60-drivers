/* Fake-card transport adapted from the hd60-linux test model
 * (MIT, Copyright (c) 2026 adorabledev). See THIRD_PARTY/. */
#ifndef HD60_TEST_FAKE_CARD_H
#define HD60_TEST_FAKE_CARD_H

#include "transport.h"

#include <stddef.h>
#include <stdint.h>

#define FAKE_DATA_MAX 32

typedef enum {
    FAKE_CTRL_IN = 0,
    FAKE_CTRL_OUT,
    FAKE_BULK_OUT
} fake_call_kind;

typedef struct {
    fake_call_kind kind;
    uint8_t req;
    uint16_t value;
    uint16_t index;
    uint16_t len;
    uint8_t data[FAKE_DATA_MAX];
} fake_call;

typedef struct {
    int booted;
    fake_call *calls;
    size_t count;
    size_t capacity;
    int fail_at_call; /* -1 = never */
    uint8_t *i2c_reads;
    size_t read_head;
    size_t read_count;
    size_t shutdown_ok_after;
    uint8_t receiver[256];
    uint8_t receiver_present[256];
    int receiver_after_enabled;
    int receiver_after_at;
    uint8_t receiver_after[256];
    uint8_t receiver_after_present[256];
    int receiver_reads;
    int last_receiver_reg; /* -1 = none */
    size_t probes;
    int last_write_was_probe;
} fake_card;

void fake_init(fake_card *c);
void fake_free(fake_card *c);
void fake_add_reads(fake_card *c, const uint8_t *bytes, size_t n);
void fake_fill_reads(fake_card *c, uint8_t value, size_t n);
void fake_set_receiver(fake_card *c, uint8_t reg, uint8_t value);
void fake_set_receiver_after(fake_card *c, int after_reads, uint8_t reg, uint8_t value);
void fake_transport(fake_card *c, hd60_transport *out);
int fake_saw_shutdown_probe(const fake_card *c);

#endif
