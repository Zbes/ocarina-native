// Consumer-side grouping, shared with tests/t_rec_group.c. Records remain
// owned by the single consumer until the caller publishes its read cursor.
#pragma once
enum { R_BEGINQ = 1, R_BEGINRP, R_BINDDS, R_BINDIB, R_BINDP, R_BINDVB, R_BLIT, R_CLRATT, R_CLRCOL, R_CLRDS, R_CPB2I, R_CPI, R_CPI2B, R_DISPATCH, R_DRAW, R_DRAWIDX, R_ENDQ, R_ENDRP,
       R_BARRIER, R_PUSH, R_RESETQ, R_RESOLVE, R_BLENDC, R_DBIAS, R_SCISSOR, R_SCMASK, R_SREF, R_SWMASK, R_VIEWPORT, R_TS, R_BEGINCB, R_ENDCB, R_SUBMIT, R_WRAP, R_CPB, R_UPDDS, R_DRAWMESH, R_DISPIND, R_DRAWIDXIND, R_FILLB, R_SETVI, R_BINDPW, R_SETEV, R_RESETEV, R_WAITEV, R_DISPBASE };
#include "rec_batch.h"

typedef struct { VkPipelineStageFlags ss, ds; VkDependencyFlags df; uint32_t nm, nb, ni; } a_barrier;
typedef struct {
    uint64_t barriers, folded, groups, extra;
} rq_group_stats;

// Only fold the replay's ordinary global memory dependency. The copies
// have exactly the same scope on both sides. No intervening work,
// layout transition, event, ownership transfer, pNext or regional scope.
static inline int rq_global(const rq_hdr *h) {
    enum { size = (sizeof(rq_hdr) + sizeof(a_barrier) + sizeof(VkMemoryBarrier) + 15) & ~15u };
    if (h->n != size) return 0;
    const a_barrier *a = (const void *)(h + 1);
    if (a->nm != 1 || a->nb || a->ni || a->df ||
        a->ss != VK_PIPELINE_STAGE_ALL_COMMANDS_BIT ||
        a->ds != VK_PIPELINE_STAGE_ALL_COMMANDS_BIT) return 0;
    const VkMemoryBarrier *m = (const void *)(a + 1);
    return m->sType == VK_STRUCTURE_TYPE_MEMORY_BARRIER && !m->pNext &&
           m->srcAccessMask == VK_ACCESS_MEMORY_WRITE_BIT &&
           m->dstAccessMask == (VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT);
}

// Cheap commands with one rq_make call per record. Keep side builds,
// descriptor updates, sync, queries, render-pass boundaries and submissions
// on their own paths. No call changes thread or order.
static inline int rq_small(uint32_t fn) {
    switch (fn) {
        case R_BINDDS: case R_BINDIB: case R_BINDP: case R_BINDVB:
        case R_BLENDC: case R_DBIAS: case R_SCISSOR: case R_VIEWPORT:
        case R_SCMASK: case R_SREF: case R_SWMASK: case R_PUSH:
        case R_DRAW: case R_DRAWIDX: case R_DRAWIDXIND:
            return 1;
        default:
            return 0;
    }
}

static uint32_t rq_make(const uint8_t *rec, uint32_t published);

// Only pure dynamic state. In particular a bind, query, dispatch, draw,
// transfer or render-pass boundary ends the search. Dispatch state in
// order and only if a complete duplicate follows in this same snapshot.
static inline int rq_state_only(uint32_t fn) {
    switch (fn) {
        case R_BLENDC: case R_DBIAS: case R_SCISSOR: case R_VIEWPORT:
        case R_SCMASK: case R_SREF: case R_SWMASK: return 1;
        default: return 0;
    }
}

// The first record is complete. Look ahead only within the original
// acquired snapshot and never past the physical ring end. A direct call
// drains the ring before it executes, so a group cannot straddle it.
// Keep room waits bounded to at most eight short commands per release.
enum { RQ_SHORT_MAX = 128, RQ_GROUP_MAX = 8 };
static inline uint32_t rq_group(const uint8_t *rec, uint32_t published, uint32_t contiguous,
                                int fold, int small, rq_group_stats *stats) {
    const rq_hdr *first = (const void *)rec;
    uint32_t used = rq_make(rec, published);
    if (first->fn == R_BARRIER) ++stats->barriers;
    const uint32_t limit = published < contiguous ? published : contiguous;
    if (used >= limit || used > RQ_SHORT_MAX || !first->cb) return used;
    const int barrier = first->fn == R_BARRIER;
    if (barrier ? !fold || !rq_global(first) : !small || !rq_small(first->fn)) return used;
    uint32_t count = 1, folded = 0;
    while (count < RQ_GROUP_MAX && limit - used >= sizeof(rq_hdr)) {
        const rq_hdr *next = (const void *)(rec + used);
        if (next->n < sizeof(rq_hdr) || (next->n & 15) || next->n > RQ_SHORT_MAX ||
            next->n > limit - used || next->fn == R_WRAP || next->cb != first->cb) break;
        if (barrier) {
            if (small && rq_state_only(next->fn) && count + 1 < RQ_GROUP_MAX &&
                limit - used - next->n >= sizeof(rq_hdr)) {
                const rq_hdr *dep = (const void *)(rec + used + next->n);
                if (dep->fn != R_BARRIER || dep->cb != first->cb ||
                    dep->n > limit - used - next->n || !rq_global(dep)) break;
                used += rq_make(rec + used, published - used);
                ++count;
                next = dep;
            }
            if (next->fn != R_BARRIER || !rq_global(next)) break;
            used += next->n;
            ++folded;
        } else {
            if (!rq_small(next->fn)) break;
            used += rq_make(rec + used, published - used);
        }
        ++count;
    }
    stats->barriers += folded;
    stats->folded += folded;
    if (count > 1 + folded) {
        ++stats->groups;
        stats->extra += count - 1 - folded;
    }
    return used;
}
