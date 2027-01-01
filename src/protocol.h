/* Portions derived from hd60-linux (MIT, Copyright (c) 2026 adorabledev)
 * and hd60-macos (MIT, Copyright (c) 2026 Filipe Brito Ferreira).
 * See THIRD_PARTY/ for license texts. */
#ifndef HD60_PROTOCOL_H
#define HD60_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#define HD60_VID 0x0fd9
#define HD60_PID 0x005c
#define HD60_INTERFACE 0

#define HD60_EP_FW_OUT 0x01
#define HD60_EP_TS_IN 0x82

#define HD60_REQ_ID 0x02
#define HD60_REQ_ID_VALUE 0x01a1
#define HD60_REQ_STATUS 0x06
#define HD60_REQ_I2C_R 0x12
#define HD60_REQ_I2C_W 0x13
#define HD60_I2C_READ_INDEX 0x0010
#define HD60_I2C_ENCODER 0x66

#define HD60_MAX_BITRATE_KBPS 40000u
#define HD60_ENCODER_MAX_PARAMS 32
#define HD60_I2C_MAX_WRITE 16

extern const uint8_t HD60_FW_GO[8];
extern const char *const HD60_TESTED_FIRMWARE_SHA256;

typedef struct {
    uint16_t reg;
    uint32_t value;
} hd60_param;

typedef struct {
    int has_bitrate;
    uint32_t bitrate_kbps;
    hd60_param params[HD60_ENCODER_MAX_PARAMS];
    size_t param_count;
} hd60_encoder_settings;

/* I2C write framing: 13, addr, 0xC0|len, 0x10, data... */
void hd60_i2c_write_payload(uint8_t addr, const uint8_t *data, size_t len,
                            uint8_t *out, size_t *out_len);

/* wValue for an I2C read of len bytes from addr. */
uint16_t hd60_i2c_read_value(uint8_t addr, uint8_t len);

/* Encoder parameter value scrambling. */
void hd60_encode_param(uint32_t value, uint8_t out[4]);
uint32_t hd60_decode_param(const uint8_t data[4]);

/* Rewrites a rate-control parameter write for an average bitrate.
 * Returns 1 and fills out[8] when data is a matching write, else 0. */
int hd60_bitrate_override(const uint8_t *data, size_t len, uint32_t kbps,
                          uint8_t out[8]);

/* Returns 1 and fills out[8] if an override (explicit params first, then
 * bitrate) applies to this encoder write, else 0. */
int hd60_encoder_rewrite(const hd60_encoder_settings *settings,
                         const uint8_t *data, size_t len, uint8_t out[8]);

void hd60_encoder_settings_init(hd60_encoder_settings *settings);
int hd60_encoder_settings_add_param(hd60_encoder_settings *settings,
                                    uint16_t reg, uint32_t value);

/* Parses REG=VALUE (register hex, value decimal or 0x-hex). Returns 1 on success. */
int hd60_parse_param(const char *text, uint16_t *reg, uint32_t *value);

#endif
