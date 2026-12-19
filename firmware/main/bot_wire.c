#include "nexa/bot.h"
#include "nexa/recorder_ctrl.h"
#include "cJSON.h"
#include "mbedtls/base64.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char *bot_body(const char *model,const uint8_t *pcm,size_t n) {
    if (!model || !*model || !pcm || n<3200 || n>320000 || n%2 || strlen(model)>=96 ||
        strspn(model,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-/:@")!=strlen(model)) return NULL;
    size_t total=n+NEXA_WAV_HEADER_SIZE, cap=4*((total+2)/3)+640;
    uint8_t *wav=malloc(total);
    char *json=malloc(cap);
    if (!wav || !json) { free(wav); free(json); return NULL; }
    nexa_wav_encode_header(wav,16000,1,16,n);
    memcpy(wav+NEXA_WAV_HEADER_SIZE,pcm,n);
    int off=snprintf(json,cap,"{\"model\":\"%s\",\"store\":false,\"messages\":[{\"role\":\"user\",\"content\":["
        "{\"type\":\"text\",\"text\":\"Nghe và trả lời câu hỏi bằng tiếng Việt. Tối đa 3 câu, văn bản thường.\"},"
        "{\"type\":\"input_audio\",\"input_audio\":{\"format\":\"wav\",\"data\":\"",model);
    size_t written=0;
    bool ok=off>0 && off<600 && !mbedtls_base64_encode((unsigned char *)json+off,cap-off-24,&written,wav,total);
    memset(wav,0,total); free(wav);
    if (!ok) { free(json); return NULL; }
    static const char end[]="\"}}]}]}";
    if (written>cap-off-sizeof(end)) { free(json); return NULL; }
    memcpy(json+off+written,end,sizeof(end));
    return json;
}

bool bot_parse(const char *json,char *out,size_t cap) {
    if (!json || !out || cap<8) return false;
    /* Limit nesting to 12 to protect the task stack. Skip escaped bytes in strings. */
    int depth=0; bool quote=false;
    for (const char *p=json;*p;p++) {
        if (quote && *p=='\\' && p[1]) { p++; continue; }
        if (*p=='"') quote=!quote;
        if (!quote && (*p=='[' || *p=='{') && ++depth>12) return false;
        if (!quote && (*p==']' || *p=='}') && --depth<0) return false;
    }
    if (depth || quote) return false;
    cJSON *root=cJSON_ParseWithOpts(json,NULL,true);
    cJSON *choice=cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(root,"choices"),0);
    cJSON *msg=cJSON_GetObjectItemCaseSensitive(choice,"message");
    const char *text=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(msg,"content"));
    bool ok=text && *text;
    if (ok) {
        size_t n=strlen(text);
        if (n>=cap) {
            n=cap-4;
            while (n && ((unsigned char)text[n]&0xc0)==0x80) n--;
            memcpy(out,text,n); strcpy(out+n,"...");
        } else memcpy(out,text,n+1);
    }
    cJSON_Delete(root);
    return ok;
}