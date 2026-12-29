// Android NVN command storage. One retired heap allocation per power of two
// from 4 KiB through 1 MiB (<2 MiB total), shared by worker and capturers.
// No opcodes, pointers inside them, lengths or object lifetimes are reused.
// Only [0,length) is ever readable, after being written by the new owner.
#pragma once
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

enum { NQ_CMD_BASE = 12, NQ_CMD_CLASSES = 9 };
typedef struct { _Atomic(uint8_t *) slot[NQ_CMD_CLASSES]; } nq_cmd_cache;

static inline int nq_cmd_index(size_t c) {
    if (c < (1u << NQ_CMD_BASE) || c > (1u << (NQ_CMD_BASE + NQ_CMD_CLASSES - 1))
        || (c & (c - 1))) return -1;
    return __builtin_ctzl((unsigned long)c) - NQ_CMD_BASE;
}

// Called only for detached storage at the point it would otherwise be freed.
// A full slot leaves ownership with the caller.
static inline int nq_cmd_retire(nq_cmd_cache *cache, uint8_t *p, size_t c) {
    int i = nq_cmd_index(c);
    if (!p || i < 0) return 0;
    uint8_t *empty = NULL;
    return atomic_compare_exchange_strong_explicit(&cache->slot[i], &empty, p,
                                                   memory_order_release, memory_order_relaxed);
}

static inline uint8_t *nq_cmd_take(nq_cmd_cache *cache, size_t *capacity) {
    int i = nq_cmd_index(*capacity);
    if (i < 0) return NULL;
    // Small requests use exact fits. A long continuation can skip up to
    // two growth steps, but only if the larger allocation already exists.
    int end = *capacity >= 65536 ? i + 2 : i;
    for (; i <= end && i < NQ_CMD_CLASSES; ++i) {
        if (!atomic_load_explicit(&cache->slot[i], memory_order_relaxed)) continue;
        uint8_t *p = atomic_exchange_explicit(&cache->slot[i], NULL, memory_order_acquire);
        if (p) {
            *capacity = (size_t)1 << (i + NQ_CMD_BASE);
            return p;
        }
    }
    return NULL;
}

// Android capture bursts contain many continuations of the same size.
// Retain a few extra blocks in the smaller classes only. In addition to
// the primary slot: 7*(4+8+16+32) + 3*(64+128) = 996 KiB at most.
// Filled by the retiring worker, consumed under g_nvn_capture_mu. Do not
// cache an allocation that still belongs to a live or growing command.
enum { NQ_SPARE_CLASSES = 6, NQ_SPARES = 7 };
typedef struct { _Atomic(uint8_t *) slot[NQ_SPARE_CLASSES][NQ_SPARES]; } nq_cmd_spares;

static inline int nq_spare_count(int i) {
    return i < 0 || i >= NQ_SPARE_CLASSES ? 0 : i < 4 ? NQ_SPARES : 3;
}

static inline int nq_spare_retire(nq_cmd_spares *s, uint8_t *p, size_t capacity) {
    int i = nq_cmd_index(capacity), count = nq_spare_count(i);
    if (!p) return 0;
    for (int j = 0; j < count; ++j) {
        if (atomic_load_explicit(&s->slot[i][j], memory_order_relaxed)) continue;
        uint8_t *empty = NULL;
        if (atomic_compare_exchange_strong_explicit(&s->slot[i][j], &empty, p,
                                                     memory_order_release, memory_order_relaxed)) return 1;
    }
    return 0;
}

static inline uint8_t *nq_spare_take(nq_cmd_spares *s, size_t *capacity) {
    int first = nq_cmd_index(*capacity);
    if (!nq_spare_count(first)) return NULL;
    // Never allocate extra or move a large block for speculation. A busy
    // small class may borrow one size up from a surplus retired block.
    int last = first < 3 ? first + 1 : first;
    for (int i = first; i <= last; ++i) {
        for (int j = 0; j < nq_spare_count(i); ++j) {
            if (!atomic_load_explicit(&s->slot[i][j], memory_order_relaxed)) continue;
            uint8_t *p = atomic_exchange_explicit(&s->slot[i][j], NULL, memory_order_acquire);
            if (p) {
                *capacity = (size_t)1 << (i + NQ_CMD_BASE);
                return p;
            }
        }
    }
    return NULL;
}
