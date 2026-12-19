#include "nexa/bot.h"
#include <stdlib.h>
#include <math.h>
#include <string.h>

/* Speaker-dependent keyword model. 20 ms frames, 16 kHz PCM. */
static unsigned energy(const int16_t *s) {
    int sum=0, mag=0;
    for (int i=0;i<320;i++) sum+=s[i];
    for (int i=0;i<320;i++) mag+=abs(s[i]-sum/320);
    return (unsigned)mag/320;
}

bool bot_sample(const int16_t *pcm, size_t count, bot_sample_t *out) {
    if (!pcm || !out || count<3200 || count>160000) return false;
    memset(out,0,sizeof(*out));
    size_t n=count/320, first=n, last=0, voiced=0;
    unsigned peak=0;
    for (size_t i=0;i<n;i++) {
        unsigned amp=energy(pcm+320*i);
        if (amp>peak) peak=amp;
    }
    if (peak<110) return false;
    for (size_t i=0;i<n;i++) {
        if (energy(pcm+320*i)>peak/13+36) {
            if (first==n) first=i;
            last=i; voiced++;
        }
    }
    if (voiced<7 || last-first<8 || last-first>210) return false;
    out->duration=(uint8_t)(last-first+1);
    static const int hz[]={200,350,500,750,1000,1450,2100,3000,4400,6000};
    float coeff[BOT_BANDS];
    for (int k=0;k<BOT_BANDS;k++) coeff[k]=2*cosf(6.2831853f*hz[k]/16000);
    for (int f=0;f<BOT_FRAMES;f++) {
        size_t offset=320*first+320*(last-first)*f/(BOT_FRAMES-1);
        const int16_t *q=pcm+offset;
        if (energy(q)<peak/24+18) continue;
        float power[BOT_BANDS],mean=0;
        for (int k=0;k<BOT_BANDS;k++) {
            float a=0,b=0,total=0;
            for (int j=0;j<320;j++) {
                float y=q[j]+coeff[k]*a-b;
                b=a; a=y;
                if ((j%80)==79) {
                    total+=a*a+b*b-coeff[k]*a*b;
                    a=b=0;
                }
            }
            power[k]=logf(1+fmaxf(0,total)); mean+=power[k]/BOT_BANDS;
        }
        for (int k=0;k<BOT_BANDS;k++)
            out->x[f][k]=(uint8_t)fminf(255,fmaxf(1,128+12*(power[k]-mean)));
    }
    return true;
}

/* Banded dynamic time warping, reject distant or ambiguous examples. */
static int distance(const bot_sample_t *a,const bot_sample_t *b) {
    int d[2][BOT_FRAMES+1];
    memset(d,0x1f,sizeof(d)); d[0][0]=0;
    for (int i=1;i<=BOT_FRAMES;i++) {
        int *row=d[i%2],*prev=d[1-i%2];
        row[0]=10000000;
        for (int j=1;j<=BOT_FRAMES;j++) {
            if (abs(i-j)>4) { row[j]=10000000; continue; }
            int best=prev[j-1];
            if (prev[j]+45<best) best=prev[j]+45;
            if (row[j-1]+45<best) best=row[j-1]+45;
            for (int k=0;k<BOT_BANDS;k++) best+=abs(a->x[i-1][k]-b->x[j-1][k]);
            row[j]=best;
        }
    }
    return d[BOT_FRAMES%2][BOT_FRAMES]/(BOT_FRAMES*BOT_BANDS)+
           32*abs(a->duration-b->duration)/(a->duration+b->duration);
}

int bot_match(const bot_sample_t *q,const bot_sample_t refs[3]) {
    if (!q || !refs || !q->duration) return -1;
    int best=10000,second=10000,index=-1;
    for (int i=0;i<3;i++) {
        if (!refs[i].duration) continue;
        int cost=distance(q,&refs[i]);
        if (cost<best) { second=best; best=cost; index=i; }
        else if (cost<second) second=cost;
    }
    return best<=25 && second-best>=3 ? index : -1;
}
#include <stdio.h>
static bool token(const char *s, const char *extra) {
    if (!s || !*s) return false;
    for (;*s;s++) if (!((*s>='0' && *s<='9') || (*s>='a' && *s<='z') ||
        (*s>='A' && *s<='Z') || strchr(extra,*s))) return false;
    return true;
}
bool bot_valid(const bot_api_t *c) {
    if (!c || strncmp(c->url,"https://",8) || !token(c->model,"._-/:@") ||
        !token(c->key,"._-+/=~") || !token(c->url+8,"._-/:") ) return false;
    const char *slash=strchr(c->url+8,'/');
    return slash && slash>c->url+8 && slash[1] && c->url[8]!=':';
}
bool bot_pack(const bot_api_t *c,char out[640]) {
    if (!out || !bot_valid(c)) return false;
    int n=snprintf(out,640,"%s|%s|%s",c->url,c->model,c->key);
    return n>0 && n<640;
}
bool bot_unpack(bot_api_t *c,const char *record) {
    if (!c || !record) return false;
    memset(c,0,sizeof(*c));
    const char *a=strchr(record,'|'), *b=a?strchr(a+1,'|'):NULL;
    if (!b || (size_t)(a-record)>=sizeof(c->url) || (size_t)(b-a-1)>=sizeof(c->model) ||
        strlen(b+1)>=sizeof(c->key)) return false;
    memcpy(c->url,record,a-record); memcpy(c->model,a+1,b-a-1); strcpy(c->key,b+1);
    return bot_valid(c);
}
