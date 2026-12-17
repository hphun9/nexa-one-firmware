#include "es3c35p_board.h"
#include "es3c35p_pins.h"
#include "driver/sdmmc_host.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

static const char *TAG = "es3c35p_sd";
static sdmmc_card_t *s_card = NULL;
static bool s_mounted = false;

esp_err_t es3c35p_sd_mount(void) {
    if (s_mounted) {
        return ESP_OK;
    }

    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = false,
        .max_files = 6,
        .allocation_unit_size = 16 * 1024,
    };

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_1;
    host.max_freq_khz = SDMMC_FREQ_DEFAULT;

    sdmmc_slot_config_t slot_cfg = SDMMC_SLOT_CONFIG_DEFAULT();
    slot_cfg.width = 4;
    slot_cfg.clk = ES3C35P_SD_PIN_CLK;
    slot_cfg.cmd = ES3C35P_SD_PIN_CMD;
    slot_cfg.d0 = ES3C35P_SD_PIN_D0;
    slot_cfg.d1 = ES3C35P_SD_PIN_D1;
    slot_cfg.d2 = ES3C35P_SD_PIN_D2;
    slot_cfg.d3 = ES3C35P_SD_PIN_D3;
    slot_cfg.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    esp_err_t err = esp_vfs_fat_sdmmc_mount(
        ES3C35P_SD_MOUNT_POINT, &host, &slot_cfg, &mount_cfg, &s_card);
    if (err != ESP_OK) {
        s_card = NULL;
        s_mounted = false;
        ESP_LOGW(TAG, "microSD mount skipped/failed: %s", esp_err_to_name(err));
        return err;
    }

    s_mounted = true;
    ESP_LOGI(TAG, "microSD mounted at %s (%llu MB)",
             ES3C35P_SD_MOUNT_POINT,
             ((uint64_t)s_card->csd.capacity) * s_card->csd.sector_size / (1024ULL * 1024ULL));
    return ESP_OK;
}

void es3c35p_sd_unmount(void) {
    if (s_mounted) {
        esp_vfs_fat_sdcard_unmount(ES3C35P_SD_MOUNT_POINT, s_card);
        s_card = NULL;
        s_mounted = false;
    }
}

bool es3c35p_sd_is_mounted(void) {
    return s_mounted && s_card != NULL;
}

esp_err_t es3c35p_sd_stat(uint32_t *out_total_mb, uint32_t *out_free_mb) {
    if (!es3c35p_sd_is_mounted()) return ESP_ERR_INVALID_STATE;
    uint64_t total_bytes = 0, free_bytes = 0;
    esp_err_t err = esp_vfs_fat_info(ES3C35P_SD_MOUNT_POINT, &total_bytes, &free_bytes);
    if (err != ESP_OK) {
        es3c35p_sd_unmount();
        return err;
    }
    if (out_total_mb) *out_total_mb = (uint32_t)(total_bytes / (1024ULL * 1024ULL));
    if (out_free_mb) *out_free_mb = (uint32_t)(free_bytes / (1024ULL * 1024ULL));
    return ESP_OK;
}

esp_err_t es3c35p_sd_format(void) {
    if (!es3c35p_sd_is_mounted()) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_vfs_fat_sdmmc_mount_config_t fmt_cfg = {
        .format_if_mount_failed = false,
        .max_files = 6,
        .allocation_unit_size = 32 * 1024,
    };
    esp_err_t err = esp_vfs_fat_sdcard_format_cfg(ES3C35P_SD_MOUNT_POINT, s_card, &fmt_cfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "microSD quick-format failed: %s", esp_err_to_name(err));
        s_card = NULL;
        s_mounted = false;
        (void)es3c35p_sd_mount();
        return err;
    }
    ESP_LOGI(TAG, "microSD quick-formatted (FAT32 32KB clusters)");
    return ESP_OK;
}
