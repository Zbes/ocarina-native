#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../vertex_range.h"

// Synthetic replay of stable direct streams at the point of promotion. Both
// variants serve the same reads. This measures CPU copies and range lookup,
// not the initial dirty stamp, driver allocation, submission or GPU time.
static void bench_vertex(bench_result *r, int trial, int sequence) {
    enum { SOURCE = 4u << 20, CACHE = 6u << 20, WINDOWS = 6 };
    static const unsigned order[] = {0, 1, 0, 2, 3, 4, 2, 5, 1, 5, 4, 3};
    enum { READS = sizeof order / sizeof order[0] };
    // Six overlapping 1 MiB views would copy 6 MiB. Verify that these
    // still use one shared 4 MiB copy on the trial path.
    const int overlap = sequence & 1;
    const size_t width = overlap ? (1u << 20) : (64u << 10);
    const size_t first[WINDOWS] = {
        0, overlap ? (512u << 10) : (128u << 10), 1u << 20,
        1536u << 10, 2u << 20, SOURCE - width
    };
    uint8_t *src = malloc(SOURCE), *cache = malloc(CACHE);
    if (!src || !cache) { r->reason = "vertex_alloc"; goto done; }
    // Touch both allocations before timing. A per-word sequence avoids
    // repeating the same payload at aligned offsets in different windows.
    for (size_t i = 0; i < CACHE; i += 4096) ((volatile uint8_t *)cache)[i] = 0;
    uint32_t seed = UINT32_C(0x73f42619);
    for (size_t i = 0; i < SOURCE; i += sizeof seed) {
        seed = seed * UINT32_C(1664525) + UINT32_C(1013904223);
        memcpy(src + i, &seed, sizeof seed);
    }
    vertex_quota quota = {0};
    vertex_slice keys[WINDOWS];
    size_t slots[WINDOWS], bound[READS], begin_at[READS], lengths[READS], used = 0;
    // Each sparse window is read twice with slightly different bounds.
    // The second access should find the original key, including when the
    // narrower view was watched first. Dense overlap stays unchanged.
    unsigned seen = 0;
    for (unsigned i = 0; i < READS; ++i) {
        unsigned w = order[i], again = (seen >> w) & 1u;
        size_t trim = !overlap && ((w & 1u) ^ again) ? 128 : 0;
        begin_at[i] = first[w] + trim;
        lengths[i] = width - 2 * trim;
        seen |= 1u << w;
    }
    unsigned entries = 0;
    uint64_t begin = bench_us();
    for (unsigned i = 0; i < READS; ++i) {
        size_t at = begin_at[i];
        vertex_slice s = vertex_slice_plan(SOURCE, at, at + lengths[i], trial);
        if (s.first > at || s.count > SOURCE - s.first || s.count < at + lengths[i] - s.first) {
            r->reason = "vertex_range";
            goto done;
        }
        unsigned k = 0;
        while (k < entries && (keys[k].first != s.first || keys[k].count != s.count)) ++k;
        if (k == entries) {
            // All synthetic ranges are 256-byte aligned and fit one frame.
            if (entries >= WINDOWS || s.count > CACHE - used ||
                (trial && !vertex_quota_take(&quota, 1, s.count))) {
                r->reason = "vertex_capacity";
                goto done;
            }
            keys[k] = s;
            slots[k] = used;
            memcpy(cache + used, src + s.first, s.count);
            used += s.count;
            ++entries;
        }
        bound[i] = slots[k] + (at - s.first);
    }
    uint64_t finish = bench_us();
    if (finish < begin) { r->reason = "vertex_clock"; goto done; }
    r->setup_us = 0;
    r->wait_us = r->total_us = finish - begin;
    r->bytes = r->prepared = used;  // all copied bytes were promoted synchronously
    int sparse = trial && !overlap;
    if (entries != (sparse ? WINDOWS : 1) || used != (sparse ? WINDOWS * width : SOURCE)) {
        r->reason = "vertex_reuse";
        goto done;
    }
    // Verify every read including cache hits, outside the timing interval.
    uint64_t digest = UINT64_C(14695981039346656037);
    for (unsigned i = 0; i < READS; ++i) {
        if (lengths[i] > used || bound[i] > used - lengths[i] ||
            memcmp(cache + bound[i], src + begin_at[i], lengths[i])) {
            r->reason = "vertex_mismatch";
            goto done;
        }
        digest = (digest ^ bench_hash(cache + bound[i], lengths[i])) * UINT64_C(1099511628211);
    }
    r->digest = digest;
    r->reason = overlap ? "overlap" : "sparse";
    r->status = "ok";
done:
    free(cache);
    free(src);
}
