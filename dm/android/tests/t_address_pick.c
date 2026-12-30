// Synthetic wait chains. Match the original count, priority and FIFO order.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
typedef struct thr {
    int wkind, prio;
    uint64_t waddr, wseq;
    struct thr *next;
    int wn, widx;
    struct { const void *obj; } wobjs[3];
} thr_t;
#include "../../host/address_pick.h"
#include "../../host/sync_wait.h"

// Compare every subset against the previous registration traversal. Include
// zero-handle waits, duplicate handles, and unlink on cancel or timeout.
static void check_sync(void) {
    int event_a = 0, event_b = 0;
    for (unsigned mask = 0; mask < 256; ++mask) {
        thr_t list[9] = {0};
        thr_t *head = NULL;
        for (int i = 8; i >= 0; --i) {
            thr_t *t = &list[i];
            t->next = head;
            head = t;
            t->wkind = 4;
            t->widx = -1;
            t->wn = i == 8 ? 0 : 3;
            t->wobjs[0].obj = &event_b;
            t->wobjs[1].obj = t->wobjs[2].obj = mask & (1u << i) ? &event_a : &event_b;
        }
        address_unlink(&head, &list[3]);
        sync_walk walk = { &head };
        for (int i = 0; i < 8; ++i) {
            if (i == 3 || !(mask & (1u << i))) continue;
            thr_t *w = sync_take_next(&walk, &event_a);
            assert(w == &list[i] && w->widx == 1 && !w->next);
        }
        assert(!sync_take_next(&walk, &event_a));
        walk.link = &head;
        assert(!sync_take_next(&walk, &event_a)); // repeated signal
        walk.link = &head;
        for (int i = 0; i < 8; ++i) {
            if (i == 3 || (mask & (1u << i))) continue;
            thr_t *w = sync_take_next(&walk, &event_b);
            assert(w == &list[i] && !w->widx && !w->next);
        }
        assert(!sync_take_next(&walk, &event_b));
        assert(list[3].widx == -1 && !list[3].next);
        assert(head == &list[8] && head->widx == -1 && !head->next);
        address_unlink(&head, &list[8]);
        assert(!head);
    }
}

static void check_locks(void) {
    const uint64_t addr = UINT64_C(0x100000004);
    thr_t list[] = {
        {1, 42, addr, 1, .next = NULL},
        {1, 39, addr, 2, .next = NULL},
        {2, 10, addr, 3, .next = NULL},
        {1, 39, addr, 4, .next = NULL},
        {3,  0, addr, 5, .next = NULL},
        {1,  5, addr + 4, 6, .next = NULL}
    };
    thr_t *head = NULL;
    for (unsigned i = 0; i < sizeof list / sizeof *list; ++i) {
        list[i].next = head;
        head = &list[i];
    }
    // A condition waiter requeued on a contended lock has a new sequence.
    list[2].wkind = 1;
    list[2].prio = 39;
    list[2].wseq = 7;
    const int order[] = {1, 3, 0, 2};
    for (int j = 0; j < 4; ++j) {
        if (j == 2) list[0].prio = 38;
        address_pick p = wait_select_addr(&head, addr, 1);
        assert(p.count == 4 - j && p.link && *p.link == &list[order[j]]);
        thr_t *taken = address_remove(p);
        assert(!taken->next);
    }
    address_pick none = wait_select_addr(&head, addr, 1);
    assert(!none.link && !none.count);
    assert(head == &list[5] && head->next == &list[4] && !list[4].next);
    puts("PASS: lock handoff count, FIFO, live priorities and requeued conditions");
}

static void check_wake_all(void) {
    const uint64_t addr = UINT64_C(0x100000004), other = UINT64_C(0x200000004);
    assert(address_bin(addr) == address_bin(other));
    for (int mode = 0; mode < 4; ++mode) for (int n = 0; n <= 96; ++n) {
        thr_t a[96], b[96], *ref = NULL, *head = NULL;
        for (int j = 0; j < n; ++j) {
            int kind = mode >= 2 && j % 4 == 0 ? 1 + (j / 4) % 2 : 3;
            int priority = mode == 0 ? 44 : (37 * j) % 9;
            uint64_t key = mode >= 2 && j % 5 == 1 ? other : addr;
            a[j] = (thr_t){kind, priority, key, (uint64_t)j + 1, .next = ref};
            b[j] = a[j];
            b[j].next = head;
            ref = &a[j];
            head = &b[j];
        }
        if (mode == 3) {
            for (int j = 3; j < n; j += 7) {
                address_unlink(&ref, &a[j]);
                address_unlink(&head, &b[j]);
            }
            if (n > 5) a[5].prio = b[5].prio = -1;
        }
        thr_t *ready = address_take_all(&head, addr);
        for (;;) {
            address_pick p = address_select(&ref, addr);
            if (!p.link) break;
            thr_t *expected = address_remove(p);
            assert(ready && ready == &b[expected - a]);
            ready = ready->next;
        }
        assert(!ready);
        // All non-matching records retain their original list order.
        for (; ref; ref = ref->next) {
            assert(head && head == &b[ref - a]);
            head = head->next;
        }
        assert(!head);
    }
    puts("PASS: address wake-all matches repeated selection with collisions and mixed wait kinds");
}

static void check_bins(void) {
    // Paired high words deliberately hash to the same bucket.
    thr_t *bins[ADDRESS_BINS] = {0}, *all = NULL;
    thr_t a[256], b[256];
    for (unsigned j = 0; j < 256; ++j) {
        uint64_t addr = (UINT64_C(1) << (32 + (j / 16) % 2)) + 4 * (j % 16);
        thr_t **bin = &bins[address_bin(addr)];
        a[j] = (thr_t){3, (int)(j % 3), addr, j, .next = all};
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
    check_sync();
    check_locks();
    for (int cnt = -1; cnt <= 3; ++cnt) {
        assert(address_direct_all(0, cnt) == (cnt <= 0));
        assert(address_direct_all(1, cnt) == (cnt <= 0));
        assert(!address_direct_all(2, cnt));
        assert(!address_direct_all(3, cnt));
    }
    check_wake_all();
    check_bins();
    for (int n = 0; n < 64; ++n) for (int key = 0; key < 7; ++key) {
        thr_t a[64], *head = NULL;
        for (int j = 0; j < n; ++j) {
            a[j] = (thr_t){j % 5 ? 3 : 1, j % 3, 0x100000000ull + j%6, (uint64_t)j, .next = head};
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
