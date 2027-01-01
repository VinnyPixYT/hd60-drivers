/* Sequence layout from hd60-macos (MIT, Copyright (c) 2026 Filipe Brito Ferreira)
 * via hd60-linux (MIT, Copyright (c) 2026 adorabledev).
 * See THIRD_PARTY/ for license texts. */
#ifndef HD60_INIT_SEQ_H
#define HD60_INIT_SEQ_H

#include <stddef.h>
#include <stdint.h>

/* One recorded USB operation replayed against the card.
 * The sequences come from hd60-macos/hd60-linux (MIT); see THIRD_PARTY/. */
typedef enum {
    HD60_OP_I2C_W = 0,
    HD60_OP_I2C_R,
    HD60_OP_I2C_POLL,
    HD60_OP_CTRL_OUT,
    HD60_OP_CTRL_IN
} hd60_op_kind;

typedef struct {
    uint8_t kind;
    uint8_t addr; /* I2C address, or vendor request number for CTRL_* */
    uint8_t len;  /* payload length, or read length for CTRL_IN */
    uint8_t data[16];
    uint8_t mask;  /* POLL: bits to compare */
    uint8_t expect; /* POLL: expected value of (read & mask) */
    uint16_t value; /* CTRL: wValue */
    uint16_t index; /* CTRL: wIndex */
} hd60_op;

typedef struct {
    const hd60_op *ops;
    size_t len;
} hd60_seq;

extern const hd60_seq hd60_stop_seq;
extern const hd60_seq hd60_init_1080p60;
extern const hd60_seq hd60_init_720p60;

#endif
