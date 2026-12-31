// Opt-in selective uploads. No queue of guest pointers. A pending base level
// belongs to the existing tracked image and expires with it on eviction.
#pragma once
#include <stddef.h>
#include <stdint.h>

enum mip_mode { MIP_ALL, MIP_PREVIEW, MIP_TOP };
typedef struct { unsigned first, end; } mip_range;
static inline mip_range mip_levels(enum mip_mode mode, unsigned levels) {
    return (mip_range){mode == MIP_PREVIEW ? 1u : 0u, mode == MIP_TOP ? 1u : levels};
}

// Only implicit fragment sampling has the intended LOD semantics with a
// narrower image view. Refuse queries, integer fetch, explicit LOD, compare,
// offsets, sparse accesses and storage images even on a different binding.
static inline int mip_shader_implicit(const uint32_t *code, size_t n) {
    if (!code || n < 5 || code[0] != 0x07230203u) return 0;
    int found = 0;
    for (size_t i = 5; i < n;) {
        unsigned op = code[i] & 65535u, wc = code[i] >> 16;
        if (!wc || wc > n - i) return 0;
        if (op == 87) {
            if (wc != 5 && !(wc == 7 && code[i+5] == 1u)) return 0;
            found = 1;
        } else if ((op >= 88 && op <= 99) || (op >= 101 && op <= 107) ||
                   (op >= 305 && op <= 320) || op == 60 || op == 252 ||
                   op == 4416 || op == 5380) return 0;
        i += wc;
    }
    return found;
}

static inline size_t mip_base_bytes(unsigned w, unsigned h, unsigned levels,
                                    int bw, int bh, int bpb) {
    if (w < 384 || h < 384 || w > 2048 || h > 2048 || levels < 4 || levels > 12 ||
        bw < 2 || bh < 2 || bw > 16 || bh > 16 || (bpb != 8 && bpb != 16)) return 0;
    size_t n = (size_t)((w + bw - 1) / bw) * ((h + bh - 1) / bh) * bpb;
    return n >= (128u << 10) && n <= (4u << 20) ? n : 0;
}

typedef struct {
    uint64_t frame, previews, deferred, restored, forced, delays, ready;
    uint64_t reserved, next;
    size_t bytes;
    unsigned jobs;
} mip_ledger;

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
