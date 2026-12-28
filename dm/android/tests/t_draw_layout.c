#include <assert.h>
#include <stdint.h>
#include <stdio.h>

enum { TEX_ARR_MAX = 1024 };
typedef struct { int type, array; } rb_tex;
#include "../draw_layout.h"

static uint32_t next(void) {
    static uint32_t seed = 35529;
    return seed = seed * 1664525u + 1013904223u;
}

int main(void) {
    rb_tex tx[64] = {{0}}, im[16] = {{0}};
    for (int r = 0; r < 4096; r++) {
        int ntx = (int)(next() % 65), nim = (int)(next() % 17);
        int total = 0, seen = 0, buffers = 0;
        if (r == 0) ntx = nim = 0;
        if (r == 1) { ntx = 64; nim = 16; }
        for (int i = 0; i < ntx + nim; i++) {
            rb_tex *t = i < ntx ? &tx[i] : &im[i - ntx];
            t->array = r == 1 ? 4096 : (int)(next() % 1100) - 12;
            t->type = (int)(next() >> 24) * 256 + (r == 1 ? 2 : (int)(next() % 6));
            int cnt = t->array > 1 ? (t->array > TEX_ARR_MAX ? TEX_ARR_MAX : t->array) : 1;
            total += cnt;
            if ((t->type & 0xff) != 2) seen += cnt;
            else buffers++;
        }
        draw_layout p = draw_layout_make(tx, ntx, im, nim);
        assert(p.all == total && p.images == seen);
        assert(draw_buffer_lookup(p, 0) == (buffers != 0));
        assert(draw_buffer_lookup(p, 1)); // runtime discovery of buffer rows
    }
    draw_vin_stamp s = {0};
    int a = 0, b = 0;
    assert(!draw_vin_repeated(&s, &a, 1, 1, 1));
    assert(draw_vin_repeated(&s, &a, 1, 1, 1));
    assert(!draw_vin_repeated(&s, &a, 2, 1, 1)); // changed stream or queue
    assert(!draw_vin_repeated(&s, &b, 2, 1, 1)); // changed shader
    assert(!draw_vin_repeated(&s, &b, 2, 0, 1)); // lost BF_VI
    assert(draw_vin_repeated(&s, &b, 2, 1, 1));
    assert(!draw_vin_repeated(&s, &b, 2, 1, 0)); // memo disabled
    assert(!draw_vin_repeated(&s, &b, 2, 1, 1));
    puts("draw_layout: ok");
    return 0;
}
