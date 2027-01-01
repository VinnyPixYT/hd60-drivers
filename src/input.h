/* Portions derived from hd60-linux (MIT, Copyright (c) 2026 adorabledev).
 * See THIRD_PARTY/ for license texts. */
#ifndef HD60_INPUT_H
#define HD60_INPUT_H

#include "protocol.h"

#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *name;
    uint16_t width;
    uint16_t height;
    uint16_t h_total;
    uint16_t v_total;
    uint16_t h_start; /* horizontal sync + back porch, in pixels */
    uint16_t v_start; /* vertical sync + back porch, in lines */
} hd60_input_format;

extern const hd60_input_format hd60_inputs[];
extern const size_t hd60_inputs_count;

const hd60_input_format *hd60_input_find(const char *name);

/* Output mode required by this input, or NULL for 1080p (any mode). */
const char *hd60_input_output_mode(const hd60_input_format *input);

/* Appends the encoder timing overrides (8 params) for this input. */
int hd60_input_add_overrides(const hd60_input_format *input,
                             hd60_encoder_settings *settings);

/* Receiver signature (64:63, 66:65) to a supported input, or NULL. */
const hd60_input_format *hd60_input_detect(uint16_t format, uint16_t rate);

#endif
