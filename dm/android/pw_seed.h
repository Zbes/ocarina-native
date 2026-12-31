// A seed marker skips redundant *driver-cache preparation*, never creation
// of the device's own retained pipelines. A mismatch refreshes in the
// background when the existing cache previously held this same seed.
#ifndef DM_PW_SEED_H
#define DM_PW_SEED_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>

// Bump on any host shader rewrite, specialization, pipeline layout or
// pipeline-state change not already covered by PC_GEN or DMSH_CHAIN.
enum { PW_SEED_ABI = 1, PW_SEED_MAX = 8 };
enum pw_reuse { PW_COLD, PW_REFRESH, PW_SAME, PW_COMPATIBLE };
typedef struct {
    uint32_t magic, id, host, abi, generation, vendor, device, driver, pool, count;
    uint8_t uuid[16];
    uint64_t settings, sizes[PW_SEED_MAX];
} pw_marker;

static inline uint64_t pw_fold(uint64_t h, const char *v) {
    // Preserve missing vs empty values. Never store user paths or settings.
    if (v) {
        h = (h ^ 1) * UINT64_C(1099511628211);
        while (*v) h = (h ^ (uint8_t)*v++) * UINT64_C(1099511628211);
    }
    return h * UINT64_C(1099511628211);
}

static inline int pw_driver_header(const void *data, size_t n, uint32_t vendor,
                                   uint32_t device, const void *uuid) {
    uint32_t h[4];
    if (!data || n <= 32) return 0;
    memcpy(h, data, sizeof h);
    return h[0] == 32 && h[1] == 1 && h[2] == vendor && h[3] == device &&
           !memcmp((const uint8_t *)data + sizeof h, uuid, 16);
}

static inline enum pw_reuse pw_accept(const pw_marker *old, const pw_marker *now,
                                      int valid, int portable) {
    if (!valid || old->magic != now->magic || old->id != now->id ||
        old->generation != now->generation || !now->count || now->count > PW_SEED_MAX ||
        old->count != now->count || old->device != now->device ||
        old->vendor != now->vendor || old->driver != now->driver ||
        memcmp(old->uuid, now->uuid, sizeof now->uuid)) return PW_COLD;
    for (unsigned i = 0; i < now->count; ++i)
        if (old->sizes[i] <= 32 || now->sizes[i] < old->sizes[i]) return PW_COLD;
    if (!portable || old->settings != now->settings || old->abi != now->abi ||
        old->pool != now->pool) return PW_REFRESH;
    return old->host == now->host ? PW_SAME : PW_COMPATIBLE;
}

// Only a short, confirmed identifier hit on a previously prepared seed
// can skip the worker's normal delay. Keep throttling when under load.
static inline int pw_fast_hit(int cached_seed, int under_load, uint64_t elapsed,
                              unsigned hits, unsigned misses, unsigned direct) {
    return cached_seed && !under_load && elapsed < UINT64_C(1000000) &&
           hits && !misses && !direct;
}
#endif
