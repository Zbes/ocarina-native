#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include "../rec_feed.h"

enum { CAP = 4096, TOTAL = 35000 };
static uint64_t ring[CAP / 8];
static _Atomic uint64_t head, tail;

// Each record in this synthetic stream occupies one 16-byte aligned block
// of variable length. Mark the padding so the reader can check every byte.
static uint64_t bytes(unsigned i) { return 16u * (1u + ((i * 137u) % 48u)); }
static void *reader(void *arg) {
    (void)arg;
    uint64_t pos = 0;
    for (unsigned i = 1; i <= TOTAL; ++i) {
        uint64_t n = bytes(i), left = CAP - pos % CAP;
        uint64_t end = pos + n + (n > left ? left : 0);
        while (atomic_load_explicit(&head, memory_order_acquire) < end) sched_yield();
        if (n > left) {
            for (uint64_t j = 0; j < left; j += 8) assert(ring[(pos + j) % CAP / 8] == 0);
            pos += left;
        }
        if (!(i % 53)) sched_yield();
        for (uint64_t j = 0; j < n; j += 8)
            assert(ring[(pos + j) % CAP / 8] == ((uint64_t)i << 32 | j));
        pos += n;
        atomic_store_explicit(&tail, pos, memory_order_release);
    }
    return NULL;
}
int main(void) {
    rq_feed_cursor c = {0};
    assert(!rq_feed_probe(&c, RQ_FEED - 1));
    assert(rq_feed_probe(&c, RQ_FEED));
    assert(!rq_feed_probe(&c, RQ_FEED + 1));
    c.probed = 0;
    assert(!rq_feed_probe(&c, RQ_EARLY));
    assert(!rq_feed_probe(&c, RQ_BATCH));
    assert(rq_feed_probe(&c, RQ_EARLY - 1));

    // Crossing the ring boundary must count padding, even if there
    // is room for just the payload. A cached prefix never grants more
    // space than the consumer has actually released.
    _Atomic uint64_t released = 16;
    assert(rq_feed_room(&c, 16, &released));
    assert(!rq_feed_room(&c, 32, &released));
    atomic_store(&released, 128);
    assert(rq_feed_room(&c, 32, &released));
    atomic_store(&released, 256);
    assert(rq_feed_room(&c, 128, &released) && c.released == 128);
    assert(!rq_feed_room(&c, 272, &released));

    pthread_t worker;
    assert(!pthread_create(&worker, NULL, reader, NULL));
    c = (rq_feed_cursor){0};
    uint64_t w = 0;
    for (unsigned i = 1; i <= TOTAL; ++i) {
        uint64_t n = bytes(i), left = CAP - w % CAP;
        uint64_t end = w + n + (n > left ? left : 0);
        uint64_t need = end > CAP ? end - CAP : 0;
        while (!rq_feed_room(&c, need, &tail)) sched_yield();
        assert(c.released >= need && c.released <= w);
        if (n > left) {
            for (uint64_t j = 0; j < left; j += 8) ring[(w + j) % CAP / 8] = 0;
            w += left;
            atomic_store_explicit(&head, w, memory_order_release);
        }
        for (uint64_t j = 0; j < n; j += 8) ring[(w + j) % CAP / 8] = (uint64_t)i << 32 | j;
        w += n;
        assert(w == end);
        atomic_store_explicit(&head, w, memory_order_release);
    }
    assert(!pthread_join(worker, NULL));
    assert(atomic_load(&tail) == w);
    puts("PASS: 35000 Vulkan recorder reservations, wrap, slow consumer and one-shot wake");
    return 0;
}
