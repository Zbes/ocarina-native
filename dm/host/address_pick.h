// Called with the guest scheduler mutex held. Combining the waiter count,
// priority selection and predecessor lookup avoids walking the same list
// three times on a single signal. The link expires on any list mutation.
#pragma once
#include <stdint.h>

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
