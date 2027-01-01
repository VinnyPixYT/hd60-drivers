/* Portions derived from hd60-linux (MIT, Copyright (c) 2026 adorabledev).
 * See THIRD_PARTY/ for license texts. */
#ifndef HD60_SESSION_H
#define HD60_SESSION_H

#include "device.h"
#include "firmware.h"
#include "input.h"
#include "protocol.h"
#include "transport.h"

#include <signal.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const hd60_firmware *firmware;
    const hd60_input_format *input; /* initial setup; default 1080p */
    int auto_input;                  /* measure after setup and periodically while streaming */
    uint32_t input_recheck_ms;       /* 0 = default (2000 ms) */
    int has_bitrate;
    uint32_t bitrate_kbps;
    const hd60_param *extra_params;
    size_t extra_param_count;
    int verbose;
} hd60_session_config;

/* MPEG-TS byte source. next() returns 1 with a chunk, 0 on timeout, -1 on error. */
typedef struct hd60_ts_source {
    void *ctx;
    int (*next)(void *ctx, int timeout_ms, const uint8_t **data, size_t *len,
                hd60_usb_error *err);
    /* Optional: cancel pending transfers before the card shutdown sequence. */
    void (*stop)(void *ctx);
} hd60_ts_source;

/* Returns 0 to keep going, non-zero to close the session cleanly. */
typedef int (*hd60_sink_fn)(void *ctx, const uint8_t *data, size_t len);

typedef enum {
    HD60_SESSION_STOPPED = 0,
    HD60_SESSION_SINK_CLOSED
} hd60_session_end;

typedef struct {
    hd60_session_end end;
    int shutdown_attempted;
    int shutdown_acked;
} hd60_session_result;

/* The mode sequence and encoder settings used for a given input. */
int hd60_session_effective(const hd60_session_config *cfg,
                           const hd60_input_format *input,
                           const hd60_seq **seq,
                           hd60_encoder_settings *encoder);

/* Boots if needed, sets up, optionally detects the input, streams, shuts down. */
int hd60_session_run(hd60_device *dev, hd60_ts_source *src,
                     const hd60_session_config *cfg, hd60_sink_fn sink,
                     void *sink_ctx, volatile sig_atomic_t *stop,
                     hd60_session_result *result, hd60_device_error *err);

#endif
