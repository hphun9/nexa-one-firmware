#include "mirror_rx.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>

int main(void) {
    char line[4096];
    assert(!mirror_line("MXB 3 7 0",3,0));
    assert(!mirror_line("MXB 3 7 4294967297",3,0));
    assert(!mirror_line("MXB 3 7 110",4,0));
    assert(!mirror_line("MXB 3 7 110",3,0));
    assert(!mirror_line("MXD XXXX",3,1));
    assert(!mirror_line("MXE 7",3,2));
    assert(!mirror_line("MXB 3 7 1",3,1));
    assert(!mirror_line("MXD AAAA",3,1));
    assert(!mirror_line("MXE 7",3,1));
    assert(!mirror_line("MXB 3 7 4096",3,0));
    assert(!mirror_line("MXD AAAA",3,5000));
    assert(!mirror_line("MXE 7",3,5001));
    unsigned frames=0;
    while(fgets(line,sizeof(line),stdin)) {
        line[strcspn(line,"\r\n")]=0;
        unsigned frame=mirror_line(line,3,400);
        if(frame) {
            assert(frame==7 && !memcmp(mirror_pixels(),"\x00\xf8\xe0\x07\x1f\x00\xff\xff",8));
            frames++;
        }
    }
    assert(frames==1);
    mirror_release();
    puts("PASS RGB565 driver -> bounded receiver; malformed, corrupt, stale and inactive rejected");
}
