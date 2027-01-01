#include "test.h"
#include "fake_card.h"
#include "firmware.h"
#include "input.h"
#include "init_seq.h"
#include "platform.h"
#include "protocol.h"
#include "session.h"

#include <signal.h>

static const uint8_t MINIMAL_FW[] = {
    0x02, 0x00, 0x00, 0x04, 0x70, 0x00, 0x8a,
    0x00, 0x00, 0x00, 0x01, 0xff,
};
static const uint8_t PROBE[5] = {0xab, 0xa9, 0x0f, 0xa4, 0x55};

#define MAX_SOURCE_ITEMS 32
typedef struct {
    int kind; /* 0 = data, 1 = error */
    uint8_t data[8];
    size_t len;
    hd60_usb_status status;
} source_item;

typedef struct {
    source_item items[MAX_SOURCE_ITEMS];
    size_t count;
    size_t next;
    int stop_called;
    unsigned sleep_ms;
} fake_source;

static void source_init(fake_source *s)
{
    memset(s, 0, sizeof(*s));
}

static void source_add_data(fake_source *s, uint8_t value, uint8_t seed)
{
    CHECK(s->count < MAX_SOURCE_ITEMS);
    s->items[s->count].kind = 0;
    s->items[s->count].data[0] = value;
    s->items[s->count].data[1] = seed;
    s->items[s->count].len = 2;
    s->count++;
}

static void source_add_error(fake_source *s, hd60_usb_status status)
{
    CHECK(s->count < MAX_SOURCE_ITEMS);
    s->items[s->count].kind = 1;
    s->items[s->count].status = status;
    s->count++;
}

static int source_next(void *ctx, int timeout_ms, const uint8_t **data, size_t *len,
                       hd60_usb_error *err)
{
    fake_source *s = ctx;
    source_item *item;

    (void)timeout_ms;
    if (s->sleep_ms > 0) {
        platform_sleep_ms(s->sleep_ms);
    }
    if (s->next >= s->count) {
        return 0;
    }
    item = &s->items[s->next++];
    if (item->kind == 1) {
        hd60_usb_error_set(err, item->status, 0, "source failed");
        return -1;
    }
    *data = item->data;
    *len = item->len;
    return 1;
}

static void source_stop(void *ctx)
{
    fake_source *s = ctx;
    s->stop_called = 1;
}

static void source_bind(fake_source *s, hd60_ts_source *out)
{
    out->ctx = s;
    out->next = source_next;
    out->stop = source_stop;
}

static void unbooted_card(hd60_device *dev, fake_card *fake)
{
    hd60_transport t;

    fake_init(fake);
    fake_fill_reads(fake, 0xff, 100000);
    fake_transport(fake, &t);
    hd60_device_init(dev, t);
}

static void cfg_init(hd60_session_config *cfg, const hd60_firmware *fw,
                     const hd60_input_format *input, int auto_input)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->firmware = fw;
    cfg->input = input;
    cfg->auto_input = auto_input;
}

static void enable_receiver_720p60(fake_card *fake)
{
    fake_set_receiver(fake, 0x64, 0xb0);
    fake_set_receiver(fake, 0x63, 0x5c);
    fake_set_receiver(fake, 0x66, 0xba);
    fake_set_receiver(fake, 0x65, 0x95);
}

static void enable_receiver_1080p(fake_card *fake)
{
    fake_set_receiver(fake, 0x64, 0xb6);
    fake_set_receiver(fake, 0x63, 0xd7);
    fake_set_receiver(fake, 0x66, 0xba);
    fake_set_receiver(fake, 0x65, 0x95);
}

static void set_after_720p60(fake_card *fake, int after_reads)
{
    fake_set_receiver_after(fake, after_reads, 0x64, 0xb0);
    fake_set_receiver_after(fake, after_reads, 0x63, 0x5c);
    fake_set_receiver_after(fake, after_reads, 0x66, 0xba);
    fake_set_receiver_after(fake, after_reads, 0x65, 0x95);
}

static int count_shutdown_probes(const fake_card *fake)
{
    size_t i;
    int count = 0;

    for (i = 0; i < fake->count; i++) {
        const fake_call *c = &fake->calls[i];
        if (c->kind == FAKE_CTRL_OUT && c->req == HD60_REQ_I2C_W &&
            c->len == 4 + sizeof(PROBE) &&
            memcmp(c->data + 4, PROBE, sizeof(PROBE)) == 0) {
            count++;
        }
    }
    return count;
}

static int wrote_encoder_reg(const fake_card *fake, uint16_t reg, uint32_t value)
{
    uint8_t encoded[4];
    size_t i;

    hd60_encode_param(value, encoded);
    for (i = 0; i < fake->count; i++) {
        const fake_call *c = &fake->calls[i];
        if (c->kind == FAKE_CTRL_OUT && c->req == HD60_REQ_I2C_W && c->len >= 12 &&
            c->data[4] == 0xa9 && c->data[5] == 0x83 &&
            c->data[6] == (uint8_t)(reg >> 8) && c->data[7] == (uint8_t)reg &&
            memcmp(c->data + 8, encoded, 4) == 0) {
            return 1;
        }
    }
    return 0;
}

static void test_effective_settings(void)
{
    hd60_firmware fw;
    hd60_fw_error_info fwerr;
    hd60_session_config cfg;
    hd60_encoder_settings encoder;
    hd60_param extra = {0xd77a, 24};
    const hd60_seq *seq = NULL;
    const hd60_input_format *p720 = hd60_input_find("720p60");
    const hd60_input_format *native = hd60_input_find("1080p");

    CHECK(hd60_firmware_parse(MINIMAL_FW, sizeof(MINIMAL_FW), &fw, &fwerr) == 0);
    cfg_init(&cfg, &fw, p720, 0);
    cfg.has_bitrate = 1;
    cfg.bitrate_kbps = 20000;
    cfg.extra_params = &extra;
    cfg.extra_param_count = 1;
    CHECK(hd60_session_effective(&cfg, p720, &seq, &encoder) == 0);
    CHECK(seq == &hd60_init_720p60);
    CHECK(encoder.has_bitrate == 1 && encoder.bitrate_kbps == 20000);
    CHECK(encoder.param_count == 9);
    CHECK(encoder.params[encoder.param_count - 1].reg == 0xd77a);
    CHECK(encoder.params[encoder.param_count - 1].value == 24);

    CHECK(hd60_session_effective(&cfg, native, &seq, &encoder) == 0);
    CHECK(seq == &hd60_init_1080p60);
    CHECK(encoder.param_count == 1);
    CHECK(encoder.params[0].reg == 0xd77a && encoder.params[0].value == 24);
    hd60_firmware_free(&fw);
}

typedef struct {
    unsigned wanted_stop_after;
    unsigned seen;
    int got_calls;
    uint8_t first_bytes;
} sink_state;

static int stop_after_sink(void *ctx, const uint8_t *data, size_t len)
{
    sink_state *s = ctx;
    CHECK(len == 2);
    CHECK(data[0] == 0x47);
    s->seen++;
    s->got_calls = 1;
    return (int)s->seen >= (int)s->wanted_stop_after ? 1 : 0;
}

static void test_stream_stop_cleanly(void)
{
    hd60_firmware fw;
    hd60_fw_error_info fwerr;
    hd60_device dev;
    fake_card fake;
    fake_source src_data;
    hd60_ts_source src;
    hd60_session_config cfg;
    hd60_session_result result;
    hd60_device_error err;
    volatile sig_atomic_t stop = 0;
    sink_state sink;

    CHECK(hd60_firmware_parse(MINIMAL_FW, sizeof(MINIMAL_FW), &fw, &fwerr) == 0);
    unbooted_card(&dev, &fake);
    source_init(&src_data);
    source_add_data(&src_data, 0x47, 0);
    source_add_data(&src_data, 0x47, 1);
    source_add_data(&src_data, 0x47, 2);
    source_add_data(&src_data, 0x47, 3);
    source_add_data(&src_data, 0x47, 4);
    source_bind(&src_data, &src);

    memset(&sink, 0, sizeof(sink));
    sink.wanted_stop_after = 1000;
    cfg_init(&cfg, &fw, &hd60_inputs[0], 0);
    /* A sink returning non-zero closes the capture cleanly after one chunk. */
    sink.wanted_stop_after = 1;
    CHECK(hd60_session_run(&dev, &src, &cfg, stop_after_sink, &sink, &stop,
                           &result, &err) == 0);
    CHECK(sink.seen == 1);
    CHECK(result.end == HD60_SESSION_SINK_CLOSED);
    CHECK(result.shutdown_attempted == 1);
    CHECK(result.shutdown_acked == 1);
    CHECK(src_data.stop_called == 1);
    CHECK(fake.booted == 1);
    CHECK(fake_saw_shutdown_probe(&fake) == 1);
    hd60_firmware_free(&fw);
    fake_free(&fake);
}

typedef struct {
    volatile sig_atomic_t *stop;
    unsigned seen;
    unsigned stop_at;
} stop_sink_state;

static int stop_sink(void *ctx, const uint8_t *data, size_t len)
{
    stop_sink_state *s = ctx;

    CHECK(len == 2);
    CHECK(data[0] == 0x47);
    s->seen++;
    if (s->seen == s->stop_at) {
        *s->stop = 1;
    }
    return 0;
}

static void test_signal_stop_cleanly(void)
{
    hd60_firmware fw;
    hd60_fw_error_info fwerr;
    hd60_device dev;
    fake_card fake;
    fake_source src_data;
    hd60_ts_source src;
    hd60_session_config cfg;
    hd60_session_result result;
    hd60_device_error err;
    volatile sig_atomic_t stop = 0;
    stop_sink_state sink;

    CHECK(hd60_firmware_parse(MINIMAL_FW, sizeof(MINIMAL_FW), &fw, &fwerr) == 0);
    unbooted_card(&dev, &fake);
    source_init(&src_data);
    source_add_data(&src_data, 0x47, 0);
    source_add_data(&src_data, 0x47, 1);
    source_add_data(&src_data, 0x47, 2);
    source_add_data(&src_data, 0x47, 3);
    source_add_data(&src_data, 0x47, 4);
    source_bind(&src_data, &src);

    sink.stop = &stop;
    sink.seen = 0;
    sink.stop_at = 3;
    cfg_init(&cfg, &fw, &hd60_inputs[0], 0);
    CHECK(hd60_session_run(&dev, &src, &cfg, stop_sink, &sink, &stop,
                           &result, &err) == 0);
    CHECK(sink.seen == 3);
    CHECK(result.end == HD60_SESSION_STOPPED);
    CHECK(result.shutdown_attempted == 1);
    CHECK(result.shutdown_acked == 1);
    CHECK(src_data.stop_called == 1);
    CHECK(fake_saw_shutdown_probe(&fake) == 1);
    hd60_firmware_free(&fw);
    fake_free(&fake);
}

static void test_source_error_skips_shutdown(void)
{
    hd60_firmware fw;
    hd60_fw_error_info fwerr;
    hd60_device dev;
    fake_card fake;
    fake_source src_data;
    hd60_ts_source src;
    hd60_session_config cfg;
    hd60_session_result result;
    hd60_device_error err;
    volatile sig_atomic_t stop = 0;
    sink_state sink;

    CHECK(hd60_firmware_parse(MINIMAL_FW, sizeof(MINIMAL_FW), &fw, &fwerr) == 0);
    unbooted_card(&dev, &fake);
    source_init(&src_data);
    source_add_data(&src_data, 0x47, 0);
    source_add_error(&src_data, HD60_USB_DISCONNECTED);
    source_bind(&src_data, &src);
    memset(&sink, 0, sizeof(sink));
    sink.wanted_stop_after = 1000;
    cfg_init(&cfg, &fw, &hd60_inputs[0], 0);
    CHECK(hd60_session_run(&dev, &src, &cfg, stop_after_sink, &sink, &stop,
                           &result, &err) == -1);
    CHECK(err.kind == HD60_DEV_USB);
    CHECK(err.usb.status == HD60_USB_DISCONNECTED);
    CHECK(fake_saw_shutdown_probe(&fake) == 0);
    hd60_firmware_free(&fw);
    fake_free(&fake);
}

static void test_sink_closed_survives_failed_shutdown(void)
{
    hd60_firmware fw;
    hd60_fw_error_info fwerr;
    hd60_device probe_dev;
    fake_card probe_fake;
    hd60_device_error perr;
    hd60_encoder_settings empty;
    volatile sig_atomic_t stop = 0;
    int booted = 0;
    int finished = 0;
    size_t first_shutdown_call;
    hd60_device dev;
    fake_card fake;
    fake_source src_data;
    hd60_ts_source src;
    hd60_session_config cfg;
    hd60_session_result result;
    hd60_device_error err;
    sink_state sink;

    CHECK(hd60_firmware_parse(MINIMAL_FW, sizeof(MINIMAL_FW), &fw, &fwerr) == 0);
    unbooted_card(&probe_dev, &probe_fake);
    CHECK(hd60_device_is_booted(&probe_dev, &booted, &perr) == 0);
    CHECK(booted == 0);
    CHECK(hd60_device_boot(&probe_dev, &fw, 0, &perr) == 0);
    hd60_encoder_settings_init(&empty);
    CHECK(hd60_device_run(&probe_dev, &hd60_init_1080p60, &empty, &stop, 0,
                          &finished, &perr) == 0);
    first_shutdown_call = probe_fake.count;
    fake_free(&probe_fake);

    unbooted_card(&dev, &fake);
    fake.fail_at_call = (int)first_shutdown_call;
    source_init(&src_data);
    source_add_data(&src_data, 0x47, 0);
    source_add_data(&src_data, 0x47, 1);
    source_add_data(&src_data, 0x47, 2);
    source_bind(&src_data, &src);
    memset(&sink, 0, sizeof(sink));
    sink.wanted_stop_after = 1;
    cfg_init(&cfg, &fw, &hd60_inputs[0], 0);
    CHECK(hd60_session_run(&dev, &src, &cfg, stop_after_sink, &sink, &stop,
                           &result, &err) == 0);
    CHECK(result.end == HD60_SESSION_SINK_CLOSED);
    CHECK(result.shutdown_attempted == 1);
    CHECK(result.shutdown_acked == 0);
    CHECK(sink.seen == 1);
    hd60_firmware_free(&fw);
    fake_free(&fake);
}

static void test_auto_input_reconfigures(void)
{
    hd60_firmware fw;
    hd60_fw_error_info fwerr;
    hd60_device dev;
    fake_card fake;
    fake_source src_data;
    hd60_ts_source src;
    hd60_session_config cfg;
    hd60_session_result result;
    hd60_device_error err;
    volatile sig_atomic_t stop = 0;
    sink_state sink;
    hd60_encoder_settings overrides;
    uint32_t want = 0;
    size_t i;

    CHECK(hd60_firmware_parse(MINIMAL_FW, sizeof(MINIMAL_FW), &fw, &fwerr) == 0);
    unbooted_card(&dev, &fake);
    enable_receiver_720p60(&fake);
    source_init(&src_data);
    source_add_data(&src_data, 0x47, 0);
    source_bind(&src_data, &src);
    memset(&sink, 0, sizeof(sink));
    sink.wanted_stop_after = 1;
    cfg_init(&cfg, &fw, &hd60_inputs[0], 1);
    CHECK(hd60_session_run(&dev, &src, &cfg, stop_after_sink, &sink, &stop,
                           &result, &err) == 0);
    CHECK(result.end == HD60_SESSION_SINK_CLOSED);
    CHECK(sink.seen == 1);

    hd60_encoder_settings_init(&overrides);
    CHECK(hd60_input_add_overrides(hd60_input_find("720p60"), &overrides) == 0);
    for (i = 0; i < overrides.param_count; i++) {
        if (overrides.params[i].reg == 0xdd7b) {
            want = overrides.params[i].value;
        }
    }
    CHECK(want != 0);
    CHECK(wrote_encoder_reg(&fake, 0xdd7b, want));
    CHECK(count_shutdown_probes(&fake) == 2);
    hd60_firmware_free(&fw);
    fake_free(&fake);
}

static void test_auto_input_keeps_setup_when_unknown(void)
{
    hd60_firmware fw;
    hd60_fw_error_info fwerr;
    hd60_device dev;
    fake_card fake;
    fake_source src_data;
    hd60_ts_source src;
    hd60_session_config cfg;
    hd60_session_result result;
    hd60_device_error err;
    volatile sig_atomic_t stop = 0;
    sink_state sink;
    size_t i;
    size_t bulk_calls = 0;

    CHECK(hd60_firmware_parse(MINIMAL_FW, sizeof(MINIMAL_FW), &fw, &fwerr) == 0);
    unbooted_card(&dev, &fake);
    source_init(&src_data);
    source_add_data(&src_data, 0x47, 0);
    source_bind(&src_data, &src);
    memset(&sink, 0, sizeof(sink));
    sink.wanted_stop_after = 1;
    cfg_init(&cfg, &fw, &hd60_inputs[0], 1);
    CHECK(hd60_session_run(&dev, &src, &cfg, stop_after_sink, &sink, &stop,
                           &result, &err) == 0);
    CHECK(result.end == HD60_SESSION_SINK_CLOSED);
    for (i = 0; i < fake.count; i++) {
        if (fake.calls[i].kind == FAKE_BULK_OUT) {
            bulk_calls++;
        }
    }
    CHECK(bulk_calls == 3); /* two firmware records + FW_GO, no second boot */
    CHECK(count_shutdown_probes(&fake) == 1);
    hd60_firmware_free(&fw);
    fake_free(&fake);
}

static void test_starting_with_remembered_format_sets_up_once(void)
{
    hd60_firmware fw;
    hd60_fw_error_info fwerr;
    hd60_device dev;
    fake_card fake;
    fake_source src_data;
    hd60_ts_source src;
    hd60_session_config cfg;
    hd60_session_result result;
    hd60_device_error err;
    volatile sig_atomic_t stop = 0;
    sink_state sink;

    CHECK(hd60_firmware_parse(MINIMAL_FW, sizeof(MINIMAL_FW), &fw, &fwerr) == 0);
    unbooted_card(&dev, &fake);
    enable_receiver_720p60(&fake);
    source_init(&src_data);
    source_add_data(&src_data, 0x47, 0);
    source_bind(&src_data, &src);
    memset(&sink, 0, sizeof(sink));
    sink.wanted_stop_after = 1;
    cfg_init(&cfg, &fw, hd60_input_find("720p60"), 1);
    CHECK(hd60_session_run(&dev, &src, &cfg, stop_after_sink, &sink, &stop,
                           &result, &err) == 0);
    CHECK(result.end == HD60_SESSION_SINK_CLOSED);
    CHECK(count_shutdown_probes(&fake) == 1);
    hd60_firmware_free(&fw);
    fake_free(&fake);
}

static void test_auto_input_rechecks_while_streaming(void)
{
    hd60_firmware fw;
    hd60_fw_error_info fwerr;
    hd60_device dev;
    fake_card fake;
    fake_source src_data;
    hd60_ts_source src;
    hd60_session_config cfg;
    hd60_session_result result;
    hd60_device_error err;
    volatile sig_atomic_t stop = 0;
    sink_state sink;
    hd60_encoder_settings overrides;
    uint32_t want = 0;
    size_t i;

    CHECK(hd60_firmware_parse(MINIMAL_FW, sizeof(MINIMAL_FW), &fw, &fwerr) == 0);
    unbooted_card(&dev, &fake);
    enable_receiver_1080p(&fake);
    set_after_720p60(&fake, 4);
    source_init(&src_data);
    source_add_data(&src_data, 0x47, 0);
    source_add_data(&src_data, 0x47, 1);
    source_add_data(&src_data, 0x47, 2);
    source_add_data(&src_data, 0x47, 3);
    src_data.sleep_ms = 5;
    source_bind(&src_data, &src);
    memset(&sink, 0, sizeof(sink));
    sink.wanted_stop_after = 2;
    cfg_init(&cfg, &fw, &hd60_inputs[0], 1);
    cfg.input_recheck_ms = 1;
    CHECK(hd60_session_run(&dev, &src, &cfg, stop_after_sink, &sink, &stop,
                           &result, &err) == 0);
    CHECK(result.end == HD60_SESSION_SINK_CLOSED);
    CHECK(sink.seen == 2);
    CHECK(result.shutdown_attempted == 1);
    CHECK(result.shutdown_acked == 1);

    hd60_encoder_settings_init(&overrides);
    CHECK(hd60_input_add_overrides(hd60_input_find("720p60"), &overrides) == 0);
    for (i = 0; i < overrides.param_count; i++) {
        if (overrides.params[i].reg == 0xdd7b) {
            want = overrides.params[i].value;
        }
    }
    CHECK(want != 0);
    CHECK(wrote_encoder_reg(&fake, 0xdd7b, want));
    CHECK(count_shutdown_probes(&fake) == 2);
    CHECK(src_data.stop_called == 1);
    hd60_firmware_free(&fw);
    fake_free(&fake);
}

void test_session(void)
{
    test_effective_settings();
    test_stream_stop_cleanly();
    test_signal_stop_cleanly();
    test_source_error_skips_shutdown();
    test_sink_closed_survives_failed_shutdown();
    test_auto_input_reconfigures();
    test_auto_input_keeps_setup_when_unknown();
    test_starting_with_remembered_format_sets_up_once();
    test_auto_input_rechecks_while_streaming();
}
