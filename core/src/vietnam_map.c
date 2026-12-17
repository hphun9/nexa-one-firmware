#include "nexa/vietnam_map.h"
#include <stdlib.h>
#include <string.h>
#include "vietnam_data.inc"

size_t nexa_map_place_count(void) {
    return sizeof(places) / sizeof(places[0]);
}

const nexa_place_t *nexa_map_place(size_t index) {
    return index < nexa_map_place_count() ? &places[index] : NULL;
}

static int clamp(int n, int lo, int hi) {
    return n < lo ? lo : (n > hi ? hi : n);
}

void nexa_map_fit(nexa_map_t *view) {
    view->center = (nexa_geo_t){15950, 108000};
    view->zoom = 0;
}

void nexa_map_zoom(nexa_map_t *view, int delta) {
    view->zoom = clamp(view->zoom + delta, 0, NEXA_MAP_MAX_ZOOM);
    if (!view->zoom) nexa_map_fit(view);
}

/* Equirectangular, standard parallel 16 N. One degree of longitude
 * spans ~0.961 degrees of latitude here. Both viewports fit at 1x. */
static int scale(const nexa_map_t *view) {
    int vertical = (view->height - 20) * 1000 / 15000;
    int horizontal = (view->width - 32) * 1000 / 12000;
    int base = vertical < horizontal ? vertical : horizontal;
    return (base > 0 ? base : 1) << view->zoom;
}

nexa_pixel_t nexa_map_project(const nexa_map_t *view, nexa_geo_t point) {
    int s = scale(view);
    return (nexa_pixel_t){
        view->width / 2 + (point.lon - view->center.lon) * s / 1040,
        view->height / 2 - (point.lat - view->center.lat) * s / 1000
    };
}

nexa_geo_t nexa_map_unproject(const nexa_map_t *view, nexa_pixel_t pixel) {
    int s = scale(view);
    return (nexa_geo_t){
        view->center.lat - (pixel.y - view->height / 2) * 1000 / s,
        view->center.lon + (pixel.x - view->width / 2) * 1040 / s
    };
}

void nexa_map_pan(nexa_map_t *view, int dx, int dy) {
    nexa_geo_t next = nexa_map_unproject(view, (nexa_pixel_t){view->width / 2 - dx, view->height / 2 - dy});
    view->center.lat = clamp(next.lat, 8500, 23500);
    view->center.lon = clamp(next.lon, 102000, 114000);
}

void nexa_map_focus(nexa_map_t *view, nexa_geo_t point) {
    view->center = point;
    if (view->zoom < 2) view->zoom = 2;
    nexa_map_pan(view, 0, 0);
}

int nexa_map_scale_pixels(const nexa_map_t *view, int km) {
    return (km * scale(view) + 55) / 111;
}

static nexa_pixel_t vertex(const nexa_map_t *v, size_t i) {
    return nexa_map_project(v, (nexa_geo_t){coast[i].lat, 100000 + coast[i].east});
}

/* Toggle scanline crossings directly in the zeroed canvas. Edges left of
 * the viewport still affect parity. Count each shared vertex only once. */
static void crossing(const nexa_map_t *v, uint16_t *buf, nexa_pixel_t a, nexa_pixel_t b) {
    if (a.y > b.y) {
        nexa_pixel_t tmp = a;
        a = b;
        b = tmp;
    }
    int end = clamp(b.y, 0, v->height);
    for (int y = clamp(a.y, 0, end); y < end; ++y) {
        int x = a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y);
        if (x < v->width) buf[y * v->width + (x < 0 ? 0 : x)] ^= 1;
    }
}

static void outline(const nexa_map_t *v, uint16_t *buf, nexa_pixel_t a, nexa_pixel_t b, uint16_t color) {
    int dx = abs(b.x - a.x), dy = -abs(b.y - a.y);
    int sx = a.x < b.x ? 1 : -1, sy = a.y < b.y ? 1 : -1;
    int error = dx + dy;
    for (;;) {
        if (a.x >= 0 && a.x < v->width && a.y >= 0 && a.y < v->height)
            buf[a.y * v->width + a.x] = color;
        if (a.x == b.x && a.y == b.y) break;
        int twice = 2 * error;
        if (twice >= dy) { error += dy; a.x += sx; }
        if (twice <= dx) { error += dx; a.y += sy; }
    }
}

static void rings(const nexa_map_t *v, uint16_t *buf, int pass, uint16_t edge) {
    size_t start = 0;
    for (size_t r = 0; r < sizeof(ring_lengths) / sizeof(ring_lengths[0]); ++r) {
        size_t end = start + ring_lengths[r];
        nexa_pixel_t a = vertex(v, end - 1);
        for (size_t i = start; i < end; ++i) {
            nexa_pixel_t b = vertex(v, i);
            if (pass == 0) crossing(v, buf, a, b);
            else outline(v, buf, a, b, edge);
            a = b;
        }
        start = end;
    }
}

void nexa_map_render(const nexa_map_t *v, uint16_t *buf,
                     uint16_t sea, uint16_t grid, uint16_t land, uint16_t edge) {
    memset(buf, 0, (size_t)v->width * v->height * sizeof(*buf));
    rings(v, buf, 0, edge);
    for (int y = 0; y < v->height; ++y) {
        int inside = 0;
        uint16_t *row = buf + y * v->width;
        for (int x = 0; x < v->width; ++x) {
            inside ^= row[x];
            row[x] = inside ? land : sea;
        }
    }

    /* Geographic grid at 4, 2, 1, 0.5 or 0.25 degree intervals. */
    int step = 4000 >> v->zoom;
    for (int lat = 0; lat <= 36000; lat += step) {
        int y = nexa_map_project(v, (nexa_geo_t){lat, 0}).y;
        if (y < 0 || y >= v->height) continue;
        for (int x = 0; x < v->width; x += 3)
            if (buf[y * v->width + x] == sea) buf[y * v->width + x] = grid;
    }
    for (int lon = 84000; lon <= 132000; lon += step) {
        int x = nexa_map_project(v, (nexa_geo_t){0, lon}).x;
        if (x < 0 || x >= v->width) continue;
        for (int y = 0; y < v->height; y += 3)
            if (buf[y * v->width + x] == sea) buf[y * v->width + x] = grid;
    }
    rings(v, buf, 1, edge);
}
