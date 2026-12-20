#include "nexa_ui/ui_app.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    CONFIRM_NONE = 0,
    CONFIRM_DELETE_ENTRY,
    CONFIRM_CLEAN_SD
} files_confirm_mode_t;

typedef struct {
    lv_obj_t *btn_up;
    lv_obj_t *btn_refresh;
    lv_obj_t *btn_clean;
    lv_obj_t *lbl_cwd;
    lv_obj_t *lbl_storage;
    lv_obj_t *list;
    lv_obj_t *banner;
    lv_obj_t *lbl_banner_ico;
    lv_obj_t *lbl_banner;
    lv_obj_t *btn_retry;

    lv_obj_t *preview_modal;
    lv_obj_t *lbl_prev_title;
    lv_obj_t *lbl_prev_body;

    lv_obj_t *confirm_backdrop;
    lv_obj_t *lbl_conf_title;
    lv_obj_t *lbl_conf_body;
    lv_obj_t *lbl_conf_ok;

    lv_obj_t *toast_pill;
    lv_obj_t *lbl_toast;
    lv_timer_t *toast_timer;

    nexa_loading_box_t loading;

    files_confirm_mode_t confirm_mode;
    char target_name[NEXA_MAX_NAME];
    bool target_is_dir;
    bool preview_open;
} files_ctx_t;

typedef struct {
    nexa_ui_app_t *app;
    size_t index;
} entry_bind_t;

static entry_bind_t g_entry_binds[NEXA_FB_MAX_ENTRIES];

static void rebuild_file_list(nexa_ui_app_t *app);
static void update_back_override(nexa_ui_app_t *app, files_ctx_t *ctx);

static bool has_ext_ci(const char *name, const char *ext) {
    if (!name || !ext) return false;
    size_t nlen = strlen(name);
    size_t elen = strlen(ext);
    if (nlen < elen) return false;
    const char *p = name + (nlen - elen);
    for (size_t i = 0; i < elen; i++) {
        if (tolower((unsigned char)p[i]) != tolower((unsigned char)ext[i])) {
            return false;
        }
    }
    return true;
}

static const char *pick_file_icon(const nexa_dir_entry_t *ent, const nexa_palette_t *pal, lv_color_t *out_col) {
    if (ent->is_dir) {
        *out_col = pal->accent;
        return LV_SYMBOL_DIRECTORY;
    }
    if (has_ext_ci(ent->name, ".wav") || has_ext_ci(ent->name, ".mp3") || has_ext_ci(ent->name, ".flac")) {
        *out_col = pal->ok;
        return LV_SYMBOL_AUDIO;
    }
    if (has_ext_ci(ent->name, ".txt") || has_ext_ci(ent->name, ".md") ||
        has_ext_ci(ent->name, ".json") || has_ext_ci(ent->name, ".log") ||
        has_ext_ci(ent->name, ".csv") || has_ext_ci(ent->name, ".ini")) {
        *out_col = pal->warn;
        return LV_SYMBOL_EDIT;
    }
    *out_col = pal->text_muted;
    return LV_SYMBOL_FILE;
}

static void on_toast_timer(lv_timer_t *t) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_timer_get_user_data(t);
    if (!app || app->current_screen != NEXA_SCREEN_FILES || !app->screen_ctx) {
        lv_timer_delete(t);
        return;
    }
    files_ctx_t *ctx = (files_ctx_t *)app->screen_ctx;
    if (ctx->toast_pill) {
        lv_obj_add_flag(ctx->toast_pill, LV_OBJ_FLAG_HIDDEN);
    }
    ctx->toast_timer = NULL;
    lv_timer_delete(t);
}

static void show_toast(nexa_ui_app_t *app, const char *msg, bool is_error) {
    files_ctx_t *ctx = (files_ctx_t *)app->screen_ctx;
    if (!ctx || !ctx->toast_pill) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);

    lv_label_set_text(ctx->lbl_toast, msg);
    lv_obj_set_style_border_color(ctx->toast_pill, is_error ? pal->danger : pal->ok, 0);
    lv_obj_set_style_text_color(ctx->lbl_toast, is_error ? pal->danger : pal->ok, 0);
    lv_obj_clear_flag(ctx->toast_pill, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(ctx->toast_pill);

    if (ctx->toast_timer) {
        lv_timer_delete(ctx->toast_timer);
        ctx->toast_timer = NULL;
    }
    ctx->toast_timer = lv_timer_create(on_toast_timer, 2600, app);
}

static void close_confirm_modal(nexa_ui_app_t *app, files_ctx_t *ctx) {
    ctx->confirm_mode = CONFIRM_NONE;
    ctx->target_name[0] = '\0';
    ctx->target_is_dir = false;
    lv_obj_add_flag(ctx->confirm_backdrop, LV_OBJ_FLAG_HIDDEN);
    update_back_override(app, ctx);
}

static void close_preview_modal(nexa_ui_app_t *app, files_ctx_t *ctx) {
    nexa_fb_close_preview(&app->fb);
    ctx->preview_open = false;
    lv_obj_add_flag(ctx->preview_modal, LV_OBJ_FLAG_HIDDEN);
    update_back_override(app, ctx);
}

static bool on_files_back_override(void *app_ptr) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)app_ptr;
    if (!app || app->current_screen != NEXA_SCREEN_FILES || !app->screen_ctx) return false;
    files_ctx_t *ctx = (files_ctx_t *)app->screen_ctx;

    if (ctx->confirm_mode != CONFIRM_NONE) {
        close_confirm_modal(app, ctx);
        return true;
    }
    if (ctx->preview_open) {
        close_preview_modal(app, ctx);
        return true;
    }
    if (strcmp(app->fb.cwd, "/") != 0) {
        (void)nexa_fb_go_parent(&app->fb, app->hal);
        rebuild_file_list(app);
        return true;
    }
    return false;
}

static void update_back_override(nexa_ui_app_t *app, files_ctx_t *ctx) {
    bool need_back = (ctx->confirm_mode != CONFIRM_NONE) ||
                     ctx->preview_open ||
                     (strcmp(app->fb.cwd, "/") != 0);
    nexa_ui_set_back_override(app, need_back ? on_files_back_override : NULL);
}

static void open_delete_confirm(nexa_ui_app_t *app, const char *name, bool is_dir) {
    files_ctx_t *ctx = (files_ctx_t *)app->screen_ctx;
    if (!ctx || !name || name[0] == '\0') return;
    ctx->confirm_mode = CONFIRM_DELETE_ENTRY;
    snprintf(ctx->target_name, sizeof(ctx->target_name), "%s", name);
    ctx->target_is_dir = is_dir;

    lv_label_set_text(ctx->lbl_conf_title, is_dir ? "Delete Folder?" : "Delete File?");
    char body[192];
    if (is_dir) {
        snprintf(body, sizeof(body),
                 "Permanently delete folder \"%.48s\" and all files inside it?", name);
    } else {
        snprintf(body, sizeof(body),
                 "Permanently delete \"%.64s\" from microSD?", name);
    }
    lv_label_set_text(ctx->lbl_conf_body, body);
    lv_label_set_text(ctx->lbl_conf_ok, "Delete");
    lv_obj_clear_flag(ctx->confirm_backdrop, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(ctx->confirm_backdrop);
    update_back_override(app, ctx);
}

static void on_clean_clicked(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app || !app->screen_ctx) return;
    files_ctx_t *ctx = (files_ctx_t *)app->screen_ctx;
    bool mounted = (app->hal && app->hal->sd_is_mounted && app->hal->sd_is_mounted(app->hal->ctx));
    if (!mounted) {
        show_toast(app, "No microSD mounted", true);
        return;
    }

    ctx->confirm_mode = CONFIRM_CLEAN_SD;
    ctx->target_name[0] = '\0';
    ctx->target_is_dir = false;
    lv_label_set_text(ctx->lbl_conf_title, "Clean Entire microSD?");
    lv_label_set_text(ctx->lbl_conf_body,
                      "This will erase ALL files and folders on the microSD card. Cannot be undone.");
    lv_label_set_text(ctx->lbl_conf_ok, "Erase All");
    lv_obj_clear_flag(ctx->confirm_backdrop, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(ctx->confirm_backdrop);
    update_back_override(app, ctx);
}

static void on_confirm_cancel(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app || !app->screen_ctx) return;
    close_confirm_modal(app, (files_ctx_t *)app->screen_ctx);
}

static void on_confirm_ok(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app || !app->screen_ctx) return;
    files_ctx_t *ctx = (files_ctx_t *)app->screen_ctx;

    files_confirm_mode_t mode = ctx->confirm_mode;
    char target[NEXA_MAX_NAME];
    snprintf(target, sizeof(target), "%s", ctx->target_name);
    bool is_dir = ctx->target_is_dir;

    close_confirm_modal(app, ctx);

    if (mode == CONFIRM_CLEAN_SD) {
        nexa_ui_loading_set(&ctx->loading, true, "Formatting microSD (FAT32)...");
        lv_obj_move_foreground(ctx->loading.card);
        lv_refr_now(NULL);

        uint32_t deleted = 0;
        nexa_err_t err = nexa_fb_clean_sd(&app->fb, app->hal, &deleted);
        nexa_ui_loading_set(&ctx->loading, false, NULL);
        ctx->preview_open = false;
        lv_obj_add_flag(ctx->preview_modal, LV_OBJ_FLAG_HIDDEN);
        rebuild_file_list(app);

        if (err == NEXA_OK) {
            char msg[64];
            if (deleted > 0) {
                snprintf(msg, sizeof(msg), "SD cleaned (%u items removed)", (unsigned)deleted);
            } else {
                snprintf(msg, sizeof(msg), "microSD formatted & cleaned!");
            }
            show_toast(app, msg, false);
        } else if (err == NEXA_ERR_BUSY) {
            show_toast(app, "Stop recording first", true);
        } else if (err == NEXA_ERR_NO_SD) {
            show_toast(app, "microSD disconnected", true);
        } else {
            show_toast(app, "Clean SD failed", true);
        }
    } else if (mode == CONFIRM_DELETE_ENTRY) {
        if (is_dir) {
            nexa_ui_loading_set(&ctx->loading, true, "Deleting folder...");
            lv_obj_move_foreground(ctx->loading.card);
            lv_refr_now(NULL);
        }
        nexa_err_t err = nexa_fb_delete_entry(&app->fb, app->hal, target);
        if (is_dir) {
            nexa_ui_loading_set(&ctx->loading, false, NULL);
        }
        if (ctx->preview_open && !app->fb.preview_open) {
            ctx->preview_open = false;
            lv_obj_add_flag(ctx->preview_modal, LV_OBJ_FLAG_HIDDEN);
        }
        rebuild_file_list(app);

        if (err == NEXA_OK) {
            char msg[80];
            snprintf(msg, sizeof(msg), "Deleted: %.48s", target);
            show_toast(app, msg, false);
        } else if (err == NEXA_ERR_BUSY) {
            show_toast(app, "Stop recording first", true);
        } else if (err == NEXA_ERR_NO_SD) {
            show_toast(app, "microSD disconnected", true);
        } else {
            show_toast(app, "Delete failed", true);
        }
    }
}

static void on_close_preview(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app || !app->screen_ctx) return;
    close_preview_modal(app, (files_ctx_t *)app->screen_ctx);
}

static void on_preview_delete(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app || !app->fb.preview_open) return;
    open_delete_confirm(app, app->fb.preview_name, false);
}

static void on_entry_clicked(lv_event_t *e) {
    entry_bind_t *bind = (entry_bind_t *)lv_event_get_user_data(e);
    if (!bind || !bind->app) return;
    nexa_ui_app_t *app = bind->app;
    if (bind->index >= app->fb.entry_count) return;

    nexa_dir_entry_t *ent = &app->fb.entries[bind->index];
    if (ent->is_dir) {
        (void)nexa_fb_enter_dir(&app->fb, app->hal, ent->name);
        rebuild_file_list(app);
    } else {
        files_ctx_t *ctx = (files_ctx_t *)app->screen_ctx;
        nexa_err_t err = nexa_fb_open_preview(&app->fb, app->hal, ent->name);
        if (err == NEXA_OK && ctx) {
            char title[140];
            char sz[24];
            nexa_fb_format_size(app->fb.preview_total_size, sz, sizeof(sz));
            snprintf(title, sizeof(title), "%s (%s%s)",
                     app->fb.preview_name, sz,
                     app->fb.preview_truncated ? ", truncated" : "");
            lv_label_set_text(ctx->lbl_prev_title, title);
            lv_label_set_text(ctx->lbl_prev_body, app->fb.preview_text);
            ctx->preview_open = true;
            lv_obj_clear_flag(ctx->preview_modal, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(ctx->preview_modal);
            update_back_override(app, ctx);
        } else {
            rebuild_file_list(app);
        }
    }
}

static void on_entry_delete_clicked(lv_event_t *e) {
    entry_bind_t *bind = (entry_bind_t *)lv_event_get_user_data(e);
    if (!bind || !bind->app) return;
    nexa_ui_app_t *app = bind->app;
    if (bind->index >= app->fb.entry_count) return;
    nexa_dir_entry_t *ent = &app->fb.entries[bind->index];
    open_delete_confirm(app, ent->name, ent->is_dir);
}

static void on_up_clicked(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    if (strcmp(app->fb.cwd, "/") == 0) return;
    (void)nexa_fb_go_parent(&app->fb, app->hal);
    rebuild_file_list(app);
}

static void on_refresh_clicked(lv_event_t *e) {
    nexa_ui_app_t *app = (nexa_ui_app_t *)lv_event_get_user_data(e);
    if (!app) return;
    if (app->hal && app->hal->sd_retry_mount) {
        (void)app->hal->sd_retry_mount(app->hal->ctx);
    }
    (void)nexa_fb_refresh(&app->fb, app->hal);
    rebuild_file_list(app);
}

static void rebuild_file_list(nexa_ui_app_t *app) {
    files_ctx_t *ctx = (files_ctx_t *)app->screen_ctx;
    if (!ctx) return;
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);

    lv_label_set_text(ctx->lbl_cwd, app->fb.cwd);
    lv_obj_clean(ctx->list);

    bool at_root = (strcmp(app->fb.cwd, "/") == 0);
    lv_obj_set_style_opa(ctx->btn_up, at_root ? LV_OPA_40 : LV_OPA_COVER, 0);

    bool mounted = (app->hal && app->hal->sd_is_mounted && app->hal->sd_is_mounted(app->hal->ctx));
    lv_obj_set_style_opa(ctx->btn_clean, mounted ? LV_OPA_COVER : LV_OPA_40, 0);

    if (mounted) {
        nexa_sd_info_t sdi = {0};
        if (app->hal && app->hal->sd_stat_info &&
            app->hal->sd_stat_info(app->hal->ctx, &sdi) == NEXA_OK && sdi.mounted) {
            char info[64];
            snprintf(info, sizeof(info), "%u items  |  %u / %u MB free",
                     (unsigned)app->fb.entry_count,
                     (unsigned)sdi.free_mb, (unsigned)sdi.total_mb);
            lv_label_set_text(ctx->lbl_storage, info);
        } else {
            char info[48];
            snprintf(info, sizeof(info), "%u items on microSD", (unsigned)app->fb.entry_count);
            lv_label_set_text(ctx->lbl_storage, info);
        }
    } else {
        lv_label_set_text(ctx->lbl_storage, "No microSD mounted");
    }

    if (app->fb.last_error == NEXA_ERR_NO_SD) {
        lv_label_set_text(ctx->lbl_banner_ico, LV_SYMBOL_SD_CARD);
        lv_obj_set_style_text_color(ctx->lbl_banner_ico, pal->warn, 0);
        lv_label_set_text(ctx->lbl_banner, "No microSD card detected. Insert a FAT32 card.");
        lv_obj_set_style_text_color(ctx->lbl_banner, pal->warn, 0);
        lv_obj_set_style_border_color(ctx->banner, pal->warn, 0);
        lv_obj_clear_flag(ctx->btn_retry, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(ctx->banner, LV_OBJ_FLAG_HIDDEN);
        update_back_override(app, ctx);
        return;
    }
    if (app->fb.last_error != NEXA_OK) {
        lv_label_set_text(ctx->lbl_banner_ico, LV_SYMBOL_WARNING);
        lv_obj_set_style_text_color(ctx->lbl_banner_ico, pal->danger, 0);
        lv_label_set_text(ctx->lbl_banner, "microSD read or mount error. Tap Retry Mount.");
        lv_obj_set_style_text_color(ctx->lbl_banner, pal->warn, 0);
        lv_obj_set_style_border_color(ctx->banner, pal->danger, 0);
        lv_obj_clear_flag(ctx->btn_retry, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(ctx->banner, LV_OBJ_FLAG_HIDDEN);
        update_back_override(app, ctx);
        return;
    }
    if (app->fb.entry_count == 0) {
        lv_label_set_text(ctx->lbl_banner_ico, LV_SYMBOL_DIRECTORY);
        lv_obj_set_style_text_color(ctx->lbl_banner_ico, pal->accent, 0);
        lv_label_set_text(ctx->lbl_banner, "Directory is empty.");
        lv_obj_set_style_text_color(ctx->lbl_banner, pal->text_muted, 0);
        lv_obj_set_style_border_color(ctx->banner, pal->border, 0);
        lv_obj_add_flag(ctx->btn_retry, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(ctx->banner, LV_OBJ_FLAG_HIDDEN);
        update_back_override(app, ctx);
        return;
    }

    lv_obj_add_flag(ctx->banner, LV_OBJ_FLAG_HIDDEN);

    for (size_t i = 0; i < app->fb.entry_count; i++) {
        nexa_dir_entry_t *ent = &app->fb.entries[i];
        g_entry_binds[i].app = app;
        g_entry_binds[i].index = i;

        lv_obj_t *row_wrap = lv_obj_create(ctx->list);
        lv_obj_remove_style_all(row_wrap);
        lv_obj_set_width(row_wrap, lv_pct(100));
        lv_obj_set_height(row_wrap, 46);
        lv_obj_set_flex_flow(row_wrap, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row_wrap, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(row_wrap, 6, 0);
        lv_obj_remove_flag(row_wrap, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *row_btn = lv_button_create(row_wrap);
        lv_obj_set_height(row_btn, 46);
        lv_obj_set_flex_grow(row_btn, 1);
        nexa_theme_apply_btn(row_btn, pal, pal->surface_alt, pal->text);
        lv_obj_set_style_pad_hor(row_btn, 10, 0);
        lv_obj_set_flex_flow(row_btn, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row_btn, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(row_btn, 8, 0);
        lv_obj_add_event_cb(row_btn, on_entry_clicked, LV_EVENT_CLICKED, &g_entry_binds[i]);

        lv_color_t ico_col = pal->text_muted;
        const char *ico_sym = pick_file_icon(ent, pal, &ico_col);
        lv_obj_t *ico = lv_label_create(row_btn);
        lv_label_set_text(ico, ico_sym);
        lv_obj_set_style_text_color(ico, ico_col, 0);
        lv_obj_set_style_text_font(ico, &lv_font_montserrat_16, 0);

        lv_obj_t *name = lv_label_create(row_btn);
        lv_label_set_text(name, ent->name);
        lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
        lv_obj_set_flex_grow(name, 1);
        lv_obj_set_style_text_font(name, &lv_font_montserrat_14, 0);

        lv_obj_t *meta = lv_label_create(row_btn);
        if (ent->is_dir) {
            lv_label_set_text(meta, "DIR");
            lv_obj_set_style_text_color(meta, pal->accent, 0);
        } else {
            char sz[24];
            nexa_fb_format_size(ent->size_bytes, sz, sizeof(sz));
            lv_label_set_text(meta, sz);
            lv_obj_set_style_text_color(meta, pal->text_muted, 0);
        }
        lv_obj_set_style_text_font(meta, &lv_font_montserrat_12, 0);

        lv_obj_t *del_btn = lv_button_create(row_wrap);
        lv_obj_set_size(del_btn, 42, 46);
        nexa_theme_apply_btn(del_btn, pal, lv_color_hex(0x3A1219), pal->danger);
        lv_obj_set_style_border_color(del_btn, pal->danger, 0);
        lv_obj_add_event_cb(del_btn, on_entry_delete_clicked, LV_EVENT_CLICKED, &g_entry_binds[i]);
        lv_obj_t *ldel = lv_label_create(del_btn);
        lv_label_set_text(ldel, LV_SYMBOL_TRASH);
        lv_obj_set_style_text_font(ldel, &lv_font_montserrat_16, 0);
        lv_obj_center(ldel);
    }

    update_back_override(app, ctx);
}

void nexa_screen_files_build(nexa_ui_app_t *app) {
    const nexa_palette_t *pal = nexa_theme_palette(app->settings.theme);
    files_ctx_t *ctx = (files_ctx_t *)calloc(1, sizeof(files_ctx_t));
    app->screen_ctx = ctx;

    lv_obj_t *root = app->content_area;

    /* Top toolbar (464x44) */
    lv_obj_t *bar = lv_obj_create(root);
    lv_obj_set_pos(bar, 8, 4);
    lv_obj_set_size(bar, app->portrait ? 304 : 464, 44);
    nexa_theme_apply_card(bar, pal, false);
    lv_obj_set_style_pad_all(bar, 5, 0);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(bar, 6, 0);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);

    ctx->btn_up = lv_button_create(bar);
    lv_obj_set_size(ctx->btn_up, 60, 34);
    nexa_theme_apply_btn(ctx->btn_up, pal, pal->surface_alt, pal->accent);
    lv_obj_add_event_cb(ctx->btn_up, on_up_clicked, LV_EVENT_CLICKED, app);
    lv_obj_t *lu = lv_label_create(ctx->btn_up);
    lv_label_set_text(lu, LV_SYMBOL_LEFT " Up");
    lv_obj_set_style_text_font(lu, &lv_font_montserrat_12, 0);
    lv_obj_center(lu);

    lv_obj_t *path_col = lv_obj_create(bar);
    lv_obj_remove_style_all(path_col);
    lv_obj_set_flex_grow(path_col, 1);
    lv_obj_set_height(path_col, 34);
    lv_obj_set_flex_flow(path_col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(path_col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(path_col, 1, 0);
    lv_obj_remove_flag(path_col, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_cwd = lv_label_create(path_col);
    lv_label_set_long_mode(ctx->lbl_cwd, LV_LABEL_LONG_DOT);
    lv_obj_set_width(ctx->lbl_cwd, lv_pct(100));
    lv_obj_set_style_text_font(ctx->lbl_cwd, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ctx->lbl_cwd, pal->text, 0);

    ctx->lbl_storage = lv_label_create(path_col);
    lv_label_set_long_mode(ctx->lbl_storage, LV_LABEL_LONG_DOT);
    lv_obj_set_width(ctx->lbl_storage, lv_pct(100));
    lv_obj_set_style_text_font(ctx->lbl_storage, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_storage, pal->text_muted, 0);

    ctx->btn_refresh = lv_button_create(bar);
    lv_obj_set_size(ctx->btn_refresh, 38, 34);
    nexa_theme_apply_btn(ctx->btn_refresh, pal, pal->surface_alt, pal->accent);
    lv_obj_add_event_cb(ctx->btn_refresh, on_refresh_clicked, LV_EVENT_CLICKED, app);
    lv_obj_t *lr = lv_label_create(ctx->btn_refresh);
    lv_label_set_text(lr, LV_SYMBOL_REFRESH);
    lv_obj_set_style_text_font(lr, &lv_font_montserrat_16, 0);
    lv_obj_center(lr);

    ctx->btn_clean = lv_button_create(bar);
    lv_obj_set_size(ctx->btn_clean, 84, 34);
    nexa_theme_apply_btn(ctx->btn_clean, pal, lv_color_hex(0x3A1219), pal->danger);
    lv_obj_set_style_border_color(ctx->btn_clean, pal->danger, 0);
    lv_obj_add_event_cb(ctx->btn_clean, on_clean_clicked, LV_EVENT_CLICKED, app);
    lv_obj_t *lcl = lv_label_create(ctx->btn_clean);
    lv_label_set_text(lcl, LV_SYMBOL_TRASH " Clean");
    lv_obj_set_style_text_font(lcl, &lv_font_montserrat_12, 0);
    lv_obj_center(lcl);

    /* Scrollable directory list (464x226) */
    ctx->list = lv_obj_create(root);
    lv_obj_set_pos(ctx->list, 8, 52);
    lv_obj_set_size(ctx->list, app->portrait ? 304 : 464, app->portrait ? 382 : 226);
    nexa_theme_apply_card(ctx->list, pal, false);
    lv_obj_set_style_pad_all(ctx->list, 6, 0);
    lv_obj_set_flex_flow(ctx->list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(ctx->list, 6, 0);

    /* Warning / empty banner */
    ctx->banner = lv_obj_create(root);
    lv_obj_set_pos(ctx->banner, app->portrait ? 8 : 30, 86);
    lv_obj_set_size(ctx->banner, app->portrait ? 304 : 420, app->portrait ? 218 : 150);
    nexa_theme_apply_card(ctx->banner, pal, false);
    lv_obj_set_style_border_color(ctx->banner, pal->warn, 0);
    lv_obj_set_flex_flow(ctx->banner, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(ctx->banner, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(ctx->banner, 8, 0);
    lv_obj_remove_flag(ctx->banner, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_banner_ico = lv_label_create(ctx->banner);
    lv_obj_set_style_text_font(ctx->lbl_banner_ico, &lv_font_montserrat_24, 0);
    lv_label_set_text(ctx->lbl_banner_ico, LV_SYMBOL_SD_CARD);

    ctx->lbl_banner = lv_label_create(ctx->banner);
    lv_obj_set_width(ctx->lbl_banner, app->portrait ? 268 : 384);
    lv_label_set_long_mode(ctx->lbl_banner, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(ctx->lbl_banner, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(ctx->lbl_banner, &lv_font_montserrat_14, 0);

    ctx->btn_retry = lv_button_create(ctx->banner);
    lv_obj_set_size(ctx->btn_retry, 128, 38);
    nexa_theme_apply_btn(ctx->btn_retry, pal, pal->accent_dim, pal->accent);
    lv_obj_set_style_border_color(ctx->btn_retry, pal->accent, 0);
    lv_obj_add_event_cb(ctx->btn_retry, on_refresh_clicked, LV_EVENT_CLICKED, app);
    lv_obj_t *lrt = lv_label_create(ctx->btn_retry);
    lv_label_set_text(lrt, "Retry Mount");
    lv_obj_set_style_text_font(lrt, &lv_font_montserrat_14, 0);
    lv_obj_center(lrt);

    /* File preview modal (464x274) */
    ctx->preview_modal = lv_obj_create(root);
    lv_obj_set_pos(ctx->preview_modal, 8, 4);
    lv_obj_set_size(ctx->preview_modal, app->portrait ? 304 : 464, app->portrait ? 430 : 274);
    nexa_theme_apply_card(ctx->preview_modal, pal, true);
    lv_obj_remove_flag(ctx->preview_modal, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_prev_title = lv_label_create(ctx->preview_modal);
    lv_obj_set_width(ctx->lbl_prev_title, app->portrait ? 130 : 286);
    lv_label_set_long_mode(ctx->lbl_prev_title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(ctx->lbl_prev_title, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ctx->lbl_prev_title, pal->accent, 0);
    lv_obj_align(ctx->lbl_prev_title, LV_ALIGN_TOP_LEFT, 0, 4);

    lv_obj_t *btn_prev_del = lv_button_create(ctx->preview_modal);
    lv_obj_set_size(btn_prev_del, 66, 30);
    lv_obj_align(btn_prev_del, LV_ALIGN_TOP_RIGHT, -74, -2);
    nexa_theme_apply_btn(btn_prev_del, pal, lv_color_hex(0x3A1219), pal->danger);
    lv_obj_set_style_border_color(btn_prev_del, pal->danger, 0);
    lv_obj_add_event_cb(btn_prev_del, on_preview_delete, LV_EVENT_CLICKED, app);
    lv_obj_t *lpd = lv_label_create(btn_prev_del);
    lv_label_set_text(lpd, "Delete");
    lv_obj_set_style_text_font(lpd, &lv_font_montserrat_12, 0);
    lv_obj_center(lpd);

    lv_obj_t *btn_close = lv_button_create(ctx->preview_modal);
    lv_obj_set_size(btn_close, 68, 30);
    lv_obj_align(btn_close, LV_ALIGN_TOP_RIGHT, 0, -2);
    nexa_theme_apply_btn(btn_close, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_close, on_close_preview, LV_EVENT_CLICKED, app);
    lv_obj_t *lc = lv_label_create(btn_close);
    lv_label_set_text(lc, "Close");
    lv_obj_set_style_text_font(lc, &lv_font_montserrat_12, 0);
    lv_obj_center(lc);

    lv_obj_t *prev_scroll = lv_obj_create(ctx->preview_modal);
    lv_obj_set_pos(prev_scroll, 0, 34);
    lv_obj_set_size(prev_scroll, app->portrait ? 282 : 444, app->portrait ? 374 : 220);
    lv_obj_set_style_bg_color(prev_scroll, pal->bg, 0);
    lv_obj_set_style_border_color(prev_scroll, pal->border, 0);
    lv_obj_set_style_border_width(prev_scroll, 1, 0);
    lv_obj_set_style_pad_all(prev_scroll, 8, 0);

    ctx->lbl_prev_body = lv_label_create(prev_scroll);
    lv_obj_set_width(ctx->lbl_prev_body, app->portrait ? 258 : 420);
    lv_label_set_long_mode(ctx->lbl_prev_body, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(ctx->lbl_prev_body, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(ctx->lbl_prev_body, pal->text, 0);
    lv_obj_add_flag(ctx->preview_modal, LV_OBJ_FLAG_HIDDEN);

    /* Confirmation backdrop + modal (380x186) */
    ctx->confirm_backdrop = lv_obj_create(root);
    lv_obj_remove_style_all(ctx->confirm_backdrop);
    lv_obj_set_pos(ctx->confirm_backdrop, 0, 0);
    lv_obj_set_size(ctx->confirm_backdrop, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(ctx->confirm_backdrop, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(ctx->confirm_backdrop, LV_OPA_60, 0);
    lv_obj_add_flag(ctx->confirm_backdrop, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(ctx->confirm_backdrop, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *conf_card = lv_obj_create(ctx->confirm_backdrop);
    lv_obj_set_size(conf_card, app->portrait ? 302 : 380, app->portrait ? 256 : 186);
    lv_obj_center(conf_card);
    nexa_theme_apply_card(conf_card, pal, false);
    lv_obj_set_style_border_color(conf_card, pal->danger, 0);
    lv_obj_set_style_border_width(conf_card, 2, 0);
    lv_obj_set_style_radius(conf_card, 12, 0);
    lv_obj_set_style_pad_all(conf_card, 14, 0);
    lv_obj_remove_flag(conf_card, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_conf_title = lv_label_create(conf_card);
    lv_obj_set_style_text_font(ctx->lbl_conf_title, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(ctx->lbl_conf_title, pal->danger, 0);
    lv_obj_align(ctx->lbl_conf_title, LV_ALIGN_TOP_MID, 0, 2);

    ctx->lbl_conf_body = lv_label_create(conf_card);
    lv_obj_set_width(ctx->lbl_conf_body, app->portrait ? 264 : 344);
    lv_label_set_long_mode(ctx->lbl_conf_body, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(ctx->lbl_conf_body, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(ctx->lbl_conf_body, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(ctx->lbl_conf_body, pal->text, 0);
    lv_obj_align(ctx->lbl_conf_body, LV_ALIGN_TOP_MID, 0, 36);

    lv_obj_t *btn_cancel = lv_button_create(conf_card);
    lv_obj_set_size(btn_cancel, app->portrait ? 128 : 162, 42);
    lv_obj_align(btn_cancel, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    nexa_theme_apply_btn(btn_cancel, pal, pal->surface_alt, pal->text);
    lv_obj_add_event_cb(btn_cancel, on_confirm_cancel, LV_EVENT_CLICKED, app);
    lv_obj_t *lcan = lv_label_create(btn_cancel);
    lv_label_set_text(lcan, "Cancel");
    lv_obj_set_style_text_font(lcan, &lv_font_montserrat_14, 0);
    lv_obj_center(lcan);

    lv_obj_t *btn_ok = lv_button_create(conf_card);
    lv_obj_set_size(btn_ok, app->portrait ? 128 : 162, 42);
    lv_obj_align(btn_ok, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    nexa_theme_apply_btn(btn_ok, pal, pal->danger, lv_color_hex(0xFFFFFF));
    lv_obj_set_style_border_color(btn_ok, pal->danger, 0);
    lv_obj_add_event_cb(btn_ok, on_confirm_ok, LV_EVENT_CLICKED, app);
    ctx->lbl_conf_ok = lv_label_create(btn_ok);
    lv_label_set_text(ctx->lbl_conf_ok, "Delete");
    lv_obj_set_style_text_font(ctx->lbl_conf_ok, &lv_font_montserrat_14, 0);
    lv_obj_center(ctx->lbl_conf_ok);

    lv_obj_add_flag(ctx->confirm_backdrop, LV_OBJ_FLAG_HIDDEN);

    /* Alpha Bot loading overlay */
    nexa_ui_loading_create(&ctx->loading, root, pal, 286, 146);

    /* Floating toast feedback pill */
    ctx->toast_pill = lv_obj_create(root);
    lv_obj_set_size(ctx->toast_pill, LV_SIZE_CONTENT, 32);
    lv_obj_align(ctx->toast_pill, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_obj_set_style_bg_color(ctx->toast_pill, pal->surface, 0);
    lv_obj_set_style_bg_opa(ctx->toast_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ctx->toast_pill, 1, 0);
    lv_obj_set_style_radius(ctx->toast_pill, 16, 0);
    lv_obj_set_style_pad_hor(ctx->toast_pill, 14, 0);
    lv_obj_set_style_pad_ver(ctx->toast_pill, 4, 0);
    lv_obj_remove_flag(ctx->toast_pill, LV_OBJ_FLAG_SCROLLABLE);

    ctx->lbl_toast = lv_label_create(ctx->toast_pill);
    lv_obj_set_style_text_font(ctx->lbl_toast, &lv_font_montserrat_12, 0);
    lv_obj_center(ctx->lbl_toast);
    lv_obj_add_flag(ctx->toast_pill, LV_OBJ_FLAG_HIDDEN);

    (void)nexa_fb_refresh(&app->fb, app->hal);
    rebuild_file_list(app);
}
