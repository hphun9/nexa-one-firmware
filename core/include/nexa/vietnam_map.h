#pragma once

#include <stddef.h>
#include <stdint.h>

#define NEXA_MAP_MAX_ZOOM 4

/* Positive north and east, in thousandths of a degree. */
typedef struct { int32_t lat, lon; } nexa_geo_t;
typedef struct { int x, y; } nexa_pixel_t;

typedef struct {
    const char *name;
    nexa_geo_t point;
    uint8_t min_zoom;
} nexa_place_t;

typedef struct {
    int width, height;
    nexa_geo_t center;
    int zoom;
} nexa_map_t;

size_t nexa_map_place_count(void);
const nexa_place_t *nexa_map_place(size_t index);
void nexa_map_fit(nexa_map_t *view);
void nexa_map_zoom(nexa_map_t *view, int delta);
void nexa_map_pan(nexa_map_t *view, int dx, int dy);
void nexa_map_focus(nexa_map_t *view, nexa_geo_t point);
nexa_pixel_t nexa_map_project(const nexa_map_t *view, nexa_geo_t point);
nexa_geo_t nexa_map_unproject(const nexa_map_t *view, nexa_pixel_t pixel);
int nexa_map_scale_pixels(const nexa_map_t *view, int km);

/* Render a tightly packed RGB565 surface of width * height pixels. */
void nexa_map_render(const nexa_map_t *view, uint16_t *pixels,
                     uint16_t sea, uint16_t grid, uint16_t land, uint16_t edge);
