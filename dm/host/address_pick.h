// Called with the guest scheduler mutex held. Combining the waiter count,
// priority selection and predecessor lookup avoids walking the same list
// three times on a single signal. The link expires on any list mutation.
#pragma once
#include <stdint.h>

// Mix word-aligned addresses, including repeated offsets in page-aligned
// job records. Bucket selection never replaces the full address check.
enum { ADDRESS_BINS = 64 };
static inline unsigned address_bin(uint64_t a) {
    return (unsigned)((a >> 2) ^ (a >> 8) ^ (a >> 14) ^ (a >> 20)) & (ADDRESS_BINS - 1);
}

static inline void address_unlink(thr_t **head, thr_t *t) {
    for (thr_t **p = head; *p; p = &(*p)->next) if (*p == t) { *p = t->next; break; }
    t->next = 0;
}

typedef struct { thr_t **link; int count; } address_pick;
static inline address_pick address_select(thr_t **head, uint64_t address) {
    address_pick r = {0};
    for (thr_t **p = head; *p; p = &(*p)->next) {
        thr_t *t = *p;
        if (t->wkind != 3 || t->waddr != address) continue;
        ++r.count;
        if (!r.link || t->prio < (*r.link)->prio ||
            (t->prio == (*r.link)->prio && t->wseq < (*r.link)->wseq)) r.link = p;
    }
    return r;
}

static inline thr_t *address_remove(address_pick r) {
    thr_t *t = *r.link;
    *r.link = t->next;
    t->next = 0;
    return t;
}
