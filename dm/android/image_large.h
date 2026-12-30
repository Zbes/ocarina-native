// One idle allocation for recurring large images, never a live image.
// All transitions are serialized by g_spare_mu. The completion thread
// alone offers a handle, after the image's last GPU use and destruction.
#pragma once
#include <stdint.h>
#include <vulkan/vulkan.h>

#define IL_MIN (UINT64_C(256) << 20)
#define IL_MAX (UINT64_C(384) << 20)
#define IL_AGE UINT64_C(3600)

// The memory is already charged to the process. The limit includes the
// regular spare list. Never allocate ahead just to fill the slot.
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
} il_slot;

// Includes the held allocation itself. Do not raise the ordinary spare
// cap when the slot is empty or when only a small part of it is in use.
static inline uint64_t il_combined_cap(const il_slot *s, uint64_t ordinary_cap) {
    if (!s->mem) return ordinary_cap;
    uint64_t room = s->limit - s->bytes;
    return s->bytes + (ordinary_cap < room ? ordinary_cap : room);
}

// Return the detached handle exactly once. The caller either transfers
// ownership to replay or queues the allocation for asynchronous release.
static inline VkDeviceMemory il_detach(il_slot *s, uint64_t *total) {
    VkDeviceMemory m = s->mem;
    *total -= s->bytes;
    s->mem = VK_NULL_HANDLE;
    s->bytes = 0;
    return m;
}

static inline VkDeviceMemory il_tick(il_slot *s, uint64_t *total, uint64_t limit, uint64_t now) {
    s->limit = limit;
    if (!s->mem) return VK_NULL_HANDLE;
    if (s->bytes > limit) ++s->trimmed;
    else if (now >= s->frame && now - s->frame >= IL_AGE) ++s->expired;
    else return VK_NULL_HANDLE;
    return il_detach(s, total);
}

static inline int il_offer(il_slot *s, uint64_t *total, VkDeviceMemory mem, uint64_t bytes,
                           uint32_t type, uint64_t now) {
    if (s->mem || !mem || type >= 32 || bytes <= IL_MIN || bytes > IL_MAX || bytes > s->limit) {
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
    ++s->hits;
    s->hit_bytes += bytes;
    return il_detach(s, total);
}
