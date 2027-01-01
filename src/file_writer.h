#ifndef HD60_FILE_WRITER_H
#define HD60_FILE_WRITER_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* Capture-file writer thread and bounded ring buffer. */
#define HD60_WRITER_DEFAULT_BUFFER_BYTES (16u * 1024u * 1024u)

typedef struct hd60_file_writer hd60_file_writer;

typedef struct {
    uint64_t bytes_written;
    uint64_t max_write_ms;
    uint64_t peak_buffer_bytes;
    uint64_t overflow_count;
    uint64_t write_errors;
    int last_errno;
} hd60_writer_stats;

/* Starts a writer thread that drains queued bytes into file. Returns NULL on error. */
hd60_file_writer *hd60_writer_start(FILE *file, size_t capacity_bytes);

/* Queues data without dropping bytes. Returns 0 on success, -1 on buffer
 * overflow, writer error, or a prior error. On overflow no bytes are queued. */
int hd60_writer_write(hd60_file_writer *writer, const uint8_t *data, size_t len);

/* Stops accepting data, drains the queue, flushes the file and joins the
 * writer thread. Returns 0 only if all writes and the final flush succeeded. */
int hd60_writer_finish(hd60_file_writer *writer);

void hd60_writer_destroy(hd60_file_writer *writer);
void hd60_writer_get_stats(const hd60_file_writer *writer, hd60_writer_stats *out);

#endif
