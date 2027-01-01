/* Portions derived from hd60-linux (MIT, Copyright (c) 2026 adorabledev).
 * See THIRD_PARTY/ for license texts. */
#include "session.h"

#include "init_seq.h"
#include "platform.h"

#include <stdio.h>
#include <string.h>

#define SESSION_POLL_MS 100
#define SESSION_INPUT_RECHECK_MS 2000u

int hd60_session_effective(const hd60_session_config *cfg,
                           const hd60_input_format *input,
                           const hd60_seq **seq,
                           hd60_encoder_settings *encoder)
{
    const char *mode;
    size_t i;

    mode = hd60_input_output_mode(input);
    if (mode != NULL && strcmp(mode, "720p60") == 0) {
        *seq = &hd60_init_720p60;
    } else {
        *seq = &hd60_init_1080p60;
    }
    hd60_encoder_settings_init(encoder);
    if (cfg->has_bitrate) {
        encoder->has_bitrate = 1;
        encoder->bitrate_kbps = cfg->bitrate_kbps;
    }
    if (hd60_input_add_overrides(input, encoder) != 0) {
        return -1;
    }
    for (i = 0; i < cfg->extra_param_count; i++) {
        if (hd60_encoder_settings_add_param(encoder, cfg->extra_params[i].reg,
                                            cfg->extra_params[i].value) != 0) {
            return -1;
        }
    }
    return 0;
}

static int follow_input(hd60_device *dev, const hd60_session_config *cfg,
                        const hd60_input_format **current, hd60_ts_source *src,
                        volatile sig_atomic_t *stop, int *finished,
                        hd60_device_error *err)
{
    uint16_t format = 0;
    uint16_t rate = 0;
    const hd60_input_format *found;

    if (hd60_device_input_signature(dev, &format, &rate, err) != 0) {
        return -1;
    }
    found = hd60_input_detect(format, rate);
    if (found == NULL) {
        if (cfg->verbose) {
            fprintf(stderr,
                    "hd60: input not recognised (64:63=0x%04x, 66:65=0x%04x); keeping %s setup\n",
                    format, rate, (*current)->name);
        }
        *finished = 1;
        return 0;
    }
    if (cfg->verbose) {
        fprintf(stderr, "hd60: input detected: %s (64:63=0x%04x, 66:65=0x%04x)\n",
                found->name, format, rate);
    }
    if (found == *current) {
        *finished = 1;
        return 0;
    }
    if (cfg->verbose) {
        fprintf(stderr, "hd60: input is %s (set up for %s): reconfiguring\n",
                found->name, (*current)->name);
    }
    if (src != NULL && src->stop != NULL) {
        src->stop(src->ctx);
    }
    {
        int acked = 0;
        if (hd60_device_shutdown(dev, cfg->verbose, &acked, err) != 0) {
            return -1;
        }
    }
    *current = found;
    {
        const hd60_seq *seq = NULL;
        hd60_encoder_settings encoder;
        if (hd60_session_effective(cfg, found, &seq, &encoder) != 0) {
            hd60_device_error_set(err, HD60_DEV_CONFIG, -1,
                                  "cannot build encoder settings for input");
            return -1;
        }
        if (hd60_device_run(dev, seq, &encoder, stop, cfg->verbose, finished, err) != 0) {
            return -1;
        }
    }
    return 0;
}

int hd60_session_run(hd60_device *dev, hd60_ts_source *src,
                     const hd60_session_config *cfg, hd60_sink_fn sink,
                     void *sink_ctx, volatile sig_atomic_t *stop,
                     hd60_session_result *result, hd60_device_error *err)
{
    const hd60_input_format *current;
    const hd60_seq *seq = NULL;
    hd60_encoder_settings encoder;
    uint32_t recheck_ms;
    uint64_t last_check;
    int finished = 0;
    int booted = 0;
    hd60_session_end end = HD60_SESSION_STOPPED;

    hd60_device_error_clear(err);
    memset(result, 0, sizeof(*result));

    if (hd60_device_is_booted(dev, &booted, err) != 0) {
        return -1;
    }
    if (booted) {
        if (cfg->verbose) {
            fprintf(stderr, "hd60: card firmware already running; skipping upload\n");
        }
    } else {
        if (cfg->verbose) {
            fprintf(stderr, "hd60: uploading firmware (%zu records)\n",
                    cfg->firmware->count);
        }
        if (hd60_device_boot(dev, cfg->firmware, cfg->verbose, err) != 0) {
            return -1;
        }
    }

    current = cfg->input != NULL ? cfg->input : &hd60_inputs[0];
    if (hd60_session_effective(cfg, current, &seq, &encoder) != 0) {
        hd60_device_error_set(err, HD60_DEV_CONFIG, -1, "cannot build encoder settings");
        return -1;
    }
    if (hd60_device_run(dev, seq, &encoder, stop, cfg->verbose, &finished, err) != 0) {
        return -1;
    }
    if (finished && cfg->auto_input) {
        if (follow_input(dev, cfg, &current, src, stop, &finished, err) != 0) {
            return -1;
        }
    }
    recheck_ms = cfg->input_recheck_ms != 0 ? cfg->input_recheck_ms
                                            : SESSION_INPUT_RECHECK_MS;
    last_check = platform_now_ms();

    if (!finished || *stop != 0) {
        end = HD60_SESSION_STOPPED;
    } else {
        if (cfg->verbose) {
            fprintf(stderr, "hd60: streaming; press Ctrl+C to stop\n");
        }
        for (;;) {
            const uint8_t *data = NULL;
            size_t len = 0;
            hd60_usb_error usb;
            int rc;

            if (*stop != 0) {
                end = HD60_SESSION_STOPPED;
                break;
            }
            if (cfg->auto_input &&
                platform_now_ms() - last_check >= recheck_ms) {
                if (follow_input(dev, cfg, &current, src, stop, &finished,
                                 err) != 0) {
                    return -1;
                }
                last_check = platform_now_ms();
                if (!finished || *stop != 0) {
                    end = HD60_SESSION_STOPPED;
                    break;
                }
            }
            hd60_usb_error_clear(&usb);
            rc = src->next(src->ctx, SESSION_POLL_MS, &data, &len, &usb);
            if (rc < 0) {
                hd60_device_error_set(err, HD60_DEV_USB, -1, NULL);
                err->usb = usb;
                return -1;
            }
            if (rc == 0) {
                continue;
            }
            if (sink(sink_ctx, data, len) != 0) {
                end = HD60_SESSION_SINK_CLOSED;
                break;
            }
        }
    }

    /* Stop bulk IN transfers before sending control requests to shut the card down. */
    if (src != NULL && src->stop != NULL) {
        src->stop(src->ctx);
    }
    {
        hd60_device_error shutdown_err;
        int acked = 0;
        result->shutdown_attempted = 1;
        if (hd60_device_shutdown(dev, cfg->verbose, &acked, &shutdown_err) != 0) {
            char buf[320];
            hd60_device_error_text(&shutdown_err, buf, sizeof(buf));
            fprintf(stderr, "hd60: card shutdown failed: %s\n", buf);
        } else {
            result->shutdown_acked = acked;
        }
    }
    result->end = end;
    return 0;
}
