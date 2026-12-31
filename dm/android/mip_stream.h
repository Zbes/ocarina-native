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

static inline size_t mip_base_bytes(unsigned w, unsigned h, unsigned levels,
                                    int bw, int bh, int bpb) {
    if (w < 384 || h < 384 || w > 2048 || h > 2048 || levels < 4 || levels > 12 ||
        bw < 2 || bh < 2 || bw > 16 || bh > 16 || (bpb != 8 && bpb != 16)) return 0;
    size_t n = (size_t)((w + bw - 1) / bw) * ((h + bh - 1) / bh) * bpb;
    return n >= (64u << 10) && n <= (4u << 20) ? n : 0;
}

// An advisory file lookup may miss a guest-owned, tracked upload, or
// contend with registration. Only split smaller images for mapped files.
static inline int mip_source_ok(size_t bytes, int tracked, int file_backed) {
    return tracked && bytes && (file_backed || bytes >= (512u << 10));
}

typedef struct {
    uint64_t frame, previews, deferred, restored, forced, delays, ready;
    uint64_t pool_shaders, pool_reads, pool_filtered, pool_exact, pool_subset, pool_cold, pool_ready;
    uint64_t pool_views, pool_published, pool_promoted, pool_storage, pool_array;
    uint64_t layer_slices, layers_copied, slice_bytes;
    uint64_t ps, unsafe, mixed, slots, sampler, view, eligible;
    uint64_t cold, shape, pressure, size, untracked, unmapped, busy, failed;
    uint64_t preview_views, tracked_only;
    uint64_t reserved, next;
    size_t bytes;
    unsigned jobs;
} mip_ledger;

// The GPU can mark several uses for an ID. Legacy marks 0..8 and
// filtered-only 9/10 must produce the same Vulkan type. Never downgrade
// an ID with an exact read, even when a different shader also marked it.
static inline uint32_t mip_pool_bits(uint32_t marks) {
    return (marks & 511u) | ((marks & 512u) ? 2u : 0u) | ((marks & 1024u) ? 32u : 0u);
}
typedef struct { uint64_t serial; uint32_t pending; } mip_pool_id;
// Pool IDs are recycled. Old marks remain useful for choosing a view
// type, but they must never authorize a preview for a different image.
static inline uint32_t mip_pool_merge(mip_pool_id *id, uint64_t serial, uint32_t prior) {
    uint32_t marks = id->pending;
    id->pending = 0;
    if (id->serial == serial) return prior | marks;
    if (!marks) return mip_pool_bits(prior);
    id->serial = serial;
    return marks;
}
static inline int mip_pool_allowed(uint32_t marks, unsigned target, unsigned depth,
                                   unsigned levels, unsigned base, unsigned count,
                                   unsigned first_layer, unsigned layers) {
    if (base || first_layer || (count && count != levels) || (layers && layers != depth)) return 0;
    return (marks == 512u && target == 1 && depth == 1) ||
           (marks == 1024u && target == 4 && depth >= 2 && depth <= 128);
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

// Up to four 512-square BC7 images or one larger image in a present.
// Reserve the next present for the first repeatedly blocked image. Store
// only a serial, expire it after one present if the image vanished.
static inline int mip_grant(mip_ledger *q, uint64_t now, uint64_t born, uint64_t serial, size_t bytes) {
    if (now < born) return 0; // born is the first eligible present
    if (now != q->frame) {
        q->reserved = now == q->frame + 1 ? q->next : 0;
        q->next = 0; q->frame = now; q->bytes = 0; q->jobs = 0;
    }
    if (now == born && bytes >= (2u << 20)) return 0;
    if ((q->reserved && q->reserved != serial) ||
        (q->jobs && (q->jobs >= 4 || q->bytes + bytes > (1u << 20)))) {
        if (now > born && !q->next) q->next = serial;
        return 0;
    }
    q->reserved = 0;
    q->bytes += bytes;
    q->jobs++;
    return 1;
}
