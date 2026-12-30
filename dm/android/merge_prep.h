#pragma once
#include <stdint.h>
#include <string.h>

// gm_seg_giveback restores sparse anonymous backing after the GPU is
// idle and the pool frozen. Test a word first for dense data, then use
// libc's vector comparison instead of branching on each of 512 words.
// Always inspect exactly one 4 KiB guest page, even on a 16 KiB host.
static inline int gm_page_has_data(const void *page) {
    static const unsigned char zeros[4096];
    uint64_t first;
    memcpy(&first, page, sizeof first);
    return first || memcmp((const unsigned char *)page + sizeof first,
                           zeros, sizeof zeros - sizeof first) != 0;
}

// Only queue behind a live owner of the single preparation slot. While
// pending, a cross-piece binding still takes its normal copy path. Never
// delay required placement, the owner's merge or the timeout fallback.
static inline int gm_queue_merge(int state, int live_owner, uint64_t elapsed, uint64_t limit) {
    return live_owner && (state == 1 || state == 2) && elapsed < limit;
}
