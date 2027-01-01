#include "usb_libusb.h"

#include "platform.h"
#include "protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#define USB_TIMEOUT_MS 1000u
#define TS_TRANSFERS 64
#define TS_TRANSFER_LEN (16u * 1024u)

static hd60_usb_status map_libusb_status(int code)
{
    switch (code) {
    case LIBUSB_ERROR_TIMEOUT:
        return HD60_USB_TIMEOUT;
    case LIBUSB_ERROR_PIPE:
        return HD60_USB_STALL;
    case LIBUSB_ERROR_NO_DEVICE:
        return HD60_USB_DISCONNECTED;
    default:
        return HD60_USB_IO;
    }
}

static const char *libusb_name(int code)
{
    const char *name = libusb_error_name(code);
    return name != NULL ? name : "unknown libusb error";
}

static void set_usb_failure(hd60_usb_error *err, int code, const char *what)
{
    char detail[160];

    snprintf(detail, sizeof(detail), "%s (%s)", what, libusb_name(code));
    hd60_usb_error_set(err, map_libusb_status(code), code, detail);
}

static int control_in_cb(void *ctx, uint8_t req, uint16_t value, uint16_t index,
                         uint16_t len, uint8_t *buf, uint16_t *got,
                         hd60_usb_error *err)
{
    hd60_libusb *u = ctx;
    int r = libusb_control_transfer(u->handle,
                                    LIBUSB_ENDPOINT_IN | LIBUSB_REQUEST_TYPE_VENDOR |
                                        LIBUSB_RECIPIENT_DEVICE,
                                    req, value, index, buf, len, USB_TIMEOUT_MS);

    if (r < 0) {
        char what[64];
        snprintf(what, sizeof(what), "control IN request 0x%02x failed", req);
        set_usb_failure(err, r, what);
        return -1;
    }
    *got = (uint16_t)r;
    return 0;
}

static int control_out_cb(void *ctx, uint8_t req, uint16_t value, uint16_t index,
                          const uint8_t *data, uint16_t len, hd60_usb_error *err)
{
    hd60_libusb *u = ctx;
    int r = libusb_control_transfer(u->handle,
                                    LIBUSB_ENDPOINT_OUT | LIBUSB_REQUEST_TYPE_VENDOR |
                                        LIBUSB_RECIPIENT_DEVICE,
                                    req, value, index, (unsigned char *)data, len,
                                    USB_TIMEOUT_MS);

    if (r < 0) {
        char what[64];
        snprintf(what, sizeof(what), "control OUT request 0x%02x failed", req);
        set_usb_failure(err, r, what);
        return -1;
    }
    if (r != (int)len) {
        char detail[160];
        snprintf(detail, sizeof(detail),
                 "short control OUT request 0x%02x (%d of %u bytes)", req, r,
                 (unsigned)len);
        hd60_usb_error_set(err, HD60_USB_IO, 0, detail);
        return -1;
    }
    return 0;
}

static int bulk_out_cb(void *ctx, uint8_t ep, const uint8_t *data, int len,
                       hd60_usb_error *err)
{
    hd60_libusb *u = ctx;
    int transferred = 0;
    int r = libusb_bulk_transfer(u->handle, ep, (unsigned char *)data, len,
                                 &transferred, USB_TIMEOUT_MS);

    if (r < 0) {
        char what[64];
        snprintf(what, sizeof(what), "bulk OUT endpoint 0x%02x failed", ep);
        set_usb_failure(err, r, what);
        return -1;
    }
    if (transferred != len) {
        char detail[160];
        snprintf(detail, sizeof(detail),
                 "short bulk OUT on endpoint 0x%02x (%d of %d bytes)", ep,
                 transferred, len);
        hd60_usb_error_set(err, HD60_USB_IO, 0, detail);
        return -1;
    }
    return 0;
}

void hd60_libusb_transport(hd60_libusb *u, hd60_transport *out)
{
    out->ctx = u;
    out->control_in = control_in_cb;
    out->control_out = control_out_cb;
    out->bulk_out = bulk_out_cb;
}

static void open_failure(hd60_device_error *err, hd60_dev_error_kind kind,
                         const char *what, int code)
{
    char detail[200];

    snprintf(detail, sizeof(detail), "%s (%s)", what, libusb_name(code));
    hd60_device_error_set(err, kind, -1, detail);
}

int hd60_libusb_open(hd60_libusb *u, hd60_device_error *err)
{
    libusb_device **list = NULL;
    libusb_device *found = NULL;
    ssize_t count;
    ssize_t i;
    int rc;

    memset(u, 0, sizeof(*u));
    hd60_device_error_clear(err);
    rc = libusb_init(&u->ctx);
    if (rc < 0) {
        open_failure(err, HD60_DEV_IO, "libusb_init failed", rc);
        u->ctx = NULL;
        return -1;
    }
    count = libusb_get_device_list(u->ctx, &list);
    if (count < 0) {
        open_failure(err, HD60_DEV_IO, "libusb_get_device_list failed", (int)count);
        hd60_libusb_close(u);
        return -1;
    }
    for (i = 0; i < count; i++) {
        struct libusb_device_descriptor desc;
        if (libusb_get_device_descriptor(list[i], &desc) == 0 &&
            desc.idVendor == HD60_VID && desc.idProduct == HD60_PID) {
            found = list[i];
            libusb_ref_device(found);
            break;
        }
    }
    libusb_free_device_list(list, 1);
    if (found == NULL) {
        hd60_device_error_set(err, HD60_DEV_NOT_FOUND, -1, NULL);
        hd60_libusb_close(u);
        return -1;
    }
    if (libusb_get_device_speed(found) != LIBUSB_SPEED_HIGH) {
        hd60_device_error_set(err, HD60_DEV_FULL_SPEED, -1,
                              "libusb reports the HD60 is not at high speed");
        libusb_unref_device(found);
        hd60_libusb_close(u);
        return -1;
    }
    rc = libusb_open(found, &u->handle);
    libusb_unref_device(found);
    if (rc < 0) {
        if (rc == LIBUSB_ERROR_ACCESS) {
            open_failure(err, HD60_DEV_ACCESS, "libusb_open failed", rc);
        } else if (rc == LIBUSB_ERROR_BUSY) {
            open_failure(err, HD60_DEV_BUSY, "libusb_open failed", rc);
        } else if (rc == LIBUSB_ERROR_NO_DEVICE) {
            hd60_device_error_set(err, HD60_DEV_NOT_FOUND, -1, NULL);
        } else {
            open_failure(err, HD60_DEV_IO, "libusb_open failed", rc);
        }
        u->handle = NULL;
        hd60_libusb_close(u);
        return -1;
    }
#if defined(LIBUSB_API_VERSION) && LIBUSB_API_VERSION >= 0x01000102
    (void)libusb_set_auto_detach_kernel_driver(u->handle, 1);
#endif
    rc = libusb_claim_interface(u->handle, HD60_INTERFACE);
    if (rc < 0) {
        if (rc == LIBUSB_ERROR_ACCESS) {
            open_failure(err, HD60_DEV_ACCESS, "libusb_claim_interface failed", rc);
        } else if (rc == LIBUSB_ERROR_BUSY) {
            open_failure(err, HD60_DEV_BUSY, "libusb_claim_interface failed", rc);
        } else if (rc == LIBUSB_ERROR_NO_DEVICE) {
            hd60_device_error_set(err, HD60_DEV_NOT_FOUND, -1, NULL);
        } else {
            open_failure(err, HD60_DEV_IO, "libusb_claim_interface failed", rc);
        }
        hd60_libusb_close(u);
        return -1;
    }
    u->claimed = 1;
    return 0;
}

void hd60_libusb_close(hd60_libusb *u)
{
    if (u == NULL) {
        return;
    }
    if (u->handle != NULL) {
        if (u->claimed) {
            (void)libusb_release_interface(u->handle, HD60_INTERFACE);
            u->claimed = 0;
        }
        libusb_close(u->handle);
        u->handle = NULL;
    }
    if (u->ctx != NULL) {
        libusb_exit(u->ctx);
        u->ctx = NULL;
    }
}

/* ---- Read-only detect report ---- */

static const char *speed_text(int speed)
{
    switch (speed) {
    case LIBUSB_SPEED_LOW:
        return "low speed";
    case LIBUSB_SPEED_FULL:
        return "full speed";
    case LIBUSB_SPEED_HIGH:
        return "high speed";
    case LIBUSB_SPEED_SUPER:
        return "super speed";
    default:
        return "unknown speed";
    }
}

static const char *transfer_type_text(uint8_t attributes)
{
    switch (attributes & LIBUSB_TRANSFER_TYPE_MASK) {
    case LIBUSB_TRANSFER_TYPE_CONTROL:
        return "control";
    case LIBUSB_TRANSFER_TYPE_ISOCHRONOUS:
        return "isochronous";
    case LIBUSB_TRANSFER_TYPE_BULK:
        return "bulk";
    case LIBUSB_TRANSFER_TYPE_INTERRUPT:
        return "interrupt";
    default:
        return "unknown";
    }
}

static void print_endpoint(const struct libusb_endpoint_descriptor *ep)
{
    const char *dir = (ep->bEndpointAddress & LIBUSB_ENDPOINT_IN) ? "IN" : "OUT";
    printf("  endpoint 0x%02x (%s %s, max packet %u)\n",
           ep->bEndpointAddress, transfer_type_text(ep->bmAttributes), dir,
           (unsigned)ep->wMaxPacketSize);
}

int hd60_usb_detect_report(void)
{
    libusb_context *ctx = NULL;
    libusb_device **list = NULL;
    libusb_device *found = NULL;
    libusb_device_handle *handle = NULL;
    struct libusb_config_descriptor *config = NULL;
    struct libusb_device_descriptor desc;
    ssize_t count;
    ssize_t i;
    int rc;
    int failed = 0;
    int high_speed = 0;
    int have_interface0 = 0;
    int have_ep01 = 0;
    int have_ep82 = 0;

    rc = libusb_init(&ctx);
    if (rc < 0) {
        fprintf(stderr, "hd60: libusb_init failed (%s)\n", libusb_name(rc));
        return 1;
    }
    count = libusb_get_device_list(ctx, &list);
    if (count < 0) {
        fprintf(stderr, "hd60: libusb_get_device_list failed (%s)\n",
                libusb_name((int)count));
        libusb_exit(ctx);
        return 1;
    }
    for (i = 0; i < count; i++) {
        struct libusb_device_descriptor d;
        if (libusb_get_device_descriptor(list[i], &d) == 0 &&
            d.idVendor == HD60_VID && d.idProduct == HD60_PID) {
            found = list[i];
            break;
        }
    }
    if (found == NULL) {
        printf("no HD60 (0fd9:005c) found\n");
        libusb_free_device_list(list, 1);
        libusb_exit(ctx);
        return 1;
    }
    libusb_ref_device(found);
    libusb_free_device_list(list, 1);
    list = NULL;

    memset(&desc, 0, sizeof(desc));
    (void)libusb_get_device_descriptor(found, &desc);
    printf("found HD60 %04x:%04x at bus %u device %u\n",
           desc.idVendor, desc.idProduct,
           (unsigned)libusb_get_bus_number(found),
           (unsigned)libusb_get_device_address(found));
    {
        int speed = libusb_get_device_speed(found);
        printf("speed: %s\n", speed_text(speed));
        high_speed = speed == LIBUSB_SPEED_HIGH;
        if (!high_speed) {
            printf("warning: HD60 needs USB high speed; unplug it and plug it into a rear USB port\n");
            failed = 1;
        }
    }

    rc = libusb_get_active_config_descriptor(found, &config);
    if (rc < 0) {
        rc = libusb_get_config_descriptor(found, 0, &config);
    }
    if (rc < 0 || config == NULL) {
        printf("configuration: cannot read descriptors (%s)\n", libusb_name(rc));
        failed = 1;
    } else {
        unsigned j;
        printf("configuration: %u interface(s)\n", (unsigned)config->bNumInterfaces);
        for (j = 0; j < config->bNumInterfaces; j++) {
            const struct libusb_interface *iface = &config->interface[j];
            unsigned k;
            for (k = 0; k < (unsigned)iface->num_altsetting; k++) {
                const struct libusb_interface_descriptor *alt = &iface->altsetting[k];
                if (alt->bInterfaceNumber != HD60_INTERFACE) {
                    continue;
                }
                have_interface0 = 1;
                printf("interface %u: class 0x%02x subclass 0x%02x protocol 0x%02x, %u endpoint(s)\n",
                       (unsigned)alt->bInterfaceNumber, alt->bInterfaceClass,
                       alt->bInterfaceSubClass, alt->bInterfaceProtocol,
                       (unsigned)alt->bNumEndpoints);
                {
                    unsigned e;
                    for (e = 0; e < alt->bNumEndpoints; e++) {
                        const struct libusb_endpoint_descriptor *ep = &alt->endpoint[e];
                        print_endpoint(ep);
                        if (ep->bEndpointAddress == HD60_EP_FW_OUT) {
                            have_ep01 = 1;
                        }
                        if (ep->bEndpointAddress == HD60_EP_TS_IN) {
                            have_ep82 = 1;
                        }
                    }
                }
                break;
            }
        }
        if (!have_interface0) {
            printf("warning: interface 0 not found\n");
            failed = 1;
        }
        if (!have_ep01) {
            printf("warning: firmware bulk OUT endpoint 0x01 not found\n");
            failed = 1;
        }
        if (!have_ep82) {
            printf("warning: stream bulk IN endpoint 0x82 not found\n");
            failed = 1;
        }
    }

    rc = libusb_open(found, &handle);
    if (rc < 0) {
        printf("USB access: libusb_open failed (%s)\n", libusb_name(rc));
        if (rc == LIBUSB_ERROR_ACCESS) {
            printf("  %s\n", platform_access_hint());
        }
        failed = 1;
    } else {
#if defined(LIBUSB_API_VERSION) && LIBUSB_API_VERSION >= 0x01000102
        (void)libusb_set_auto_detach_kernel_driver(handle, 1);
#endif
        rc = libusb_claim_interface(handle, HD60_INTERFACE);
        if (rc < 0) {
            printf("USB access: cannot claim interface 0 (%s)\n", libusb_name(rc));
            failed = 1;
        } else {
            uint8_t id[4] = {0};
            int r = libusb_control_transfer(handle,
                                            LIBUSB_ENDPOINT_IN | LIBUSB_REQUEST_TYPE_VENDOR |
                                                LIBUSB_RECIPIENT_DEVICE,
                                            HD60_REQ_ID, HD60_REQ_ID_VALUE, 0, id,
                                            (uint16_t)sizeof(id), USB_TIMEOUT_MS);
            if (r == (int)sizeof(id)) {
                printf("bridge firmware: running (request 0x02 answered)\n");
            } else if (r == LIBUSB_ERROR_PIPE) {
                printf("bridge firmware: not running (request 0x02 stalled; capture will upload it)\n");
            } else if (r < 0) {
                printf("bridge firmware: query failed (%s)\n", libusb_name(r));
                failed = 1;
            } else {
                printf("bridge firmware: unexpected reply (%d bytes)\n", r);
                failed = 1;
            }
            (void)libusb_release_interface(handle, HD60_INTERFACE);
        }
        libusb_close(handle);
    }

    if (config != NULL) {
        libusb_free_config_descriptor(config);
    }
    libusb_unref_device(found);
    libusb_exit(ctx);
    return failed ? 1 : 0;
}

/* ---- Async MPEG-TS stream ---- */

struct hd60_libusb_stream {
    libusb_context *ctx;
    libusb_device_handle *handle;
    struct libusb_transfer *xfer[TS_TRANSFERS];
    uint8_t *buf[TS_TRANSFERS];
    int submitted[TS_TRANSFERS];
    int active;
    int started;
    int stopping;
    int failed;
    hd60_usb_error fail_err;
    int queue[TS_TRANSFERS];
    int q_head;
    int q_tail;
    int q_count;
    uint8_t out[TS_TRANSFER_LEN];
    uint64_t failed_transfers;
    uint64_t short_transfers;
    uint64_t max_event_gap_ms;
    uint64_t last_event_end_ms;
    int have_event_end;
};

static void LIBUSB_CALL ts_callback(struct libusb_transfer *t);

static void stream_set_failure(hd60_libusb_stream *s, hd60_usb_status status,
                               int code, const char *detail)
{
    if (s->failed) {
        return;
    }
    s->failed = 1;
    hd60_usb_error_set(&s->fail_err, status, code, detail);
}

static const char *transfer_status_name(enum libusb_transfer_status status)
{
    switch (status) {
    case LIBUSB_TRANSFER_COMPLETED:
        return "LIBUSB_TRANSFER_COMPLETED";
    case LIBUSB_TRANSFER_ERROR:
        return "LIBUSB_TRANSFER_ERROR";
    case LIBUSB_TRANSFER_TIMED_OUT:
        return "LIBUSB_TRANSFER_TIMED_OUT";
    case LIBUSB_TRANSFER_CANCELLED:
        return "LIBUSB_TRANSFER_CANCELLED";
    case LIBUSB_TRANSFER_STALL:
        return "LIBUSB_TRANSFER_STALL";
    case LIBUSB_TRANSFER_NO_DEVICE:
        return "LIBUSB_TRANSFER_NO_DEVICE";
    case LIBUSB_TRANSFER_OVERFLOW:
        return "LIBUSB_TRANSFER_OVERFLOW";
    default:
        return "LIBUSB_TRANSFER_UNKNOWN";
    }
}

static void LIBUSB_CALL ts_callback(struct libusb_transfer *t)
{
    hd60_libusb_stream *s = t->user_data;
    int idx = -1;
    int i;

    for (i = 0; i < TS_TRANSFERS; i++) {
        if (s->xfer[i] == t) {
            idx = i;
            break;
        }
    }
    if (idx < 0) {
        return;
    }
    if (s->submitted[idx]) {
        s->submitted[idx] = 0;
        if (s->active > 0) {
            s->active--;
        }
    }
    if (t->status == LIBUSB_TRANSFER_COMPLETED) {
        if ((int)t->actual_length < (int)TS_TRANSFER_LEN) {
            s->short_transfers++;
        }
        if (s->q_count >= TS_TRANSFERS) {
            s->failed_transfers++;
            stream_set_failure(s, HD60_USB_IO, 0,
                               "bulk IN completion queue overflow");
            return;
        }
        s->queue[s->q_tail] = idx;
        s->q_tail = (s->q_tail + 1) % TS_TRANSFERS;
        s->q_count++;
    } else if (t->status == LIBUSB_TRANSFER_CANCELLED) {
        /* Expected during shutdown. */
    } else {
        hd60_usb_status us = HD60_USB_IO;
        int code = 0;
        char detail[160];

        s->failed_transfers++;
        if (t->status == LIBUSB_TRANSFER_STALL) {
            us = HD60_USB_STALL;
            code = LIBUSB_ERROR_PIPE;
        } else if (t->status == LIBUSB_TRANSFER_NO_DEVICE) {
            us = HD60_USB_DISCONNECTED;
            code = LIBUSB_ERROR_NO_DEVICE;
        } else if (t->status == LIBUSB_TRANSFER_TIMED_OUT) {
            us = HD60_USB_TIMEOUT;
            code = LIBUSB_ERROR_TIMEOUT;
        }
        snprintf(detail, sizeof(detail), "bulk IN transfer failed (%s)",
                 transfer_status_name(t->status));
        stream_set_failure(s, us, code, detail);
    }
}

hd60_libusb_stream *hd60_libusb_stream_new(hd60_libusb *u)
{
    hd60_libusb_stream *s = calloc(1, sizeof(*s));
    int i;

    if (s == NULL) {
        return NULL;
    }
    s->ctx = u->ctx;
    s->handle = u->handle;
    for (i = 0; i < TS_TRANSFERS; i++) {
        s->xfer[i] = libusb_alloc_transfer(0);
        s->buf[i] = malloc(TS_TRANSFER_LEN);
        if (s->xfer[i] == NULL || s->buf[i] == NULL) {
            int j;
            for (j = 0; j < TS_TRANSFERS; j++) {
                if (s->xfer[j] != NULL) {
                    libusb_free_transfer(s->xfer[j]);
                }
                free(s->buf[j]);
            }
            free(s);
            return NULL;
        }
        libusb_fill_bulk_transfer(s->xfer[i], s->handle, HD60_EP_TS_IN,
                                  s->buf[i], TS_TRANSFER_LEN, ts_callback, s, 0);
    }
    return s;
}

static int stream_submit_slot(hd60_libusb_stream *s, int idx)
{
    int rc = libusb_submit_transfer(s->xfer[idx]);

    if (rc < 0) {
        char detail[160];
        snprintf(detail, sizeof(detail), "bulk IN submit failed (%s)",
                 libusb_name(rc));
        stream_set_failure(s, map_libusb_status(rc), rc, detail);
        return -1;
    }
    s->submitted[idx] = 1;
    s->active++;
    return 0;
}

static void event_handling_started(hd60_libusb_stream *s)
{
    uint64_t now = platform_now_ms();

    if (s->have_event_end) {
        uint64_t gap = now >= s->last_event_end_ms ? now - s->last_event_end_ms : 0;

        if (gap > s->max_event_gap_ms) {
            s->max_event_gap_ms = gap;
        }
    }
}

static void event_handling_finished(hd60_libusb_stream *s)
{
    s->last_event_end_ms = platform_now_ms();
    s->have_event_end = 1;
}

static void stream_cancel(hd60_libusb_stream *s)
{
    uint64_t deadline;
    int i;

    if (!s->started) {
        s->q_head = 0;
        s->q_tail = 0;
        s->q_count = 0;
        return;
    }
    for (i = 0; i < TS_TRANSFERS; i++) {
        if (s->submitted[i]) {
            (void)libusb_cancel_transfer(s->xfer[i]);
        }
    }
    deadline = platform_now_ms() + 5000u;
    while (s->active > 0) {
        struct timeval tv;
        int completed = 0;
        int rc;

        if (platform_now_ms() >= deadline) {
            break;
        }
        tv.tv_sec = 0;
        tv.tv_usec = 10000;
        /* Do not update max_event_gap_ms here: cancelling transfer slots at
         * shutdown can be slow and is not streaming event-loop starvation. */
        rc = libusb_handle_events_timeout_completed(s->ctx, &tv, &completed);
        if (rc < 0 && rc != LIBUSB_ERROR_INTERRUPTED) {
            break;
        }
    }
    if (s->active > 0) {
        /* Cancellation did not complete; do not resubmit or reuse buffers. */
        s->stopping = 1;
        return;
    }
    for (i = 0; i < TS_TRANSFERS; i++) {
        s->submitted[i] = 0;
    }
    s->q_head = 0;
    s->q_tail = 0;
    s->q_count = 0;
    s->started = 0;
    s->stopping = 0;
}

void hd60_libusb_stream_free(hd60_libusb_stream *s)
{
    int i;

    if (s == NULL) {
        return;
    }
    stream_cancel(s);
    if (s->active > 0) {
        /* Cancellation did not complete; leaking is safer than freeing a buffer
         * libusb may still write to. The process is normally exiting. */
        return;
    }
    for (i = 0; i < TS_TRANSFERS; i++) {
        if (s->xfer[i] != NULL) {
            libusb_free_transfer(s->xfer[i]);
        }
        free(s->buf[i]);
    }
    free(s);
}

static int stream_next(hd60_libusb_stream *s, int timeout_ms,
                       const uint8_t **data, size_t *len, hd60_usb_error *err)
{
    uint64_t deadline;
    int polled = 0;

    if (data != NULL) {
        *data = NULL;
    }
    if (len != NULL) {
        *len = 0;
    }
    if (s->failed) {
        if (err != NULL) {
            *err = s->fail_err;
        }
        return -1;
    }
    if (s->stopping) {
        return 0;
    }
    if (!s->started) {
        int i;
        s->started = 1;
        for (i = 0; i < TS_TRANSFERS; i++) {
            if (stream_submit_slot(s, i) != 0) {
                if (err != NULL) {
                    *err = s->fail_err;
                }
                return -1;
            }
        }
    }
    if (timeout_ms < 0) {
        timeout_ms = 0;
    }
    deadline = platform_now_ms() + (uint64_t)timeout_ms;

    for (;;) {
        if (s->q_count > 0) {
            int idx = s->queue[s->q_head];
            size_t n;
            int submit_ok;

            s->q_head = (s->q_head + 1) % TS_TRANSFERS;
            s->q_count--;
            n = (size_t)s->xfer[idx]->actual_length;
            if (n > TS_TRANSFER_LEN) {
                n = TS_TRANSFER_LEN;
            }
            if (n > 0) {
                memcpy(s->out, s->buf[idx], n);
            }
            submit_ok = stream_submit_slot(s, idx) == 0;
            if (n > 0) {
                if (data != NULL) {
                    *data = s->out;
                }
                if (len != NULL) {
                    *len = n;
                }
                return 1;
            }
            if (!submit_ok) {
                if (err != NULL) {
                    *err = s->fail_err;
                }
                return -1;
            }
            continue;
        }
        if (s->failed) {
            if (err != NULL) {
                *err = s->fail_err;
            }
            return -1;
        }
        if (s->stopping) {
            return 0;
        }
        {
            uint64_t now = platform_now_ms();
            uint64_t remaining = now < deadline ? deadline - now : 0;
            struct timeval tv;
            int completed = 0;
            int rc;

            if (polled && remaining == 0) {
                return 0;
            }
            tv.tv_sec = (time_t)(remaining / 1000u);
            tv.tv_usec = (long)((remaining % 1000u) * 1000u);
            event_handling_started(s);
            rc = libusb_handle_events_timeout_completed(s->ctx, &tv, &completed);
            event_handling_finished(s);
            polled = 1;
            if (rc == LIBUSB_ERROR_INTERRUPTED) {
                /* A signal arrived: return so the caller can observe its stop flag. */
                return 0;
            }
            if (rc < 0) {
                char detail[160];
                snprintf(detail, sizeof(detail), "libusb_handle_events failed (%s)",
                         libusb_name(rc));
                stream_set_failure(s, map_libusb_status(rc), rc, detail);
                if (err != NULL) {
                    *err = s->fail_err;
                }
                return -1;
            }
        }
    }
}

static int stream_next_cb(void *ctx, int timeout_ms, const uint8_t **data,
                          size_t *len, hd60_usb_error *err)
{
    return stream_next((hd60_libusb_stream *)ctx, timeout_ms, data, len, err);
}

static void stream_stop_cb(void *ctx)
{
    stream_cancel((hd60_libusb_stream *)ctx);
}

void hd60_libusb_stream_source(hd60_libusb_stream *s, hd60_ts_source *out)
{
    out->ctx = s;
    out->next = stream_next_cb;
    out->stop = stream_stop_cb;
}

void hd60_libusb_stream_get_stats(const hd60_libusb_stream *s,
                                  hd60_libusb_stream_stats *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (s == NULL) {
        return;
    }
    out->failed_transfers = s->failed_transfers;
    out->short_transfers = s->short_transfers;
    out->max_event_gap_ms = s->max_event_gap_ms;
}
