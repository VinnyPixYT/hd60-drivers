#include "file_writer.h"

#include "platform.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

struct hd60_file_writer {
    FILE *file;
    uint8_t *buffer;
    size_t capacity;
    size_t head;
    size_t tail;
    size_t used;
    int finishing;
    int finished;
    int producer_error;
    int writer_error;
    platform_mutex *mutex;
    platform_cond *cond;
    platform_thread *thread;
    hd60_writer_stats stats;
};

static void writer_thread(void *arg)
{
    hd60_file_writer *writer = arg;

    for (;;) {
        size_t chunk;
        size_t written;
        uint64_t start_ms;
        uint64_t elapsed_ms;
        int flush_rc = 0;
        int flush_errno = 0;

        platform_mutex_lock(writer->mutex);
        while (writer->used == 0 && !writer->finishing) {
            platform_cond_wait(writer->cond, writer->mutex);
        }
        if (writer->used == 0 && writer->finishing) {
            platform_mutex_unlock(writer->mutex);
            start_ms = platform_now_ms();
            flush_rc = fflush(writer->file);
            flush_errno = errno;
            elapsed_ms = platform_now_ms() - start_ms;
            platform_mutex_lock(writer->mutex);
            if (elapsed_ms > writer->stats.max_write_ms) {
                writer->stats.max_write_ms = elapsed_ms;
            }
            if (flush_rc != 0) {
                writer->writer_error = 1;
                writer->stats.write_errors++;
                if (flush_errno != 0) {
                    writer->stats.last_errno = flush_errno;
                } else if (writer->stats.last_errno == 0) {
                    writer->stats.last_errno = EIO;
                }
            }
            writer->finished = 1;
            platform_cond_broadcast(writer->cond);
            platform_mutex_unlock(writer->mutex);
            return;
        }

        chunk = writer->used;
        if (chunk > writer->capacity - writer->head) {
            chunk = writer->capacity - writer->head;
        }
        platform_mutex_unlock(writer->mutex);

        start_ms = platform_now_ms();
        written = fwrite(writer->buffer + writer->head, 1, chunk, writer->file);
        {
            int write_errno = errno;
            elapsed_ms = platform_now_ms() - start_ms;
            platform_mutex_lock(writer->mutex);
            if (elapsed_ms > writer->stats.max_write_ms) {
                writer->stats.max_write_ms = elapsed_ms;
            }
            if (written != chunk) {
                writer->writer_error = 1;
                writer->stats.write_errors++;
                if (write_errno != 0) {
                    writer->stats.last_errno = write_errno;
                } else if (writer->stats.last_errno == 0) {
                    writer->stats.last_errno = EIO;
                }
                writer->finished = 1;
                platform_cond_broadcast(writer->cond);
                platform_mutex_unlock(writer->mutex);
                return;
            }
        }
        writer->head = (writer->head + chunk) % writer->capacity;
        writer->used -= chunk;
        writer->stats.bytes_written += (uint64_t)chunk;
        platform_cond_broadcast(writer->cond);
        platform_mutex_unlock(writer->mutex);
    }
}

hd60_file_writer *hd60_writer_start(FILE *file, size_t capacity_bytes)
{
    hd60_file_writer *writer;

    if (file == NULL || capacity_bytes == 0) {
        errno = EINVAL;
        return NULL;
    }
    writer = calloc(1, sizeof(*writer));
    if (writer == NULL) {
        return NULL;
    }
    writer->buffer = malloc(capacity_bytes);
    if (writer->buffer == NULL) {
        free(writer);
        return NULL;
    }
    writer->file = file;
    writer->capacity = capacity_bytes;
    writer->mutex = platform_mutex_create();
    writer->cond = platform_cond_create();
    if (writer->mutex == NULL || writer->cond == NULL) {
        platform_mutex_destroy(writer->mutex);
        platform_cond_destroy(writer->cond);
        free(writer->buffer);
        free(writer);
        errno = ENOMEM;
        return NULL;
    }
    if (platform_thread_start(&writer->thread, writer_thread, writer) != 0) {
        int saved_errno = errno;
        platform_mutex_destroy(writer->mutex);
        platform_cond_destroy(writer->cond);
        free(writer->buffer);
        free(writer);
        errno = saved_errno;
        return NULL;
    }
    return writer;
}

int hd60_writer_write(hd60_file_writer *writer, const uint8_t *data, size_t len)
{
    size_t first;

    if (writer == NULL || (data == NULL && len != 0)) {
        errno = EINVAL;
        return -1;
    }
    if (len == 0) {
        return 0;
    }

    platform_mutex_lock(writer->mutex);
    if (writer->finishing || writer->producer_error || writer->writer_error) {
        platform_mutex_unlock(writer->mutex);
        return -1;
    }
    if (len > writer->capacity - writer->used) {
        /* Never discard data silently: report the overflow and stop the sink. */
        writer->stats.overflow_count++;
        writer->producer_error = 1;
        platform_mutex_unlock(writer->mutex);
        errno = ENOBUFS;
        return -1;
    }

    first = writer->capacity - writer->tail;
    if (first > len) {
        first = len;
    }
    memcpy(writer->buffer + writer->tail, data, first);
    if (len > first) {
        memcpy(writer->buffer, data + first, len - first);
    }
    writer->tail = (writer->tail + len) % writer->capacity;
    writer->used += len;
    if ((uint64_t)writer->used > writer->stats.peak_buffer_bytes) {
        writer->stats.peak_buffer_bytes = (uint64_t)writer->used;
    }
    platform_cond_signal(writer->cond);
    platform_mutex_unlock(writer->mutex);
    return 0;
}

int hd60_writer_finish(hd60_file_writer *writer)
{
    int result;

    if (writer == NULL) {
        return -1;
    }
    platform_mutex_lock(writer->mutex);
    writer->finishing = 1;
    platform_cond_broadcast(writer->cond);
    platform_mutex_unlock(writer->mutex);

    if (writer->thread != NULL) {
        platform_thread_join(writer->thread);
        writer->thread = NULL;
    }

    platform_mutex_lock(writer->mutex);
    result = (writer->producer_error || writer->writer_error ||
              !writer->finished) ? -1 : 0;
    platform_mutex_unlock(writer->mutex);
    return result;
}

void hd60_writer_destroy(hd60_file_writer *writer)
{
    if (writer == NULL) {
        return;
    }
    if (writer->thread != NULL) {
        (void)hd60_writer_finish(writer);
    }
    platform_mutex_destroy(writer->mutex);
    platform_cond_destroy(writer->cond);
    free(writer->buffer);
    free(writer);
}

void hd60_writer_get_stats(const hd60_file_writer *writer, hd60_writer_stats *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (writer == NULL) {
        return;
    }
    platform_mutex_lock((platform_mutex *)writer->mutex);
    *out = writer->stats;
    platform_mutex_unlock((platform_mutex *)writer->mutex);
}
