#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Synthetic format table. A layout can contain unrecognized formats,
// direct attributes and attributes converted in an extra binding.
typedef struct { uint8_t fmt, stream; uint16_t offset; } va_st;
static unsigned decodes;
static int vfmt_desc(int fmt, int *kind, int *bits) {
    ++decodes;
    *kind = 0;
    *bits = 8;
    return fmt < 4;
}
static int vfmt_direct(int fmt, char t) {
    return (fmt == 1 && t == 'f') || (fmt == 2 && t == 'u');
}
#include "../draw_plan.h"

static uint32_t seed = 831;
static uint32_t next_word(void) {
    seed = seed * 1664525u + 1013904223u;
    return seed;
}
static void check_plan(void) {
    draw_vertex_plan p = {0};
    uint32_t attr[16] = {0};
    char vin[16] = {0};
    assert(!draw_plan_prepare(&p, attr, vin, 0));
    assert(!p.defined && !p.convert && !p.streams);
    assert(draw_plan_zero(&p, ~0u) == 65535);
    for (unsigned n = 0; n < 4096; ++n) {
        uint32_t streams = 0, convert = 0, zero = 0, io = next_word();
        for (unsigned i = 0; i < 16; ++i) {
            va_st a = {(uint8_t)(next_word() % 5), (uint8_t)((next_word() >> 12) & 15u), (uint16_t)next_word()};
            memcpy(attr+i, &a, 4);
            vin[i] = "fus"[next_word() % 3];
            if (a.fmt) streams |= 1u << a.stream;
            if (!a.fmt && ((io >> i) & 1u)) zero |= 1u << i;
            if (a.fmt && a.fmt < 4 && !vfmt_direct(a.fmt, vin[i])) convert |= 1u << i;
        }
        assert(!draw_plan_prepare(&p, attr, vin, 1));
        unsigned before = decodes;
        assert(draw_plan_prepare(&p, attr, vin, 1));
        assert(decodes == before && p.streams == streams && p.convert == convert);
        assert(draw_plan_zero(&p, io) == zero);
        assert(draw_plan_zero(&p, ~io) == (~io & ~p.defined & 65535u));
        unsigned todo = p.convert;
        for (unsigned i = 0; i < 16; ++i) if (convert & (1u << i)) {
            assert(todo && (unsigned)__builtin_ctz(todo) == i);
            todo &= todo - 1;
        }
        assert(!todo);
        vin[15] ^= 1;
        assert(!draw_plan_prepare(&p, attr, vin, 1));
        attr[15] ^= 1;
        assert(!draw_plan_prepare(&p, attr, vin, 1));
        assert(!draw_plan_prepare(&p, attr, vin, 2));
    }
}
static void check_sampling(void) {
    draw_phase_stats s = {0};
    for (unsigned i = 0; i < 128; ++i) {
        int sample = draw_phase_sample(&s);
        assert(sample == (i % 64 == 0));
        if (sample) draw_phase_begin(&s, 10 + i);
    }
    assert(s.samples == 2 && !s.dense);
    assert(draw_phase_sample(&s));
    uint64_t stamp = 40000010;
    draw_phase_begin(&s, stamp);
    draw_phase_add(&s.textures, &stamp, 41000010);
    draw_phase_add(&s.sets, &stamp, 42000010);
    draw_phase_add(&s.tail, &stamp, 42000011);
    assert(s.textures == 1000000 && s.sets == 1000000 && s.tail == 1);
    assert(s.dense && draw_phase_sample(&s));
    s = (draw_phase_stats){0};
    assert(draw_phase_sample(&s) && !draw_phase_sample(&s));
}
int main(void) {
    check_plan();
    check_sampling();
    puts("PASS: 4096 vertex plans, binding order, invalidation and sparse to dense draw sampling");
    return 0;
}
