// Synchronization waits never change wait class while registered. G must
// cover the entire walk including every wake. Keep nonmatching predecessors
// in place and return the first matching index even for repeated handles.
#pragma once
typedef struct { thr_t **link; } sync_walk;
static inline thr_t *sync_take_next(sync_walk *walk, const void *obj) {
    while (*walk->link) {
        thr_t *w = *walk->link;
        for (int i = 0; i < w->wn; ++i) {
            if (w->wobjs[i].obj != obj) continue;
            w->widx = i;
            *walk->link = w->next;
            w->next = 0;
            return w;
        }
        walk->link = &w->next;
    }
    return 0;
}
