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

static void check_bins(void) {
    // Paired high words deliberately hash to the same bucket.
    thr_t *bins[ADDRESS_BINS] = {0}, *all = NULL;
    thr_t a[256], b[256];
    for (unsigned j = 0; j < 256; ++j) {
        uint64_t addr = (UINT64_C(1) << (32 + (j / 16) % 2)) + 4 * (j % 16);
        thr_t **bin = &bins[address_bin(addr)];
        a[j] = (thr_t){3, (int)(j % 3), addr, j, all};
        b[j] = a[j];
        b[j].next = *bin;
        all = &a[j];
        *bin = &b[j];
    }
    // Simulate timeouts, live priority changes and a failed signal
    // (selecting without removing anything).
    for (unsigned j = 0; j < 256; j += 5) {
        address_unlink(&all, &a[j]);
        address_unlink(&bins[address_bin(b[j].waddr)], &b[j]);
    }
    a[19].prio = b[19].prio = -1;
    while (all) {
        uint64_t addr = all->waddr;
        thr_t **bin = &bins[address_bin(addr)];
        address_pick x = address_select(&all, addr);
        address_pick y = address_select(bin, addr);
        assert(x.count == y.count && y.link && (*x.link)->wseq == (*y.link)->wseq);
        y = address_select(bin, addr);
        assert(address_remove(x)->wseq == address_remove(y)->wseq);
    }
    for (unsigned i = 0; i < ADDRESS_BINS; ++i) assert(!bins[i]);
    puts("PASS: address bins preserve collisions, counts, timeout unlink and live priorities");
}

int main(void) {
    check_bins();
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
