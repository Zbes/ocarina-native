// Synthetic wait chains. Match the original count, priority and FIFO order.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
typedef struct thr {
    int wkind, prio;
    uint64_t waddr, wseq;
    struct thr *next;
} thr_t;
#include "../../host/address_pick.h"

int main(void) {
    for (int n = 0; n < 64; ++n) for (int key = 0; key < 7; ++key) {
        thr_t a[64], *head = NULL;
        for (int j = 0; j < n; ++j) {
            a[j] = (thr_t){j % 5 ? 3 : 1, j % 3, 0x100000000ull + j%6, (uint64_t)j, head};
            head = &a[j];
        }
        uint64_t addr = 0x100000000ull + key;
        int left = n;
        for (;;) {
            address_pick p = address_select(&head, addr);
            thr_t *best = NULL;
            int count = 0, length = 0;
            for (thr_t *t = head; t; t=t->next) {
                ++length;
                if (t->wkind != 3 || t->waddr != addr) continue;
                ++count;
                if (!best || t->prio < best->prio ||
                    (t->prio == best->prio && t->wseq < best->wseq)) best=t;
            }
            assert(length == left && count == p.count);
            if (!best) { assert(!p.link); break; }
            assert(p.link && *p.link == best);
            assert(address_remove(p) == best && !best->next);
            --left;
        }
    }
    puts("PASS: address signal priority, FIFO, exact match and unlink");
    return 0;
}
