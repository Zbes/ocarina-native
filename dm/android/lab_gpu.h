// Replay-only preupload plan. A copy never crosses a layer boundary.
// Each buffer slice has its own aligned offset, so an odd 16-bit row
// length does not impose alignment requirements on the next layer.
#pragma once
#include <stdint.h>
#include <stddef.h>

enum { LAB_GPU_SLICE = 1u<<20, LAB_GPU_MAX = 40u<<20 };
typedef struct {
    unsigned layer, y, rows;
    size_t offset, bytes;
} lab_gpu_rows;

static inline int lab_gpu_layout(uint32_t w, uint32_t h, uint32_t layers,
                                 unsigned texel, size_t stride, size_t total,
                                 size_t span, size_t backing) {
    if (!w || !h || layers<2 || layers>8 || (texel!=1 && texel!=2 && texel!=4) ||
        w>LAB_GPU_SLICE/texel || span!=backing || span>LAB_GPU_MAX ||
        !total || total>span || span%layers || total%layers) return 0;
    size_t pitch=(size_t)w*texel;
    return h<=LAB_GPU_MAX/pitch && h*pitch==stride && stride==total/layers;
}

// Cursor and output refer to the tightly packed decoded bytes, never to
// the tiled source. Returning zero cannot authorize an incomplete image.
static inline int lab_gpu_next(size_t cursor, size_t total, size_t stride,
                               size_t pitch, lab_gpu_rows *out) {
    if (!out || !pitch || pitch>LAB_GPU_SLICE || !stride || stride%pitch ||
        cursor%pitch || cursor>=total || total>LAB_GPU_MAX || total%stride) return 0;
    size_t pos=cursor%stride;
    size_t n=(stride-pos)/pitch;
    if (n>LAB_GPU_SLICE/pitch) n=LAB_GPU_SLICE/pitch;
    *out=(lab_gpu_rows){(unsigned)(cursor/stride), (unsigned)(pos/pitch),
                        (unsigned)n, cursor, n*pitch};
    return 1;
}

static inline int lab_gpu_complete(size_t cursor, size_t total, size_t span,
                                   size_t live, int cancelled, int pressure) {
    return !cancelled && !pressure && total && cursor==total && span==live &&
           total<=span && span<=LAB_GPU_MAX;
}
