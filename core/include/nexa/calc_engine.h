#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NEXA_CALC_OP_NONE = 0,
    NEXA_CALC_OP_ADD,
    NEXA_CALC_OP_SUB,
    NEXA_CALC_OP_MUL,
    NEXA_CALC_OP_DIV
} nexa_calc_op_t;

typedef struct {
    char display[24];
    char expr[64];
    double accumulator;
    nexa_calc_op_t pending_op;
    bool entering_new;
    bool has_accumulator;
    bool error;
} nexa_calc_t;

void nexa_calc_init(nexa_calc_t *c);
void nexa_calc_clear(nexa_calc_t *c);
void nexa_calc_input_digit(nexa_calc_t *c, char digit);
void nexa_calc_input_dot(nexa_calc_t *c);
void nexa_calc_backspace(nexa_calc_t *c);
void nexa_calc_toggle_sign(nexa_calc_t *c);
void nexa_calc_set_op(nexa_calc_t *c, nexa_calc_op_t op);
void nexa_calc_equals(nexa_calc_t *c);

#ifdef __cplusplus
}
#endif
