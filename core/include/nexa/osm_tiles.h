#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NEXA_OSM_TILE_SIZE 256
#define NEXA_OSM_MIN_ZOOM  6
#define NEXA_OSM_MAX_ZOOM  16

typedef struct {
    const char *name;
    const char *aliases;
    double lat;
    double lon;
    uint8_t suggest_zoom;
} nexa_poi_t;

void nexa_osm_latlon_to_world_px(double lat, double lon, uint8_t zoom,
                                 int32_t *out_wx, int32_t *out_wy);
void nexa_osm_world_px_to_latlon(int32_t wx, int32_t wy, uint8_t zoom,
                                 double *out_lat, double *out_lon);
float nexa_geo_distance_km(double lat1, double lon1, double lat2, double lon2);
float nexa_geo_bearing_deg(double lat1, double lon1, double lat2, double lon2);
const char *nexa_geo_compass(float bearing_deg);

/* Normalizes UTF-8 Vietnamese/ASCII text to lowercase plain ASCII for matching */
void nexa_text_fold_ascii(const char *src, char *dst, size_t dst_len);
bool nexa_osm_find_poi(const char *query, nexa_poi_t *out);
size_t nexa_osm_poi_count(void);
const nexa_poi_t *nexa_osm_poi_at(size_t idx);

#ifdef __cplusplus
}
#endif
