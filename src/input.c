/* Portions derived from hd60-linux (MIT, Copyright (c) 2026 adorabledev);
 * receiver constants from elgato-gchd (MIT) via that project.
 * See THIRD_PARTY/ for license texts. */
#include "input.h"

#include "init_seq.h"

#include <string.h>

const hd60_input_format hd60_inputs[] = {
    {"1080p", 1920, 1080, 2200, 1125, 192, 41},
    {"720p60", 1280, 720, 1650, 750, 260, 25},
    {"720p50", 1280, 720, 1980, 750, 260, 25},
    {"576p50", 720, 576, 864, 625, 132, 44},
};
const size_t hd60_inputs_count = sizeof(hd60_inputs) / sizeof(hd60_inputs[0]);

const hd60_input_format *hd60_input_find(const char *name)
{
    size_t i;

    for (i = 0; i < hd60_inputs_count; i++) {
        if (strcmp(hd60_inputs[i].name, name) == 0) {
            return &hd60_inputs[i];
        }
    }
    return NULL;
}

static int is_native(const hd60_input_format *input)
{
    return input == &hd60_inputs[0];
}

const char *hd60_input_output_mode(const hd60_input_format *input)
{
    return is_native(input) ? NULL : "720p60";
}

/* The value Elgato's 1080p sequence first writes to encoder parameter reg. */
static int elgato_value(uint16_t reg, uint32_t *value)
{
    size_t i;

    for (i = 0; i < hd60_init_1080p60.len; i++) {
        const hd60_op *op = &hd60_init_1080p60.ops[i];
        if (op->kind == HD60_OP_I2C_W && op->addr == HD60_I2C_ENCODER &&
            op->len == 8 && op->data[0] == 0xa9 && op->data[1] == 0x83) {
            uint16_t written = (uint16_t)(((uint16_t)op->data[2] << 8) | op->data[3]);
            if (written == reg) {
                *value = hd60_decode_param(op->data + 4);
                return 1;
            }
        }
    }
    return 0;
}

int hd60_input_add_overrides(const hd60_input_format *input,
                             hd60_encoder_settings *settings)
{
    const struct {
        uint16_t reg;
        uint16_t low;
    } set[8] = {
        {0xdd7b, input->width},
        {0xd37b, input->height},
        {0xbd7b, (uint16_t)(input->h_total - 1)},
        {0xb37b, input->v_total},
        {0xb17b, (uint16_t)(input->h_start - 1)},
        {0xb77b, (uint16_t)(input->v_start + 1)},
        {0xab7b, input->width},
        {0xa97b, input->height},
    };
    size_t i;

    if (is_native(input)) {
        return 0;
    }
    for (i = 0; i < sizeof(set) / sizeof(set[0]); i++) {
        uint32_t base = 0;
        uint32_t value;
        if (!elgato_value(set[i].reg, &base)) {
            return -1;
        }
        value = (base & 0xffff0000u) | set[i].low;
        if (hd60_encoder_settings_add_param(settings, set[i].reg, value) != 0) {
            return -1;
        }
    }
    return 0;
}

static int near(uint16_t value, uint16_t target)
{
    int diff = (int)value - (int)target;
    return diff <= 10 && diff >= -10;
}

const hd60_input_format *hd60_input_detect(uint16_t format, uint16_t rate)
{
    int fifty_hz = near(rate, 0xbb75) || near(rate, 0xbb74);
    int sixty_hz = near(rate, 0xba95);
    const char *name = NULL;

    if (near(rate, 0xad4d)) {
        return NULL; /* no signal */
    }
    if (near(format, 0xb6d7) && (fifty_hz || sixty_hz)) {
        name = "1080p";
    } else if (near(format, 0xb05c) && sixty_hz) {
        name = "720p60";
    } else if (near(format, 0xb05c) && fifty_hz) {
        name = "720p50";
    } else if (near(format, 0xb0c3) && fifty_hz) {
        name = "576p50";
    }
    return name != NULL ? hd60_input_find(name) : NULL;
}
