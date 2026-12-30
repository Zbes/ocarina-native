#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../texture_scene.h"

int main(void) {
    for (unsigned mask=0;mask<32;++mask) {
        int result=scene_source(mask&1,mask&2,mask&4,mask&8,mask&16);
        if (mask&2) assert(result==SCENE_SKIP);
        else if (!(mask&12)) assert(result==SCENE_ORDINARY);
        else if (!(mask&1) || !(mask&24)) assert(result==SCENE_SKIP);
        else assert(result==SCENE_FILE_ONLY);
    }
    puts("PASS: large storage views require file backing and non-sparse layout");
    scene_window w={0};
    assert(!scene_tick(&w,1,1,0,0,0,0));
    assert(scene_tick(&w,2,90,4,0,0,0));
    assert(scene_tick(&w,13,2500,0,0,0,0));
    assert(!scene_tick(&w,14,2500,0,0,0,0));
    assert(!scene_tick(&w,15,2000,5,4,5000,0));
    for (unsigned f=16;f<61;f++) assert(scene_tick(&w,f,2200,17,1,0,0));
    assert(!scene_tick(&w,61,2200,50,1,0,0));
    assert(!scene_tick(&w,105,2200,20,1,0,0));
    assert(scene_tick(&w,106,2200,0,0,8u<<20,0));
    assert(!scene_tick(&w,107,2200,200,64,0,1));
    assert(w.starts==3 && w.frames==48);
    size_t layer=657920;
    assert(scene_file_span(3*layer-1,6*layer,90*layer,layer)==2*layer);
    assert(scene_file_span(layer-1,6*layer,90*layer,layer)==0);
    assert(scene_file_span(6*layer,6*layer,90*layer,layer)==6*layer);
    assert(scene_file_span(9,10,10,1)==0 && !scene_file_span(3,4,8,0));
    assert(scene_high_end(0,15153ull<<20) && !scene_high_end(1,15153ull<<20));
    assert(!scene_high_end(0,12ull<<30));
    assert(scene_first_touch(1,5120,0,0,100,4096));
    assert(!scene_first_touch(1,5120,0,2,100,4096));
    assert(!scene_first_touch(1,5120,1,0,100,4096));
    assert(!scene_first_touch(1,5120,0,1,4000000,4096));
    assert(!scene_first_touch(1,4000,0,0,100,16384));
    unsigned char buf[32770]; memset(buf,0x35,sizeof(buf));
    assert(scene_touch_pages(buf+1,32768,16384)==2);
    for (unsigned i=0;i<sizeof(buf);i++) assert(buf[i]==((i==1||i==16385)?0:0x35));
    puts("PASS: transition budget, complete layer ranges and exclusive staging page touch");
}
