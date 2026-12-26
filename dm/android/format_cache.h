#pragma once
#include <stdatomic.h>
#include <vulkan/vulkan.h>

// Vulkan 1.0's core formats are dense; extensions and unknown values go
// straight to the driver. Only immutable physical-device properties are
// cached. A first-use race may make one extra query, never wait for a worker.
typedef struct {
    _Atomic unsigned char state;
    VkFormatProperties props;
} dm_format_slot;
static dm_format_slot dm_formats[VK_FORMAT_ASTC_12x12_SRGB_BLOCK + 1];

static void dm_formats_reset(void) {
    // Device creation and driver fallback precede rendering / prewarm.
    for (unsigned i = 0; i < sizeof dm_formats / sizeof dm_formats[0]; i++)
        atomic_store_explicit(&dm_formats[i].state, 0, memory_order_relaxed);
}
static inline void dm_format_props(VkPhysicalDevice pd, VkFormat fmt, VkFormatProperties *out) {
    if ((unsigned)fmt > VK_FORMAT_ASTC_12x12_SRGB_BLOCK || fmt == VK_FORMAT_UNDEFINED) {
        vkGetPhysicalDeviceFormatProperties(pd, fmt, out);
        return;
    }
    dm_format_slot *s = &dm_formats[fmt];
    if (atomic_load_explicit(&s->state, memory_order_acquire) == 2) {
        *out = s->props;
        return;
    }
    vkGetPhysicalDeviceFormatProperties(pd, fmt, out);
    unsigned char empty = 0;
    if (atomic_compare_exchange_strong_explicit(&s->state, &empty, 1, memory_order_relaxed, memory_order_relaxed)) {
        s->props = *out;
        atomic_store_explicit(&s->state, 2, memory_order_release);
    }
}
