#include "nexa/bot.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
int main(void){
 bot_api_t c={"https://example.invalid/v1/chat/completions","demo/audio-1","test-only"};
 assert(bot_valid(&c));
 bot_api_t copy={0}; char record[640];
 assert(bot_pack(&c,record) && bot_unpack(&copy,record) && !strcmp(copy.key,c.key));
 strcpy(c.url,"http://example.invalid/v1/chat/completions");assert(!bot_valid(&c));
 strcpy(c.url,"https://x@y.invalid/v1/chat/completions");assert(!bot_valid(&c));
 strcpy(c.url,copy.url); strcpy(c.key,"a\r\nB"); assert(!bot_valid(&c));
 strcpy(c.key,copy.key); strcpy(c.model,"a\"b");assert(!bot_valid(&c));
 assert(!bot_unpack(&c,"missing"));
 static uint8_t samples[320000];
 char *body=bot_body(copy.model,samples,sizeof(samples));assert(body);
 cJSON *json=cJSON_Parse(body);assert(json);
 assert(!strstr(body,copy.key));
 puts(body);free(body);cJSON_Delete(json);
 char result[128];
 assert(!bot_parse("{}",result,sizeof(result)));
 assert(bot_parse("{\"choices\":[{\"message\":{\"content\":\"Ch\\u00e0o!\"}}]}",result,sizeof(result)));
 assert(!strcmp(result,"Chào!"));
 assert(!bot_body(copy.model,samples,sizeof(samples)+2));
 assert(!bot_body("foo\"bar",samples,3200));
 assert(!bot_body("foo\\bar",samples,3200));
 assert(!bot_unpack(&c,"http://example.invalid/a|model|test-only"));
 assert(bot_parse("{\"choices\":[{\"message\":{\"content\":\"a \\\"[ }\\\" b\"}}]}",result,sizeof(result)));
 assert(!strcmp(result,"a \"[ }\" b"));
 assert(!bot_parse("[[[[[[[[[[[[[1]]]]]]]]]]]]]",result,sizeof(result)));
 assert(!bot_body("",samples,3200));
}