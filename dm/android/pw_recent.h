// .met4 stores the first draw of each pipeline, not a per-draw counter.
// Reuse across two recent sessions is the frequency signal. A history can
// only change the order of local keys that passed pw_read's existing checks.
#pragma once
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../gfx/nvn/nvn_hmap.h"

enum { PW_HISTORY_MIN = 64, PW_HISTORY_LIMIT = 65536 };
typedef struct { size_t latest, prior, repeated; } pw_history;

static inline pw_history pw_recent_plan(uint8_t *keys, size_t count, uint32_t width,
                                        FILE *latest, FILE *prior, int (*normalize)(uint8_t *), int route) {
    pw_history result = {0};
    if (!keys || !width || count < PW_HISTORY_MIN || count > PW_HISTORY_LIMIT ||
        count > SIZE_MAX / width || (!latest && !prior)) return result;

    // The optional last-route order adds at most 256 KiB per plan. Never
    // allocate from a file's length or put an unknown key in the plan.
    size_t cap = 1;
    while (cap < 2 * count) cap *= 2;
    uint32_t *slots = calloc(cap, sizeof *slots);
    uint32_t *source = malloc(count * sizeof *source);
    uint32_t *order = route && latest ? malloc(count * sizeof *order) : NULL;
    uint8_t *seen = calloc(count, 1), *record = malloc(width);
    unsigned valid = 0;
    size_t next = 0;
    if (!slots || !source || !seen || !record) goto done;
    for (size_t i = 0; i < count; ++i) {
        size_t s = nvn_hm_hash(keys + i * width, width) & (cap - 1);
        while (slots[s]) s = (s + 1) & (cap - 1);
        slots[s] = (uint32_t)i + 1;
    }

    for (unsigned bit = 1; bit <= 2; bit *= 2) {
        FILE *f = bit == 2 ? latest : prior;
        if (!f) continue;
        size_t matches = 0;
        for (size_t n = 0; n <= PW_HISTORY_LIMIT; ++n) {
            size_t bytes = fread(record, 1, width, f);
            if (!bytes && feof(f) && !ferror(f) && matches >= PW_HISTORY_MIN) {
                valid |= bit;
                if (bit == 2) result.latest = matches;
                else result.prior = matches;
                break;
            }
            // Short, malformed or overlong histories contribute no votes.
            // In particular a torn .new cannot replace the last good .met4.
            if (bytes != width || n == PW_HISTORY_LIMIT || !normalize(record)) break;
            size_t s = nvn_hm_hash(record, width) & (cap - 1);
            while (slots[s]) {
                size_t i = slots[s] - 1;
                if (!memcmp(keys + i * width, record, width)) {
                    if (!(seen[i] & bit)) {
                        if (bit == 2 && order) order[matches] = (uint32_t)i;
                        ++matches; seen[i] |= bit;
                    }
                    break;
                }
                s = (s + 1) & (cap - 1);
            }
        }
    }
    if (!valid) goto done;

    // Replay the last route in first-use order. A corrupt or incomplete
    // latest file never displaces the verified previous session.
    if (order && (valid & 2)) {
        memcpy(source, order, result.latest * sizeof *source);
        next = result.latest;
        for (size_t i = 0; i < next; ++i)
            if ((seen[order[i]] & valid) == 3) ++result.repeated;
    }
    for (int rank = 3; rank >= 0; --rank) {
        if (rank >= 2 && order && (valid & 2)) continue;
        for (size_t i = 0; i < count; ++i)
            if ((seen[i] & valid) == (unsigned)rank) source[next++] = (uint32_t)i;
        if (rank == 3) result.repeated = next;
    }
    // Apply the permutation in place, borrowing the reader's scratch record.
    for (size_t i = 0; i < count; ++i) {
        if (source[i] == i) continue;
        memcpy(record, keys + i * width, width);
        size_t dst = i;
        while (source[dst] != i) {
            size_t src = source[dst];
            memcpy(keys + dst * width, keys + src * width, width);
            source[dst] = (uint32_t)dst;
            dst = src;
        }
        memcpy(keys + dst * width, record, width);
        source[dst] = (uint32_t)dst;
    }
done:
    free(slots); free(source); free(seen); free(record); free(order);
    return result;
}

static inline pw_history pw_recent_rank(uint8_t *keys, size_t count, uint32_t width,
                                        FILE *latest, FILE *prior, int (*normalize)(uint8_t *)) {
    return pw_recent_plan(keys, count, width, latest, prior, normalize, 0);
}
