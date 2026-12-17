#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <zlib.h>

static void write_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFU);
    p[1] = (uint8_t)((v >> 16) & 0xFFU);
    p[2] = (uint8_t)((v >> 8) & 0xFFU);
    p[3] = (uint8_t)(v & 0xFFU);
}

static int write_chunk(FILE *f, const char type[4], const uint8_t *data, uint32_t len) {
    uint8_t hdr[8];
    write_be32(hdr, len);
    hdr[4] = (uint8_t)type[0];
    hdr[5] = (uint8_t)type[1];
    hdr[6] = (uint8_t)type[2];
    hdr[7] = (uint8_t)type[3];

    if (fwrite(hdr, 1, 8, f) != 8) return -1;
    if (len > 0 && fwrite(data, 1, len, f) != len) return -1;

    uint32_t crc = (uint32_t)crc32(0L, Z_NULL, 0);
    crc = (uint32_t)crc32(crc, hdr + 4, 4);
    if (len > 0) {
        crc = (uint32_t)crc32(crc, data, len);
    }
    uint8_t crc_be[4];
    write_be32(crc_be, crc);
    if (fwrite(crc_be, 1, 4, f) != 4) return -1;
    return 0;
}

int nexa_write_png_rgb565(const char *path, const uint16_t *rgb565, int width, int height) {
    if (!path || !rgb565 || width <= 0 || height <= 0) return -1;

    size_t row_bytes = (size_t)width * 3U + 1U;
    size_t raw_size = row_bytes * (size_t)height;
    uint8_t *raw = (uint8_t *)malloc(raw_size);
    if (!raw) return -1;

    for (int y = 0; y < height; y++) {
        uint8_t *row = raw + (size_t)y * row_bytes;
        row[0] = 0; /* filter type: None */
        for (int x = 0; x < width; x++) {
            uint16_t px = rgb565[(size_t)y * (size_t)width + (size_t)x];
            uint8_t r5 = (uint8_t)((px >> 11) & 0x1FU);
            uint8_t g6 = (uint8_t)((px >> 5) & 0x3FU);
            uint8_t b5 = (uint8_t)(px & 0x1FU);
            row[1 + x * 3 + 0] = (uint8_t)((r5 << 3) | (r5 >> 2));
            row[1 + x * 3 + 1] = (uint8_t)((g6 << 2) | (g6 >> 4));
            row[1 + x * 3 + 2] = (uint8_t)((b5 << 3) | (b5 >> 2));
        }
    }

    uLongf comp_bound = compressBound((uLong)raw_size);
    uint8_t *comp = (uint8_t *)malloc((size_t)comp_bound);
    if (!comp) {
        free(raw);
        return -1;
    }
    uLongf comp_len = comp_bound;
    int zerr = compress2(comp, &comp_len, raw, (uLong)raw_size, Z_DEFAULT_COMPRESSION);
    free(raw);
    if (zerr != Z_OK) {
        free(comp);
        return -1;
    }

    FILE *f = fopen(path, "wb");
    if (!f) {
        free(comp);
        return -1;
    }

    static const uint8_t PNG_SIG[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    int rc = 0;
    if (fwrite(PNG_SIG, 1, 8, f) != 8) rc = -1;

    uint8_t ihdr[13];
    write_be32(ihdr + 0, (uint32_t)width);
    write_be32(ihdr + 4, (uint32_t)height);
    ihdr[8] = 8;  /* bit depth */
    ihdr[9] = 2;  /* color type RGB */
    ihdr[10] = 0; /* compression */
    ihdr[11] = 0; /* filter */
    ihdr[12] = 0; /* interlace */
    if (rc == 0) rc = write_chunk(f, "IHDR", ihdr, 13);
    if (rc == 0) rc = write_chunk(f, "IDAT", comp, (uint32_t)comp_len);
    if (rc == 0) rc = write_chunk(f, "IEND", NULL, 0);

    fclose(f);
    free(comp);
    return rc;
}
