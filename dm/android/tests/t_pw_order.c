// Run with cc -std=c11 -O2 -Wall -Wextra -Werror -pthread dm/android/tests/t_pw_order.c -o /tmp/t_pw_order && /tmp/t_pw_order
#include "../pw_order.h"
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>

static void check(size_t cs, size_t local, size_t graphics, size_t early) {
    size_t next = 0;
    for (size_t i = 0; i < local; ++i) assert(pw_order(next++, cs, local, early) == i);
    for (size_t i = 0; i < early; ++i) assert(pw_order(next++, cs, local, early) == cs + i);
    for (size_t i = local; i < cs; ++i) assert(pw_order(next++, cs, local, early) == i);
    for (size_t i = early; i < graphics; ++i) assert(pw_order(next++, cs, local, early) == cs + i);
    assert(next == cs + graphics);
}

enum { COMPUTE = 4642, LOCAL = 142, GRAPHICS = 9176, EARLY = 1547, TOTAL = COMPUTE + GRAPHICS };
static _Atomic size_t next;
static _Atomic unsigned seen[TOTAL];
static void *worker(void *arg) {
    (void)arg;
    for (;;) {
        size_t ticket = atomic_fetch_add(&next, 1);
        if (ticket >= TOTAL) break;
        size_t j = pw_order(ticket, COMPUTE, LOCAL, EARLY);
        assert(j < TOTAL && atomic_fetch_add(&seen[j], 1) == 0);
    }
    return NULL;
}

int main(void) {
    for (size_t c = 0; c <= 15; ++c) for (size_t local = 0; local <= c; ++local)
        for (size_t g = 0; g <= 15; ++g) for (size_t early = 0; early <= g; ++early)
            check(c, local, g, early);
    check(COMPUTE, LOCAL, GRAPHICS, 0);
    check(COMPUTE, LOCAL, GRAPHICS, EARLY);
    check(COMPUTE, LOCAL, 20000, 3000);
    pthread_t th[6];
    for (int i = 0; i < 6; ++i) assert(!pthread_create(&th[i], NULL, worker, NULL));
    for (int i = 0; i < 6; ++i) assert(!pthread_join(th[i], NULL));
    for (size_t j = 0; j < TOTAL; ++j) assert(atomic_load(&seen[j]) == 1);
    puts("PASS: prewarm order, cold and cached lists, six-worker coverage");
    return 0;
}
