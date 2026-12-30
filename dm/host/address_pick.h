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
static inline int wait_precedes(const thr_t *a, const thr_t *b) {
    return a->prio < b->prio || (a->prio == b->prio && a->wseq < b->wseq);
}

// Lock and address waiters share waddr. Condition waiters use wkey instead.
static inline address_pick wait_select_addr(thr_t **head, uint64_t address, int kind) {
    address_pick r = {0};
    for (thr_t **p = head; *p; p = &(*p)->next) {
        thr_t *t = *p;
        if (t->wkind != kind || t->waddr != address) continue;
        ++r.count;
        if (!r.link || wait_precedes(t, *r.link)) r.link = p;
    }
    return r;
}

static inline address_pick address_select(thr_t **head, uint64_t address) {
    return wait_select_addr(head, address, 3);
}

static inline thr_t *address_remove(address_pick r) {
    thr_t *t = *r.link;
    *r.link = t->next;
    t->next = 0;
    return t;
}

// A broadcast with no waiter-dependent value update can go straight to
// extraction after any required compare/exchange. Type 2 needs the exact
// count first, even for a broadcast; partial wakes need ordered selection.
static inline int address_direct_all(int type, int count) {
    return count <= 0 && (type == 0 || type == 1);
}

// After a successful signal that wakes ALL matching address waiters, walk
// the bucket once and order just those waiters by their current priority and
// registration sequence. When all matches have equal priority, each goes
// straight to the front because the bucket holds the newest waiter first.
static inline thr_t *address_take_all(thr_t **head, uint64_t address) {
    thr_t *ready = 0;
    for (thr_t **p = head; *p; ) {
        thr_t *t = *p;
        if (t->wkind != 3 || t->waddr != address) {
            p = &t->next;
            continue;
        }
        *p = t->next;
        thr_t **q = &ready;
        while (*q && !wait_precedes(t, *q)) q = &(*q)->next;
        t->next = *q;
        *q = t;
    }
    return ready;
}
