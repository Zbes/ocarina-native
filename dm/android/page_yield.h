// A sample is local to the current run. Apply only to optional new
// predictions, after validation, duplicate checks and the ordinary budget.
// Never put an actual fault, a promotion or a demand behind this gate.
#pragma once
#include <stdint.h>

typedef struct {
    uint64_t start;
    unsigned issued, matched, late, reduced, skipped, tries;
} page_yield;

static inline int page_allow(page_yield *p, uint64_t frame, unsigned grace,
                             unsigned hits, unsigned late) {
    if (!p->issued) {
        p->start=frame;
        p->matched=hits;
        p->late=late;
    }
    // Wait a full attribution interval before judging a batch. Completions
    // crossing the boundary credit the next batch. Late demand is a reason
    // to keep predicting, not evidence that the work was unnecessary.
    if (p->issued>=32 && frame>=p->start && frame-p->start>=grace) {
        uint64_t used=(uint64_t)(hits-p->matched)+(late-p->late);
        if (used*16<p->issued) p->reduced=1;
        else if (used*8>=p->issued) p->reduced=0;
        p->start=frame;
        p->issued=p->tries=0;
        p->matched=hits;
        p->late=late;
    }
    // Retest every eighth candidate. Resume immediately when two of the
    // first sampled requests find demand in a different scene.
    if (p->reduced && ((hits-p->matched)>=2 || (late-p->late)>=2)) p->reduced=0;
    if (p->reduced && (++p->tries & 7)) {
        ++p->skipped;
        return 0;
    }
    ++p->issued;
    return 1;
}
