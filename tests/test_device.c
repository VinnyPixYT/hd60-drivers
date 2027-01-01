#include "test.h"
#include "fake_card.h"
#include "device.h"
#include "firmware.h"
#include "init_seq.h"
#include "protocol.h"

#include <signal.h>

static const uint8_t MINIMAL_FW[] = {
    0x02, 0x00, 0x00, 0x04, 0x70, 0x00, 0x8a,
    0x00, 0x00, 0x00, 0x01, 0xff,
};

static void booted_card(hd60_device *dev, fake_card *fake)
{
    hd60_transport t;

    fake_init(fake);
    fake->booted = 1;
    fake_fill_reads(fake, 0xff, 100000);
    fake_transport(fake, &t);
    hd60_device_init(dev, t);
}

static int equals_fw_go(const fake_call *c)
{
    return c->kind == FAKE_BULK_OUT && c->len == sizeof(HD60_FW_GO) &&
           memcmp(c->data, HD60_FW_GO, sizeof(HD60_FW_GO)) == 0;
}

static void count_kinds(const hd60_seq *seq, size_t counts[5])
{
    size_t i;

    memset(counts, 0, 5 * sizeof(counts[0]));
    for (i = 0; i < seq->len; i++) {
        CHECK(seq->ops[i].kind <= HD60_OP_CTRL_IN);
        counts[seq->ops[i].kind]++;
    }
}

static void test_init_table_shape(void)
{
    size_t c[5];

    CHECK(hd60_stop_seq.len == 333);
    CHECK(hd60_init_1080p60.len == 2292);
    CHECK(hd60_init_720p60.len == 2292);

    count_kinds(&hd60_stop_seq, c);
    CHECK(c[HD60_OP_I2C_W] == 188);
    CHECK(c[HD60_OP_I2C_R] == 144);
    CHECK(c[HD60_OP_I2C_POLL] == 0);
    CHECK(c[HD60_OP_CTRL_OUT] == 1);
    CHECK(c[HD60_OP_CTRL_IN] == 0);

    count_kinds(&hd60_init_1080p60, c);
    CHECK(c[HD60_OP_I2C_W] == 1378);
    CHECK(c[HD60_OP_I2C_R] == 895);
    CHECK(c[HD60_OP_I2C_POLL] == 10);
    CHECK(c[HD60_OP_CTRL_OUT] == 7);
    CHECK(c[HD60_OP_CTRL_IN] == 2);

    count_kinds(&hd60_init_720p60, c);
    CHECK(c[HD60_OP_I2C_W] == 1378);
    CHECK(c[HD60_OP_I2C_R] == 895);
    CHECK(c[HD60_OP_I2C_POLL] == 10);
    CHECK(c[HD60_OP_CTRL_OUT] == 7);
    CHECK(c[HD60_OP_CTRL_IN] == 2);
}

static void test_boot_uploads_records_then_go(void)
{
    hd60_firmware fw;
    hd60_fw_error_info fwerr;
    fake_card fake;
    hd60_transport t;
    hd60_device dev;
    hd60_device_error err;
    int booted = 0;
    size_t i;
    size_t bulk_count = 0;

    CHECK(hd60_firmware_parse(MINIMAL_FW, sizeof(MINIMAL_FW), &fw, &fwerr) == 0);
    fake_init(&fake);
    fake_transport(&fake, &t);
    hd60_device_init(&dev, t);

    CHECK(hd60_device_is_booted(&dev, &booted, &err) == 0);
    CHECK(booted == 0);
    CHECK(hd60_device_boot(&dev, &fw, 0, &err) == 0);
    CHECK(hd60_device_is_booted(&dev, &booted, &err) == 0);
    CHECK(booted == 1);

    for (i = 0; i < fake.count; i++) {
        if (fake.calls[i].kind == FAKE_BULK_OUT) {
            const fake_call *c = &fake.calls[i];
            if (bulk_count == 0) {
                CHECK(c->len == 7);
                CHECK(memcmp(c->data, MINIMAL_FW, 7) == 0);
            } else if (bulk_count == 1) {
                CHECK(c->len == 5);
                CHECK(memcmp(c->data, MINIMAL_FW + 7, 5) == 0);
            } else if (bulk_count == 2) {
                CHECK(equals_fw_go(c));
            }
            bulk_count++;
        }
    }
    CHECK(bulk_count == 3);
    hd60_firmware_free(&fw);
    fake_free(&fake);
}

static void test_run_1080p60_completes(void)
{
    hd60_device dev;
    fake_card fake;
    hd60_device_error err;
    hd60_encoder_settings encoder;
    volatile sig_atomic_t stop = 0;
    int finished = 0;

    booted_card(&dev, &fake);
    hd60_encoder_settings_init(&encoder);
    CHECK(hd60_device_run(&dev, &hd60_init_1080p60, &encoder, &stop, 0,
                          &finished, &err) == 0);
    CHECK(finished == 1);
    fake_free(&fake);
}

static void test_bitrate_applied(void)
{
    hd60_device dev;
    fake_card fake;
    hd60_device_error err;
    hd60_encoder_settings encoder;
    volatile sig_atomic_t stop = 0;
    int finished = 0;
    int hit = 0;
    size_t i;
    uint8_t encoded[4];

    booted_card(&dev, &fake);
    hd60_encoder_settings_init(&encoder);
    encoder.has_bitrate = 1;
    encoder.bitrate_kbps = 10666;
    hd60_encode_param(10666, encoded);
    CHECK(hd60_device_run(&dev, &hd60_init_1080p60, &encoder, &stop, 0,
                          &finished, &err) == 0);
    for (i = 0; i < fake.count; i++) {
        const fake_call *c = &fake.calls[i];
        if (c->kind == FAKE_CTRL_OUT && c->req == HD60_REQ_I2C_W &&
            c->len >= 12 && c->data[4] == 0xa9 && c->data[5] == 0x83 &&
            c->data[6] == 0xf3 && c->data[7] == 0x7a &&
            memcmp(c->data + 8, encoded, 4) == 0) {
            hit = 1;
            break;
        }
    }
    CHECK(hit);
    fake_free(&fake);
}

static void test_init_io_error_reports_step(void)
{
    hd60_device dev;
    fake_card fake;
    hd60_device_error err;
    hd60_encoder_settings encoder;
    volatile sig_atomic_t stop = 0;
    int finished = 0;

    booted_card(&dev, &fake);
    fake.fail_at_call = 1000;
    hd60_encoder_settings_init(&encoder);
    CHECK(hd60_device_run(&dev, &hd60_init_1080p60, &encoder, &stop, 0,
                          &finished, &err) == -1);
    CHECK(err.kind == HD60_DEV_USB);
    CHECK(err.step > 0 && err.step < 2292);
    CHECK(finished == 0);
    fake_free(&fake);
}

static void test_stop_during_init_still_shuts_down(void)
{
    hd60_device dev;
    fake_card fake;
    hd60_device_error err;
    hd60_encoder_settings encoder;
    volatile sig_atomic_t stop = 1;
    int finished = 0;
    int acked = 0;
    size_t i;
    size_t i2c_writes = 0;

    booted_card(&dev, &fake);
    hd60_encoder_settings_init(&encoder);
    CHECK(hd60_device_run(&dev, &hd60_init_1080p60, &encoder, &stop, 0,
                          &finished, &err) == 0);
    CHECK(finished == 0);
    for (i = 0; i < fake.count; i++) {
        if (fake.calls[i].kind == FAKE_CTRL_OUT &&
            fake.calls[i].req == HD60_REQ_I2C_W) {
            i2c_writes++;
        }
    }
    CHECK(i2c_writes == 0);
    fake.shutdown_ok_after = 2;
    CHECK(hd60_device_shutdown(&dev, 0, &acked, &err) == 0);
    CHECK(acked == 1);
    fake_free(&fake);
}

static void test_poll_timeout(void)
{
    static const hd60_op poll_ops[] = {
        {HD60_OP_I2C_POLL, 0x66, 3, {0x99, 0x89, 0xed}, 0x40, 0x40, 0, 0},
    };
    static const hd60_seq seq = {poll_ops, 1};
    hd60_device dev;
    fake_card fake;
    hd60_device_error err;
    hd60_encoder_settings encoder;
    volatile sig_atomic_t stop = 0;
    int finished = 0;

    fake_init(&fake);
    fake.booted = 1;
    {
        hd60_transport t;
        fake_transport(&fake, &t);
        hd60_device_init(&dev, t);
    }
    hd60_encoder_settings_init(&encoder);
    CHECK(hd60_device_run(&dev, &seq, &encoder, &stop, 0, &finished, &err) == -1);
    CHECK(err.kind == HD60_DEV_POLL_TIMEOUT);
    CHECK(err.step == 0);
    fake_free(&fake);
}

static void test_boot_tolerates_errors_while_firmware_starts(void)
{
    hd60_firmware fw;
    hd60_fw_error_info fwerr;
    fake_card fake;
    hd60_transport t;
    hd60_device dev;
    hd60_device_error err;
    int booted = 0;

    CHECK(hd60_firmware_parse(MINIMAL_FW, sizeof(MINIMAL_FW), &fw, &fwerr) == 0);
    fake_init(&fake);
    fake.fail_at_call = 3;
    fake_transport(&fake, &t);
    hd60_device_init(&dev, t);
    CHECK(hd60_device_boot(&dev, &fw, 0, &err) == 0);
    CHECK(hd60_device_is_booted(&dev, &booted, &err) == 0);
    CHECK(booted == 1);
    hd60_firmware_free(&fw);
    fake_free(&fake);
}

static void test_input_signature(void)
{
    hd60_device dev;
    fake_card fake;
    hd60_device_error err;
    uint16_t format = 0;
    uint16_t rate = 0;
    uint8_t reads[] = {0xb6, 0xd7, 0xad, 0x4d};
    uint8_t probes[] = {0x64, 0x63, 0x66, 0x65};
    size_t i;
    size_t write_idx = 0;

    booted_card(&dev, &fake);
    fake_free(&fake);
    fake_init(&fake);
    fake.booted = 1;
    fake_add_reads(&fake, reads, sizeof(reads));
    {
        hd60_transport t;
        fake_transport(&fake, &t);
        hd60_device_init(&dev, t);
    }
    CHECK(hd60_device_input_signature(&dev, &format, &rate, &err) == 0);
    CHECK(format == 0xb6d7);
    CHECK(rate == 0xad4d);
    for (i = 0; i < fake.count; i++) {
        const fake_call *c = &fake.calls[i];
        if (c->kind == FAKE_CTRL_OUT && c->req == HD60_REQ_I2C_W) {
            if (write_idx == 0) {
                CHECK(c->len == 6);
                CHECK(c->data[1] == 0x9c && c->data[2] == 0xc2 &&
                      c->data[3] == 0x10 && c->data[4] == 0x00 &&
                      c->data[5] == 0xcc);
            } else if (write_idx >= 1 && write_idx <= 4) {
                CHECK(c->len == 7);
                CHECK(c->data[4] == 0x9d && c->data[5] == 0xcd);
                CHECK(c->data[6] == probes[write_idx - 1]);
            }
            write_idx++;
        }
    }
    CHECK(write_idx == 5);
    fake_free(&fake);
}

void test_device(void)
{
    test_init_table_shape();
    test_boot_uploads_records_then_go();
    test_run_1080p60_completes();
    test_bitrate_applied();
    test_init_io_error_reports_step();
    test_stop_during_init_still_shuts_down();
    test_poll_timeout();
    test_boot_tolerates_errors_while_firmware_starts();
    test_input_signature();
}
