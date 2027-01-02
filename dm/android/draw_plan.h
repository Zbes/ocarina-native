#pragma once
#include <stdint.h>
#include <string.h>

// Only immutable format decisions. Stream buffers, divisor, stride, ranges,
// shader read mask and any writes still in flight are read on every draw.
typedef struct {
    uint32_t attr[16], streams, convert, defined;
    char vin[16];
    uint32_t indirect, end[32];
    uint8_t order[16], nstreams;
    uintptr_t device;
    int valid;
} draw_vertex_plan;

static inline int draw_plan_matches(const draw_vertex_plan *p, const uint32_t attr[16],
                                    const char vin[16], uintptr_t device) {
    return p->valid && p->device == device && !memcmp(p->attr, attr, sizeof p->attr) &&
           !memcmp(p->vin, vin, sizeof p->vin);
}

// va_st, vfmt_desc and vfmt_direct are the same format decoders used by
// the non-memoized binding loop. Never key by shader or buffer address.
static inline int draw_plan_prepare(draw_vertex_plan *p, const uint32_t attr[16],
                                    const char vin[16], uintptr_t device) {
    if (draw_plan_matches(p, attr, vin, device)) return 1;
    p->streams = p->convert = p->defined = p->indirect = p->nstreams = 0;
    for (unsigned i = 0; i < 16; ++i) {
        va_st a;
        memcpy(&a, &attr[i], 4);
        if (!a.fmt) continue;
        p->defined |= 1u << i;
        unsigned s = a.stream & 31u;
        if (!(p->streams & (1u << s))) {
            p->streams |= 1u << s;
            p->order[p->nstreams++] = (uint8_t)s; // first appearance, as in draw_view
            p->end[s] = 0;
        }
        int kind, bits;
        int cn = vfmt_desc(a.fmt, &kind, &bits);
        if (!cn || !vfmt_direct(a.fmt, vin[i])) {
            p->indirect |= 1u << s;
            if (cn) p->convert |= 1u << i;
        }
        // Same conservative extent as stream_rng for an unknown format.
        uint32_t end = (uint32_t)a.offset + (!cn ? 16u : kind >= 7 ? 4u : (uint32_t)cn * (uint32_t)bits / 8u);
        if (p->end[s] < end) p->end[s] = end;
    }
    memcpy(p->attr, attr, sizeof p->attr);
    memcpy(p->vin, vin, sizeof p->vin);
    p->device = device;
    p->valid = 1;
    return 0;
}

// Keep a small FIFO for alternating layouts. Check the last match first
// so the view and bind phases of a draw share a single decode in practice.
enum { DRAW_PLAN_WAYS = 8 };
typedef struct {
    draw_vertex_plan entries[DRAW_PLAN_WAYS];
    unsigned last, next;
} draw_plan_cache;

static inline const draw_vertex_plan *draw_plan_lookup(draw_plan_cache *cache,
        const uint32_t attr[16], const char vin[16], uintptr_t device, int *hit) {
    *hit = 1;
    if (draw_plan_matches(&cache->entries[cache->last], attr, vin, device))
        return &cache->entries[cache->last];
    for (unsigned i = 0; i < DRAW_PLAN_WAYS; ++i) {
        if (i == cache->last || !draw_plan_matches(&cache->entries[i], attr, vin, device)) continue;
        *hit = 2;
        cache->last = i;
        return &cache->entries[i];
    }
    *hit = 0;
    cache->last = cache->next;
    cache->next = (cache->next + 1u) % DRAW_PLAN_WAYS;
    draw_vertex_plan *p = &cache->entries[cache->last];
    draw_plan_prepare(p, attr, vin, device);
    return p;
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
// Add one frame's phases into a window's (the periodic draw_phases line,
// gfx_vk_draw.inc): every bucket sums, dense counts the frames that went
// dense, and first (one frame's first sample) has no window meaning.
static inline void draw_phase_accumulate(draw_phase_stats *w, const draw_phase_stats *s) {
    w->prog += s->prog; w->view += s->view; w->textures += s->textures;
    w->pipeline += s->pipeline; w->sets += s->sets; w->emit += s->emit; w->tail += s->tail;
    w->emit_state += s->emit_state; w->emit_index += s->emit_index;
    w->emit_vertex += s->emit_vertex; w->emit_cmd += s->emit_cmd;
    w->draws += s->draws; w->samples += s->samples; w->dense += s->dense;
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
