#pragma once

#include "nexa/hal.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NEXA_FB_MAX_ENTRIES 64
#define NEXA_FB_PREVIEW_MAX 4096

typedef struct {
    char cwd[NEXA_MAX_PATH];
    nexa_dir_entry_t entries[NEXA_FB_MAX_ENTRIES];
    size_t entry_count;
    nexa_err_t last_error;
    bool preview_open;
    bool preview_is_binary;
    bool preview_truncated;
    char preview_name[NEXA_MAX_NAME];
    uint32_t preview_total_size;
    char preview_text[NEXA_FB_PREVIEW_MAX + 1];
} nexa_file_browser_t;

void nexa_fb_init(nexa_file_browser_t *fb);
nexa_err_t nexa_fb_refresh(nexa_file_browser_t *fb, const nexa_hal_t *hal);
nexa_err_t nexa_fb_enter_dir(nexa_file_browser_t *fb, const nexa_hal_t *hal, const char *dir_name);
nexa_err_t nexa_fb_go_parent(nexa_file_browser_t *fb, const nexa_hal_t *hal);
nexa_err_t nexa_fb_open_preview(nexa_file_browser_t *fb, const nexa_hal_t *hal, const char *file_name);
void nexa_fb_close_preview(nexa_file_browser_t *fb);
nexa_err_t nexa_fb_delete_entry(nexa_file_browser_t *fb, const nexa_hal_t *hal, const char *name);
nexa_err_t nexa_fb_clean_sd(nexa_file_browser_t *fb, const nexa_hal_t *hal, uint32_t *out_deleted_count);
void nexa_fb_format_size(uint32_t bytes, char *out, size_t out_len);

#ifdef __cplusplus
}
#endif
