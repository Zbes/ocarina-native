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
#include "../vertex_range.h"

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
        uint32_t blocked = 0, end[16] = {0};
        uint8_t order[16], nstreams = 0;
        for (unsigned i = 0; i < 16; ++i) {
            va_st a = {(uint8_t)(next_word() % 5), (uint8_t)((next_word() >> 12) & 15u), (uint16_t)next_word()};
            memcpy(attr+i, &a, 4);
            vin[i] = "fus"[next_word() % 3];
            if (a.fmt) {
                if (!(streams & (1u << a.stream))) order[nstreams++] = a.stream;
                streams |= 1u << a.stream;
                uint32_t e = a.offset + (a.fmt < 4 ? 1u : 16u);
                if (e > end[a.stream]) end[a.stream] = e;
                if (!vfmt_direct(a.fmt, vin[i])) blocked |= 1u << a.stream;
            }
            if (!a.fmt && ((io >> i) & 1u)) zero |= 1u << i;
            if (a.fmt && a.fmt < 4 && !vfmt_direct(a.fmt, vin[i])) convert |= 1u << i;
        }
        assert(!draw_plan_prepare(&p, attr, vin, 1));
        unsigned before = decodes;
        assert(draw_plan_prepare(&p, attr, vin, 1));
        assert(decodes == before && p.streams == streams && p.convert == convert);
        assert(p.indirect == blocked && nstreams == p.nstreams && !memcmp(order, p.order, nstreams));
        for (unsigned i = 0; i < nstreams; ++i) assert(p.end[order[i]] == end[order[i]]);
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
static void check_history(void) {
    draw_plan_cache c = {0};
    uint32_t attr[16] = {0};
    char vin[16] = "f";
    int hit;
    for (unsigned i = 0; i < 128; ++i) {
        va_st a = {1, 3, (uint16_t)(i % DRAW_PLAN_WAYS)};
        memcpy(attr, &a, 4);
        unsigned before = decodes;
        const draw_vertex_plan *p = draw_plan_lookup(&c, attr, vin, 1, &hit);
        assert(hit == (i < DRAW_PLAN_WAYS ? 0 : 2));
        assert(p->end[3] == a.offset + 1u && !p->indirect);
        assert(decodes == before + (i < DRAW_PLAN_WAYS));
        assert(draw_plan_lookup(&c, attr, vin, 1, &hit) == p && hit == 1);
        assert(decodes == before + (i < DRAW_PLAN_WAYS));
    }
    vin[0] = 's';
    assert(draw_plan_lookup(&c, attr, vin, 1, &hit)->indirect == 8 && !hit);
    draw_plan_lookup(&c, attr, vin, 2, &hit);
    assert(!hit);
    va_st evicted = {1, 3, 0};
    memcpy(attr, &evicted, 4);
    vin[0] = 'f';
    assert(draw_plan_lookup(&c, attr, vin, 1, &hit)->end[3] == 1 && !hit);
}
static void check_bind_runs(void) {
    // All possible changed masks after filtering. Compare each recorded
    // slot with the original one-at-a-time loop, including sparse holes.
    for (uint32_t bits = 0; bits <= 0xffffu; ++bits) {
        uint32_t remaining = bits;
        unsigned first, n, groups = 0, cursor = 0;
        while ((n = draw_bind_run(&remaining, &first)) != 0) {
            while (cursor < 16 && !(bits & (1u << cursor))) ++cursor;
            assert(first == cursor && first + n <= 16);
            for (unsigned i = 0; i < n; ++i) {
                assert(bits & (1u << cursor));
                ++cursor;
            }
            assert(!(bits & (1u << cursor)));
            assert(remaining == (bits & (~0u << cursor)));
            ++groups;
        }
        assert(!remaining);
        assert(groups == (unsigned)__builtin_popcount(bits & ~(bits << 1)));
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
    stamp = 100;
    draw_emit_finish(&s, &stamp, 101, 103, 106, 110);
    draw_emit_finish(&s, &stamp, 110, 111, 113, 113);
    assert(stamp == 113 && s.emit == 13);
    assert(s.emit_state == 1 && s.emit_index == 3 && s.emit_vertex == 5 && s.emit_cmd == 4);
    assert(s.emit == s.emit_state + s.emit_index + s.emit_vertex + s.emit_cmd);
    draw_phase_add(&s.tail, &stamp, 115);
    assert(s.tail == 3);
    draw_emit_finish(&s, &stamp, 118, 117, 119, 120);  // clock regression
    assert(stamp == 120 && s.emit == 18);
    assert(s.emit_state == 1 && s.emit_index == 3 && s.emit_vertex == 5 && s.emit_cmd == 4);
    s = (draw_phase_stats){0};
    assert(draw_phase_sample(&s) && !draw_phase_sample(&s));
    // A window's sums: buckets and counts add, dense counts dense frames,
    // first stays the window's own (unset).
    draw_phase_stats w = {0};
    draw_phase_stats a = {.first = 5, .prog = 1, .view = 2, .textures = 3, .pipeline = 4,
                          .sets = 5, .emit = 6, .tail = 7, .emit_state = 1, .emit_index = 2,
                          .emit_vertex = 3, .emit_cmd = 0, .draws = 100, .samples = 2, .dense = 1};
    draw_phase_stats b = {.first = 9, .prog = 10, .textures = 30, .emit = 60,
                          .draws = 200, .samples = 3, .dense = 0};
    draw_phase_accumulate(&w, &a);
    draw_phase_accumulate(&w, &b);
    assert(!w.first && w.prog == 11 && w.view == 2 && w.textures == 33 && w.pipeline == 4);
    assert(w.sets == 5 && w.emit == 66 && w.tail == 7);
    assert(w.emit_state == 1 && w.emit_index == 2 && w.emit_vertex == 3 && !w.emit_cmd);
    assert(w.draws == 300 && w.samples == 5 && w.dense == 1);
}
static void check_vertex_ranges(void) {
    const uint64_t total = 8u << 20, from = 128u << 10, need = from + (64u << 10);
    vertex_slice off = vertex_slice_plan(total, from, need, 0);
    vertex_slice raw = vertex_slice_plan(total, from, need, 1);
    assert(!off.partial && !off.first && off.count == total);
    assert(raw.partial && raw.first == from && raw.count == need - from);
    vertex_slice inset = vertex_slice_plan(total, from + 128, need - 128, 1);
    assert(inset.partial && inset.first == raw.first && inset.count == raw.count);
    vertex_slice edge = vertex_slice_plan(total - 81, total - (128u << 10) + 128, total - 129, 1);
    assert(edge.partial && edge.first + edge.count == total - 81);
    vertex_slice head = vertex_slice_plan(total, 0, need - 64, 1);
    assert(head.partial && !head.first && head.count == need);
    vertex_slice near_max = vertex_slice_plan(UINT64_MAX, UINT64_MAX - 65535, UINT64_MAX, 1);
    assert(near_max.partial && near_max.first == UINT64_MAX - 65535 && near_max.count == 65535);
    vertex_slice capped = vertex_slice_plan(64u << 20, 128, 128 + VERTEX_QUOTA_BYTES, 1);
    assert(capped.partial && capped.first == 128 && capped.count == VERTEX_QUOTA_BYTES);
    vertex_slice converted = vertex_slice_units(65536, 4099, 6140, 1, 32, 16);
    assert(converted.partial && converted.first == 4096 && converted.count == 2048);
    assert(!vertex_slice_units(65536, 1, 2, 1, 0, 16).partial);
    assert(!vertex_slice_plan(total, from, from + total / 4, 1).partial);
    assert(vertex_slice_plan(total, from, from + total / 4 - 1, 1).partial);
    assert(!vertex_slice_plan(1024, 0, 128, 1).partial);
    assert(!vertex_slice_plan(total, 0, total - 1, 1).partial);
    assert(!vertex_slice_plan(total, 90, 90, 1).partial);
    assert(!vertex_slice_plan(total, 90, 40, 1).partial);
    assert(!vertex_slice_plan(total, 90, total + 1, 1).partial);
    // A shader reading the original vertex ID keeps a zero start, even
    // when the first index fetched by the draw is much larger.
    vertex_slice vid = vertex_slice_plan(total, 0, need, 1);
    assert(vid.partial && vid.first == 0 && vid.count == need);
    uint64_t start, span;
    assert(vertex_slice_source((vertex_slice){0, 1, 0}, 12, 0, 12, &start, &span));
    assert(!start && span == 12);
    assert(!vertex_slice_source((vertex_slice){0, 1, 0}, 11, 0, 12, &start, &span));
    assert(!vertex_slice_source((vertex_slice){1, 1, 1}, 12, 0, 12, &start, &span));
    assert(!vertex_slice_source((vertex_slice){0, 0, 1}, 32, 4, 4, &start, &span));
    assert(!vertex_slice_source((vertex_slice){UINT64_MAX, 3, 1}, UINT64_MAX, 2, 4, &start, &span));
    assert(!vertex_slice_source((vertex_slice){2, UINT64_MAX, 1}, UINT64_MAX, 1, 1, &start, &span));
    for (unsigned i = 0; i < 8192; ++i) {
        uint64_t stride = 1 + next_word() % 256, end = 1 + next_word() % 320;
        uint64_t count = 1 + next_word() % 65536;
        uint64_t bytes = (count - 1) * stride + end + next_word() % stride;
        uint64_t first = i % 3 ? next_word() % count : 0;
        uint64_t last = first + 1 + next_word() % (count - first);
        vertex_slice s = vertex_slice_units(count, first, last, i % 5 != 0, stride, 16);
        assert(s.first <= first && s.first + s.count >= last);
        assert(vertex_slice_source(s, bytes, stride, end, &start, &span));
        assert(start + span <= bytes && start + span >= (last - 1) * stride + end);
        assert(s.count == (span - end) / stride + 1); // cache key implies packed output length
        uint64_t bound = first - s.first;
        assert(start + bound * stride == first * stride);
        assert(start + (bound + last - first - 1) * stride + end == (last - 1) * stride + end);
        if (s.partial) {
            assert(bound * stride <= 4096 && (s.first + s.count - last) * stride <= 4096);
            assert(bound * 16 <= 4096 && (s.first + s.count - last) * 16 <= 4096);
            assert(s.count <= (last - first) + (last - first) / 4);
            assert(!vertex_slice_source(s, start + span - 1, stride, end, &start, &span));
        } else {
            assert(!start && span == bytes);
        }
    }
    vertex_quota q = {0};
    assert(!vertex_quota_take(&q, 0, 0));
    assert(vertex_quota_take(&q, 0, VERTEX_QUOTA_BYTES));
    assert(!vertex_quota_take(&q, 0, 1));
    assert(!vertex_quota_take(&q, 1, UINT64_MAX));
    for (unsigned i = 0; i < VERTEX_QUOTA_FILLS; ++i) assert(vertex_quota_take(&q, 1, 256));
    assert(!vertex_quota_take(&q, 1, 256) && q.bytes == VERTEX_QUOTA_FILLS * 256);
    assert(vertex_quota_take(&q, 2, VERTEX_QUOTA_BYTES) && q.fills == 1);
}
int main(void) {
    check_plan();
    check_history();
    check_bind_runs();
    check_sampling();
    check_vertex_ranges();
    puts("PASS: 4096 vertex plans, binding order, invalidation and sparse to dense draw sampling");
    puts("PASS: 65536 vertex binding masks, ordered groups and draw emit breakdown");
    puts("PASS: 8192 vertex ranges, strided dirty spans, vertex IDs and promotion quotas");
    puts("PASS: coalesced sparse vertex windows, dense sharing guard and overflow bounds");
    return 0;
}
