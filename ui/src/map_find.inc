/* Keep the large name index out of RAM until the user submits a query. */
static void city_close(map_ctx_t *m) {
    lv_obj_delete(m->dialog);
    m->dialog = NULL;
}
static void city_choose(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    map_ctx_t *m = app->screen_ctx;
    for (int i = 0; i < m->hits; i++)
        if (m->hit[i].btn == lv_event_get_target(e)) {
            nexa_osm_world_px_to_latlon(m->hit[i].x, m->hit[i].y, 18, &m->osm_lat, &m->osm_lon);
            m->target_lat = m->osm_lat;
            m->target_lon = m->osm_lon;
            snprintf(m->target_name, sizeof(m->target_name), "%s", m->hit[i].name);
            m->selected = NULL;
            m->has_target = true;
            m->show_center = false;
            m->osm_mode = true;
            m->osm_zoom = 18;
            city_close(m);
            snap_native(m);
            redraw(m);
            return;
        }
}
static void city_results(map_ctx_t *m) {
    city_t *c = &m->city;
    char key[64];
    nexa_text_fold_ascii(lv_textarea_get_text(m->field), key, sizeof(key));
    if (strlen(key) < 2) {
        lv_label_set_text(m->notice, "Nhập ít nhất 2 ký tự");
        return;
    }
    uint8_t *buf = malloc(c->directory);
    m->hits = 0;
    if (!buf || !city_read(m, c->base - c->directory, buf, c->directory) ||
        city_crc(buf, c->directory) != c->directory_crc) {
        free(buf);
        lv_label_set_text(m->notice, "Lỗi dữ liệu hoặc bộ nhớ");
        return;
    }
    int32_t cx, cy;
    nexa_osm_latlon_to_world_px(m->osm_lat, m->osm_lon, 18, &cx, &cy);
    const uint8_t *p = buf, *end = p + c->directory;
    while (end - p >= 10) {
        int n = p[9];
        if (!n || n > 47 || end - p < 10 + n || p[8] > 2)
            break;
        uint32_t x = city_u32(p), y = city_u32(p + 4);
        int rank = p[8];
        char name[48], fold[64];
        memcpy(name, p + 10, n);
        name[n] = 0;
        p += 10 + n;
        nexa_text_fold_ascii(name, fold, sizeof(fold));
        const char *match = strstr(fold, key);
        if (!match || x >= 1u << 26 || y >= 1u << 26 || !city_id(c, x / CITY_SIDE, y / CITY_SIDE))
            continue;
        int dist = abs((int)x - cx) + abs((int)y - cy);
        int score =
            (strcmp(fold, key) ? (match == fold ? 1 : 2) : 0) * 100000000 + rank * 10000000 + dist;
        int where = 0;
        while (where < m->hits && m->hit[where].score <= score)
            where++;
        if (where >= 12)
            continue;
        if (m->hits < 12)
            m->hits++;
        for (int j = m->hits - 1; j > where; j--)
            m->hit[j] = m->hit[j - 1];
        city_hit_t *r = &m->hit[where];
        r->score = score;
        r->x = (int)x;
        r->y = (int)y;
        strcpy(r->name, name);
    }
    bool valid = p == end;
    free(buf);
    if (!valid || !m->hits) {
        lv_label_set_text(m->notice, valid ? "Không tìm thấy - thử tên khác" : "Lỗi dữ liệu");
        return;
    }
    lv_obj_add_flag(m->keys, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(m->notice, LV_OBJ_FLAG_HIDDEN);
    lv_obj_t *list = lv_obj_create(m->dialog);
    lv_obj_remove_style_all(list);
    lv_obj_set_pos(list, 0, 52);
    int w = m->view.width;
    lv_obj_set_size(list, w, m->view.height - 4);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    for (int i = 0; i < m->hits; i++) {
        city_hit_t *r = &m->hit[i];
        r->btn = button(m->app, list, r->name, 6, i * 48, w - 14, 44, city_choose);
        lv_obj_t *l = lv_obj_get_child(r->btn, 0);
        lv_obj_set_style_text_font(l, &nexa_vi_14, 0);
        lv_obj_set_width(l, w - 34);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    }
}
static void city_event(lv_event_t *e) {
    map_ctx_t *m = lv_event_get_user_data(e);
    if (lv_event_get_code(e) == LV_EVENT_READY)
        city_results(m);
    else
        city_close(m);
}
static void city_find(lv_event_t *e) {
    nexa_ui_app_t *app = lv_event_get_user_data(e);
    map_ctx_t *m = app->screen_ctx;
    if (m->dialog || !m->city.count)
        return;
    int w = m->view.width, h = m->view.height + HEADER;
    lv_obj_t *d = m->dialog = lv_obj_create(app->content_area);
    lv_obj_remove_style_all(d);
    lv_obj_set_size(d, w, h);
    lv_obj_set_style_bg_color(d, m->pal->bg, 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    lv_obj_remove_flag(d, LV_OBJ_FLAG_SCROLLABLE);
    m->field = lv_textarea_create(d);
    lv_textarea_set_one_line(m->field, true);
    lv_obj_set_size(m->field, w - 68, 44);
    lv_obj_set_pos(m->field, 6, 4);
    lv_textarea_set_placeholder_text(m->field, "TP.HCM: cho ben thanh");
    lv_textarea_set_max_length(m->field, 40);
    lv_obj_t *close = lv_button_create(d);
    lv_obj_set_pos(close, w - 54, 4);
    lv_obj_set_size(close, 48, 44);
    lv_obj_add_event_cb(close, city_event, LV_EVENT_CLICKED, m);
    lv_obj_t *x = lv_label_create(close);
    lv_label_set_text(x, LV_SYMBOL_CLOSE);
    lv_obj_center(x);
    m->notice = label(d, "Tên đường hoặc địa danh, gõ không dấu", 10, 58, m->pal->text);
    lv_obj_set_style_text_font(m->notice, &nexa_vi_14, 0);
    lv_obj_set_width(m->notice, w - 16);
    label(d, "OpenStreetMap contributors / ODbL", 10, 87, m->pal->text_muted);
    m->keys = lv_keyboard_create(d);
    lv_obj_set_align(m->keys, LV_ALIGN_TOP_LEFT);
    int kh = w < h ? 254 : 210;
    lv_obj_set_size(m->keys, w, kh);
    lv_obj_set_pos(m->keys, 0, h - kh);
    lv_keyboard_set_textarea(m->keys, m->field);
    lv_obj_add_event_cb(m->keys, city_event, LV_EVENT_READY, m);
    lv_obj_add_event_cb(m->keys, city_event, LV_EVENT_CANCEL, m);
}
