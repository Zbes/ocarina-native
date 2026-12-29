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

static void test_spares(void) {
    static nq_cmd_spares spare;
    size_t total = 0, c;
    uint8_t dummy;
    assert(!nq_spare_retire(&spare, NULL, 4096));
    assert(!nq_spare_retire(&spare, &dummy, 2048));
    assert(!nq_spare_retire(&spare, &dummy, 262144));
    for (c=4096; c<=131072; c*=2) {
        int count=c<=32768 ? 7 : 3;
        for (int i=0; i<count; ++i) {
            uint8_t *p=malloc(c);
            assert(p && nq_spare_retire(&spare,p,c));
            total+=c;
        }
        assert(!nq_spare_retire(&spare,&dummy,c));
    }
    assert(total==996u*1024);
    for (c=4096; c<=131072; c*=2) {
        for (int i=0; i<(c<=32768 ? 7 : 3); ++i) {
            size_t request=i==0 && c>=8192 && c<=32768 ? c/2 : c;
            uint8_t *p=nq_spare_take(&spare,&request);
            assert(p && request==c);
            free(p);
        }
        if (c>=32768) {
            size_t request=c;
            assert(!nq_spare_take(&spare,&request) && request==c);
        }
    }
    puts("PASS: 996 KiB command spare cap, class limits and one-step borrowing");
}

int main(void) {
    test_spares();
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
