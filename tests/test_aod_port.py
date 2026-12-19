"""Integration checks for paths that the host simulator cannot link."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / 'firmware/main/main.c').read_text()
HAL = (ROOT / 'firmware/main/hal_esp32s3.c').read_text()


class PortTest(unittest.TestCase):
    def test_boot_and_touch(self):
        self.assertIn('nexa_standby_press(&key', MAIN)
        self.assertIn('return nexa_ui_on_touch_activity(&s_app, pressed);', MAIN)
        self.assertNotIn('nexa_wake_guard_process(', MAIN)
        self.assertIn('.pin_bit_mask = 1ULL << GPIO_NUM_0', MAIN)

    def test_no_parallel_filter(self):
        self.assertNotIn('s_hal.power_get_status(', MAIN)
        self.assertIn('out->before_trim_mv = mv;', HAL)
        self.assertIn('NEXA_RESP:AOD', MAIN)
        self.assertIn('NEXA_RESP:POWER vbat=', MAIN)
        self.assertIn('ESP_ERR_NVS_NOT_FOUND', HAL)

    def test_rise_uses_timed_samples_not_charger_claims(self):
        self.assertIn('out->sample_ms = now;', HAL)
        self.assertLess(HAL.index('out->sample_ms = now;'), HAL.index('nexa_power_filter_apply('))
        diag = (ROOT / 'ui/src/screen_diag.c').read_text()
        self.assertIn('NEXA_LED_POLICY_RED_RISE', diag)
        self.assertIn('CHRG: N/A', diag)
        self.assertNotIn('ExtPwr(Est)', diag)

    def test_idle_peripherals(self):
        board = ROOT / 'firmware/components/board_es3c35p/src'
        src = lambda name: (board / ('es3c35p_' + name + '.c')).read_text()
        self.assertNotIn('i2s_channel_enable(', src('audio'))
        for name in ('audio', 'net', 'wifi'):
            self.assertIn('es3c35p_' + name + '_quiet(', src(name))
            self.assertIn('xQueuePeek(', src(name))
        self.assertIn('WIFI_PS_MIN_MODEM', src('wifi'))
        self.assertIn('esp_lcd_panel_io_tx_param(', src('display'))
        self.assertIn('ledc_timer_pause(', src('display'))
        self.assertIn('ledc_timer_resume(', src('display'))
        self.assertIn('uart_flush_input(', src('uart_gpio'))

    def test_dark_light_sleep(self):
        self.assertIn('esp_light_sleep_start()', MAIN)
        self.assertIn('esp_sleep_enable_timer_wakeup(', MAIN)
        self.assertIn('gpio_wakeup_enable(ES3C35P_TOUCH_PIN_INT', MAIN)
        self.assertNotIn('nexa_ui_wake_screen(&s_app)', MAIN)
        self.assertNotIn('nexa_ui_toggle_screen_off(&s_app)', MAIN)
        self.assertIn('if (!s_app.wake_guard.asleep) nexa_ui_enter_screen_off(&s_app);', MAIN)
        self.assertIn('NEXA_RESP:SLEEP', MAIN)
        self.assertIn('lvgl_port_stop()', MAIN)
        self.assertIn('lvgl_port_resume()', MAIN)
        self.assertIn('nexa_esp_sd_try_idle()', MAIN)
        self.assertIn('nexa_esp_sd_end_idle()', MAIN)

    def test_standby_clock_budget(self):
        self.assertIn('ESP_PM_CPU_FREQ_MAX', HAL)
        self.assertIn('.min_freq_mhz = 80', HAL)
        self.assertIn('.light_sleep_enable = false', HAL)
        self.assertIn('esp_pm_lock_release', HAL)
        self.assertNotIn('esp_deep_sleep_start', MAIN)