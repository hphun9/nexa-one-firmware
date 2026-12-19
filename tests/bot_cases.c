#include "nexa/bot.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static int16_t pcm[160000];
static bot_sample_t refs[3],query;
static void read_voice(char *file, bot_sample_t *out) {
    FILE *f=fopen(file,"rb"); assert(f);
    size_t n=fread(pcm,2,160000,f); fclose(f);
    assert(bot_sample(pcm,n,out));
}
int main(int argc,char **argv){
    assert(argc==7);
    assert(!bot_sample(pcm,16000,&query));
    assert(bot_match(&query,refs)<0);
    for(int i=0;i<3;++i) read_voice(argv[1+i],refs+i);
    for(int i=0;i<3;++i){
        read_voice(argv[4+i],&query);
        int predicted=bot_match(&query,refs);
        printf("voice %d -> %d\n",i,predicted); fflush(stdout); assert(predicted==i);
    }
    refs[0]=refs[1]=query;
    assert(bot_match(&query,refs)<0);
    puts("PASS: silence, 3 speed/gain pairs, ambiguity");
}
