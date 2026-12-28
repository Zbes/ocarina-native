// The slot layout is immutable after shader creation. Counts exclude bindless
// pool entries (already removed) and use the same array cap as stage_set.
// No image, sampler, address, descriptor set or shader bytecode is cached here.
#pragma once
#include <stdint.h>

typedef struct {
    int all;      // stage_set writes every slot, including buffer views
    int images;   // stage_textures resolves only non-buffer slots
} draw_layout;

static inline draw_layout draw_layout_make(const rb_tex *tx, int ntx, const rb_tex *im, int nim) {
    draw_layout p = {0};
    for (int pass = 0; pass < 2; pass++) {
        const rb_tex *slots = pass ? im : tx;
        int count = pass ? nim : ntx;
        for (int i = 0; i < count; i++) {
            int n = slots[i].array;
            n = n <= 1 ? 1 : n > TEX_ARR_MAX ? TEX_ARR_MAX : n;
            p.all += n;
            if ((slots[i].type & 0xff) != 2) p.images += n;
        }
    }
    return p;
}

// A nominally 2D slot can also read a buffer in rows. The replay learns
// about that at run time, so check it even with a precomputed layout.
static inline int draw_buffer_lookup(draw_layout p, int rows) {
    return rows || p.all != p.images;
}

typedef struct { const void *vs; uint64_t gen; } draw_vin_stamp;

// valid means the current command buffer still carries BF_VI. A queue
// change, reset or changed attributes/streams advance the state generation.
// Only the pipeline memo tracks this generation for every state update.
static inline int draw_vin_repeated(draw_vin_stamp *last, const void *vs, uint64_t gen, int valid, int tracked) {
    int same = valid && tracked && vs && last->vs == vs && last->gen == gen;
    *last = (draw_vin_stamp){tracked ? vs : 0, gen};
    return same;
}
