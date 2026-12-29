#define _POSIX_C_SOURCE 200809L
#include "../fence_notify.h"
#include <assert.h>
#include <stdio.h>
#include <pthread.h>

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static pthread_cond_t state = PTHREAD_COND_INITIALIZER;
static fence_notify gate;
static uint64_t completed;
static unsigned armed, returned;

static void *sleeper(void *p) {
    uint64_t target = *(uint64_t *)p;
    pthread_mutex_lock(&mu);
    while (target > completed) {
        fence_arm(&gate, target);
        ++armed;
        pthread_cond_signal(&state);
        assert(!pthread_cond_wait(&cv, &mu));
        fence_return(&gate);
    }
    ++returned;
    pthread_cond_signal(&state);
    pthread_mutex_unlock(&mu);
    return NULL;
}
int main(void) {
    fence_notify s = {0};
    assert(!fence_publish(&s, 1, 1));
    fence_arm(&s, 3);
    fence_arm(&s, 5);
    fence_return(&s); // first wait timed out, conservative extra wake
    assert(!fence_publish(&s, 2, 1));
    assert(fence_publish(&s, 3, 1));
    fence_return(&s);
    assert(!s.first && !s.sleeping);
    assert(fence_publish(&s, 4, 0));
    assert(s.idle == 1 && s.early == 1 && s.broadcasts == 2);

    uint64_t targets[] = {9, 5};
    pthread_t t[2];
    for (int j=0; j<2; ++j) assert(!pthread_create(t+j, NULL, sleeper, targets+j));
    pthread_mutex_lock(&mu);
    while (armed < 2) pthread_cond_wait(&state, &mu);
    assert(gate.sleeping == 2 && gate.first == 5);
    completed = 4;
    assert(!fence_publish(&gate, completed, 1));
    pthread_cond_broadcast(&cv); // spurious wake, must recheck and arm
    while (armed < 4) pthread_cond_wait(&state, &mu);
    assert(!returned && gate.sleeping == 2);
    completed = 5;
    assert(fence_publish(&gate, completed, 1));
    pthread_cond_broadcast(&cv);
    while (!returned || !gate.first) pthread_cond_wait(&state, &mu);
    assert(returned == 1 && gate.first == 9);
    completed = 9;
    assert(fence_publish(&gate, completed, 1));
    pthread_cond_broadcast(&cv);
    pthread_mutex_unlock(&mu);
    for (int j=0; j<2; ++j) assert(!pthread_join(t[j], NULL));
    assert(returned == 2 && !gate.first && !gate.sleeping);
    puts("PASS: fence publication, timeout, predicate rechecks and two distinct timeline targets");
    return 0;
}
