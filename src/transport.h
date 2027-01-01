#ifndef HD60_TRANSPORT_H
#define HD60_TRANSPORT_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    HD60_USB_OK = 0,
    HD60_USB_STALL,
    HD60_USB_TIMEOUT,
    HD60_USB_DISCONNECTED,
    HD60_USB_IO
} hd60_usb_status;

typedef struct {
    hd60_usb_status status;
    int libusb_code; /* LIBUSB_ERROR_* when from libusb, else 0 */
    char detail[160];
} hd60_usb_error;

/* Vendor control and bulk OUT transfers, as the HD60 needs them.
 * Every function returns 0 on success, -1 on failure with *err filled. */
typedef struct hd60_transport {
    void *ctx;
    int (*control_in)(void *ctx, uint8_t req, uint16_t value, uint16_t index,
                      uint16_t len, uint8_t *buf, uint16_t *got,
                      hd60_usb_error *err);
    int (*control_out)(void *ctx, uint8_t req, uint16_t value, uint16_t index,
                       const uint8_t *data, uint16_t len, hd60_usb_error *err);
    int (*bulk_out)(void *ctx, uint8_t ep, const uint8_t *data, int len,
                    hd60_usb_error *err);
} hd60_transport;

void hd60_usb_error_clear(hd60_usb_error *err);
void hd60_usb_error_set(hd60_usb_error *err, hd60_usb_status status,
                        int libusb_code, const char *detail);
void hd60_usb_error_text(const hd60_usb_error *err, char *buf, size_t len);

#endif
