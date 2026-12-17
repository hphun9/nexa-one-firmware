#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NEXA_SNAKE_W 16
#define NEXA_SNAKE_H 12
#define NEXA_SNAKE_MAX_LEN (NEXA_SNAKE_W * NEXA_SNAKE_H)

typedef enum {
    NEXA_DIR_UP = 0,
    NEXA_DIR_RIGHT,
    NEXA_DIR_DOWN,
    NEXA_DIR_LEFT
} nexa_dir_t;

typedef struct {
    uint8_t x[NEXA_SNAKE_MAX_LEN];
    uint8_t y[NEXA_SNAKE_MAX_LEN];
    uint16_t len;
    nexa_dir_t dir;
    nexa_dir_t pending_dir;
    uint8_t food_x;
    uint8_t food_y;
    uint32_t score;
    uint32_t best_score;
    uint32_t rng;
    bool game_over;
} nexa_snake_t;

typedef struct {
    uint16_t grid[4][4];
    uint32_t score;
    uint32_t best_score;
    uint32_t rng;
    bool game_over;
} nexa_2048_t;

void nexa_snake_init(nexa_snake_t *s, uint32_t seed, uint32_t best_score);
void nexa_snake_set_dir(nexa_snake_t *s, nexa_dir_t dir);
bool nexa_snake_step(nexa_snake_t *s);

void nexa_2048_init(nexa_2048_t *g, uint32_t seed, uint32_t best_score);
bool nexa_2048_move(nexa_2048_t *g, nexa_dir_t dir);

#ifdef __cplusplus
}
#endif
