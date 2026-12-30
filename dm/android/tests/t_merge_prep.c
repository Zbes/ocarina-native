#include <assert.h>
#include <stdio.h>
#include "../merge_prep.h"

static void pieces(void) {
    const size_t mib = 1u << 20, piece = 256*mib, n = 305*mib;
    const uint64_t placed = 2000ull*mib, cap = placed + 354*mib;
    // The same partition as gm_swap. The second offer must fit even
    // if the worker is cancelled just as a synchronous import starts.
    assert(gm_prep_bytes(n, 0, piece, placed, cap, 0) == piece);
    assert(gm_prep_bytes(n, piece, piece, placed, cap, 0) == 49*mib);
    assert(!gm_prep_bytes(n, piece, piece, placed, cap-1, 0));
    assert(!gm_prep_bytes(n, 0, piece, placed, placed+piece-1, 0));
    assert(!gm_prep_bytes(n, 0, piece, placed, cap, 1));
    assert(!gm_prep_bytes(n, piece, piece, placed, cap, 1));
    assert(gm_prep_bytes(88*mib, 0, piece, placed, cap, 0) == 88*mib);
    assert(gm_prep_bytes(n, 0, piece/2, placed, cap, 0) == piece/2);
    assert(!gm_prep_bytes(n, piece/2, piece/2, placed, cap, 0));
    assert(!gm_prep_bytes(n, piece-1, piece, 0, 0, 0));
    assert(!gm_prep_bytes(n, n, piece, 0, 0, 0));
    assert(!gm_prep_bytes(n, 0, 0, 0, 0, 0));
    assert(!gm_prep_bytes(n, 0, piece+1, 0, 0, 0));
    assert(!gm_prep_bytes(n, 0, piece, UINT64_MAX-1, UINT64_MAX, 0));
    assert(!gm_prep_bytes(piece+GM_TAIL_LIMIT+1, piece, piece, 0, 0, 0));
    assert(!gm_prep_bytes(piece+GM_PREP_MIN-1, piece, piece, 0, 0, 0));
    assert(gm_prep_bytes(piece+GM_PREP_MIN, piece, piece, 0, 0, 0) == GM_PREP_MIN);
    assert(gm_prep_bytes(SIZE_MAX, 0, piece, 0, 0, 0) == piece);
    gm_prep_key first = {1, 4096, n, 0, piece}, last = {1, 4096, n, piece, n-piece};
    assert(gm_same_piece(first, first) && gm_same_piece(last, last));
    assert(!gm_same_piece(first, last) && !gm_same_piece(last, first));
    gm_prep_key stale = first; stale.owner = 2;
    assert(!gm_same_piece(stale, first));
    stale = first; stale.total = piece;
    assert(!gm_same_piece(first, stale));
    stale = first; stale.lo += 4096;
    assert(!gm_same_piece(first, stale));
    stale = first; stale.n--;
    assert(!gm_same_piece(first, stale));
}

static void publication(void) {
    // Exercise both interleavings of a worker finishing as the pool
    // goes away, with or without a valid mapping. Retry on the same slot.
    _Atomic int state = GM_EMPTY;
    for (unsigned i = 0; i < 4096; i++) {
        int ok = i & 1;
        assert(atomic_load(&state) == GM_EMPTY);
        atomic_store(&state, GM_BUILDING);
        if (i & 2) {
            assert(gm_cancel_build(&state));
            assert(!gm_publish_build(&state, ok));
            assert(atomic_load(&state) == GM_CANCEL);
        } else {
            assert(gm_publish_build(&state, ok));
            assert(!gm_cancel_build(&state));
            assert(atomic_load(&state) == (ok ? GM_READY : GM_FAILED));
        }
        assert(!gm_publish_build(&state, ok));
        assert(!gm_cancel_build(&state));
        atomic_store(&state, GM_EMPTY);
    }
}

int main(void) {
    pieces();
    publication();
    puts("PASS: 305 MiB merge pieces, capacity, stale owners, failure, cancellation and retry");
    unsigned char buf[4098] = {1};
    buf[4097] = 1;
    unsigned char *p = buf + 1;
    assert(!gm_page_has_data(p));
    for (int i = 0; i < 4096; ++i) {
        p[i] = 128;
        assert(gm_page_has_data(p));
        p[i] = 0;
    }
    assert(!gm_page_has_data(p));
    for (int s = 0; s <= 3; ++s) {
        assert(!gm_queue_merge(s, 0, 0, 100));
        assert(gm_queue_merge(s, 1, 99, 100) == (s == 1 || s == 2));
        assert(!gm_queue_merge(s, 1, 100, 100));
        assert(!gm_queue_merge(s, 1, UINT64_MAX, 100));
    }
    puts("PASS: sparse page restore, merge owner priority and timeout");
    return 0;
}
