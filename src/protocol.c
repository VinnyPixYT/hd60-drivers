/* Portions derived from hd60-linux (MIT, Copyright (c) 2026 adorabledev)
 * and hd60-macos (MIT, Copyright (c) 2026 Filipe Brito Ferreira).
 * See THIRD_PARTY/ for license texts. */
#include "protocol.h"

#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

const uint8_t HD60_FW_GO[8] = {0x08, 0x00, 0x00, 0x00, 0x70, 0x00, 0x00, 0x00};
const char *const HD60_TESTED_FIRMWARE_SHA256 =
    "285bae6c7313fe12be513ca6c7a1c6790eb0ff8071a8e306170987004d941ebb";

void hd60_i2c_write_payload(uint8_t addr, const uint8_t *data, size_t len,
                            uint8_t *out, size_t *out_len)
{
    out[0] = HD60_REQ_I2C_W;
    out[1] = addr;
    out[2] = (uint8_t)(0xc0u | (uint8_t)len);
    out[3] = 0x10;
    if (len > 0) {
        memcpy(out + 4, data, len);
    }
    *out_len = 4 + len;
}

uint16_t hd60_i2c_read_value(uint8_t addr, uint8_t len)
{
    return (uint16_t)(((uint16_t)(0xc0u | len) << 8) | addr);
}

void hd60_encode_param(uint32_t value, uint8_t out[4])
{
    out[0] = (uint8_t)(((value >> 16) & 0xffu) ^ 0xe1u);
    out[1] = (uint8_t)(((value >> 24) & 0xffu) ^ 0xfeu);
    out[2] = (uint8_t)((value & 0xffu) ^ 0xc7u);
    out[3] = (uint8_t)(((value >> 8) & 0xffu) ^ 0x3au);
}

uint32_t hd60_decode_param(const uint8_t data[4])
{
    uint32_t hi = (uint32_t)(data[0] ^ 0xe1u) |
                  ((uint32_t)(data[1] ^ 0xfeu) << 8);
    uint32_t lo = (uint32_t)(data[2] ^ 0xc7u) |
                  ((uint32_t)(data[3] ^ 0x3au) << 8);
    return (hi << 16) | lo;
}

static uint64_t min_u64(uint64_t a, uint64_t b)
{
    return a < b ? a : b;
}

int hd60_bitrate_override(const uint8_t *data, size_t len, uint32_t kbps,
                          uint8_t out[8])
{
    uint16_t reg;
    uint64_t a = kbps;
    uint64_t value;
    uint32_t result;

    if (len != 8 || data[0] != 0xa9 || data[1] != 0x83) {
        return 0;
    }
    reg = (uint16_t)(((uint16_t)data[2] << 8) | data[3]);
    switch (reg) {
    case 0xfd7a:
        value = min_u64(2u * a, 40000u);
        break;
    case 0xf37a:
        value = a;
        break;
    case 0xdb7a:
        value = a * 7u / 10u;
        break;
    case 0xd97a:
        value = min_u64(a * 18u / 10u, 40000u);
        break;
    case 0xfd7e:
        value = min_u64(a * 22u / 10u, 43501u);
        break;
    default:
        return 0;
    }
    result = (uint32_t)value;
    memcpy(out, data, 8);
    hd60_encode_param(result, out + 4);
    return 1;
}

int hd60_encoder_rewrite(const hd60_encoder_settings *settings,
                         const uint8_t *data, size_t len, uint8_t out[8])
{
    uint16_t reg;
    size_t i;

    if (len != 8 || data[0] != 0xa9 || data[1] != 0x83) {
        return 0;
    }
    reg = (uint16_t)(((uint16_t)data[2] << 8) | data[3]);
    for (i = settings->param_count; i > 0; i--) {
        const hd60_param *p = &settings->params[i - 1];
        if (p->reg == reg) {
            memcpy(out, data, 8);
            hd60_encode_param(p->value, out + 4);
            return 1;
        }
    }
    if (settings->has_bitrate) {
        return hd60_bitrate_override(data, len, settings->bitrate_kbps, out);
    }
    return 0;
}

void hd60_encoder_settings_init(hd60_encoder_settings *settings)
{
    memset(settings, 0, sizeof(*settings));
}

int hd60_encoder_settings_add_param(hd60_encoder_settings *settings,
                                    uint16_t reg, uint32_t value)
{
    if (settings->param_count >= HD60_ENCODER_MAX_PARAMS) {
        return -1;
    }
    settings->params[settings->param_count].reg = reg;
    settings->params[settings->param_count].value = value;
    settings->param_count++;
    return 0;
}

static int parse_uint(const char *text, int base, uint32_t max, uint32_t *out)
{
    char *end = NULL;
    unsigned long value;

    if (text == NULL || *text == '\0' || *text == '-') {
        return 0;
    }
    errno = 0;
    value = strtoul(text, &end, base);
    if (errno != 0 || end == text || *end != '\0' || value > max) {
        return 0;
    }
    *out = (uint32_t)value;
    return 1;
}

int hd60_parse_param(const char *text, uint16_t *reg, uint32_t *value)
{
    const char *eq;
    char reg_buf[16];
    const char *reg_text;
    size_t reg_len;
    uint32_t r, v;

    eq = strchr(text, '=');
    if (eq == NULL || eq == text || eq[1] == '\0') {
        return 0;
    }
    reg_text = text;
    if (reg_text[0] == '0' && (reg_text[1] == 'x' || reg_text[1] == 'X')) {
        reg_text += 2;
    }
    reg_len = (size_t)(eq - reg_text);
    if (reg_len == 0 || reg_len >= sizeof(reg_buf)) {
        return 0;
    }
    memcpy(reg_buf, reg_text, reg_len);
    reg_buf[reg_len] = '\0';
    if (!parse_uint(reg_buf, 16, 0xffffu, &r)) {
        return 0;
    }
    if (eq[1] == '0' && (eq[2] == 'x' || eq[2] == 'X')) {
        if (!parse_uint(eq + 3, 16, 0xffffffffu, &v)) {
            return 0;
        }
    } else {
        if (!parse_uint(eq + 1, 10, 0xffffffffu, &v)) {
            return 0;
        }
    }
    *reg = (uint16_t)r;
    *value = v;
    return 1;
}
