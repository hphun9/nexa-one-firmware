/* NXCITY01: little-endian records. World coordinates are z18 Web Mercator pixels.
 * A z15 viewport touches at most nine cells. Cache only validated blocks. */
static uint32_t city_u32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static int city_i16(const uint8_t *p) { return (int16_t)(p[0] | (unsigned)p[1] << 8); }
static uint32_t city_crc(const uint8_t *p, size_t n) {
    uint32_t table[16];
    for (unsigned i = 0; i < 16; i++) {
        uint32_t r = i;
        for (int j = 0; j < 4; j++)
            r = (r >> 1) ^ ((r & 1) ? 0xedb88320u : 0);
        table[i] = r;
    }
    uint32_t r = ~0u;
    while (n--) {
        r ^= *p++;
        r = (r >> 4) ^ table[r & 15];
        r = (r >> 4) ^ table[r & 15];
    }
    return ~r;
}
static bool city_read(map_ctx_t *m, unsigned off, uint8_t *buf, size_t len) {
    const nexa_hal_t *h = m->app->hal;
    size_t got = 0;
    uint32_t total = 0;
    if (!h || !h->sd_read_file_chunk ||
        h->sd_read_file_chunk(h->ctx, CITY_PATH, off, buf, len, &got, &total) != NEXA_OK || got != len)
        return false;
    if (!off)
        m->city.size = total;
    return total == m->city.size;
}
static bool city_open(map_ctx_t *m) {
    city_t *c = &m->city;
    uint8_t h[128];
    if (!city_read(m, 0, h, sizeof(h)) || memcmp(h, "NXCITY01", 8))
        return false;
    uint32_t n = city_u32(h + 8), d = city_u32(h + 12), g = city_u32(h + 16);
    if (!n || n % 16 || n > sizeof(c->index) || !d || d > 2097152 || g > 33554432 ||
        128 + n + d + g != c->size || city_u32(h + 28) > CITY_BLOCK)
        return false;
    if (!city_read(m, 128, c->index, n) || city_crc(c->index, n) != city_u32(h + 20))
        return false;
    uint32_t prev = 0, offset = 0;
    for (unsigned i = 0; i < n; i += 16) {
        uint8_t *p = c->index + i;
        uint32_t key = city_u32(p), len = city_u32(p + 8);
        uint32_t sorted = (key << 16) | (key >> 16);
        if (sorted <= prev || (key & 0x80008000u) || city_u32(p + 4) != offset || !len ||
            len > CITY_BLOCK || len > g - offset)
            return false;
        prev = sorted;
        offset += len;
    }
    if (offset != g)
        return false;
    c->base = 128 + n + d;
    c->directory = d;
    c->directory_crc = city_u32(h + 24);
    c->count = n / 16;
    return true;
}
static int city_id(city_t *c, int x, int y) {
    if (x < 0 || y < 0 || x >= 32768 || y >= 32768)
        return 0;
    int a = 0, b = (int)c->count;
    while (a < b) {
        int i = (a + b) / 2;
        const uint8_t *p = c->index + 16 * i;
        int dx = city_i16(p) - x, dy = city_i16(p + 2) - y;
        if (!dx && !dy)
            return i + 1;
        if (dx < 0 || (!dx && dy < 0))
            a = i + 1;
        else
            b = i;
    }
    return 0;
}
static bool city_here(map_ctx_t *m) {
    int32_t x, y;
    nexa_osm_latlon_to_world_px(m->osm_lat, m->osm_lon, 18, &x, &y);
    return city_id(&m->city, x / CITY_SIDE, y / CITY_SIDE) != 0;
}
static bool city_valid(const uint8_t *p, size_t n) {
    while (n) {
        if (n < 3)
            return false;
        unsigned type = p[0] & 127, count = p[1], name = p[2], len = 3 + name + 4 * count;
        if (type > 8 || !count || count > 128 || (type >= 7 ? count != 1 : count < 2) || name > 47 ||
            len > n || memchr(p + 3, 0, name))
            return false;
        for (unsigned i = 3 + name; i < len; i += 2)
            if (city_i16(p + i) < -CITY_SIDE || city_i16(p + i) > 2 * CITY_SIDE)
                return false;
        p += len;
        n -= len;
    }
    return true;
}
static const uint8_t *city_load(map_ctx_t *m, int id, unsigned *size) {
    city_t *c = &m->city;
    const uint8_t *p = c->index + 16 * (id - 1);
    *size = city_u32(p + 8);
    city_block_t *b = c->cache;
    for (int i = 0; i < CITY_SLOTS; i++) {
        city_block_t *t = &c->cache[i];
        if (t->id == id) {
            t->tick = ++c->clock;
            return t->data;
        }
        if (t->tick < b->tick)
            b = t;
    }
    b->id = 0;
    if (!city_read(m, c->base + city_u32(p + 4), b->data, *size) ||
        city_crc(b->data, *size) != city_u32(p + 12) || !city_valid(b->data, *size))
        return NULL;
    b->id = id;
    b->tick = ++c->clock;
    return b->data;
}
static uint16_t ink(uint32_t rgb) { return lv_color_to_u16(lv_color_hex(rgb)); }
static void stroke(map_ctx_t *m, int x, int y, int u, int v, int r, uint16_t color) {
    int dx = abs(u - x), dy = abs(v - y), steps = dx > dy ? dx : dy;
    if (!steps)
        steps = 1;
    for (int i = 0; i <= steps; i++) {
        int a = x + (u - x) * i / steps, b = y + (v - y) * i / steps;
        if (a < -r || a >= m->view.width + r || b < -r || b >= m->view.height + r)
            continue;
        for (int j = -r; j <= r; j++)
            if (b + j >= 0 && b + j < m->view.height)
                for (int k = -r; k <= r; k++)
                    if (a + k >= 0 && a + k < m->view.width && j * j + k * k <= r * r + 1)
                        m->pixels[(b + j) * m->view.width + a + k] = color;
    }
}
static void city_label(map_ctx_t *m, const uint8_t *p, int x, int y, bool poi) {
    int w = m->view.width, h = m->view.height;
    if (!p[2] || m->used >= MAX_LABELS || x < 0 || x >= w || y < 8 || y >= h - 36)
        return;
    char name[48];
    memcpy(name, p + 3, p[2]);
    name[p[2]] = 0;
    for (int i = 0; i < m->used; i++)
        if (!strcmp(lv_label_get_text(m->labels[i]), name))
            return;
    int width = lv_text_get_width(name, p[2], &nexa_vi_14, 0) + 8;
    int left = x - width / 2;
    if (left < 5)
        left = 5;
    if (left + width > w - 5)
        left = w - 5 - width;
    for (int i = 0; i < 2; i++) {
        int top = y + (i ? 6 : -23);
        lv_area_t box = {left, top, left + width, top + 18};
        if (!fits(m, box) || box.y2 > h - 29 ||
            (box.x1 < w / 2 + 14 && box.x2 > w / 2 - 14 && box.y1 < h / 2 + 6 && box.y2 > h / 2 - 32))
            continue;
        if (box.x1 < 70 && box.y1 < 50)
            continue;
        lv_obj_t *l = m->labels[m->used];
        m->bounds[m->used++] = box;
        lv_obj_set_style_text_font(l, &nexa_vi_14, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(poi ? 0x08625f : 0x22354b), 0);
        lv_obj_set_style_bg_color(l, lv_color_hex(poi ? 0xd5faf1 : 0xffffff), 0);
        lv_label_set_text(l, name);
        lv_obj_set_pos(l, left, top);
        lv_obj_remove_flag(l, LV_OBJ_FLAG_HIDDEN);
        break;
    }
}
static void city_feature(map_ctx_t *m, const uint8_t *p, int ox, int oy, int factor, int pass) {
    int type = p[0] & 127;
    const uint8_t *q = p + 3 + p[2];
    int x = m->view.width / 2 + (ox + city_i16(q)) / factor,
        y = m->view.height / 2 + (oy + city_i16(q + 2)) / factor;
    if (type >= 7) {
        if (pass == 2 && (type == 7 || factor <= 2)) {
            draw_dot(m, x, y, 4, ink(0x078a80), ink(0xffffff));
            city_label(m, p, x, y, true);
        }
        return;
    }
    if (pass == 2 || (!type && pass != 0) || (type == 1 && factor > 2) || (type == 2 && factor > 4))
        return;
    if (pass == 3 && type < 4)
        return;
    if (pass == 4 && type >= 4)
        return;
    int radius = (type == 0 ? 6 : type >= 5 ? 5 : type == 4 ? 4 : type == 3 ? 3 : type == 2 ? 2 : 1);
    if (factor >= 4)
        radius /= 2;
    uint16_t color = ink(!type       ? 0x86cbed
                         : !pass     ? 0xb4c1c9
                         : type >= 5 ? 0xffc366
                         : type == 4 ? 0xffdf96
                         : type == 1 ? 0xbac6b4
                                     : 0xffffff);
    int best = 0, bx = 0, by = 0;
    for (int i = 1; i < p[1]; i++) {
        q += 4;
        int a = m->view.width / 2 + (ox + city_i16(q)) / factor,
            b = m->view.height / 2 + (oy + city_i16(q + 2)) / factor;
        if (!((x < -8 && a < -8) || (y < -8 && b < -8) ||
              (x >= m->view.width + 8 && a >= m->view.width + 8) ||
              (y >= m->view.height + 8 && b >= m->view.height + 8))) {
            if (pass < 2)
                stroke(m, x, y, a, b, radius + (!pass && type), color);
            else {
                int dx = a - x, dy = b - y, len = dx * dx + dy * dy;
                int cx = (x + a) / 2, cy = (y + b) / 2;
                if (len > best && cx >= 0 && cx < m->view.width && cy >= 0 && cy < m->view.height) {
                    best = len;
                    bx = cx;
                    by = cy;
                }
                if ((p[0] & 128) && len >= 900 && factor <= 4) {
                    float size = sqrtf((float)len);
                    int sx = (int)lroundf(dx * 5 / size), sy = (int)lroundf(dy * 5 / size);
                    for (int k = -1; k <= 1; k += 2)
                        stroke(m, cx + sx, cy + sy, cx - sx + k * sy, cy - sy - k * sx, 1,
                               ink(0x23528b));
                }
            }
        }
        x = a;
        y = b;
    }
    if (pass >= 3 && best >= (factor >= 4 ? 900 : 100))
        city_label(m, p, bx, by, false);
}
static bool city_draw(map_ctx_t *m) {
    int w = m->view.width, h = m->view.height, f = 1 << (18 - m->osm_zoom);
    int32_t x, y;
    nexa_osm_latlon_to_world_px(m->osm_lat, m->osm_lon, 18, &x, &y);
    for (int i = 0; i < w * h; i++)
        m->pixels[i] = ink(0xe3e9e1);
    bool any = false;
    for (int pass = 0; pass < 5; pass++) {
        for (int u = (x - w / 2 * f) / CITY_SIDE; u <= (x + w / 2 * f) / CITY_SIDE; u++) {
            for (int v = (y - h / 2 * f) / CITY_SIDE; v <= (y + h / 2 * f) / CITY_SIDE; v++) {
                int id = city_id(&m->city, u, v);
                if (!id)
                    continue;
                unsigned size;
                const uint8_t *p = city_load(m, id, &size);
                if (!p)
                    return false;
                any = true;
                const uint8_t *end = p + size;
                for (; p < end; p += 3 + p[2] + 4 * p[1])
                    city_feature(m, p, u * CITY_SIDE - x, v * CITY_SIDE - y, f, pass);
            }
        }
    }
    return any;
}
