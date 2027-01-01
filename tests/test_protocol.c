#include "test.h"
#include "protocol.h"

static void test_i2c_framing(void)
{
    const uint8_t data[] = {0x01, 0x02};
    uint8_t payload[4 + HD60_I2C_MAX_WRITE];
    size_t len = 0;

    hd60_i2c_write_payload(0x66, data, sizeof(data), payload, &len);
    CHECK(len == 6);
    CHECK(payload[0] == 0x13);
    CHECK(payload[1] == 0x66);
    CHECK(payload[2] == 0xc2);
    CHECK(payload[3] == 0x10);
    CHECK(payload[4] == 0x01);
    CHECK(payload[5] == 0x02);
    CHECK(hd60_i2c_read_value(0x66, 1) == 0xc166);
    CHECK(hd60_i2c_read_value(0x66, 3) == 0xc366);
    CHECK(hd60_i2c_read_value(0x9c, 64) == 0xc09c);
}

static void test_param_scrambling(void)
{
    static const uint32_t values[] = {0u, 1u, 0x12345678u, 0xa6000500u, 0xffffffffu};
    size_t i;

    for (i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
        uint8_t encoded[4];
        hd60_encode_param(values[i], encoded);
        CHECK(hd60_decode_param(encoded) == values[i]);
    }
    {
        uint8_t encoded[4];
        hd60_encode_param(0xdeadbeefu, encoded);
        CHECK(encoded[0] == 0x4c);
        CHECK(encoded[1] == 0x20);
        CHECK(encoded[2] == 0x28);
        CHECK(encoded[3] == 0x84);
    }
}

static void write_reg(const uint16_t reg, uint32_t value, uint8_t out[8])
{
    out[0] = 0xa9;
    out[1] = 0x83;
    out[2] = (uint8_t)(reg >> 8);
    out[3] = (uint8_t)reg;
    hd60_encode_param(value, out + 4);
}

static void test_bitrate_override(void)
{
    uint32_t kbps = 10666;
    static const struct {
        uint16_t reg;
        uint32_t value;
    } want[] = {
        {0xfd7a, 21332},
        {0xf37a, 10666},
        {0xdb7a, 7466},
        {0xd97a, 19198},
        {0xfd7e, 23465},
    };
    size_t i;

    for (i = 0; i < sizeof(want) / sizeof(want[0]); i++) {
        uint8_t in[8];
        uint8_t out[8];
        uint8_t expected[8];

        write_reg(want[i].reg, 999999u, in);
        CHECK(hd60_bitrate_override(in, sizeof(in), kbps, out) == 1);
        write_reg(want[i].reg, want[i].value, expected);
        CHECK(memcmp(out, expected, 8) == 0);
    }
    {
        uint8_t in[8];
        uint8_t out[8];
        write_reg(0x5d7b, 1001, in);
        CHECK(hd60_bitrate_override(in, sizeof(in), kbps, out) == 0);
        in[0] = 0xaa;
        CHECK(hd60_bitrate_override(in, sizeof(in), kbps, out) == 0);
        in[0] = 0xa9;
        CHECK(hd60_bitrate_override(in, 7, kbps, out) == 0);
    }
    /* Clamping at the high end. */
    {
        uint8_t in[8];
        uint8_t out[8];
        uint8_t expected[8];

        write_reg(0xfd7a, 1, in);
        CHECK(hd60_bitrate_override(in, sizeof(in), 40000, out) == 1);
        write_reg(0xfd7a, 40000, expected);
        CHECK(memcmp(out, expected, 8) == 0);
        write_reg(0xfd7e, 1, in);
        CHECK(hd60_bitrate_override(in, sizeof(in), 25000, out) == 1);
        write_reg(0xfd7e, 43501, expected);
        CHECK(memcmp(out, expected, 8) == 0);
    }
}

static void test_encoder_settings(void)
{
    hd60_encoder_settings settings;
    uint8_t in[8];
    uint8_t out[8];
    uint8_t expected[8];

    hd60_encoder_settings_init(&settings);
    CHECK(settings.param_count == 0);
    CHECK(settings.has_bitrate == 0);

    CHECK(hd60_encoder_settings_add_param(&settings, 0xf37a, 1234) == 0);
    CHECK(hd60_encoder_settings_add_param(&settings, 0xf37a, 5678) == 0);
    write_reg(0xf37a, 1, in);
    CHECK(hd60_encoder_rewrite(&settings, in, 8, out) == 1);
    write_reg(0xf37a, 5678, expected);
    CHECK(memcmp(out, expected, 8) == 0);

    settings.has_bitrate = 1;
    settings.bitrate_kbps = 10666;
    write_reg(0xfd7a, 1, in);
    CHECK(hd60_encoder_rewrite(&settings, in, 8, out) == 1);
    write_reg(0xfd7a, 21332, expected);
    CHECK(memcmp(out, expected, 8) == 0);

    /* Explicit params win over bitrate derivation. */
    write_reg(0xf37a, 1, in);
    CHECK(hd60_encoder_rewrite(&settings, in, 8, out) == 1);
    write_reg(0xf37a, 5678, expected);
    CHECK(memcmp(out, expected, 8) == 0);

    write_reg(0x5d7b, 1001, in);
    CHECK(hd60_encoder_rewrite(&settings, in, 8, out) == 0);
}

static void test_parse_param(void)
{
    uint16_t reg;
    uint32_t value;

    CHECK(hd60_parse_param("5d7b=1001", &reg, &value) == 1);
    CHECK(reg == 0x5d7b && value == 1001);
    CHECK(hd60_parse_param("0x5D7B=0x3e9", &reg, &value) == 1);
    CHECK(reg == 0x5d7b && value == 0x3e9);
    CHECK(hd60_parse_param("dd7b=0xffffffff", &reg, &value) == 1);
    CHECK(reg == 0xdd7b && value == 0xffffffffu);
    CHECK(hd60_parse_param("f77a=0", &reg, &value) == 1);
    CHECK(reg == 0xf77a && value == 0);

    CHECK(hd60_parse_param("5d7b", &reg, &value) == 0);
    CHECK(hd60_parse_param("=1", &reg, &value) == 0);
    CHECK(hd60_parse_param("zz=1", &reg, &value) == 0);
    CHECK(hd60_parse_param("5d7b=-1", &reg, &value) == 0);
    CHECK(hd60_parse_param("5d7b=", &reg, &value) == 0);
    CHECK(hd60_parse_param("10000=1", &reg, &value) == 0);
}

void test_protocol(void)
{
    test_i2c_framing();
    test_param_scrambling();
    test_bitrate_override();
    test_encoder_settings();
    test_parse_param();
}
