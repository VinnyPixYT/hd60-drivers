#include "test.h"
#include "file_writer.h"
#include "platform.h"

#include <errno.h>

#define CHUNK_SIZE 16384u

static void wait_for_written(hd60_file_writer *writer, uint64_t wanted)
{
    unsigned spins = 0;

    for (;;) {
        hd60_writer_stats stats;

        hd60_writer_get_stats(writer, &stats);
        if (stats.bytes_written >= wanted) {
            CHECK(stats.bytes_written == wanted);
            return;
        }
        CHECK(writer != NULL);
        platform_sleep_ms(1);
        CHECK(++spins < 10000u);
    }
}

static void test_writer_drains_in_order(void)
{
    const size_t total = 512u * 1024u;
    uint8_t *input = malloc(total);
    uint8_t *output = malloc(total);
    FILE *file = tmpfile();
    hd60_file_writer *writer;
    hd60_writer_stats stats;
    size_t offset = 0;

    CHECK(input != NULL);
    CHECK(output != NULL);
    CHECK(file != NULL);
    for (offset = 0; offset < total; offset++) {
        input[offset] = (uint8_t)(offset * 31u + (offset >> 8));
    }
    writer = hd60_writer_start(file, 1024u * 1024u);
    CHECK(writer != NULL);
    for (offset = 0; offset < total; offset += CHUNK_SIZE) {
        CHECK(hd60_writer_write(writer, input + offset, CHUNK_SIZE) == 0);
    }
    CHECK(hd60_writer_finish(writer) == 0);
    hd60_writer_get_stats(writer, &stats);
    CHECK_U64_EQ(stats.bytes_written, total);
    CHECK_U64_EQ(stats.overflow_count, 0);
    CHECK_U64_EQ(stats.write_errors, 0);
    CHECK(stats.peak_buffer_bytes > 0);
    CHECK(stats.peak_buffer_bytes <= 1024u * 1024u);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    CHECK(fread(output, 1, total, file) == total);
    CHECK(memcmp(input, output, total) == 0);
    hd60_writer_destroy(writer);
    CHECK(fclose(file) == 0);
    free(output);
    free(input);
}

static void test_writer_wraps_ring(void)
{
    const size_t capacity = 1024u * 1024u;
    const size_t first_len = 900u * 1024u;
    const size_t second_len = 200u * 1024u;
    uint8_t *first = malloc(first_len);
    uint8_t *second = malloc(second_len);
    uint8_t *output = malloc(first_len + second_len);
    FILE *file = tmpfile();
    hd60_file_writer *writer;
    size_t i;

    CHECK(first != NULL && second != NULL && output != NULL && file != NULL);
    for (i = 0; i < first_len; i++) {
        first[i] = (uint8_t)(i * 7u + 3u);
    }
    for (i = 0; i < second_len; i++) {
        second[i] = (uint8_t)(i * 13u + 9u);
    }
    writer = hd60_writer_start(file, capacity);
    CHECK(writer != NULL);
    CHECK(hd60_writer_write(writer, first, first_len) == 0);
    wait_for_written(writer, first_len);
    CHECK(hd60_writer_write(writer, second, second_len) == 0);
    CHECK(hd60_writer_finish(writer) == 0);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    CHECK(fread(output, 1, first_len + second_len, file) == first_len + second_len);
    CHECK(memcmp(output, first, first_len) == 0);
    CHECK(memcmp(output + first_len, second, second_len) == 0);
    hd60_writer_destroy(writer);
    CHECK(fclose(file) == 0);
    free(output);
    free(second);
    free(first);
}

static void test_writer_reports_overflow(void)
{
    uint8_t first[100];
    uint8_t overflow[5000];
    uint8_t check[100];
    FILE *file = tmpfile();
    hd60_file_writer *writer;
    hd60_writer_stats stats;

    CHECK(file != NULL);
    memset(first, 0x5a, sizeof(first));
    memset(overflow, 0xa5, sizeof(overflow));
    writer = hd60_writer_start(file, 4096u);
    CHECK(writer != NULL);
    CHECK(hd60_writer_write(writer, first, sizeof(first)) == 0);
    CHECK(hd60_writer_write(writer, overflow, sizeof(overflow)) != 0);
    CHECK(errno == ENOBUFS);
    CHECK(hd60_writer_finish(writer) != 0);
    hd60_writer_get_stats(writer, &stats);
    CHECK_U64_EQ(stats.overflow_count, 1);
    CHECK_U64_EQ(stats.bytes_written, sizeof(first));
    CHECK(fseek(file, 0, SEEK_END) == 0);
    CHECK(ftell(file) == (long)sizeof(first));
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    CHECK(fread(check, 1, sizeof(check), file) == sizeof(check));
    CHECK(memcmp(check, first, sizeof(first)) == 0);
    hd60_writer_destroy(writer);
    CHECK(fclose(file) == 0);
}

static void test_writer_reports_write_error(void)
{
    FILE *file = fopen("/dev/full", "wb");
    uint8_t chunk[CHUNK_SIZE];
    hd60_file_writer *writer;
    hd60_writer_stats stats;

    if (file == NULL) {
        return;
    }
    memset(chunk, 0x3c, sizeof(chunk));
    writer = hd60_writer_start(file, 1024u * 1024u);
    CHECK(writer != NULL);
    CHECK(hd60_writer_write(writer, chunk, sizeof(chunk)) == 0);
    CHECK(hd60_writer_finish(writer) != 0);
    hd60_writer_get_stats(writer, &stats);
    CHECK(stats.write_errors > 0);
    CHECK(stats.last_errno != 0);
    hd60_writer_destroy(writer);
    (void)fclose(file);
}

void test_writer(void)
{
    test_writer_drains_in_order();
    test_writer_wraps_ring();
    test_writer_reports_overflow();
    test_writer_reports_write_error();
}
