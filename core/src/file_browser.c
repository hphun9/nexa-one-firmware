#include "nexa/file_browser.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int str_casecmp_local(const char *a, const char *b) {
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) {
            return ca - cb;
        }
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static int cmp_entries(const void *pa, const void *pb) {
    const nexa_dir_entry_t *a = (const nexa_dir_entry_t *)pa;
    const nexa_dir_entry_t *b = (const nexa_dir_entry_t *)pb;
    if (a->is_dir != b->is_dir) {
        return a->is_dir ? -1 : 1;
    }
    return str_casecmp_local(a->name, b->name);
}

void nexa_fb_init(nexa_file_browser_t *fb) {
    if (!fb) {
        return;
    }
    memset(fb, 0, sizeof(*fb));
    snprintf(fb->cwd, sizeof(fb->cwd), "/");
}

nexa_err_t nexa_fb_refresh(nexa_file_browser_t *fb, const nexa_hal_t *hal) {
    if (!fb || !hal) {
        return NEXA_ERR_INVALID_ARG;
    }
    fb->entry_count = 0;
    if (!hal->sd_is_mounted || !hal->sd_is_mounted(hal->ctx)) {
        fb->last_error = NEXA_ERR_NO_SD;
        return NEXA_ERR_NO_SD;
    }
    if (!hal->sd_list_dir) {
        fb->last_error = NEXA_ERR_UNAVAILABLE;
        return NEXA_ERR_UNAVAILABLE;
    }
    size_t count = 0;
    nexa_err_t err = hal->sd_list_dir(hal->ctx, fb->cwd, fb->entries,
                                      NEXA_FB_MAX_ENTRIES, &count);
    if (err != NEXA_OK) {
        fb->last_error = err;
        return err;
    }
    if (count > NEXA_FB_MAX_ENTRIES) {
        count = NEXA_FB_MAX_ENTRIES;
    }
    if (count > 1) {
        qsort(fb->entries, count, sizeof(nexa_dir_entry_t), cmp_entries);
    }
    fb->entry_count = count;
    fb->last_error = NEXA_OK;
    return NEXA_OK;
}

static void join_path(const char *base, const char *name, char *out, size_t out_len) {
    if (strcmp(base, "/") == 0) {
        snprintf(out, out_len, "/%s", name);
    } else {
        snprintf(out, out_len, "%s/%s", base, name);
    }
}

nexa_err_t nexa_fb_enter_dir(nexa_file_browser_t *fb, const nexa_hal_t *hal, const char *dir_name) {
    if (!fb || !hal || !dir_name || dir_name[0] == '\0') {
        return NEXA_ERR_INVALID_ARG;
    }
    char next_path[NEXA_MAX_PATH];
    join_path(fb->cwd, dir_name, next_path, sizeof(next_path));

    char saved_cwd[NEXA_MAX_PATH];
    snprintf(saved_cwd, sizeof(saved_cwd), "%s", fb->cwd);
    snprintf(fb->cwd, sizeof(fb->cwd), "%s", next_path);
    fb->preview_open = false;

    nexa_err_t err = nexa_fb_refresh(fb, hal);
    if (err != NEXA_OK && err != NEXA_ERR_NO_SD) {
        snprintf(fb->cwd, sizeof(fb->cwd), "%s", saved_cwd);
    }
    return err;
}

nexa_err_t nexa_fb_go_parent(nexa_file_browser_t *fb, const nexa_hal_t *hal) {
    if (!fb || !hal) {
        return NEXA_ERR_INVALID_ARG;
    }
    fb->preview_open = false;
    if (strcmp(fb->cwd, "/") != 0) {
        char *slash = strrchr(fb->cwd, '/');
        if (slash == fb->cwd || slash == NULL) {
            snprintf(fb->cwd, sizeof(fb->cwd), "/");
        } else {
            *slash = '\0';
        }
    }
    return nexa_fb_refresh(fb, hal);
}

nexa_err_t nexa_fb_open_preview(nexa_file_browser_t *fb, const nexa_hal_t *hal, const char *file_name) {
    if (!fb || !hal || !file_name || file_name[0] == '\0') {
        return NEXA_ERR_INVALID_ARG;
    }
    if (!hal->sd_is_mounted || !hal->sd_is_mounted(hal->ctx)) {
        fb->last_error = NEXA_ERR_NO_SD;
        return NEXA_ERR_NO_SD;
    }
    if (!hal->sd_read_file_chunk) {
        fb->last_error = NEXA_ERR_UNAVAILABLE;
        return NEXA_ERR_UNAVAILABLE;
    }
    char full_path[NEXA_MAX_PATH];
    join_path(fb->cwd, file_name, full_path, sizeof(full_path));

    uint8_t buf[NEXA_FB_PREVIEW_MAX];
    size_t read_bytes = 0;
    uint32_t total_size = 0;
    nexa_err_t err = hal->sd_read_file_chunk(hal->ctx, full_path, 0,
                                             buf, sizeof(buf),
                                             &read_bytes, &total_size);
    if (err != NEXA_OK) {
        fb->last_error = err;
        return err;
    }

    bool binary = false;
    for (size_t i = 0; i < read_bytes; i++) {
        uint8_t c = buf[i];
        if (c == 0 || (c < 0x20 && c != '\n' && c != '\r' && c != '\t')) {
            binary = true;
            break;
        }
    }

    snprintf(fb->preview_name, sizeof(fb->preview_name), "%s", file_name);
    fb->preview_total_size = total_size;
    fb->preview_is_binary = binary;
    fb->preview_truncated = (total_size > read_bytes);
    fb->preview_open = true;

    if (binary) {
        snprintf(fb->preview_text, sizeof(fb->preview_text),
                 "[Binary file: %u bytes]\nPreview available for text files only.",
                 (unsigned)total_size);
    } else {
        size_t copy_len = read_bytes > NEXA_FB_PREVIEW_MAX ? NEXA_FB_PREVIEW_MAX : read_bytes;
        memcpy(fb->preview_text, buf, copy_len);
        fb->preview_text[copy_len] = '\0';
    }
    fb->last_error = NEXA_OK;
    return NEXA_OK;
}

void nexa_fb_close_preview(nexa_file_browser_t *fb) {
    if (!fb) {
        return;
    }
    fb->preview_open = false;
    fb->preview_text[0] = '\0';
}

nexa_err_t nexa_fb_delete_entry(nexa_file_browser_t *fb, const nexa_hal_t *hal, const char *name) {
    if (!fb || !hal || !name || name[0] == '\0' ||
        strcmp(name, ".") == 0 || strcmp(name, "..") == 0 ||
        strchr(name, '/') != NULL || strchr(name, '\\') != NULL) {
        return NEXA_ERR_INVALID_ARG;
    }
    if (!hal->sd_is_mounted || !hal->sd_is_mounted(hal->ctx)) {
        fb->last_error = NEXA_ERR_NO_SD;
        return NEXA_ERR_NO_SD;
    }
    if (!hal->sd_delete) {
        fb->last_error = NEXA_ERR_UNAVAILABLE;
        return NEXA_ERR_UNAVAILABLE;
    }
    char full_path[NEXA_MAX_PATH];
    join_path(fb->cwd, name, full_path, sizeof(full_path));
    if (strcmp(full_path, "/") == 0) {
        return NEXA_ERR_INVALID_ARG;
    }
    nexa_err_t err = hal->sd_delete(hal->ctx, full_path);
    if (err != NEXA_OK) {
        fb->last_error = err;
        return err;
    }
    if (fb->preview_open && strcmp(fb->preview_name, name) == 0) {
        nexa_fb_close_preview(fb);
    }
    return nexa_fb_refresh(fb, hal);
}

nexa_err_t nexa_fb_clean_sd(nexa_file_browser_t *fb, const nexa_hal_t *hal, uint32_t *out_deleted_count) {
    if (out_deleted_count) {
        *out_deleted_count = 0;
    }
    if (!fb || !hal) {
        return NEXA_ERR_INVALID_ARG;
    }
    if (!hal->sd_is_mounted || !hal->sd_is_mounted(hal->ctx)) {
        fb->last_error = NEXA_ERR_NO_SD;
        return NEXA_ERR_NO_SD;
    }
    if (!hal->sd_clean_all) {
        fb->last_error = NEXA_ERR_UNAVAILABLE;
        return NEXA_ERR_UNAVAILABLE;
    }
    nexa_err_t err = hal->sd_clean_all(hal->ctx, out_deleted_count);
    if (err != NEXA_OK) {
        fb->last_error = err;
        return err;
    }
    snprintf(fb->cwd, sizeof(fb->cwd), "/");
    nexa_fb_close_preview(fb);
    return nexa_fb_refresh(fb, hal);
}

void nexa_fb_format_size(uint32_t bytes, char *out, size_t out_len) {
    if (!out || out_len == 0) {
        return;
    }
    if (bytes < 1024U) {
        snprintf(out, out_len, "%u B", (unsigned)bytes);
    } else if (bytes < 1024U * 1024U) {
        snprintf(out, out_len, "%.1f KB", (double)bytes / 1024.0);
    } else {
        snprintf(out, out_len, "%.1f MB", (double)bytes / (1024.0 * 1024.0));
    }
}
