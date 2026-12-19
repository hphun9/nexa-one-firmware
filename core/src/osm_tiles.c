#include "nexa/osm_tiles.h"
#include <ctype.h>
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static const nexa_poi_t VIETNAM_POIS[] = {
    { "TP.HCM (Q1)",       "ho chi minh|tphcm|hcm|sai gon|saigon|ben thanh|quan 1|q1",  10.7725, 106.6980, 14 },
    { "Thu Duc",           "thu duc|thao dien|linh trung|quan 2|quan 9",                 10.8494, 106.7537, 13 },
    { "Tan Son Nhat",      "tan son nhat|san bay|airport|tan binh",                      10.8185, 106.6588, 14 },
    { "Can Gio",           "can gio|rung sac|can thanh|dao khi",                         10.4114, 106.9547, 12 },
    { "Long An (Tan An)",  "long an|tan an|ben luc|duc hoa|can giuoc",                   10.5359, 106.4137, 12 },
    { "Dong Nai (Bien Hoa)","dong nai|bien hoa|amata|trang bom",                        10.9574, 106.8427, 13 },
    { "Long Thanh",        "long thanh|nhon trach|san bay long thanh",                   10.7950, 106.9510, 12 },
    { "Vung Tau",          "vung tau|ba ria|phu my|bai sau|long hai",                    10.3460, 107.0843, 13 },
    { "Binh Duong",        "binh duong|thu dau mot|di an|thuan an",                      10.9804, 106.6519, 13 },
    { "Tay Ninh",          "tay ninh|nui ba den|moc bai|hoa thanh",                      11.3100, 106.0983, 12 },
    { "Khanh Hoa (Nha Trang)", "khanh hoa|nha trang|tran phu|thap ba",                   12.2388, 109.1967, 13 },
    { "Cam Ranh",          "cam ranh|bai dai|vinh cam ranh",                             11.9214, 109.1591, 12 },
    { "Da Lat",            "da lat|lam dong|ho xuan huong",                              11.9404, 108.4583, 13 },
    { "Phan Thiet",        "phan thiet|binh thuan|mui ne",                               10.9333, 108.1000, 12 },
    { "Can Tho",           "can tho|ninh kieu|ben ninh kieu",                            10.0452, 105.7469, 13 },
    { "Da Nang",           "da nang|danang|cau rong|my khe",                             16.0544, 108.2022, 13 },
    { "Ha Noi",            "ha noi|hanoi|hoan kiem|ba dinh",                             21.0285, 105.8542, 13 }
};

void nexa_osm_latlon_to_world_px(double lat, double lon, uint8_t zoom,
                                 int32_t *out_wx, int32_t *out_wy) {
    if (zoom > 18) zoom = 18;
    if (lat > 85.0511) lat = 85.0511;
    if (lat < -85.0511) lat = -85.0511;
    if (lon > 180.0) lon = 180.0;
    if (lon < -180.0) lon = -180.0;

    double world_px = (double)(1UL << zoom) * (double)NEXA_OSM_TILE_SIZE;
    double x = (lon + 180.0) / 360.0 * world_px;
    double lat_rad = lat * M_PI / 180.0;
    double s = sin(lat_rad);
    double y = (0.5 - log((1.0 + s) / (1.0 - s)) / (4.0 * M_PI)) * world_px;

    if (out_wx) *out_wx = (int32_t)llround(x);
    if (out_wy) *out_wy = (int32_t)llround(y);
}

void nexa_osm_world_px_to_latlon(int32_t wx, int32_t wy, uint8_t zoom,
                                 double *out_lat, double *out_lon) {
    if (zoom > 18) zoom = 18;
    double world_px = (double)(1UL << zoom) * (double)NEXA_OSM_TILE_SIZE;
    double lon = ((double)wx / world_px) * 360.0 - 180.0;
    double n = M_PI - 2.0 * M_PI * ((double)wy / world_px);
    double lat = (180.0 / M_PI) * atan(sinh(n));

    if (out_lat) *out_lat = lat;
    if (out_lon) *out_lon = lon;
}

float nexa_geo_distance_km(double lat1, double lon1, double lat2, double lon2) {
    const double R = 6371.0;
    double dlat = (lat2 - lat1) * M_PI / 180.0;
    double dlon = (lon2 - lon1) * M_PI / 180.0;
    double a = sin(dlat * 0.5) * sin(dlat * 0.5) +
               cos(lat1 * M_PI / 180.0) * cos(lat2 * M_PI / 180.0) *
               sin(dlon * 0.5) * sin(dlon * 0.5);
    double c = 2.0 * atan2(sqrt(a), sqrt(1.0 - a));
    return (float)(R * c);
}

float nexa_geo_bearing_deg(double lat1, double lon1, double lat2, double lon2) {
    double phi1 = lat1 * M_PI / 180.0;
    double phi2 = lat2 * M_PI / 180.0;
    double dlam = (lon2 - lon1) * M_PI / 180.0;
    double y = sin(dlam) * cos(phi2);
    double x = cos(phi1) * sin(phi2) - sin(phi1) * cos(phi2) * cos(dlam);
    double deg = atan2(y, x) * 180.0 / M_PI;
    while (deg < 0.0) deg += 360.0;
    while (deg >= 360.0) deg -= 360.0;
    return (float)deg;
}

const char *nexa_geo_compass(float bearing_deg) {
    static const char *DIRS[8] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
    int idx = ((int)llround((double)bearing_deg / 45.0)) & 7;
    return DIRS[idx];
}

static char fold_utf8_vn(uint32_t cp) {
    if (cp == 0x0110 || cp == 0x0111) return 'd';
    if ((cp >= 0x00C0 && cp <= 0x00C5) || (cp >= 0x00E0 && cp <= 0x00E5) ||
        cp == 0x0102 || cp == 0x0103 || (cp >= 0x1EA0 && cp <= 0x1EB7)) return 'a';
    if ((cp >= 0x00C8 && cp <= 0x00CB) || (cp >= 0x00E8 && cp <= 0x00EB) ||
        (cp >= 0x1EB8 && cp <= 0x1EC7)) return 'e';
    if ((cp >= 0x00CC && cp <= 0x00CF) || (cp >= 0x00EC && cp <= 0x00EF) ||
        cp == 0x0128 || cp == 0x0129 || (cp >= 0x1EC8 && cp <= 0x1ECB)) return 'i';
    if ((cp >= 0x00D2 && cp <= 0x00D6) || (cp >= 0x00F2 && cp <= 0x00F6) ||
        cp == 0x01A0 || cp == 0x01A1 || (cp >= 0x1ECC && cp <= 0x1EE3)) return 'o';
    if ((cp >= 0x00D9 && cp <= 0x00DC) || (cp >= 0x00F9 && cp <= 0x00FC) ||
        cp == 0x0168 || cp == 0x0169 || cp == 0x01AF || cp == 0x01B0 ||
        (cp >= 0x1EE4 && cp <= 0x1EF1)) return 'u';
    if (cp == 0x00DD || cp == 0x00FD || cp == 0x00FF ||
        (cp >= 0x1EF2 && cp <= 0x1EF9)) return 'y';
    return 0;
}

void nexa_text_fold_ascii(const char *src, char *dst, size_t dst_len) {
    if (!dst || dst_len == 0) return;
    dst[0] = '\0';
    if (!src) return;

    size_t j = 0;
    const unsigned char *p = (const unsigned char *)src;
    while (*p && j + 1U < dst_len) {
        if (*p < 0x80) {
            dst[j++] = (char)tolower((int)*p);
            p++;
        } else if ((*p & 0xE0) == 0xC0 && p[1]) {
            uint32_t cp = ((uint32_t)(p[0] & 0x1F) << 6) | (uint32_t)(p[1] & 0x3F);
            char ch = fold_utf8_vn(cp);
            if (ch) dst[j++] = ch;
            p += 2;
        } else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) {
            uint32_t cp = ((uint32_t)(p[0] & 0x0F) << 12) |
                          ((uint32_t)(p[1] & 0x3F) << 6) |
                          (uint32_t)(p[2] & 0x3F);
            char ch = fold_utf8_vn(cp);
            if (ch) dst[j++] = ch;
            p += 3;
        } else {
            p++;
        }
    }
    dst[j] = '\0';
}

bool nexa_osm_find_poi(const char *query, nexa_poi_t *out) {
    if (!query || query[0] == '\0') return false;
    char qnorm[128];
    nexa_text_fold_ascii(query, qnorm, sizeof(qnorm));
    if (qnorm[0] == '\0') return false;

    enum { N = (int)(sizeof(VIETNAM_POIS) / sizeof(VIETNAM_POIS[0])) };
    for (int i = 0; i < N; i++) {
        const char *p = VIETNAM_POIS[i].aliases;
        while (*p) {
            char tok[48];
            size_t k = 0;
            while (*p && *p != '|' && k + 1U < sizeof(tok)) {
                tok[k++] = *p++;
            }
            tok[k] = '\0';
            if (*p == '|') p++;
            if (tok[0] && strstr(qnorm, tok) != NULL) {
                if (out) *out = VIETNAM_POIS[i];
                return true;
            }
        }
    }
    return false;
}

size_t nexa_osm_poi_count(void) {
    return sizeof(VIETNAM_POIS) / sizeof(VIETNAM_POIS[0]);
}

const nexa_poi_t *nexa_osm_poi_at(size_t idx) {
    if (idx >= nexa_osm_poi_count()) return NULL;
    return &VIETNAM_POIS[idx];
}
