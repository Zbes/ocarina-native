#pragma once
#include <stdint.h>
#include <string.h>

// Only immutable format decisions. Stream buffers, divisor, stride, ranges,
// shader read mask and any writes still in flight are read on every draw.
typedef struct {
    uint32_t attr[16], streams, convert, defined;
    char vin[16];
    uintptr_t device;
    int valid;
} draw_vertex_plan;

// va_st, vfmt_desc and vfmt_direct are the same format decoders used by
// the non-memoized binding loop. Never key by shader or buffer address.
static inline int draw_plan_prepare(draw_vertex_plan *p, const uint32_t attr[16],
                                    const char vin[16], uintptr_t device) {
    if (p->valid && p->device == device && !memcmp(p->attr, attr, sizeof p->attr) &&
        !memcmp(p->vin, vin, sizeof p->vin)) return 1;
    p->streams = p->convert = p->defined = 0;
    for (unsigned i = 0; i < 16; ++i) {
        va_st a;
        memcpy(&a, &attr[i], 4);
        if (!a.fmt) continue;
        p->defined |= 1u << i;
        p->streams |= 1u << (a.stream & 31u);
        int kind, bits;
        if (vfmt_desc(a.fmt, &kind, &bits) && !vfmt_direct(a.fmt, vin[i]))
            p->convert |= 1u << i;
    }
    memcpy(p->attr, attr, sizeof p->attr);
    memcpy(p->vin, vin, sizeof p->vin);
    p->device = device;
    p->valid = 1;
    return 0;
}

static inline uint32_t draw_plan_zero(const draw_vertex_plan *p, uint32_t read) {
    return read & ~p->defined & 0xffffu;
}

// Pop one maximal run of consecutive changed stream slots, in binding
// order. Holes (including bindings already held) are never overwritten.
// Capping the mask to the 16 stream slots keeps both ctz inputs nonzero.
static inline unsigned draw_bind_run(uint32_t *remaining, unsigned *first) {
    uint32_t bits = *remaining & 0xffffu;
    if (!bits) return 0;
    *first = (unsigned)__builtin_ctz(bits);
    unsigned n = (unsigned)__builtin_ctz(~(bits >> *first));
    *remaining = bits & ~(((1u << n) - 1u) << *first);
    return n;
}

// Sample actual phase wall times, never extrapolate a sample across all
// draws. Switch to dense sampling only inside a long frame. The caller
// provides a fresh zeroed accumulator at the next replay frame boundary.
typedef struct {
    uint64_t first, prog, view, textures, pipeline, sets, emit, tail;
    uint64_t emit_state, emit_index, emit_vertex, emit_cmd;
    unsigned draws, samples, dense;
} draw_phase_stats;

static inline int draw_phase_sample(draw_phase_stats *s) {
    unsigned index = s->draws++;
    return s->dense || !(index & 63u);
}
static inline void draw_phase_begin(draw_phase_stats *s, uint64_t now) {
    if (!s->samples++) s->first = now;
    if (now >= s->first && now - s->first >= 40000000) s->dense = 1;
}
static inline void draw_phase_add(uint64_t *bucket, uint64_t *stamp, uint64_t now) {
    if (now >= *stamp) *bucket += now - *stamp;
    *stamp = now;
}
// Commit the breakdown only for a finished emit. Early exits still count
// toward tail exactly as before; never advance the main stamp mid-emit.
static inline void draw_emit_finish(draw_phase_stats *s, uint64_t *stamp, uint64_t state,
                                    uint64_t index, uint64_t vertex, uint64_t end) {
    if (*stamp <= state && state <= index && index <= vertex && vertex <= end) {
        s->emit_state += state - *stamp;
        s->emit_index += index - state;
        s->emit_vertex += vertex - index;
        s->emit_cmd += end - vertex;
    }
    draw_phase_add(&s->emit, stamp, end);
}
