/* Portions derived from hd60-linux (MIT, Copyright (c) 2026 adorabledev).
 * See THIRD_PARTY/ for license texts. */
#ifndef HD60_FIRMWARE_H
#define HD60_FIRMWARE_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    HD60_FW_OK = 0,
    HD60_FW_MISSING,
    HD60_FW_IO,
    HD60_FW_TRUNCATED,
    HD60_FW_BAD_LENGTH,
    HD60_FW_BAD_CHECKSUM,
    HD60_FW_NO_EOF,
    HD60_FW_NOT_IN_LIBRARY,
    HD60_FW_OUT_OF_MEMORY
} hd60_fw_error_kind;

typedef struct {
    hd60_fw_error_kind kind;
    size_t offset;
    char detail[256];
} hd60_fw_error_info;

typedef struct {
    uint8_t len;      /* total wire record length: 5 + data length */
    uint8_t bytes[21]; /* len, addr_hi, addr_lo, type, data..., checksum */
} hd60_fw_record;

typedef struct {
    hd60_fw_record *records;
    size_t count;
    char sha256[65];
} hd60_firmware;

/* Parses and validates wire-format firmware. Returns 0 on success, -1 on error. */
int hd60_firmware_parse(const uint8_t *bytes, size_t len, hd60_firmware *out,
                        hd60_fw_error_info *err);

/* Reads, parses and validates a firmware file. */
int hd60_firmware_load(const char *path, hd60_firmware *out,
                       hd60_fw_error_info *err);

void hd60_firmware_free(hd60_firmware *fw);

/* Returns 1 when the image matches the tested Elgato 2.11.14 image. */
int hd60_firmware_is_tested(const hd60_firmware *fw);

/* Extracts wire-format records from BeddoLibrary.dylib into a newly allocated
 * buffer. The caller frees *out_bytes. Returns 0 on success, -1 on error. */
int hd60_firmware_extract_library(const uint8_t *lib, size_t lib_len,
                                  uint8_t **out_bytes, size_t *out_len,
                                  hd60_fw_error_info *err);

void hd60_fw_error_message(const hd60_fw_error_info *err, char *buf, size_t len);

#endif
