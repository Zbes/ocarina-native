// The queue mutex protects both the slot map and its caller's ring counters.
// Only indices move. Even a full reorder never copies a pipeline key.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include "../gfx/nvn/nvn_hmap.h"

enum { PP_CAP = 256, PP_BURST = 4, PP_HISTORY = 64 };
typedef struct {
    unsigned urgent, streak;
    uint8_t slots[PP_CAP];
} pipe_priority;

static inline void pp_init(pipe_priority *s) {
    s->urgent = s->streak = 0;
    for (unsigned i = 0; i < PP_CAP; ++i) s->slots[i] = (uint8_t)i;
}

// [tail,tail+urgent) are required by the recorder. The rest are redraws
// with a limited wait. Keep FIFO order within each lane. Caller checks space.
static inline unsigned pp_push(pipe_priority *s, unsigned tail, unsigned head, int required) {
    unsigned slot = s->slots[head % PP_CAP];
    if (required) {
        unsigned pos = tail + s->urgent++;
        for (unsigned i = head; i != pos; --i) s->slots[i % PP_CAP] = s->slots[(i - 1) % PP_CAP];
        s->slots[pos % PP_CAP] = (uint8_t)slot;
    }
    return slot;
}

static inline unsigned pp_pop(pipe_priority *s, unsigned tail, unsigned head) {
    if (s->urgent && (s->streak < PP_BURST || s->urgent == head - tail)) {
        if (s->streak < PP_BURST) ++s->streak;
        --s->urgent;
        return s->slots[tail % PP_CAP];
    }
    s->streak = 0;
    unsigned pos = tail + s->urgent, slot = s->slots[pos % PP_CAP];
    for (unsigned i = pos; i != tail; --i) s->slots[i % PP_CAP] = s->slots[(i - 1) % PP_CAP];
    s->slots[tail % PP_CAP] = (uint8_t)slot;
    return slot;
}

// A short visit to the title screen may be valid, but should not evict
// an entire previous playthrough's history. Still use it in this ranking.
static inline int pp_rotate(size_t latest, size_t prior) {
    return latest && (latest >= 256 || latest >= prior / 4);
}

// Scheduling hints only: never supply keys, modules, or pipeline data from
// this file. A stale or colliding hash can at most reorder a valid local key.
typedef struct { uint64_t hash[PP_HISTORY]; } pp_history;
static inline void pp_load(pp_history *h, FILE *f) {
    if (!f || fread(h, 1, sizeof *h, f) != sizeof *h || fgetc(f) != EOF || ferror(f))
        memset(h, 0, sizeof *h);
}
static inline int pp_note(pp_history *h, uint64_t hash) {
    if (!hash || h->hash[0] == hash) return 0;
    unsigned i = 1;
    while (i < PP_HISTORY - 1 && h->hash[i] && h->hash[i] != hash) ++i;
    memmove(h->hash + 1, h->hash, i * sizeof hash);
    h->hash[0] = hash;
    return 1;
}

// An in-place stable partition, preserving the existing two-session rank
// among all other entries. Hold at most 64 source positions and records.
static inline size_t pp_promote(const pp_history *h, uint8_t *keys, size_t count, uint32_t width) {
    if (!h->hash[0] || !keys || !width || count > 65536 || count > SIZE_MAX / width) return 0;
    size_t pos[PP_HISTORY], found = 0;
    for (size_t i = 0; i < count && found < PP_HISTORY; ++i) {
        uint64_t hash = nvn_hm_hash(keys + i * width, width);
        for (size_t j = 0; j < PP_HISTORY && h->hash[j]; ++j)
            if (h->hash[j] == hash) { pos[found++] = i; break; }
    }
    if (!found) return 0;
    uint8_t *block = malloc(found * width);
    if (!block) return 0;
    for (size_t i = 0; i < found; ++i) memcpy(block + i * width, keys + pos[i] * width, width);
    for (size_t i = found; i; --i) {
        size_t src = i > 1 ? pos[i - 2] + 1 : 0;
        size_t n = pos[i - 1] - src;
        if (n) memmove(keys + (src + found - i + 1) * width, keys + src * width, n * width);
    }
    memcpy(keys, block, found * width);
    free(block);
    return found;
}

// Keep the optional hints separate. A redraw must never age a required key
// out of wait4 or promote a seed, an invalid key or a non-resident record.
enum { PP_REDRAWS = 4 };
typedef struct { uint64_t hash[PP_REDRAWS]; } pp_redraw;
static inline int pp_redraw_room(const pp_history *required) {
    for (unsigned i = PP_HISTORY - 2 * PP_REDRAWS; i < PP_HISTORY; ++i)
        if (required->hash[i]) return 0;
    return 1;
}
static inline void pp_redraw_load(pp_redraw *h, FILE *f) {
    if (!f || fread(h, 1, sizeof *h, f) != sizeof *h || fgetc(f) != EOF || ferror(f))
        memset(h, 0, sizeof *h);
}
static inline int pp_redraw_note(pp_redraw *h, const pp_history *required, uint64_t hash) {
    if (!hash || !pp_redraw_room(required)) return 0;
    for (unsigned i = 0; i < PP_HISTORY && required->hash[i]; ++i)
        if (required->hash[i] == hash) return 0;
    for (unsigned i = 0; i < PP_REDRAWS; ++i) if (h->hash[i] == hash) return 0;
    memmove(h->hash + 1, h->hash, (PP_REDRAWS - 1) * sizeof hash);
    h->hash[0] = hash;
    return 1;
}
static inline size_t pp_redraw_promote(const pp_redraw *h, const pp_history *required, size_t prefix,
                                       uint8_t *keys, size_t keep, uint32_t width) {
    if (!h->hash[0] || !pp_redraw_room(required) || (required->hash[0] && !prefix) ||
        !keys || !width || keep > 65536 || keep > SIZE_MAX / width || prefix >= keep) return 0;
    pp_history optional = {0};
    memcpy(optional.hash, h->hash, sizeof h->hash);
    return pp_promote(&optional, keys + prefix * width, keep - prefix, width);
}

// One replay frame. A timed-out wait and a successful take can coincide
// when the builder publishes just before apw_take checks again.
typedef struct {
    uint64_t ns, peak, present;
    unsigned calls, expired, exhausted, errors, ready, failed, pending;
} pp_redraw_wait;
static inline void pp_wait_note(pp_redraw_wait *s, uint64_t present, uint64_t ns,
                                int budget, int rc, int taken, int valid) {
    s->present = present;
    s->ns += ns;
    if (s->peak < ns) s->peak = ns;
    ++s->calls;
    if (!budget) ++s->exhausted;
    else if (rc == ETIMEDOUT) ++s->expired;
    else if (rc) ++s->errors;
    if (!taken) ++s->pending;
    else if (valid) ++s->ready;
    else ++s->failed;
}
