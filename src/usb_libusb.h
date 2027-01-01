#ifndef HD60_USB_LIBUSB_H
#define HD60_USB_LIBUSB_H

#include "device.h"
#include "session.h"
#include "transport.h"

#include <libusb.h>

/* libusb transport and async MPEG-TS stream for one HD60.
 * libusb is used directly so the same code can later target WinUSB. */
typedef struct {
    libusb_context *ctx;
    libusb_device_handle *handle;
    int claimed;
} hd60_libusb;

/* Enumerate 0fd9:005c, require high speed, open it and claim interface 0. */
int hd60_libusb_open(hd60_libusb *u, hd60_device_error *err);
void hd60_libusb_close(hd60_libusb *u);
void hd60_libusb_transport(hd60_libusb *u, hd60_transport *out);

/* Read-only detect report for the CLI. Return 0 on success. */
int hd60_usb_detect_report(void);

typedef struct hd60_libusb_stream hd60_libusb_stream;

typedef struct {
    uint64_t failed_transfers;
    uint64_t short_transfers;
    uint64_t max_event_gap_ms;
} hd60_libusb_stream_stats;

hd60_libusb_stream *hd60_libusb_stream_new(hd60_libusb *u);
void hd60_libusb_stream_free(hd60_libusb_stream *s);
void hd60_libusb_stream_source(hd60_libusb_stream *s, hd60_ts_source *out);
void hd60_libusb_stream_get_stats(const hd60_libusb_stream *s,
                                  hd60_libusb_stream_stats *out);

#endif
