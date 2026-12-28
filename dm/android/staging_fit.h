// Included after stg_t. Only .used and .n are read, from the recording
// chunk's own blocks. The CPU-only test provides the same two fields.
#pragma once
#include <stdint.h>

// No block is reordered or rewound: existing write-back indices, offsets
// and pointers stay valid. Ties favor the newest block. Never search the
// free list or blocks owned by another chunk here.
static inline int sp_pick_tail(const stg_t *blocks, int count, uint64_t bytes,
                               uint64_t align, int reuse, uint64_t *offset) {
    int best = -1;
    uint64_t waste = UINT64_MAX;
    if (!align || !bytes || count <= 0) return -1;
    for (int i = count - 1; i >= 0; --i) {
        uint64_t used = blocks[i].used, capacity = blocks[i].n;
        if (used <= capacity && bytes <= capacity - used) {
            uint64_t remainder = used % align;
            uint64_t pad = remainder ? align - remainder : 0;
            uint64_t left = capacity - used - bytes;
            if (pad <= left && left - pad < waste) {
                best = i;
                *offset = used + pad;
                waste = left - pad;
            }
        }
        // Most transfers are small. For those, look beyond the newest
        // block only when it would otherwise require a pool acquisition.
        if (!reuse || !waste || (best >= 0 && bytes < (64u << 10))) break;
    }
    return best;
}

// A fresh allocation normally leaves the current window's low-water
// mark at zero. Allow one following window to spare a single idle block.
// No permanent reserve, no extra worker, no change to the pool cap.
enum { SP_SLOW_NEW_NS = 4000000, SP_GRACE_WINDOWS = 2 };
static inline int sp_trim_count(int low, unsigned *grace) {
    if (!*grace) return low;
    --*grace;
    if (low <= 0) return 0;
    *grace = 0;
    return low - 1;
}
