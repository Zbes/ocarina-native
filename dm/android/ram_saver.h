// One choice for the lifetime of the game process. Use physical memory,
// never MemAvailable, for the default. Temporary memory pressure is handled
// separately by mp_poll and can still shorten the normal cache lifetimes.
#pragma once
#include <stdint.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <unistd.h>

static inline int ram_select(const char *choice, uint64_t bytes) {
    if (choice && choice[0] >= '0' && choice[0] <= '2' && !choice[1])
        return choice[0] - '0';
    if (!bytes || bytes > (UINT64_C(12) << 30)) return 0;
    return bytes <= (UINT64_C(8) << 30) ? 2 : 1;
}
static inline uint64_t ram_phys_bytes(long pages, long page_size) {
    if (pages <= 0 || page_size <= 0 || (uint64_t)pages > UINT64_MAX / (uint64_t)page_size)
        return 0;
    return (uint64_t)pages * (uint64_t)page_size;
}
static inline uint64_t ram_total_bytes(void) {
    static _Atomic uint64_t cached;
    uint64_t bytes = atomic_load_explicit(&cached, memory_order_relaxed);
    if (!bytes) {
        bytes = ram_phys_bytes(sysconf(_SC_PHYS_PAGES), sysconf(_SC_PAGESIZE));
        atomic_store_explicit(&cached, bytes ? bytes : UINT64_MAX, memory_order_relaxed);
    }
    return bytes == UINT64_MAX ? 0 : bytes;
}
static inline int ram_level(void) {
    static _Atomic int cached;
    int code = atomic_load_explicit(&cached, memory_order_relaxed);
    if (!code) {
        code = 1 + ram_select(getenv("DM_VK_RAM_SAVER"), ram_total_bytes());
        atomic_store_explicit(&cached, code, memory_order_relaxed);
    }
    return code - 1;
}

// These are defaults for reclaimable caches. No mode limits image sizes,
// drops mip levels, changes the output resolution or shrinks the game heap.
static inline unsigned ram_gc_mib(int level) { return level == 2 ? 128u : level ? 256u : 512u; }
static inline unsigned ram_spare_mib(int level) { return level == 2 ? 64u : level ? 96u : 256u; }
static inline unsigned ram_idle_frames(int level) { return level == 2 ? 150u : level ? 300u : 600u; }
static inline unsigned ram_empty_frames(int level) { return level == 2 ? 30u : level ? 60u : 120u; }
static inline int ram_reserve_blocks(int level, int request) {
    return request >= 1 && request <= 4 ? request : level ? 1 : 2;
}
static inline int ram_keep_blocks(int level, int reserve) {
    return !level && reserve < 2 ? 2 : reserve;
}
