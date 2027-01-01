// Opt-in selective uploads. No queue of guest pointers. A pending base level
// belongs to the existing tracked image and expires with it on eviction.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

enum mip_mode { MIP_ALL, MIP_PREVIEW, MIP_TOP };
typedef struct { unsigned first, end; } mip_range;
static inline mip_range mip_levels(enum mip_mode mode, unsigned levels) {
    return (mip_range){mode == MIP_PREVIEW ? 1u : 0u, mode == MIP_TOP ? 1u : levels};
}

// An explicit ImageOperands None is equivalent to no operands. Bias preserves
// the interpretation of implicit LOD. Offsets, gradients and clamps do not.
static inline int mip_implicit_sample(const uint32_t *op, unsigned wc) {
    return wc == 5 || (wc == 6 && op[5] == 0) || (wc == 7 && op[5] == 1u);
}
// Cheap path for a shader whose every access is an implicit sample.
static inline int mip_shader_implicit(const uint32_t *code, size_t n) {
    if (!code || n < 5 || code[0] != 0x07230203u) return 0;
    int found = 0;
    for (size_t i = 5; i < n;) {
        unsigned op = code[i] & 65535u, wc = code[i] >> 16;
        if (!wc || wc > n - i) return 0;
        if (op == 87) {
            if (!mip_implicit_sample(code + i, wc)) return 0;
            found = 1;
        } else if ((op >= 88 && op <= 99) || (op >= 101 && op <= 107) ||
                   (op >= 305 && op <= 320) || op == 60 || op == 252 ||
                   op == 4416 || op == 5380) return 0;
        i += wc;
    }
    return found;
}

// Mixed fragment modules may query one texture and only sample another.
// Trace simple direct loads of set 1 at module creation only. One unresolved
// image use (including an array, phi or function parameter), storage access,
// discard or sparse opcode disqualifies the entire mixed module. A query or
// explicit read disqualifies that binding, even via a second load of it.
static inline uint64_t mip_mixed_bindings(const uint32_t *code, size_t n) {
    if (!code || n < 5 || code[0] != 0x07230203u || !code[3] || code[3] > 65536u) return 0;
    uint32_t bound = code[3];
    uint8_t *ids = NULL;
    uint64_t implicit = 0, blocked = 0;
    for (size_t i = 5; i < n;) {
        const uint32_t *w = code + i;
        unsigned op = w[0] & 65535u, wc = w[0] >> 16;
        if (!wc || wc > n - i) goto reject;
        if (op == 15) { // OpEntryPoint Fragment
            if (wc < 4 || w[1] != 4 || ids) goto reject;
            if (!(ids = calloc(bound, 1))) return 0;
        } else if (op == 71 && wc == 4 && ids) { // OpDecorate
            if (!w[1] || w[1] >= bound) goto reject;
            if (w[2] == 34 && w[3] == 1) ids[w[1]] |= 128u;
            if (w[2] == 33 && w[3] < 64) ids[w[1]] |= (uint8_t)(1u + w[3]);
        } else if (op == 61 || op == 83 || op == 86 || op == 100) {
            // OpLoad, OpCopyObject, OpSampledImage and OpImage
            if (!ids || wc < 4 || w[2] >= bound || w[3] >= bound) goto reject;
            ids[w[2]] = ids[w[3]];
        } else if ((op >= 87 && op <= 97) || (op >= 101 && op <= 107)) {
            if (!ids || wc < 4 || w[3] >= bound || ids[w[3]] <= 128u || ids[w[3]] > 192u) goto reject;
            uint64_t bit = UINT64_C(1) << (ids[w[3]] - 129u);
            if (op == 87 && mip_implicit_sample(w, wc)) implicit |= bit;
            else blocked |= bit;
        } else if (op == 60 || op == 98 || op == 99 || op == 252 ||
                   (op >= 305 && op <= 320) || op == 4416 || op == 5380) goto reject;
        i += wc;
    }
    free(ids);
    return implicit & ~blocked;
reject:
    free(ids);
    return 0;
}

// Explicit identity views are common. Never widen a subset to the full chain.
static inline int mip_whole_view(unsigned levels, unsigned base, unsigned count,
                                 unsigned first_layer, unsigned layers) {
    return !base && (!count || count == levels) && !first_layer && layers <= 1;
}

static inline size_t mip_block_bytes(unsigned w, unsigned h, unsigned levels,
                                     int bw, int bh, int bpb, unsigned min_side) {
    if (w < min_side || h < min_side || w > 2048 || h > 2048 || levels < 4 || levels > 12 ||
        bw < 2 || bh < 2 || bw > 16 || bh > 16 || (bpb != 8 && bpb != 16)) return 0;
    size_t n = (size_t)((w + bw - 1) / bw) * ((h + bh - 1) / bh) * bpb;
    return n >= (64u << 10) && n <= (4u << 20) ? n : 0;
}
static inline size_t mip_base_bytes(unsigned w, unsigned h, unsigned levels,
                                    int bw, int bh, int bpb) {
    return mip_block_bytes(w,h,levels,bw,bh,bpb,384);
}

// This path is reached only after classification as CPU-sourced content.
// The guest IMAGE flag alone is not a storage binding: block formats
// without Vulkan storage support still reach the regular sampler.
static inline int mip_source_ok(size_t bytes, int tracked, int storage) {
    return tracked && bytes && !storage;
}

// A top-level promotion is optional. Charge the work already performed
// by *all* texture uploads, including mandatory and non-streamed ones.
// A burst can spill into one more present. A scene-sized peak also
// ramps the optional budget back up over the follow-up presents.
// Exact accesses bypass this gate.
typedef struct {
    uint64_t frame, bytes, ns, crowded, held, grace;
    uint64_t bursts, blocked, throttled, drained;
    uint64_t surges, surge_holds, narrow_count, narrow_bytes, offer_skips;
    uint64_t narrow_frame;
    unsigned narrow_jobs, narrow_now, offers, prior_surge;
    unsigned count, spill, recovery;
} mip_traffic;
static inline int mip_burst(const mip_traffic *q) {
    return q->bytes >= (64u << 20) || q->ns >= 16000000 || q->count >= 128;
}
// Reserve the first very expensive present for mandatory uploads. A
// consecutive burst can still make progress on an older waiting serial.
static inline int mip_surge(const mip_traffic *q) {
    return q->bytes >= (128u << 20) || q->ns >= 32000000 || q->count >= 192;
}
static inline void mip_turn(mip_traffic *q, uint64_t frame) {
    if (q->frame == frame) return;
    uint64_t elapsed = frame > q->frame ? frame - q->frame : UINT64_MAX;
    q->recovery = elapsed < q->recovery ? q->recovery - (unsigned)elapsed : 0;
    q->spill = elapsed == 1 &&
        (q->bytes >= (16u << 20) || q->ns >= 8000000 || q->count >= 96);
    q->prior_surge = elapsed == 1 && mip_surge(q);
    q->narrow_jobs = q->narrow_now = q->offers = 0;
    q->frame = frame;
    q->bytes = q->ns = 0;
    q->count = 0;
}
static inline int mip_crowded(const mip_traffic *q) {
    return q->bytes >= (4u << 20) || q->ns >= 3000000 || q->count >= 32;
}
static inline void mip_charge(mip_traffic *q, uint64_t frame, uint64_t bytes, uint64_t ns) {
    mip_turn(q, frame);
    int was = mip_crowded(q);
    int huge = mip_surge(q);
    q->bytes += bytes;
    q->ns += ns;
    ++q->count;
    if (!was && mip_crowded(q)) ++q->crowded;
    if (!huge && mip_surge(q)) ++q->surges;
    if (q->recovery != 4 && mip_burst(q)) {
        ++q->bursts;
        q->recovery = 4;
    }
}
// Only directly sampled, single-layer block textures that passed the
// regular preview guards. Move at most one MiB per eight presents off
// this cold upload. Count bytes only after a valid tail is bound.
static inline size_t mip_narrow_base(const mip_traffic *q, uint64_t frame,
        unsigned w, unsigned h, unsigned levels, int bw, int bh, int bpb) {
    if (q->frame != frame || !mip_burst(q) || (w >= 384 && h >= 384) ||
        q->narrow_jobs >= 8 || (q->narrow_count && frame != q->narrow_frame &&
        frame - q->narrow_frame < 8)) return 0;
    size_t n = mip_block_bytes(w,h,levels,bw,bh,bpb,256);
    return n <= (256u << 10) && n + q->narrow_now <= (1u << 20) ? n : 0;
}
static inline void mip_narrow_note(mip_traffic *q, unsigned bytes) {
    q->narrow_frame = q->frame;
    ++q->narrow_jobs;
    q->narrow_now += bytes;
    ++q->narrow_count;
    q->narrow_bytes += bytes;
}
// Bound extra, speculative TOP requests to the worker while the replay
// is already moving a scene. Resident cache hits and all required reads
// bypass this gate. No request or guest address is held across presents.
static inline int mip_offer_top(mip_traffic *q, uint64_t frame) {
    if (q->frame != frame || !mip_burst(q)) return 1;
    if (q->offers < 4) { ++q->offers; return 1; }
    ++q->offer_skips;
    return 0;
}
static inline int mip_hold(mip_traffic *q, uint64_t frame, uint64_t born) {
    mip_turn(q, frame);
    if (frame < born) return 1;
    if (!q->spill && !mip_crowded(q)) return 0;
    // Do not leave actively used surfaces blurry during sustained pressure.
    // The original byte budget and serial reservation still apply.
    if (frame - born >= 3) { ++q->grace; return 0; }
    ++q->held;
    return 1;
}

typedef struct {
    uint64_t frame, previews, deferred, restored, forced, delays, ready;
    uint64_t pool_shaders, pool_reads, pool_filtered, pool_exact, pool_subset, pool_cold, pool_ready;
    uint64_t pool_views, pool_published, pool_promoted, pool_storage, pool_array;
    uint64_t pool_target, pool_depth, pool_type, pool_base, pool_levels, pool_layer;
    uint64_t pool_format, pool_stencil, pool_reused, pool_deferred, pool_resident;
    uint64_t pool_level_zero, pool_level_one, pool_view_one;
    uint64_t pool_view_default, pool_view_explicit, pool_view_all;
    uint64_t layer_slices, layers_copied, slice_bytes;
    uint64_t ps, unsafe, mixed, slots, sampler, view, eligible;
    uint64_t cold, shape, pressure, size, untracked, unmapped, busy, failed;
    uint64_t preview_views, tracked_only;
    uint64_t reserved, next;
    size_t bytes;
    unsigned jobs, backlog, last_backlog;
} mip_ledger;

// The GPU can mark several uses for an ID. Legacy marks 0..8 and
// filtered-only 9/10 must produce the same Vulkan type. Never downgrade
// an ID with an exact read, even when a different shader also marked it.
static inline uint32_t mip_pool_bits(uint32_t marks) {
    return (marks & 511u) | ((marks & 512u) ? 2u : 0u) | ((marks & 1024u) ? 32u : 0u);
}
typedef struct { uint64_t serial; uint32_t pending; } mip_pool_id;
// The previous registration's bits are not observations of the new
// image. Zero means registration only, with no known shader use yet.
static inline uint32_t mip_pool_merge(mip_pool_id *id, uint64_t serial, uint32_t prior) {
    uint32_t marks = id->pending;
    id->pending = 0;
    if (serial && id->serial == serial) return prior | marks;
    id->serial = serial;
    // On removal keep only a type hint for the next registration.
    return serial ? marks : mip_pool_bits(prior | marks);
}
// A previously read ID can wait for the new image's first shader mark
// once. If the game registers that image again first, populate the
// descriptor eagerly rather than leaving a repeated binding empty.
static inline int mip_pool_repeat(const mip_pool_id *id, uint64_t serial, uint32_t prior) {
    return serial && id->serial == serial && !id->pending && !prior;
}
enum mip_pool_gate {
    MP_ACCEPT, MP_EXACT, MP_TARGET, MP_DEPTH, MP_TYPE, MP_BASE, MP_LEVELS,
    MP_LAYER, MP_FORMAT, MP_STENCIL
};
// Tail uploads cover every layer. Views retain the requested layer range
// and lose only the absent base level. With a zero base, view_get_ clamps
// oversized counts (including the remaining-level sentinel) to the image.
static inline unsigned mip_tail_count(unsigned levels, unsigned count) {
    if (!count || count > levels) count = levels;
    return count > 1 ? count - 1 : 0;
}
// Count only rejected pool reads. First identify the underlying image,
// then the registration. An omitted range and an explicit one-level
// view are different even if the source itself has only one level.
static inline void mip_pool_single(mip_ledger *m, unsigned levels, int set, unsigned count) {
    if (!levels) ++m->pool_level_zero;
    else if (levels == 1) ++m->pool_level_one;
    else ++m->pool_view_one;
    if (!set) ++m->pool_view_default;
    else if (count == 1) ++m->pool_view_explicit;
    else ++m->pool_view_all;
}
static inline enum mip_pool_gate mip_pool_check(uint32_t marks, unsigned target,
        unsigned depth, unsigned levels, unsigned view_target, unsigned base,
        unsigned count, unsigned first_layer, unsigned layers, int format_ok, int stencil) {
    if (marks != 512u && marks != 1024u) return MP_EXACT;
    if ((target != 1 && target != 4) || (view_target != 1 && view_target != 4)) return MP_TARGET;
    if (!depth || depth > 128 || (target == 1 && depth != 1)) return MP_DEPTH;
    if (base) return MP_BASE;
    if (!mip_tail_count(levels, count)) return MP_LEVELS;
    if (first_layer >= depth) return MP_LAYER;
    unsigned remaining = depth - first_layer;
    int all = !layers || layers == UINT32_MAX || (!first_layer && layers > depth);
    if (!all && layers > remaining) return MP_LAYER;
    // A 2D shader uses exactly one slice at first_layer. An array
    // shader may also read a one-layer image. Do not reinterpret an
    // explicit multi-layer selection as a single slice or vice versa.
    if ((marks == 512u && !all && layers != 1) ||
        (marks == 1024u && view_target == 1 && (all ? remaining : layers) > 1)) return MP_TYPE;
    if (stencil) return MP_STENCIL;
    if (!format_ok) return MP_FORMAT;
    return MP_ACCEPT;
}
static inline int mip_pool_allowed(uint32_t marks, unsigned target, unsigned depth,
                                   unsigned levels, unsigned base, unsigned count,
                                   unsigned first_layer, unsigned layers) {
    return mip_pool_check(marks, target, depth, levels, target, base, count,
                          first_layer, layers, 1, 0) == MP_ACCEPT;
}
static inline int mip_pool_count(mip_ledger *m, enum mip_pool_gate gate) {
    ++m->pool_reads;
    switch (gate) {
        case MP_ACCEPT: ++m->pool_filtered; return 1;
        case MP_EXACT: ++m->pool_exact; return 0;
        case MP_TARGET: ++m->pool_target; break;
        case MP_DEPTH: ++m->pool_depth; break;
        case MP_TYPE: ++m->pool_type; break;
        case MP_BASE: ++m->pool_base; break;
        case MP_LEVELS: ++m->pool_levels; break;
        case MP_LAYER: ++m->pool_layer; break;
        case MP_FORMAT: ++m->pool_format; break;
        case MP_STENCIL: ++m->pool_stencil; break;
    }
    ++m->pool_subset;
    return 0;
}

// A slice contains whole top-level layers only. The sampled view stays
// on the complete tail until the very last base layer has been recorded.
static inline unsigned mip_slice_layers(size_t bytes, unsigned remaining) {
    if (!bytes || !remaining) return 0;
    size_t n = (2u << 20) / bytes;
    if (!n) n = 1;
    return n > remaining ? remaining : (unsigned)n;
}
static inline unsigned mip_view_base(int preview) { return preview ? 1u : 0u; }

// Reserve the next present for the first repeatedly blocked image. Store
// only a serial, expire it after one present if the image vanished.
static inline void mip_ledger_turn(mip_ledger *q, uint64_t now) {
    if (now != q->frame) {
        q->reserved = now == q->frame + 1 ? q->next : 0;
        q->last_backlog = now == q->frame + 1 ? q->backlog : 0;
        q->backlog = 0;
        q->next = 0; q->frame = now; q->bytes = 0; q->jobs = 0;
    }
}
static inline int mip_grant_limit(mip_ledger *q, uint64_t now, uint64_t born, uint64_t serial,
                                  size_t bytes, unsigned jobs, size_t budget) {
    if (now < born) return 0; // born is the first eligible present
    mip_ledger_turn(q, now);
    if (now == born && bytes >= (2u << 20)) return 0;
    if ((q->reserved && q->reserved != serial) ||
        (q->jobs && (q->jobs >= jobs || q->bytes + bytes > budget))) {
        if (now > born && !q->next) q->next = serial;
        ++q->backlog;
        return 0;
    }
    q->reserved = 0;
    q->bytes += bytes;
    q->jobs++;
    return 1;
}
static inline int mip_grant(mip_ledger *q, uint64_t now, uint64_t born, uint64_t serial, size_t bytes) {
    return mip_grant_limit(q, now, born, serial, bytes, 4, 1u << 20);
}

// Once per clean, filtered image per present. Never queue the image or
// point into guest memory. If its only remaining use is exact, the caller
// must restore it synchronously, irrespective of this optional budget.
static inline unsigned mip_plan_restore(mip_traffic *traffic, mip_ledger *q, uint64_t now,
        uint64_t born, uint64_t serial, size_t layer, unsigned remaining) {
    if (!layer || !remaining || mip_hold(traffic, now, born)) return 0;
    mip_ledger_turn(q, now);
    // A large scene upload can make even a previously aged preview
    // expensive. Extend grace by at most three frames under heavy load.
    if (mip_burst(traffic) && now - born < 6) {
        ++traffic->blocked;
        return 0;
    }
    if (now - born < 12 && !traffic->prior_surge && mip_surge(traffic)) {
        if (!q->next || q->reserved == serial) q->next = serial;
        ++traffic->surge_holds;
        ++traffic->blocked;
        return 0;
    }
    unsigned count = mip_slice_layers(layer, remaining);
    // A large queue of visible previews needs room to recover. Keep
    // the byte and upload-count cutoffs even when allowing the extra ms.
    int backlog = q->last_backlog >= 8;
    int busy = mip_crowded(traffic) || traffic->spill ||
               traffic->ns >= (backlog ? 2000000u : 1000000u);
    if (busy || traffic->recovery) {
        // Full layers only. A single layer larger than the slice budget
        // still makes progress and the tail stays bound until completion.
        unsigned limit = (1u << 20) / layer;
        if (count > limit) count = limit ? limit : 1;
        if (!mip_grant_limit(q, now, born, serial, count * layer, busy ? 1 : 2, 512u << 10)) {
            ++traffic->blocked;
            return 0;
        }
        ++traffic->throttled;
    } else if (q->jobs >= 4 && backlog && now - born >= 3 &&
               traffic->ns < 500000 && traffic->count < 8 && count * layer <= (192u << 10)) {
        // Catch up with small, older requests on cheap frames without
        // raising the one MiB aggregate allowance or bypassing a reservation.
        if (!mip_grant_limit(q, now, born, serial, count * layer, 6, 1u << 20)) return 0;
        ++traffic->drained;
    } else if (!mip_grant(q, now, born, serial, count * layer)) return 0;
    return count;
}
