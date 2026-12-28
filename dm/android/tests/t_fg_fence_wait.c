#include <assert.h>
#include <stdio.h>
#include <unistd.h>
#include "../fg_fence_wait.h"

// Simulated driver, including the race where the next job is queued
// before the previous ALooper_wake returns.
typedef struct {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    unsigned issued, allow, wakes, release;
} probe;

static fg_fence_result simulate(void *arg) {
    probe *p=arg;
    pthread_mutex_lock(&p->mu);
    unsigned n=++p->issued;
    pthread_cond_broadcast(&p->cv);
    while (p->allow<n) pthread_cond_wait(&p->cv,&p->mu);
    pthread_mutex_unlock(&p->mu);
    return (fg_fence_result){(int)(n%3)-1,n,n+1};
}
static void notify(void *arg) {
    probe *p=arg;
    pthread_mutex_lock(&p->mu);
    unsigned n=++p->wakes;
    pthread_cond_broadcast(&p->cv);
    while (p->release<n) pthread_cond_wait(&p->cv,&p->mu);
    pthread_mutex_unlock(&p->mu);
}
int main(void) {
    alarm(45);
    fg_waiter w=FG_WAITER_INIT;
    probe p={.mu=PTHREAD_MUTEX_INITIALIZER,.cv=PTHREAD_COND_INITIALIZER};
    fg_fence_result out;
    assert(!fg_wait_take(&w,&out));
    for (unsigned n=1;n<=1024;n++) {
        assert(fg_wait_start(&w,simulate,notify,&p));
        assert(!fg_wait_start(&w,simulate,notify,&p));
        pthread_mutex_lock(&p.mu);
        p.release=n-1;
        pthread_cond_broadcast(&p.cv);
        while (p.issued<n) pthread_cond_wait(&p.cv,&p.mu);
        assert(!fg_wait_take(&w,&out));
        p.allow=n;
        pthread_cond_broadcast(&p.cv);
        while (p.wakes<n) pthread_cond_wait(&p.cv,&p.mu);
        pthread_mutex_unlock(&p.mu);
        assert(fg_wait_take(&w,&out));
        assert(out.begin==n && out.end==n+1 && out.status==(int)(n%3)-1);
        assert(!fg_wait_take(&w,&out));
    }
    pthread_mutex_lock(&p.mu);
    p.release=p.allow=~0u;
    pthread_cond_broadcast(&p.cv);
    pthread_mutex_unlock(&p.mu);
    // A closed swapchain may discard a request or wait for it to finish.
    // No worker and no stale result may survive into the next window.
    for (int i=0;i<16;i++) {
        assert(fg_wait_start(&w,simulate,notify,&p));
        fg_wait_stop(&w);
        assert(!w.started && !w.active && !fg_wait_take(&w,&out));
        assert(p.issued==p.wakes);
    }
    fg_wait_stop(&w);
    puts("PASS: FG fence completion, timeout, error, wake race and window teardown");
    return 0;
}
