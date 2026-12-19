from pathlib import Path
import unittest, re
root = Path(__file__).resolve().parents[1]
class Lite(unittest.TestCase):
    def test_usb_view(self):
        main=(root/'firmware/main/main.c').read_text()
        self.assertIn('NEXA_CMD:VIEW',main)
        self.assertIn('NEXA_RESP:TOUCH',main)
        self.assertIn('nexa_mirror_boot(&s_app',main)
        self.assertIn('nexa_mirror_pop(&s_app',main)
        self.assertIn('NEXA_RESP:VIEW 1',main)
        self.assertIn('mirror_release();',main)
        self.assertIn('nexa_mirror_present(',main)
        self.assertIn('mirror_rx.c',(root/'firmware/main/CMakeLists.txt').read_text())
    def test_transport(self):
        f=root/'firmware/main/bot_https.c'
        self.assertTrue(f.exists())
        for token in ['.disable_auto_redirect = true', 'esp_crt_bundle_attach', 'bot_valid(', 'bot_body(', 'bot_parse(', 'esp_http_client_cleanup(', 'mbedtls_platform_zeroize(']:
            self.assertIn(token,f.read_text())
        self.assertNotIn('ESP_LOG',f.read_text())
        self.assertIn('CONFIG_MBEDTLS_HAVE_TIME_DATE=y',(root/'firmware/sdkconfig.defaults').read_text())
        self.assertNotIn('s_voice_tx_active = true',(root/'firmware/main/main.c').read_text())
    def test_mic_privacy(self):
        audio=(root/'firmware/components/board_es3c35p/src/es3c35p_audio.c').read_text()
        self.assertTrue('atomic_bool s_capture_requested' in audio)
        self.assertTrue('void es3c35p_audio_voice_clear(' in audio)
        self.assertTrue('nexa_bot_cancel(' in (root/'ui/src/aod.c').read_text())
    def test_alpha_usb(self):
        main=(root/'firmware/main/main.c').read_text()
        self.assertIn('NEXA_CMD:ALPHA_STATUS',main)
        self.assertIn('nexa_bot_import(&s_app',main)
        self.assertIn('clear_usb_bytes(line',main)
        self.assertIn('clear_usb_bytes(rxchunk',main)
        bridge=main.split('static void alpha_line(')[1].split('static void view_line(')[0]
        self.assertNotRegex(bridge,'ESP_LOG|printf|bot_send|nvs_')
        self.assertIn('lvgl_port_lock',bridge)
    def test_live_read_only(self):
        main=(root/'firmware/main/main.c').read_text()
        self.assertTrue('NEXA_CMD:BOT' in main)
        section=main.split('NEXA_CMD:BOT')[1].split('NEXA_CMD:SLEEP')[0]
        for token in ['s_hal.gps_open','s_hal.uart_open','s_hal.bot_send','s_hal.i2c_probe','es3c35p_audio_is_available']:
            self.assertIn(token,section)
        self.assertNotRegex(section,r'key|bot_pcm|nvs_get')
    def test_routes(self):
        launch = (root/'ui/src/screen_launcher.c').read_text()
        tiles = re.findall(r'{ NEXA_SCREEN_([A-Z0-9_]+),', launch)
        self.assertCountEqual(tiles, 'WIFI CLOCK I2C MUSIC MAP RECORDER FILES SETTINGS DIAG'.split())
        for f in ('screen_map.c', 'screen_diag.c', 'screen_settings.c'):
            self.assertNotRegex((root/'ui/src'/f).read_text(), r'->gps_|NEXA_SCREEN_(GPS|RADXA|TORCH|SERIAL)')
    def test_uart_retired(self):
        for f in ('main.c', 'hal_esp32s3.c'):
            text=(root/'firmware/main'/f).read_text()
            text=text.replace("!!s_hal.gps_open, !!s_hal.uart_open,", "")
            self.assertFalse(any(s in text for s in ['gps_open','uart_open','uart_send','gpio_set_dir =']))
        self.assertTrue('i2c_master_probe(' in (root/'firmware/main/hal_esp32s3.c').read_text())