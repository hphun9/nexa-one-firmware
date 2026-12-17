#include "nexa/games_engine.h"
#include <string.h>

static uint32_t next_rand(uint32_t *state) {
    uint32_t x = *state;
    if (x == 0) x = 0x12345678U;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static void snake_spawn_food(nexa_snake_t *s) {
    uint8_t free_x[NEXA_SNAKE_MAX_LEN];
    uint8_t free_y[NEXA_SNAKE_MAX_LEN];
    uint16_t free_cnt = 0;

    for (uint8_t yy = 0; yy < NEXA_SNAKE_H; yy++) {
        for (uint8_t xx = 0; xx < NEXA_SNAKE_W; xx++) {
            bool occ = false;
            for (uint16_t i = 0; i < s->len; i++) {
                if (s->x[i] == xx && s->y[i] == yy) {
                    occ = true;
                    break;
                }
            }
            if (!occ) {
                free_x[free_cnt] = xx;
                free_y[free_cnt] = yy;
                free_cnt++;
            }
        }
    }
    if (free_cnt == 0) {
        s->game_over = true;
        return;
    }
    uint32_t idx = next_rand(&s->rng) % free_cnt;
    s->food_x = free_x[idx];
    s->food_y = free_y[idx];
}

void nexa_snake_init(nexa_snake_t *s, uint32_t seed, uint32_t best_score) {
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->rng = seed ? seed : 0xCAFEBABEU;
    s->best_score = best_score;
    s->len = 3;
    s->dir = NEXA_DIR_RIGHT;
    s->pending_dir = NEXA_DIR_RIGHT;
    s->x[0] = 6; s->y[0] = 6;
    s->x[1] = 5; s->y[1] = 6;
    s->x[2] = 4; s->y[2] = 6;
    snake_spawn_food(s);
}

void nexa_snake_set_dir(nexa_snake_t *s, nexa_dir_t dir) {
    if (!s || s->game_over) return;
    bool opposite = ((s->dir == NEXA_DIR_UP && dir == NEXA_DIR_DOWN) ||
                     (s->dir == NEXA_DIR_DOWN && dir == NEXA_DIR_UP) ||
                     (s->dir == NEXA_DIR_LEFT && dir == NEXA_DIR_RIGHT) ||
                     (s->dir == NEXA_DIR_RIGHT && dir == NEXA_DIR_LEFT));
    if (!opposite) {
        s->pending_dir = dir;
    }
}

bool nexa_snake_step(nexa_snake_t *s) {
    if (!s || s->game_over) return false;
    s->dir = s->pending_dir;

    int nx = (int)s->x[0];
    int ny = (int)s->y[0];
    if (s->dir == NEXA_DIR_UP) ny--;
    else if (s->dir == NEXA_DIR_DOWN) ny++;
    else if (s->dir == NEXA_DIR_LEFT) nx--;
    else if (s->dir == NEXA_DIR_RIGHT) nx++;

    if (nx < 0 || nx >= NEXA_SNAKE_W || ny < 0 || ny >= NEXA_SNAKE_H) {
        s->game_over = true;
        return false;
    }

    bool grow = (nx == (int)s->food_x && ny == (int)s->food_y);
    uint16_t check_len = grow ? s->len : (uint16_t)(s->len - 1);
    for (uint16_t i = 0; i < check_len; i++) {
        if ((int)s->x[i] == nx && (int)s->y[i] == ny) {
            s->game_over = true;
            return false;
        }
    }

    if (grow && s->len < NEXA_SNAKE_MAX_LEN) {
        for (uint16_t i = s->len; i > 0; i--) {
            s->x[i] = s->x[i - 1];
            s->y[i] = s->y[i - 1];
        }
        s->len++;
        s->x[0] = (uint8_t)nx;
        s->y[0] = (uint8_t)ny;
        s->score += 10;
        if (s->score > s->best_score) s->best_score = s->score;
        snake_spawn_food(s);
    } else {
        for (uint16_t i = s->len - 1; i > 0; i--) {
            s->x[i] = s->x[i - 1];
            s->y[i] = s->y[i - 1];
        }
        s->x[0] = (uint8_t)nx;
        s->y[0] = (uint8_t)ny;
    }
    return true;
}

static bool spawn_2048_tile(nexa_2048_t *g) {
    uint8_t er[16], ec[16], cnt = 0;
    for (uint8_t r = 0; r < 4; r++) {
        for (uint8_t c = 0; c < 4; c++) {
            if (g->grid[r][c] == 0) {
                er[cnt] = r;
                ec[cnt] = c;
                cnt++;
            }
        }
    }
    if (cnt == 0) return false;
    uint32_t k = next_rand(&g->rng) % cnt;
    uint16_t val = ((next_rand(&g->rng) % 10U) == 0U) ? 4U : 2U;
    g->grid[er[k]][ec[k]] = val;
    return true;
}

static bool can_2048_move(const nexa_2048_t *g) {
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            uint16_t v = g->grid[r][c];
            if (v == 0) return true;
            if (r + 1 < 4 && g->grid[r + 1][c] == v) return true;
            if (c + 1 < 4 && g->grid[r][c + 1] == v) return true;
        }
    }
    return false;
}

void nexa_2048_init(nexa_2048_t *g, uint32_t seed, uint32_t best_score) {
    if (!g) return;
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 0x2048BEEFU;
    g->best_score = best_score;
    spawn_2048_tile(g);
    spawn_2048_tile(g);
}

static bool slide_line_left(uint16_t line[4], uint32_t *score) {
    uint16_t orig[4];
    memcpy(orig, line, sizeof(orig));

    uint16_t compact[4] = {0};
    int idx = 0;
    for (int i = 0; i < 4; i++) {
        if (line[i] != 0) compact[idx++] = line[i];
    }
    uint16_t merged[4] = {0};
    int m = 0;
    for (int i = 0; i < idx; i++) {
        if (i + 1 < idx && compact[i] == compact[i + 1]) {
            uint16_t nv = (uint16_t)(compact[i] * 2U);
            merged[m++] = nv;
            *score += nv;
            i++;
        } else {
            merged[m++] = compact[i];
        }
    }
    memcpy(line, merged, sizeof(merged));
    return memcmp(orig, line, sizeof(orig)) != 0;
}

bool nexa_2048_move(nexa_2048_t *g, nexa_dir_t dir) {
    if (!g || g->game_over) return false;
    bool moved = false;
    for (int i = 0; i < 4; i++) {
        uint16_t line[4];
        for (int j = 0; j < 4; j++) {
            if (dir == NEXA_DIR_LEFT)       line[j] = g->grid[i][j];
            else if (dir == NEXA_DIR_RIGHT) line[j] = g->grid[i][3 - j];
            else if (dir == NEXA_DIR_UP)    line[j] = g->grid[j][i];
            else                            line[j] = g->grid[3 - j][i];
        }
        if (slide_line_left(line, &g->score)) moved = true;
        for (int j = 0; j < 4; j++) {
            if (dir == NEXA_DIR_LEFT)       g->grid[i][j] = line[j];
            else if (dir == NEXA_DIR_RIGHT) g->grid[i][3 - j] = line[j];
            else if (dir == NEXA_DIR_UP)    g->grid[j][i] = line[j];
            else                            g->grid[3 - j][i] = line[j];
        }
    }
    if (moved) {
        if (g->score > g->best_score) g->best_score = g->score;
        spawn_2048_tile(g);
    }
    if (!can_2048_move(g)) {
        g->game_over = true;
    }
    return moved;
}
