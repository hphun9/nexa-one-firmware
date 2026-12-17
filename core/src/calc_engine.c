#include "nexa/calc_engine.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CALC_MAX_INPUT_LEN 14

static const char *op_symbol(nexa_calc_op_t op) {
    switch (op) {
        case NEXA_CALC_OP_ADD: return "+";
        case NEXA_CALC_OP_SUB: return "-";
        case NEXA_CALC_OP_MUL: return "*";
        case NEXA_CALC_OP_DIV: return "/";
        default: return "";
    }
}

static void format_number(double val, char *out, size_t out_len) {
    if (!isfinite(val)) {
        snprintf(out, out_len, "ERR: OVERFLOW");
        return;
    }
    if (fabs(val) < 1e-12) {
        val = 0.0;
    }
    double abs_val = fabs(val);
    if (abs_val >= 1e12 || (abs_val > 0.0 && abs_val < 1e-7)) {
        snprintf(out, out_len, "%.6g", val);
        return;
    }
    char buf[32];
    snprintf(buf, sizeof(buf), "%.8f", val);
    char *dot = strchr(buf, '.');
    if (dot) {
        char *end = buf + strlen(buf) - 1;
        while (end > dot && *end == '0') {
            *end-- = '\0';
        }
        if (end == dot) {
            *end = '\0';
        }
    }
    snprintf(out, out_len, "%s", buf);
}

static bool apply_pending(nexa_calc_t *c, double rhs, double *out_res) {
    double res = rhs;
    switch (c->pending_op) {
        case NEXA_CALC_OP_ADD: res = c->accumulator + rhs; break;
        case NEXA_CALC_OP_SUB: res = c->accumulator - rhs; break;
        case NEXA_CALC_OP_MUL: res = c->accumulator * rhs; break;
        case NEXA_CALC_OP_DIV:
            if (fabs(rhs) < 1e-15) {
                return false;
            }
            res = c->accumulator / rhs;
            break;
        case NEXA_CALC_OP_NONE:
        default:
            res = rhs;
            break;
    }
    *out_res = res;
    return isfinite(res);
}

static void set_error(nexa_calc_t *c, const char *msg) {
    c->error = true;
    c->pending_op = NEXA_CALC_OP_NONE;
    c->has_accumulator = false;
    c->entering_new = true;
    snprintf(c->display, sizeof(c->display), "%s", msg);
}

void nexa_calc_init(nexa_calc_t *c) {
    nexa_calc_clear(c);
}

void nexa_calc_clear(nexa_calc_t *c) {
    if (!c) {
        return;
    }
    memset(c, 0, sizeof(*c));
    snprintf(c->display, sizeof(c->display), "0");
    c->entering_new = true;
}

void nexa_calc_input_digit(nexa_calc_t *c, char digit) {
    if (!c || digit < '0' || digit > '9') {
        return;
    }
    if (c->error) {
        nexa_calc_clear(c);
    }
    if (c->entering_new) {
        c->display[0] = digit;
        c->display[1] = '\0';
        c->entering_new = false;
        return;
    }
    if (strcmp(c->display, "0") == 0) {
        c->display[0] = digit;
        c->display[1] = '\0';
        return;
    }
    if (strcmp(c->display, "-0") == 0) {
        c->display[1] = digit;
        c->display[2] = '\0';
        return;
    }
    size_t len = strlen(c->display);
    if (len < CALC_MAX_INPUT_LEN) {
        c->display[len] = digit;
        c->display[len + 1] = '\0';
    }
}

void nexa_calc_input_dot(nexa_calc_t *c) {
    if (!c) {
        return;
    }
    if (c->error) {
        nexa_calc_clear(c);
    }
    if (c->entering_new) {
        snprintf(c->display, sizeof(c->display), "0.");
        c->entering_new = false;
        return;
    }
    if (strchr(c->display, '.') != NULL) {
        return;
    }
    size_t len = strlen(c->display);
    if (len + 1 < sizeof(c->display) && len < CALC_MAX_INPUT_LEN) {
        c->display[len] = '.';
        c->display[len + 1] = '\0';
    }
}

void nexa_calc_backspace(nexa_calc_t *c) {
    if (!c) {
        return;
    }
    if (c->error) {
        nexa_calc_clear(c);
        return;
    }
    if (c->entering_new) {
        return;
    }
    size_t len = strlen(c->display);
    if (len <= 1 || (len == 2 && c->display[0] == '-')) {
        snprintf(c->display, sizeof(c->display), "0");
        c->entering_new = true;
    } else {
        c->display[len - 1] = '\0';
    }
}

void nexa_calc_toggle_sign(nexa_calc_t *c) {
    if (!c || c->error) {
        return;
    }
    if (strcmp(c->display, "0") == 0) {
        return;
    }
    if (c->display[0] == '-') {
        memmove(c->display, c->display + 1, strlen(c->display));
    } else {
        size_t len = strlen(c->display);
        if (len + 1 < sizeof(c->display)) {
            memmove(c->display + 1, c->display, len + 1);
            c->display[0] = '-';
        }
    }
}

void nexa_calc_set_op(nexa_calc_t *c, nexa_calc_op_t op) {
    if (!c || op == NEXA_CALC_OP_NONE) {
        return;
    }
    if (c->error) {
        return;
    }
    double val = strtod(c->display, NULL);
    if (c->has_accumulator && !c->entering_new && c->pending_op != NEXA_CALC_OP_NONE) {
        double res = 0.0;
        if (!apply_pending(c, val, &res)) {
            set_error(c, (c->pending_op == NEXA_CALC_OP_DIV && fabs(val) < 1e-15)
                             ? "ERR: DIV/0"
                             : "ERR: OVERFLOW");
            return;
        }
        c->accumulator = res;
        format_number(res, c->display, sizeof(c->display));
    } else {
        c->accumulator = val;
        c->has_accumulator = true;
    }
    c->pending_op = op;
    c->entering_new = true;
    char acc_buf[24];
    format_number(c->accumulator, acc_buf, sizeof(acc_buf));
    snprintf(c->expr, sizeof(c->expr), "%s %s", acc_buf, op_symbol(op));
}

void nexa_calc_equals(nexa_calc_t *c) {
    if (!c || c->error) {
        return;
    }
    if (!c->has_accumulator || c->pending_op == NEXA_CALC_OP_NONE) {
        return;
    }
    double rhs = strtod(c->display, NULL);
    double res = 0.0;
    char acc_buf[24];
    char rhs_buf[24];
    format_number(c->accumulator, acc_buf, sizeof(acc_buf));
    format_number(rhs, rhs_buf, sizeof(rhs_buf));
    snprintf(c->expr, sizeof(c->expr), "%.20s %s %.20s =", acc_buf, op_symbol(c->pending_op), rhs_buf);

    if (!apply_pending(c, rhs, &res)) {
        set_error(c, (c->pending_op == NEXA_CALC_OP_DIV && fabs(rhs) < 1e-15)
                         ? "ERR: DIV/0"
                         : "ERR: OVERFLOW");
        return;
    }
    c->accumulator = res;
    c->pending_op = NEXA_CALC_OP_NONE;
    c->has_accumulator = false;
    c->entering_new = true;
    format_number(res, c->display, sizeof(c->display));
}
