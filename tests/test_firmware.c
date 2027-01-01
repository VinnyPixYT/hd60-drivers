#include "test.h"
#include "firmware.h"

static const uint8_t MINIMAL[] = {
    0x02, 0x00, 0x00, 0x04, 0x70, 0x00, 0x8a,
    0x00, 0x00, 0x00, 0x01, 0xff,
};

static void test_parse(void)
{
    hd60_firmware fw;
    hd60_fw_error_info err;

    CHECK(hd60_firmware_parse(MINIMAL, sizeof(MINIMAL), &fw, &err) == 0);
    CHECK(fw.count == 2);
    CHECK(fw.records[0].len == 7);
    CHECK(fw.records[1].len == 5);
    CHECK(fw.records[1].bytes[3] == 0x01);
    CHECK(strlen(fw.sha256) == 64);
    CHECK(hd60_firmware_is_tested(&fw) == 0);
    hd60_firmware_free(&fw);
}

static void test_rejections(void)
{
    hd60_firmware fw;
    hd60_fw_error_info err;
    uint8_t bad[sizeof(MINIMAL)];
    static const uint8_t oversized[] = {0x11, 0x00, 0x00, 0x00};

    memcpy(bad, MINIMAL, sizeof(bad));
    bad[6] ^= 0x01;
    CHECK(hd60_firmware_parse(bad, sizeof(bad), &fw, &err) == -1);
    CHECK(err.kind == HD60_FW_BAD_CHECKSUM && err.offset == 0);

    CHECK(hd60_firmware_parse(MINIMAL, sizeof(MINIMAL) - 1, &fw, &err) == -1);
    CHECK(err.kind == HD60_FW_TRUNCATED && err.offset == 7);

    CHECK(hd60_firmware_parse(oversized, sizeof(oversized), &fw, &err) == -1);
    CHECK(err.kind == HD60_FW_BAD_LENGTH && err.offset == 0);

    CHECK(hd60_firmware_parse(MINIMAL, 7, &fw, &err) == -1);
    CHECK(err.kind == HD60_FW_NO_EOF);

    CHECK(hd60_firmware_parse(MINIMAL, 0, &fw, &err) == -1);
    CHECK(err.kind == HD60_FW_NO_EOF);
}

static void test_missing_file(void)
{
    hd60_firmware fw;
    hd60_fw_error_info err;
    char msg[320];

    CHECK(hd60_firmware_load("/nonexistent/hd60-bridge.bin", &fw, &err) == -1);
    CHECK(err.kind == HD60_FW_MISSING);
    hd60_fw_error_message(&err, msg, sizeof(msg));
    CHECK(strstr(msg, "firmware not found") != NULL);
}

static void push_library_record(uint8_t *lib, size_t *pos, uint8_t len,
                                uint16_t addr, uint8_t type, const uint8_t *data)
{
    uint8_t *r = lib + *pos;
    uint8_t sum;
    size_t i;

    memset(r, 0, 22);
    r[0] = len;
    r[1] = 0;
    r[2] = (uint8_t)addr;
    r[3] = (uint8_t)(addr >> 8);
    r[4] = type;
    for (i = 0; i < len; i++) {
        r[5 + i] = data[i];
    }
    sum = (uint8_t)(r[0] + r[3] + r[2] + r[4]);
    for (i = 0; i < len; i++) {
        sum = (uint8_t)(sum + data[i]);
    }
    r[21] = (uint8_t)(0 - sum);
    *pos += 22;
}

static void test_extract_library(void)
{
    uint8_t lib[128];
    size_t pos = 0;
    const uint8_t first_data[] = {0x70, 0x00};
    const uint8_t second_data[] = {1, 2, 3, 4};
    const char header[] = "\xcf\xfa\xed\xfe synthetic mach-o header";
    uint8_t *wire = NULL;
    size_t wire_len = 0;
    hd60_fw_error_info err;
    hd60_firmware fw;

    memset(lib, 0, sizeof(lib));
    memcpy(lib, header, sizeof(header) - 1);
    pos = sizeof(header) - 1;
    push_library_record(lib, &pos, 2, 0x0000, 0x04, first_data);
    push_library_record(lib, &pos, 4, 0x1234, 0x00, second_data);
    push_library_record(lib, &pos, 0, 0x0000, 0x01, NULL);
    memcpy(lib + pos, "trailing data", 13);

    CHECK(hd60_firmware_extract_library(lib, sizeof(lib), &wire, &wire_len, &err) == 0);
    CHECK(wire != NULL);
    CHECK(wire_len == 7 + 9 + 5);
    CHECK(hd60_firmware_parse(wire, wire_len, &fw, &err) == 0);
    CHECK(fw.count == 3);
    CHECK(fw.records[0].bytes[0] == 0x02);
    CHECK(fw.records[0].bytes[1] == 0x00);
    CHECK(fw.records[0].bytes[2] == 0x00);
    CHECK(fw.records[0].bytes[3] == 0x04);
    CHECK(fw.records[0].bytes[4] == 0x70);
    CHECK(fw.records[0].bytes[5] == 0x00);
    CHECK(fw.records[1].bytes[0] == 0x04);
    CHECK(fw.records[1].bytes[1] == 0x12);
    CHECK(fw.records[1].bytes[2] == 0x34);
    CHECK(fw.records[1].bytes[3] == 0x00);
    CHECK(fw.records[1].bytes[4] == 1 && fw.records[1].bytes[7] == 4);
    CHECK(fw.records[2].bytes[0] == 0x00);
    CHECK(fw.records[2].bytes[3] == 0x01);
    CHECK(fw.records[2].bytes[4] == 0xff);
    hd60_firmware_free(&fw);
    free(wire);

    wire = NULL;
    CHECK(hd60_firmware_extract_library((const uint8_t *)"not a library", 13,
                                        &wire, &wire_len, &err) == -1);
    CHECK(err.kind == HD60_FW_NOT_IN_LIBRARY);
    CHECK(wire == NULL);
}

void test_firmware(void)
{
    test_parse();
    test_rejections();
    test_missing_file();
    test_extract_library();
}
