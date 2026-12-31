#pragma once
#include <stdint.h>

// Limit the visible 16:9 picture in the Android presentation buffer.
// Keep the whole surface aspect (including bars), never supersample.
static inline int window_extent(uint32_t w, uint32_t h, unsigned rows,
                                uint32_t minw, uint32_t minh, uint32_t maxw, uint32_t maxh,
                                uint32_t *outw, uint32_t *outh) {
    if (!w || !h || (rows!=720 && rows!=900 && rows!=1080 && rows!=1440)) return 0;
    uint64_t width = w, height = h;
    if (width*9 <= height*16) {
        width = rows*16u/9u;
        height = ((uint64_t)h*width+w/2)/w;
    } else {
        height = rows;
        width = ((uint64_t)w*height+h/2)/h;
    }
    if (!width || !height || width>=w || height>=h || width<minw || height<minh ||
        width>maxw || height>maxh) return 0;
    *outw=(uint32_t)width; *outh=(uint32_t)height;
    return 1;
}
