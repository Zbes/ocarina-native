// One idle allocation for recurring large images, never a live image.
// All transitions are serialized by g_spare_mu. The completion thread
// alone offers a handle, after the image's last GPU use and destruction.
#pragma once
#include <stdint.h>
#include <vulkan/vulkan.h>

#define IL_MIN (UINT64_C(256) << 20)
#define IL_MAX (UINT64_C(384) << 20)
#define IL_AGE UINT64_C(3600)

// The first scene on the measured Qualcomm profile requests one 64.5 MiB
// and two 64.25 MiB allocations. These are unbound, not per-texture
// predictions: the game's images are often announced too early for IA_LIFE.
enum { IL_MID_COUNT = 3 };
#define IL_MID_A (UINT64_C(65792) << 10)
#define IL_MID_B (UINT64_C(66048) << 10)
static inline uint64_t il_mid_bytes(unsigned i) { return i == 1 ? IL_MID_B : IL_MID_A; }
static inline int il_mid_size(uint64_t bytes) { return bytes == IL_MID_A || bytes == IL_MID_B; }
typedef struct {
    VkDeviceMemory mem[IL_MID_COUNT];
    uint32_t type[IL_MID_COUNT];
    uint64_t held, pending;
    unsigned tried, cancelled, requests, kept, hits_a, hits_b, excluded, mismatch, trimmed, failed;
    unsigned resumed, cap_skips, low_skips;
} il_mid;

// This is the combined cap for the ordinary list, retired large images
// and an outstanding first-scene allocation (including the driver call).
static inline uint64_t il_budget(int enabled, int high_end, int saver, int pressure,
                                 uint64_t available_mib, uint64_t user_cap) {
    if (!enabled || !high_end || saver || pressure || available_mib < 2240) return 0;
    uint64_t cap = (uint64_t)(available_mib < 2560 ? 320 : available_mib < 3072 ? 384 : 448) << 20;
    if (user_cap && user_cap < cap) cap = user_cap;
    return cap > IL_MIN ? cap : 0;
}

typedef struct {
    VkDeviceMemory mem;
    uint64_t bytes, frame, limit;
    uint32_t type;
    uint64_t requests, hits, hit_bytes, kept, rejected, expired, trimmed, mismatch, excluded;
    uint64_t pending;
    unsigned attempted, cancelled, staged, staged_hits;
    il_mid mid;
} il_slot;

// The first non-dedicated target on the Adreno 830 profile has this same
// requirement with the game and SGSR paths. This is only a prediction:
// the real image must still pass il_take's exact size/type checks.
#define IL_FIRST_BYTES (UINT64_C(297216) << 10)
#define IL_FIRST_LAST UINT64_C(1800)
// The initial gate covers the 290.25 MiB image. Its own allocation
// can lower MemAvailable past that gate. Only the two smaller shapes
// can then proceed, with at least 4 GiB left after the next allocation.
#define IL_FIRST_MIN_MIB UINT64_C(4608)
#define IL_MID_MIN_MIB (UINT64_C(4096) + ((IL_MID_B + 1048575) >> 20))
// Additional headroom is available only for the short preallocation
// window. Keep the existing pressure, RAM saver and explicit cap gates.
static inline uint64_t il_scene_limit(uint64_t base, uint64_t user_cap, int enabled,
                                      uint64_t frame, uint64_t available_mib) {
    if (!enabled || base < (UINT64_C(448)<<20) || frame > IL_FIRST_LAST || available_mib < 5120) return base;
    uint64_t cap=UINT64_C(512)<<20;
    return user_cap && user_cap < cap ? user_cap : cap;
}
// The optional third block is normally admitted above 5 GiB free. Avoid
// immediately dropping it when allocating the block itself crosses that
// line. Keep only bytes already committed (including a live driver call),
// never additional room for ordinary spares. A lower explicit cap, expiry
// or pressure still takes precedence. Caller holds g_spare_mu.
static inline uint64_t il_scene_held_limit(const il_slot *s, uint64_t base, uint64_t user_cap,
                                          int enabled, uint64_t frame, uint64_t available_mib) {
    uint64_t limit=il_scene_limit(base,user_cap,enabled,frame,available_mib);
    if (limit!=base || !enabled || !s->staged || s->limit<=base ||
        base<(UINT64_C(448)<<20) || frame>IL_FIRST_LAST || available_mib<IL_FIRST_MIN_MIB)
        return limit;
    uint64_t committed=s->bytes+s->mid.held+s->mid.pending;
    if (committed>base && committed<=s->limit && (!user_cap || committed<=user_cap))
        return committed;
    return limit;
}
static inline int il_stage_window(uint64_t frame, int compiling, int pressure, uint64_t available_mib,
                                  int continuation) {
    return frame>=300 && frame<=IL_FIRST_LAST && !compiling && !pressure &&
           available_mib >= (continuation ? IL_MID_MIN_MIB : IL_FIRST_MIN_MIB);
}
static inline int il_first_window(uint64_t frame, int compiling, int pressure, uint64_t available_mib) {
    return il_stage_window(frame,compiling,pressure,available_mib,0);
}
static inline int il_first_start(il_slot *s, uint64_t total, uint64_t available_mib) {
    if (s->attempted || s->requests || s->mem || available_mib < IL_FIRST_MIN_MIB ||
        total > s->limit || IL_FIRST_BYTES > s->limit - total) return 0;
    s->attempted = 1;
    s->pending = IL_FIRST_BYTES;
    return 1;
}

// Includes the held allocation itself. Do not raise the ordinary spare
// cap when the slot is empty or when only a small part of it is in use.
static inline uint64_t il_combined_cap(const il_slot *s, uint64_t ordinary_cap) {
    const uint64_t pending=s->pending+s->mid.pending, held=s->bytes+s->mid.held;
    if (!pending && !held) return ordinary_cap;
    uint64_t cap=s->limit>pending ? s->limit-pending : 0;
    return held>=cap || ordinary_cap>=cap-held ? cap : held+ordinary_cap;
}

// One idle allocation per turn. Keep the two distinct sizes first so a
// smaller budget can serve both. Never start after replay reaches the burst.
static inline uint64_t il_mid_start(il_slot *s, uint64_t total, uint64_t avail) {
    il_mid *p=&s->mid;
    if (!s->staged || s->requests || p->requests || p->pending || p->cancelled ||
        p->tried>=IL_MID_COUNT) return 0;
    uint64_t n=il_mid_bytes(p->tried);
    if (avail<IL_MID_MIN_MIB) { ++p->low_skips; return 0; }
    if (total>s->limit || n>s->limit-total) { ++p->cap_skips; return 0; }
    if (avail<IL_FIRST_MIN_MIB) ++p->resumed;
    ++p->tried;
    return p->pending=n;
}
static inline int il_mid_finish(il_slot *s, uint64_t *total, VkDeviceMemory mem, uint32_t type, int pressure) {
    il_mid *p=&s->mid;
    uint64_t n=p->pending;
    p->pending=0;
    if (!n || !p->tried || !mem || type>=32 || pressure || p->cancelled || p->requests || s->requests ||
        !s->staged || *total>s->limit || n>s->limit-*total) { ++p->failed; return 0; }
    unsigned i=p->tried-1;
    p->mem[i]=mem;
    p->type[i]=type;
    p->held+=n; *total+=n; ++p->kept;
    return 1;
}
static inline VkDeviceMemory il_mid_detach(il_mid *p, uint64_t *total, unsigned i) {
    VkDeviceMemory m=p->mem[i];
    p->mem[i]=VK_NULL_HANDLE;
    p->held-=il_mid_bytes(i); *total-=il_mid_bytes(i);
    return m;
}
// Trim the last prediction first, preserving the 290 MiB slot. Cancellation
// is latched even if memory pressure recovers before a driver call returns.
static inline VkDeviceMemory il_mid_trim(il_slot *s, uint64_t *total, uint64_t now) {
    il_mid *p=&s->mid;
    uint64_t held=s->bytes+p->held;
    if (p->pending && (now>IL_FIRST_LAST || !s->limit || held+p->pending>s->limit)) p->cancelled=1;
    if (!p->held || (now<=IL_FIRST_LAST && held<=s->limit)) return VK_NULL_HANDLE;
    for (unsigned i=IL_MID_COUNT; i-- > 0;) if (p->mem[i]) {
        ++p->trimmed;
        return il_mid_detach(p,total,i);
    }
    return VK_NULL_HANDLE;
}
static inline VkDeviceMemory il_mid_take(il_slot *s, uint64_t *total, uint64_t bytes, uint32_t bits,
                                         int eligible, uint32_t *type) {
    il_mid *p=&s->mid;
    if (!il_mid_size(bytes)) return VK_NULL_HANDLE;
    ++p->requests;
    if (!eligible) { ++p->excluded; return VK_NULL_HANDLE; }
    for (unsigned i=0;i<IL_MID_COUNT;i++) {
        if (!p->mem[i] || bytes!=il_mid_bytes(i)) continue;
        if (!(bits & (1u<<p->type[i]))) { ++p->mismatch; continue; }
        *type=p->type[i];
        if (bytes==IL_MID_A) ++p->hits_a; else ++p->hits_b;
        return il_mid_detach(p,total,i);
    }
    return VK_NULL_HANDLE;
}

// Return the detached handle exactly once. The caller either transfers
// ownership to replay or queues the allocation for asynchronous release.
static inline VkDeviceMemory il_detach(il_slot *s, uint64_t *total) {
    VkDeviceMemory m = s->mem;
    *total -= s->bytes;
    s->mem = VK_NULL_HANDLE;
    s->bytes = 0;
    s->staged = 0;
    return m;
}

static inline VkDeviceMemory il_tick(il_slot *s, uint64_t *total, uint64_t limit, uint64_t now) {
    s->limit = limit;
    if (s->pending > limit) s->cancelled = 1;
    if (!s->mem) return VK_NULL_HANDLE;
    if (s->bytes > limit) ++s->trimmed;
    else if (now >= s->frame && now - s->frame >= IL_AGE) ++s->expired;
    else return VK_NULL_HANDLE;
    return il_detach(s, total);
}

static inline int il_offer(il_slot *s, uint64_t *total, VkDeviceMemory mem, uint64_t bytes,
                           uint32_t type, uint64_t now) {
    if (s->pending || s->mem || !mem || type >= 32 || bytes <= IL_MIN || bytes > IL_MAX || bytes > s->limit) {
        ++s->rejected;
        return 0;
    }
    s->mem = mem;
    s->bytes = bytes;
    s->type = type;
    s->frame = now;
    *total += bytes; // caller trims the regular list under the same lock
    ++s->kept;
    return 1;
}

// Run under the same lock as il_first_start. The worker frees any late or
// rejected allocation. The render thread never waits for the driver here.
static inline int il_first_finish(il_slot *s, uint64_t *total, VkDeviceMemory mem,
                                  uint32_t type, uint64_t now, int pressure) {
    uint64_t bytes = s->pending;
    s->pending = 0;
    if (!bytes || !mem || s->requests || s->cancelled || pressure ||
        *total > s->limit || bytes > s->limit - *total) return 0;
    if (!il_offer(s, total, mem, bytes, type, now)) return 0;
    s->staged = 1;
    return 1;
}

// Bind at offset zero with the live image's exact size and a permitted
// type. A failed or unavailable dedicated-allocation query is ineligible.
static inline VkDeviceMemory il_take(il_slot *s, uint64_t *total, uint64_t bytes, uint32_t bits,
                                    int eligible, uint32_t *type) {
    ++s->requests;
    if (!eligible) { ++s->excluded; return VK_NULL_HANDLE; }
    if (!s->mem) return VK_NULL_HANDLE;
    if (bytes != s->bytes || !(bits & (1u << s->type))) {
        ++s->mismatch;
        return VK_NULL_HANDLE;
    }
    *type = s->type;
    if (s->staged) ++s->staged_hits;
    ++s->hits;
    s->hit_bytes += bytes;
    return il_detach(s, total);
}
