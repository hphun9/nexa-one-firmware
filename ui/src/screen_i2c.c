#include "nexa_ui/ui_app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    lv_obj_t *label;
    char list[600];
} bus_view_t;

static void scan(lv_event_t *evt) {
    nexa_ui_app_t *app = lv_event_get_user_data(evt);
    bus_view_t *v = app->screen_ctx;
    if (!app->hal->i2c_probe) {
        lv_label_set_text(v->label, "I2C không khả dụng.");
        return;
    }
    v->list[0] = 0;
    for (int addr = 8; addr < 0x78; addr++) {
        if (addr == 0x18 || addr == 0x55) continue;
        int rc = app->hal->i2c_probe(app->hal->ctx, addr);
        if (rc < 0) {
            lv_label_set_text(v->label, "Bus bận hoặc lỗi. Dừng âm thanh rồi thử lại.");
            return;
        }
        if (rc) {
            size_t end = strlen(v->list);
            snprintf(v->list + end, sizeof(v->list) - end, "0x%02X ", (unsigned)addr);
        }
    }
    lv_label_set_text(v->label, v->list[0] ? v->list : "Chưa thấy thiết bị ngoài.");
}

void nexa_screen_i2c_build(nexa_ui_app_t *app) {
    const nexa_palette_t *p = nexa_theme_palette(app->settings.theme);
    bus_view_t *v = calloc(1, sizeof(*v));
    if (!v) return;
    app->screen_ctx = v;
    lv_obj_t *root = app->content_area;
    lv_obj_t *title = lv_label_create(root);
    lv_label_set_text(title, "P4    /    SDA 38     SCL 39    /    I2C");
    lv_obj_set_style_text_font(title, app->portrait ? &lv_font_montserrat_16 : &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, p->accent, 0);
    lv_obj_set_pos(title, 20, 22);
    lv_obj_t *pane = lv_obj_create(root);
    lv_obj_set_pos(pane, 16, 66);
    lv_obj_set_size(pane, app->portrait ? 288 : 448, app->portrait ? 268 : 130);
    nexa_theme_apply_card(pane,p,true);
    lv_obj_set_scroll_dir(pane, LV_DIR_VER);
    v->label = lv_label_create(pane);
    lv_obj_set_width(v->label, app->portrait ? 256 : 404);
    lv_obj_set_style_text_font(v->label,&nexa_vi_16,0);
    lv_obj_set_style_text_color(v->label,p->text,0);
    lv_label_set_text(v->label,"Quét địa chỉ ngoài. Bỏ qua loa (0x18) và cảm ứng (0x55). Không ghi dữ liệu.");
    lv_obj_t *button = lv_button_create(root);
    nexa_theme_apply_btn(button,p,p->accent_dim,p->accent);
    lv_obj_set_size(button, 192, 48);
    lv_obj_set_pos(button, app->portrait ? 64 : 144, app->portrait ? 358 : 214);
    lv_obj_t *label = lv_label_create(button);
    lv_obj_set_style_text_font(label,&nexa_vi_16,0);
    lv_label_set_text(label,"Quét I2C");
    lv_obj_center(label);
    lv_obj_add_event_cb(button,scan,LV_EVENT_CLICKED,app);
}
