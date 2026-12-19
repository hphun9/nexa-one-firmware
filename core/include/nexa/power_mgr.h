#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NEXA_LED_POLICY_OFF = 0,
    NEXA_LED_POLICY_RED_USB_POWER,
    NEXA_LED_POLICY_GREEN_BAT_FULL,
    NEXA_LED_POLICY_BLUE_DATA_LINK,
    NEXA_LED_POLICY_RED_LOW_BAT_WARN,
    NEXA_LED_POLICY_RED_RISE
} nexa_led_policy_state_t;

typedef struct {
    int32_t vbat_mv;           /* Measured battery voltage (mV), -1 if unreadable */
    int32_t before_trim_mv;
    int32_t adc_raw;           /* Averaged 12-bit ADC sample */
    bool vbat_valid;           /* True when vbat_mv is within LiPo measurement range */
    bool adc_calibrated;       /* True when ESP-IDF curve-fitting calibration is active */
    uint8_t est_pct;           /* Estimated SoC % from LiPo discharge curve (NOT coulomb-counted) */
    bool low_battery;          /* True when vbat_valid && vbat_mv <= 3500 mV */
    bool critical_battery;     /* True when vbat_valid && vbat_mv <= 3350 mV */
    bool battery_full;         /* True when vbat_valid && (vbat_mv >= 4150 || est_pct >= 98) */
    bool usb_connected;        /* Hardware USB-Serial/JTAG SOF / bus detection */
    bool ext_power_inferred;   /* Reserved. A voltage trend cannot verify external power. */
    uint64_t sample_ms;        /* Monotonic time of the ADC reading */
    bool voltage_rising;       /* Sustained rise, NOT charge status */
    bool usb_data_active;      /* Active Radxa link or recent USB/UART data exchange */
    bool charging_hw_available;/* Always false on ES3C35P (no CHRG/STDBY pin wired to MCU) */
    bool power_saving;         /* Power-saving mode active (no automatic deep sleep) */
} nexa_power_status_t;

typedef struct {
    uint64_t start_ms, last_ms;
    int count, last_mv;
    int16_t samples[30]; /* Up to two per second for 15 seconds */
    int medians[13];
    unsigned used;
    bool rising;
} nexa_voltage_trend_t;

typedef struct {
    nexa_voltage_trend_t trend;
    bool initialized;
    int32_t ema_mv;
    int32_t last_pct_mv;
    int32_t min_ema_mv;
    int32_t max_ema_mv;
    bool ext_power_inferred;
    uint8_t stable_pct;
} nexa_power_filter_t;

typedef enum { NEXA_AOD_OFF, NEXA_AOD_SMART, NEXA_AOD_ECO, NEXA_AOD_ALWAYS } nexa_aod_t;
enum { NEXA_AOD_MIN_MV = 3650, NEXA_AOD_ECO_MS = 15000 };
nexa_aod_t nexa_aod_mode(unsigned preference, bool manual);
bool nexa_aod_allowed(nexa_aod_t mode, uint64_t elapsed_ms, int raw_mv, int corrected_mv);
typedef struct {
    uint64_t changed, pressed;
    bool sample, armed, down;
} nexa_standby_key_t;
bool nexa_standby_press(nexa_standby_key_t *key, bool low, uint64_t now);

enum { NEXA_TRIM_LIMIT = 120, NEXA_BAD_OFFSET = 1000 };
int nexa_meter_offset(int raw, int reference);
int nexa_adc_trimmed(const int codes[16]);
uint8_t nexa_lipo_mv_to_pct(int32_t mv);
void nexa_power_eval(nexa_power_status_t *st);
void nexa_power_filter_apply(nexa_power_filter_t *f, nexa_power_status_t *st);
nexa_led_policy_state_t nexa_power_compute_led(const nexa_power_status_t *st,
                                               uint8_t *out_r,
                                               uint8_t *out_g,
                                               uint8_t *out_b);
const char *nexa_led_policy_label(nexa_led_policy_state_t state);

#ifdef __cplusplus
}
#endif