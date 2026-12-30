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

// Protect the bottom of the LIFO free list only after actual demand.
// The first trim window usually has no idle blocks after growth. A
// second allocation in that window, or a slow one, justifies two
// blocks across the next few trims. Hits do not renew the lifetime.
// Caller serializes all state under the existing pool mutex.
typedef struct {
    unsigned remaining, target, grew, protected_count;
    uint64_t holds, hits;
} sp_reserve;

static inline void sp_grew(sp_reserve *r, uint64_t elapsed) {
    if (r->grew || elapsed >= SP_SLOW_NEW_NS) {
        r->target = 2;
        r->remaining = 4;
    } else if (r->remaining < 3) {
        r->target = 1;
        r->remaining = 3;
    }
    r->grew = 1;
}

static inline void sp_borrow(sp_reserve *r, unsigned free_after) {
    if (free_after < r->protected_count) {
        r->hits++;
        r->protected_count = free_after;
    }
}

// The previous slow-allocation grace and the new reserve overlap.
// Never stack them. A pressured device sheds all idle blocks eligible
// for this sweep. Other chunks still own their in-flight ranges.
static inline int sp_reserve_trim(sp_reserve *r, int low, unsigned *grace, int pressure) {
    r->grew = 0;
    r->protected_count = 0;
    if (pressure) {
        r->remaining = r->target = *grace = 0;
        return low;
    }
    int old = sp_trim_count(low, grace);
    if (!r->remaining) return old;
    --r->remaining;
    int keep = low < (int)r->target ? low : (int)r->target;
    int trim = low - keep;
    if (trim >= old) return old;
    r->protected_count = (unsigned)(old - trim);
    r->holds += r->protected_count;
    return trim;
}

// The background pipeline pass runs just once beside play. Bound its
// contribution independently of the normal reserve and of the pool cap.
enum { SP_WARM_EXTRA = 3, SP_WARM_TARGET = 5, SP_WARM_AGE = 5400 };
static inline int sp_warm_room(unsigned blocks, unsigned cap, unsigned made,
                               uint64_t available_mib, int pressure) {
    return !pressure && available_mib >= 3072 && blocks < cap &&
           blocks < SP_WARM_TARGET && made < SP_WARM_EXTRA;
}
// Keep the regular policy on smaller devices. On a roomy device use
// spare slots in the same pool to absorb the first upload burst. A slow
// allocation stops further speculation, never the synchronous fallback.
enum { SP_BURST_MIN_MIB = 5120, SP_BURST_AGE = 2700, SP_BURST_EXTRA = 4 };
static inline int sp_burst_room(unsigned blocks, unsigned cap, unsigned made,
                                uint64_t avail, int pressure, int enabled, uint64_t spent_ns) {
    if (sp_warm_room(blocks, cap, made, avail, pressure)) return 1;
    return enabled && !pressure && avail >= SP_BURST_MIN_MIB && blocks < cap &&
           made < SP_WARM_EXTRA + SP_BURST_EXTRA && spent_ns < 24000000u;
}
static inline unsigned sp_warm_keep(unsigned made, uint64_t start,
                                    uint64_t now, int pressure) {
    return !pressure && now >= start && now - start < SP_WARM_AGE ? made : 0;
}
static inline int sp_warm_trim(int trim, int low, unsigned keep) {
    int extra = low > (int)keep ? low - (int)keep : 0;
    return trim < extra ? trim : extra;
}
static inline unsigned sp_burst_keep(unsigned made, uint64_t start, uint64_t now,
                                     uint64_t avail, int pressure) {
    if (avail < 3072) return 0;
    unsigned keep = sp_warm_keep(made, start, now, pressure);
    if (keep > SP_WARM_EXTRA && (avail < SP_BURST_MIN_MIB || now - start >= SP_BURST_AGE))
        keep = SP_WARM_EXTRA;
    return keep;
}
// Large arrays already have a private suffix. Keep two warmed blocks for
// nearby small uploads that would otherwise allocate on the replay thread.
static inline int sp_warm_hold_array(unsigned idle, unsigned keep) {
    // The extra blocks cover ordinary slices. Consuming them with the
    // first large array would force a new allocation later in that burst.
    unsigned reserve = keep > SP_WARM_EXTRA ? keep - 1 : 2;
    return idle && idle <= keep && idle <= reserve;
}

// Large grouped uploads otherwise leave nearly every warmed block idle
// while allocating a private buffer. A prefix may borrow the surplus.
// Leave one block for the final slice and two for unrelated transfers.
static inline int sp_array_borrow(unsigned idle, unsigned keep, uint64_t total,
                                  uint64_t avail, int pressure) {
    return !pressure && avail >= SP_BURST_MIN_MIB && total >= (32u << 20) &&
           keep > SP_WARM_EXTRA && idle > 3 && sp_warm_hold_array(idle, keep);
}

// A single-level surface can use two of the idle, already mapped blocks.
// Leave at least three for small uploads. If the pool is busy, keep all
// layers in one private buffer and still share the CPU copy work.
static inline int sp_surface_room(unsigned idle, uint64_t avail, int pressure) {
    // Reuse already mapped blocks during a scene change. Two borrowed
    // blocks leave at least three available for nearby small uploads.
    return !pressure && avail >= 2304 && idle >= 5;
}

// Only the completion owner moves a private buffer. All write-backs have
// consumed it and its Vulkan fence has signalled. Free after publication
// in this same completion, before advancing to another chunk.
enum { SP_RETIRE_MAX = 16 };
typedef struct {
    stg_t owned[SP_RETIRE_MAX];
    unsigned count;
    uint64_t bytes;
} sp_retire;
static inline int sp_retire_take(sp_retire *r, stg_t *s, int saver, int pressure) {
    const uint64_t cap = (uint64_t)(saver >= 2 ? 16 : saver ? 32 : 64) << 20;
    if (pressure || r->count >= SP_RETIRE_MAX || !s->n || s->n > cap || r->bytes > cap - s->n) return 0;
    r->bytes += s->n;
    r->owned[r->count++] = *s;
    *s = (stg_t){0};
    return 1;
}
static inline unsigned sp_idle_window(unsigned base, int saver, int pressure) {
    return pressure ? base/8 : saver >= 2 ? base/4 : saver ? base/2 : base;
}
