#ifndef HD60_SHA256_H
#define HD60_SHA256_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t state[8];
    uint64_t bit_length;
    uint8_t block[64];
    size_t block_len;
} hd60_sha256_ctx;

void hd60_sha256_init(hd60_sha256_ctx *ctx);
void hd60_sha256_update(hd60_sha256_ctx *ctx, const uint8_t *data, size_t len);
void hd60_sha256_final(hd60_sha256_ctx *ctx, uint8_t digest[32]);
void hd60_sha256_hex(const uint8_t digest[32], char out[65]);

#endif
