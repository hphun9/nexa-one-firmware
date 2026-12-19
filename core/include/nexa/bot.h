#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
typedef struct { char url[192], model[96], key[320]; } bot_api_t;
bool bot_valid(const bot_api_t *c);
bool bot_pack(const bot_api_t *c,char out[640]);
bool bot_unpack(bot_api_t *c,const char *record);
char *bot_body(const char *model,const uint8_t *pcm,size_t n);
bool bot_parse(const char *json,char *out,size_t cap);
#define BOT_FRAMES 24
#define BOT_BANDS 10
typedef struct { uint8_t duration; uint8_t x[BOT_FRAMES][BOT_BANDS]; } bot_sample_t;
bool bot_sample(const int16_t *pcm, size_t count, bot_sample_t *out);
int bot_match(const bot_sample_t *query, const bot_sample_t refs[3]);