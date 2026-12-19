#include "nexa/power_mgr.h"
#include <stddef.h>

nexa_aod_t nexa_aod_mode(unsigned preference, bool manual) {
    (void)manual; /* Only explicit Always keeps the clock lit overnight. */
    if (preference == NEXA_AOD_SMART) return NEXA_AOD_ECO;
    return preference <= NEXA_AOD_ALWAYS ? (nexa_aod_t)preference : NEXA_AOD_OFF;
}

/* A display budget, NOT a cell protection limit. Never mask a low or bad sample. */
bool nexa_aod_allowed(nexa_aod_t mode, uint64_t elapsed_ms, int raw_mv, int corrected_mv) {
    if (raw_mv <= NEXA_AOD_MIN_MV || raw_mv > 4300 || corrected_mv <= NEXA_AOD_MIN_MV ||
        corrected_mv > 4300) return false;
    return mode == NEXA_AOD_ALWAYS || (mode == NEXA_AOD_ECO && elapsed_ms < NEXA_AOD_ECO_MS);
}

/* Active low. Arm only on stable release, so reset or a wake press cannot re-lock. */
bool nexa_standby_press(nexa_standby_key_t *key, bool low, uint64_t now) {
    if (low != key->sample) {
        key->sample = low;
        key->changed = now;
        return false;
    }
    if (now - key->changed < 30) return false;
    if (low) {
        if (key->armed && !key->down) {
            key->down = true;
            key->pressed = key->changed;
        }
        return false;
    }
    bool fire = key->down && key->changed - key->pressed <= 1000;
    key->down = false;
    key->armed = true;
    return fire;
}

int nexa_meter_offset(int raw, int reference) {
    if (raw < 3000 || raw > 4300 || reference < 3000 || reference > 4250) return NEXA_BAD_OFFSET;
    int offset = reference - raw;
    return offset < -NEXA_TRIM_LIMIT || offset > NEXA_TRIM_LIMIT ? NEXA_BAD_OFFSET : offset;
}

/* Reject clipped input, average the central 12 of the 16 calibrated-path ADC codes. */
int nexa_adc_trimmed(const int codes[16]) {
    int sorted[16];
    for (int i = 0; i < 16; ++i) {
        if (codes[i] <= 0 || codes[i] >= 4095) return -1;
        int j = i;
        while (j && sorted[j - 1] > codes[i]) {
            sorted[j] = sorted[j - 1];
            --j;
        }
        sorted[j] = codes[i];
    }
    int sum = 0;
    for (int i = 2; i < 14; ++i) sum += sorted[i];
    return (sum + 6) / 12;
}

typedef struct {
    int32_t mv;
    uint8_t pct;
} lipo_pt_t;

/* Piecewise-linear 1S LiPo OCV estimation table (conservative handheld profile) */
static const lipo_pt_t LIPO_CURVE[] = {
    { 3300,   0 },
    { 3450,   5 },
    { 3550,  10 },
    { 3650,  20 },
    { 3700,  30 },
    { 3740,  40 },
    { 3780,  50 },
    { 3830,  60 },
    { 3900,  70 },
    { 3980,  80 },
    { 4070,  90 },
    { 4150,  98 },
    { 4200, 100 }
};

uint8_t nexa_lipo_mv_to_pct(int32_t mv) {
    enum { N = (int)(sizeof(LIPO_CURVE) / sizeof(LIPO_CURVE[0])) };
    if (mv <= LIPO_CURVE[0].mv) return 0;
    if (mv >= LIPO_CURVE[N - 1].mv) return 100;

    for (int i = 0; i < N - 1; i++) {
        int32_t v0 = LIPO_CURVE[i].mv;
        int32_t v1 = LIPO_CURVE[i + 1].mv;
        if (mv >= v0 && mv <= v1) {
            int32_t p0 = LIPO_CURVE[i].pct;
            int32_t p1 = LIPO_CURVE[i + 1].pct;
            int32_t num = (mv - v0) * (p1 - p0);
            int32_t den = v1 - v0;
            return (uint8_t)(p0 + (den > 0 ? (num / den) : 0));
        }
    }
    return 0;
}

void nexa_power_eval(nexa_power_status_t *st) {
    if (!st) return;
    st->charging_hw_available = false; /* ES3C35P has no charger status GPIO */
    st->vbat_valid = (st->vbat_mv >= 2500 && st->vbat_mv <= 4300);
    if (!st->vbat_valid) {
        st->est_pct = 0;
        st->low_battery = false;
        st->critical_battery = false;
        st->battery_full = false;
        return;
    }
    st->est_pct = nexa_lipo_mv_to_pct(st->vbat_mv);
    st->low_battery = (st->vbat_mv <= 3500);
    st->critical_battery = (st->vbat_mv <= 3350);
    st->battery_full = (st->vbat_mv >= 4150 || st->est_pct >= 98);
}

/* No VBUS/CHRG input. Report a voltage trend, never a charger or current.
 * Use elapsed time rather than a sample count: AOD polls much less often. */
static bool voltage_rising(nexa_voltage_trend_t *t, const nexa_power_status_t *p) {
    const uint64_t now = p->sample_ms;
    const int mv = p->before_trim_mv;
    if (!p->vbat_valid || !p->adc_calibrated || mv <= 3500 || mv > 4300 ||
        p->low_battery || p->battery_full || p->usb_connected || p->usb_data_active) {
        *t = (nexa_voltage_trend_t){0};
        return false;
    }
    /* Drop stale history, load steps and abrupt unplug events immediately. */
    if (!t->count || now < t->last_ms || now - t->last_ms > 25000 ||
        mv < t->last_mv - 18 || mv > t->last_mv + 24 ||
        (t->used && mv < t->medians[t->used - 1] - 12)) {
        *t = (nexa_voltage_trend_t){.start_ms = now};
    }
    if (t->count && now - t->last_ms < 500) return t->rising;
    if (now - t->start_ms >= 15000) {
        if (t->used == 13) {
            for (unsigned i = 1; i < 13; ++i) t->medians[i - 1] = t->medians[i];
            --t->used;
        }
        /* Pick a real sample: averaging across a step can invent a ramp. */
        int *a = t->medians;
        a[t->used++] = t->samples[t->count / 2];
        if (t->used >= 5) {
            a += t->used - 5;
            unsigned gains = 0;
            bool steady = true;
            for (unsigned i = 1; i < 5; ++i) {
                int delta = a[i] - a[i - 1];
                if (delta >= 2) ++gains;
                if (delta < -3 || delta > 24) steady = false;
            }
            t->rising = steady && gains >= 3 && a[4] - a[0] >= 10 &&
                        a[2] - a[0] >= 4 && a[4] - a[2] >= 4 && mv >= a[4] - 5;
        }
        /* Slow rise: thirteen completed 15 s windows. Require net progress
         * in each minute; two load steps or a flat final minute cannot qualify. */
        if (!t->rising && t->used == 13) {
            const int *v = t->medians;
            bool gradual = v[12] - v[0] >= 8 && mv >= v[12] - 3;
            for (unsigned i = 1; i < 13; ++i) {
                int d = v[i] - v[i - 1];
                if (d < -2 || d > 5) gradual = false;
                if (i % 4 == 0 && v[i] - v[i - 4] < 2) gradual = false;
            }
            t->rising = gradual;
        }
        t->start_ms = now;
        t->count = 0;
    }
    if (t->count < (int)(sizeof t->samples / sizeof t->samples[0])) {
        int i = t->count++;
        while (i > 0 && t->samples[i - 1] > mv) {
            t->samples[i] = t->samples[i - 1];
            --i;
        }
        t->samples[i] = (int16_t)mv;
    }
    t->last_ms = now;
    t->last_mv = mv;
    return t->rising;
}

void nexa_power_filter_apply(nexa_power_filter_t *f, nexa_power_status_t *st) {
    if (!st) return;
    nexa_power_eval(st);
    st->voltage_rising = false;
    st->ext_power_inferred = false;
    if (!f) return;
    if (!f->initialized) f->trend = (nexa_voltage_trend_t){0};
    st->voltage_rising = voltage_rising(&f->trend, st);
    if (!st->vbat_valid) {
        f->initialized = false;
        return;
    }

    if (!f->initialized || st->vbat_mv <= 3650 || f->ema_mv <= 3650) {
        f->initialized = true;
        f->ema_mv = st->vbat_mv;
        f->last_pct_mv = st->vbat_mv;
        f->min_ema_mv = st->vbat_mv;
        f->max_ema_mv = st->vbat_mv;
        f->ext_power_inferred = false;
        f->stable_pct = nexa_lipo_mv_to_pct(f->ema_mv);
    } else {
        int32_t raw_mv = st->vbat_mv;
        f->ema_mv = (f->ema_mv * 7 + raw_mv + 4) / 8;
        f->ext_power_inferred = false;
        f->min_ema_mv = f->ema_mv;
        f->max_ema_mv = f->ema_mv;

        int32_t diff = f->ema_mv - f->last_pct_mv;
        if (diff < 0) diff = -diff;
        uint8_t cand = nexa_lipo_mv_to_pct(f->ema_mv);
        if (diff >= 18 ||
            cand == 0 || cand == 100 ||
            (f->ema_mv >= 4150 && f->stable_pct < 98) ||
            (f->ema_mv <= 3500 && f->stable_pct > 8)) {
            f->stable_pct = cand;
            f->last_pct_mv = f->ema_mv;
        }
    }

    /* Smooth only the estimate, never voltage or the safety thresholds. */
    st->est_pct = f->stable_pct;
    st->low_battery = (st->vbat_mv <= 3500);
    st->critical_battery = (st->vbat_mv <= 3350);
    st->battery_full = (st->vbat_mv >= 4150 || st->est_pct >= 98);
}

nexa_led_policy_state_t nexa_power_compute_led(const nexa_power_status_t *st,
                                               uint8_t *out_r,
                                               uint8_t *out_g,
                                               uint8_t *out_b) {
    uint8_t r = 0, g = 0, b = 0;
    nexa_led_policy_state_t state = NEXA_LED_POLICY_OFF;

    if (st) {
        if (st->battery_full) {
            /* Full battery -> Green */
            g = 32;
            state = NEXA_LED_POLICY_GREEN_BAT_FULL;
        } else if (st->usb_data_active) {
            /* Active signal/data link -> Blue */
            b = 36;
            state = NEXA_LED_POLICY_BLUE_DATA_LINK;
        } else if (st->usb_connected) {
            /* Hardware USB debug cable / host connected -> Red */
            r = 36;
            state = NEXA_LED_POLICY_RED_USB_POWER;
        } else if (st->low_battery) {
            /* Low-battery warning -> Red */
            r = 36;
            state = NEXA_LED_POLICY_RED_LOW_BAT_WARN;
        } else if (st->voltage_rising && st->vbat_valid && st->adc_calibrated) {
            r = 32;
            state = NEXA_LED_POLICY_RED_RISE;
        }
    }

    if (out_r) *out_r = r;
    if (out_g) *out_g = g;
    if (out_b) *out_b = b;
    return state;
}

const char *nexa_led_policy_label(nexa_led_policy_state_t state) {
    switch (state) {
        case NEXA_LED_POLICY_RED_USB_POWER:    return "RED (USB/Ext Power)";
        case NEXA_LED_POLICY_GREEN_BAT_FULL:   return "GREEN (Battery Full)";
        case NEXA_LED_POLICY_BLUE_DATA_LINK:   return "BLUE (Data/Signal)";
        case NEXA_LED_POLICY_RED_LOW_BAT_WARN: return "RED (Low Battery)";
        case NEXA_LED_POLICY_RED_RISE:       return "Red pulse: V rising";
        case NEXA_LED_POLICY_OFF:
        default:                               return "OFF (Battery Idle)";
    }
}