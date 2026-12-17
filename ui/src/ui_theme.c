#include "nexa_ui/ui_app.h"

static nexa_palette_t g_palettes[NEXA_THEME_COUNT];
static bool g_palettes_inited = false;

static void init_palettes(void) {
    if (g_palettes_inited) return;
    g_palettes_inited = true;

    /* 0: Slate Cyan (Default tactical dark) */
    g_palettes[NEXA_THEME_SLATE_CYAN] = (nexa_palette_t){
        .bg          = lv_color_hex(0x0B1220),
        .surface     = lv_color_hex(0x162033),
        .surface_alt = lv_color_hex(0x1F2D46),
        .border      = lv_color_hex(0x2D3F5E),
        .accent      = lv_color_hex(0x22D3EE),
        .accent_dim  = lv_color_hex(0x0E4F61),
        .warn        = lv_color_hex(0xF59E0B),
        .danger      = lv_color_hex(0xEF4444),
        .ok          = lv_color_hex(0x10B981),
        .text        = lv_color_hex(0xF8FAFC),
        .text_muted  = lv_color_hex(0x94A3B8),
    };

    /* 1: Tactical Amber */
    g_palettes[NEXA_THEME_TACTICAL_AMBER] = (nexa_palette_t){
        .bg          = lv_color_hex(0x111317),
        .surface     = lv_color_hex(0x1B1F26),
        .surface_alt = lv_color_hex(0x262C36),
        .border      = lv_color_hex(0x3B4252),
        .accent      = lv_color_hex(0xF59E0B),
        .accent_dim  = lv_color_hex(0x5C3D08),
        .warn        = lv_color_hex(0xFBBF24),
        .danger      = lv_color_hex(0xEF4444),
        .ok          = lv_color_hex(0x22C55E),
        .text        = lv_color_hex(0xF8FAFC),
        .text_muted  = lv_color_hex(0xA1A1AA),
    };

    /* 2: High Contrast */
    g_palettes[NEXA_THEME_HIGH_CONTRAST] = (nexa_palette_t){
        .bg          = lv_color_hex(0x000000),
        .surface     = lv_color_hex(0x10141C),
        .surface_alt = lv_color_hex(0x1C2433),
        .border      = lv_color_hex(0x64748B),
        .accent      = lv_color_hex(0x38BDF8),
        .accent_dim  = lv_color_hex(0x0B4A6F),
        .warn        = lv_color_hex(0xFACC15),
        .danger      = lv_color_hex(0xF87171),
        .ok          = lv_color_hex(0x4ADE80),
        .text        = lv_color_hex(0xFFFFFF),
        .text_muted  = lv_color_hex(0xCBD5E1),
    };
}

const nexa_palette_t *nexa_theme_palette(nexa_theme_id_t theme) {
    init_palettes();
    if ((int)theme < 0 || theme >= NEXA_THEME_COUNT) {
        theme = NEXA_THEME_SLATE_CYAN;
    }
    return &g_palettes[theme];
}

void nexa_theme_apply_card(lv_obj_t *obj, const nexa_palette_t *pal, bool highlighted) {
    lv_obj_set_style_bg_color(obj, pal->surface, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(obj, highlighted ? pal->accent : pal->border, 0);
    lv_obj_set_style_border_width(obj, highlighted ? 2 : 1, 0);
    lv_obj_set_style_radius(obj, 10, 0);
    lv_obj_set_style_pad_all(obj, 8, 0);
}

void nexa_theme_apply_btn(lv_obj_t *btn, const nexa_palette_t *pal, lv_color_t bg_col, lv_color_t fg_col) {
    lv_obj_set_style_bg_color(btn, bg_col, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(btn, pal->border, 0);
    lv_obj_set_style_border_width(btn, 1, 0);
    lv_obj_set_style_radius(btn, 8, 0);
    lv_obj_set_style_text_color(btn, fg_col, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);

    lv_obj_set_style_border_color(btn, pal->accent, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(btn, LV_OPA_80, LV_STATE_PRESSED);
    lv_obj_set_style_translate_y(btn, 1, LV_STATE_PRESSED);
}
