#include <assert.h>
#include <stdio.h>
#include "../window_extent.h"
int main(void) {
    uint32_t w=0,h=0;
    assert(window_extent(2560,1600,900,1,1,4096,4096,&w,&h) && w==1600 && h==1000);
    assert(window_extent(3040,1900,1080,1,1,4096,4096,&w,&h) && w==1920 && h==1200);
    assert(window_extent(2400,1080,720,1,1,4096,4096,&w,&h) && w==1600 && h==720);
    assert(window_extent(3200,1800,1440,1,1,4096,4096,&w,&h) && w==2560 && h==1440);
    assert(!window_extent(1920,1080,1440,1,1,4096,4096,&w,&h));
    assert(!window_extent(2560,1600,720,1920,1080,4096,4096,&w,&h));
    assert(!window_extent(2560,1600,0,1,1,4096,4096,&w,&h));
    assert(!window_extent(0,900,720,1,1,4096,4096,&w,&h));
    assert(w==2560 && h==1440);
    assert(window_extent(3040,1904,900,1,1,4096,4096,&w,&h) && w==1600 && h==1002);
    puts("PASS: Android window caps, 16:10 bars, ultrawide, no supersampling and fallback");
    return 0;
}
