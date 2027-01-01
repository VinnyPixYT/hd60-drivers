#include "transport.h"

#include <stdio.h>
#include <string.h>

void hd60_usb_error_clear(hd60_usb_error *err)
{
    memset(err, 0, sizeof(*err));
}

void hd60_usb_error_set(hd60_usb_error *err, hd60_usb_status status,
                        int libusb_code, const char *detail)
{
    if (err == NULL) {
        return;
    }
    err->status = status;
    err->libusb_code = libusb_code;
    err->detail[0] = '\0';
    if (detail != NULL) {
        snprintf(err->detail, sizeof(err->detail), "%s", detail);
    }
}

void hd60_usb_error_text(const hd60_usb_error *err, char *buf, size_t len)
{
    if (err == NULL) {
        snprintf(buf, len, "unknown USB error");
        return;
    }
    if (err->detail[0] != '\0') {
        snprintf(buf, len, "%s", err->detail);
        return;
    }
    switch (err->status) {
    case HD60_USB_STALL:
        snprintf(buf, len, "endpoint stalled");
        break;
    case HD60_USB_TIMEOUT:
        snprintf(buf, len, "transfer timed out");
        break;
    case HD60_USB_DISCONNECTED:
        snprintf(buf, len, "device disconnected");
        break;
    case HD60_USB_IO:
        snprintf(buf, len, "USB I/O error");
        break;
    default:
        snprintf(buf, len, "no error");
        break;
    }
}
