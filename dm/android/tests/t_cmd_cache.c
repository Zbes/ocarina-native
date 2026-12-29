#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../gfx/nvn/nvn_cmd_cache.h"

static nq_cmd_cache cache;

static void *exercise(void *arg) {
    uint8_t mark = *(uint8_t *)arg;
    for (unsigned round = 0; round < 2000; ++round) {
        size_t size = 4096;
        uint8_t *p = nq_cmd_take(&cache, &size);
        if (!p) p = malloc(size);
        assert(p && size == 4096);
        p[0] = mark;
        p[4095] = (uint8_t)round;
        assert(p[0] == mark && p[4095] == (uint8_t)round);
        if (!nq_cmd_retire(&cache, p, size)) free(p);
    }
    return NULL;
}

int main(void) {
    size_t bad[] = {0, 128, 4095, 4097, 65535, 2097152, SIZE_MAX};
    uint8_t dummy = 0;
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        size_t c = bad[i];
        assert(!nq_cmd_retire(&cache, &dummy, c));
        assert(!nq_cmd_take(&cache, &c) && c == bad[i]);
    }
    assert(!nq_cmd_retire(&cache, NULL, 4096));
    size_t total = 0;
    for (size_t c = 4096; c <= 1048576; c *= 2) {
        uint8_t *p = malloc(c);
        assert(p && nq_cmd_retire(&cache, p, c));
        assert(!nq_cmd_retire(&cache, &dummy, c));
        total += c;
    }
    assert(total < 2u * 1024 * 1024);
    for (size_t c = 4096; c <= 1048576; c *= 2) {
        size_t requested = c;
        uint8_t *p = nq_cmd_take(&cache, &requested);
        assert(p && c == requested);
        free(p);
    }
    size_t c = 65536;
    uint8_t *large = malloc(524288);
    assert(large && nq_cmd_retire(&cache, large, 524288));
    assert(!nq_cmd_take(&cache, &c) && c == 65536);
    c = 131072;
    assert(nq_cmd_take(&cache, &c) == large && c == 524288);
    assert(!nq_cmd_take(&cache, &c));
    free(large);

    pthread_t workers[4];
    uint8_t marks[] = {1,2,3,4};
    for (unsigned i = 0; i < 4; ++i)
        assert(!pthread_create(&workers[i], NULL, exercise, &marks[i]));
    for (unsigned i = 0; i < 4; ++i)
        assert(!pthread_join(workers[i], NULL));
    c = 4096;
    free(nq_cmd_take(&cache, &c));
    assert(!nq_cmd_take(&cache, &c));
    puts("PASS: bounded command storage, exact and larger fits, concurrent ownership");
    return 0;
}
