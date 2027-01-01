/* Portions derived from hd60-linux (MIT, Copyright (c) 2026 adorabledev).
 * See THIRD_PARTY/ for license texts. */
#include "firmware.h"

#include "protocol.h"
#include "sha256.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FW_MAX_DATA 16u
#define FW_RECORD_OVERHEAD 5u
#define FW_TYPE_EOF 0x01u
#define FW_LIBRARY_RECORD 22u
static const uint8_t FW_LIBRARY_FIRST[7] = {0x02, 0x00, 0x00, 0x00, 0x04, 0x70, 0x00};

static void clear_error(hd60_fw_error_info *err)
{
    if (err != NULL) {
        memset(err, 0, sizeof(*err));
    }
}

static void set_error(hd60_fw_error_info *err, hd60_fw_error_kind kind,
                      size_t offset, const char *detail)
{
    if (err == NULL) {
        return;
    }
    err->kind = kind;
    err->offset = offset;
    err->detail[0] = '\0';
    if (detail != NULL) {
        snprintf(err->detail, sizeof(err->detail), "%s", detail);
    }
}

void hd60_firmware_free(hd60_firmware *fw)
{
    if (fw == NULL) {
        return;
    }
    free(fw->records);
    memset(fw, 0, sizeof(*fw));
}

void hd60_fw_error_message(const hd60_fw_error_info *err, char *buf, size_t len)
{
    if (err == NULL) {
        snprintf(buf, len, "unknown firmware error");
        return;
    }
    switch (err->kind) {
    case HD60_FW_MISSING:
        snprintf(buf, len,
                 "firmware not found at %s (extract it from Elgato's Game Capture HD app first)",
                 err->detail);
        break;
    case HD60_FW_IO:
        snprintf(buf, len, "cannot read firmware: %s", err->detail);
        break;
    case HD60_FW_TRUNCATED:
        snprintf(buf, len, "firmware truncated in the record at byte %zu", err->offset);
        break;
    case HD60_FW_BAD_LENGTH:
        snprintf(buf, len, "firmware record at byte %zu is longer than %u bytes",
                 err->offset, FW_MAX_DATA);
        break;
    case HD60_FW_BAD_CHECKSUM:
        snprintf(buf, len, "firmware record at byte %zu has a bad checksum", err->offset);
        break;
    case HD60_FW_NO_EOF:
        snprintf(buf, len, "firmware has no end-of-file record");
        break;
    case HD60_FW_NOT_IN_LIBRARY:
        snprintf(buf, len,
                 "no HD60 firmware found in this file (expected BeddoLibrary.dylib from Game Capture HD 2.11.x)");
        break;
    case HD60_FW_OUT_OF_MEMORY:
        snprintf(buf, len, "out of memory");
        break;
    default:
        snprintf(buf, len, "firmware error");
        break;
    }
}

int hd60_firmware_parse(const uint8_t *bytes, size_t len, hd60_firmware *out,
                        hd60_fw_error_info *err)
{
    hd60_sha256_ctx sha;
    uint8_t digest[32];
    size_t offset = 0;
    size_t capacity = 0;

    clear_error(err);
    memset(out, 0, sizeof(*out));
    while (offset < len) {
        size_t record_len;
        uint8_t sum = 0;
        size_t i;

        if (bytes[offset] > FW_MAX_DATA) {
            set_error(err, HD60_FW_BAD_LENGTH, offset, NULL);
            hd60_firmware_free(out);
            return -1;
        }
        record_len = (size_t)bytes[offset] + FW_RECORD_OVERHEAD;
        if (offset + record_len > len) {
            set_error(err, HD60_FW_TRUNCATED, offset, NULL);
            hd60_firmware_free(out);
            return -1;
        }
        for (i = 0; i < record_len; i++) {
            sum = (uint8_t)(sum + bytes[offset + i]);
        }
        if (sum != 0) {
            set_error(err, HD60_FW_BAD_CHECKSUM, offset, NULL);
            hd60_firmware_free(out);
            return -1;
        }
        if (out->count == capacity) {
            size_t new_capacity = capacity == 0 ? 64 : capacity * 2;
            hd60_fw_record *grown = realloc(out->records,
                                            new_capacity * sizeof(*grown));
            if (grown == NULL) {
                set_error(err, HD60_FW_OUT_OF_MEMORY, 0, NULL);
                hd60_firmware_free(out);
                return -1;
            }
            out->records = grown;
            capacity = new_capacity;
        }
        out->records[out->count].len = (uint8_t)record_len;
        memset(out->records[out->count].bytes, 0, 21);
        memcpy(out->records[out->count].bytes, bytes + offset, record_len);
        out->count++;
        offset += record_len;
    }
    if (out->count == 0 || out->records[out->count - 1].bytes[3] != FW_TYPE_EOF) {
        set_error(err, HD60_FW_NO_EOF, 0, NULL);
        hd60_firmware_free(out);
        return -1;
    }
    hd60_sha256_init(&sha);
    hd60_sha256_update(&sha, bytes, len);
    hd60_sha256_final(&sha, digest);
    hd60_sha256_hex(digest, out->sha256);
    return 0;
}

int hd60_firmware_load(const char *path, hd60_firmware *out,
                       hd60_fw_error_info *err)
{
    FILE *file;
    uint8_t *bytes = NULL;
    size_t len = 0;
    size_t capacity = 0;
    int failed = 0;

    clear_error(err);
    file = fopen(path, "rb");
    if (file == NULL) {
        if (errno == ENOENT) {
            set_error(err, HD60_FW_MISSING, 0, path);
        } else {
            char detail[256];
            snprintf(detail, sizeof(detail), "%s: %s", path, strerror(errno));
            set_error(err, HD60_FW_IO, 0, detail);
        }
        return -1;
    }
    for (;;) {
        size_t n;
        if (len == capacity) {
            size_t new_capacity = capacity == 0 ? 65536 : capacity * 2;
            uint8_t *grown = realloc(bytes, new_capacity);
            if (grown == NULL) {
                failed = 1;
                errno = ENOMEM;
                break;
            }
            bytes = grown;
            capacity = new_capacity;
        }
        n = fread(bytes + len, 1, capacity - len, file);
        len += n;
        if (n == 0) {
            if (ferror(file)) {
                failed = 1;
            }
            break;
        }
    }
    fclose(file);
    if (failed) {
        char detail[256];
        snprintf(detail, sizeof(detail), "%s: %s", path,
                 errno == ENOMEM ? "out of memory" : strerror(errno));
        set_error(err, errno == ENOMEM ? HD60_FW_OUT_OF_MEMORY : HD60_FW_IO,
                  0, detail);
        free(bytes);
        return -1;
    }
    if (hd60_firmware_parse(bytes, len, out, err) != 0) {
        free(bytes);
        return -1;
    }
    free(bytes);
    return 0;
}

int hd60_firmware_is_tested(const hd60_firmware *fw)
{
    return strcmp(fw->sha256, HD60_TESTED_FIRMWARE_SHA256) == 0;
}

int hd60_firmware_extract_library(const uint8_t *lib, size_t lib_len,
                                  uint8_t **out_bytes, size_t *out_len,
                                  hd60_fw_error_info *err)
{
    size_t start;
    size_t offset;
    uint8_t *out = NULL;
    size_t len = 0;
    size_t capacity = 0;
    int found = 0;

    clear_error(err);
    *out_bytes = NULL;
    *out_len = 0;
    if (lib_len >= sizeof(FW_LIBRARY_FIRST)) {
        size_t i;
        for (i = 0; i + sizeof(FW_LIBRARY_FIRST) <= lib_len; i++) {
            if (memcmp(lib + i, FW_LIBRARY_FIRST, sizeof(FW_LIBRARY_FIRST)) == 0) {
                found = 1;
                start = i;
                break;
            }
        }
    }
    if (!found) {
        set_error(err, HD60_FW_NOT_IN_LIBRARY, 0, NULL);
        return -1;
    }

    offset = start;
    for (;;) {
        const uint8_t *rec;
        size_t data_len;
        size_t wire_start;
        uint8_t sum = 0;
        size_t i;

        if (offset > lib_len || lib_len - offset < FW_LIBRARY_RECORD) {
            set_error(err, HD60_FW_TRUNCATED, offset, NULL);
            free(out);
            return -1;
        }
        rec = lib + offset;
        data_len = rec[0];
        if (data_len > FW_MAX_DATA || rec[1] != 0) {
            set_error(err, HD60_FW_BAD_LENGTH, offset, NULL);
            free(out);
            return -1;
        }
        if (len + 4 + data_len + 1 > capacity) {
            size_t new_capacity = capacity == 0 ? 65536 : capacity * 2;
            uint8_t *grown;
            while (new_capacity < len + 4 + data_len + 1) {
                new_capacity *= 2;
            }
            grown = realloc(out, new_capacity);
            if (grown == NULL) {
                set_error(err, HD60_FW_OUT_OF_MEMORY, 0, NULL);
                free(out);
                return -1;
            }
            out = grown;
            capacity = new_capacity;
        }
        wire_start = len;
        out[len++] = rec[0];
        out[len++] = rec[3];
        out[len++] = rec[2];
        out[len++] = rec[4];
        for (i = 0; i < data_len; i++) {
            out[len++] = rec[5 + i];
        }
        out[len++] = rec[21];
        for (i = wire_start; i < len; i++) {
            sum = (uint8_t)(sum + out[i]);
        }
        if (sum != 0) {
            set_error(err, HD60_FW_BAD_CHECKSUM, offset, NULL);
            free(out);
            return -1;
        }
        if (rec[4] == FW_TYPE_EOF) {
            *out_bytes = out;
            *out_len = len;
            return 0;
        }
        offset += FW_LIBRARY_RECORD;
    }
}
