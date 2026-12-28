// One outstanding, bounded fence wait. Only the window thread can submit,
// take or stop. A late wake is harmless: it conveys no ownership. Shutdown
// joins the waiter before destroying the fence or the wake destination.
#pragma once
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>

typedef struct {
    int status;
    uint64_t begin, end;
} fg_fence_result;

typedef struct {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    pthread_t thread;
    int started, active, failed;   // window thread only
    int request, stop;            // protected by mu
    _Atomic int done;
    fg_fence_result result;
    fg_fence_result (*wait)(void *);
    void (*wake)(void *);
    void *context;
} fg_waiter;

#define FG_WAITER_INIT { .mu=PTHREAD_MUTEX_INITIALIZER, .cv=PTHREAD_COND_INITIALIZER }

static inline void *fg_wait_thread(void *arg) {
    fg_waiter *w=arg;
    pthread_mutex_lock(&w->mu);
    for (;;) {
        while (!w->request && !w->stop) pthread_cond_wait(&w->cv,&w->mu);
        if (w->stop) break;
        w->request=0;
        pthread_mutex_unlock(&w->mu);
        w->result=w->wait(w->context);
        atomic_store_explicit(&w->done,1,memory_order_release);
        w->wake(w->context);
        pthread_mutex_lock(&w->mu);
    }
    pthread_mutex_unlock(&w->mu);
    return NULL;
}

// The callbacks and context remain fixed for the lifetime of this window.
static inline int fg_wait_start(fg_waiter *w, fg_fence_result (*wait)(void *),
                                void (*wake)(void *), void *ctx) {
    if (w->failed || w->active) return 0;
    if (!w->started) {
        w->wait=wait;
        w->wake=wake;
        w->context=ctx;
        if (pthread_create(&w->thread,NULL,fg_wait_thread,w)) {
            w->failed=1;
            return 0;
        }
        w->started=1;
    }
    w->active=1;
    atomic_store_explicit(&w->done,0,memory_order_relaxed);
    pthread_mutex_lock(&w->mu);
    w->request=1;
    pthread_cond_signal(&w->cv);
    pthread_mutex_unlock(&w->mu);
    return 1;
}

static inline int fg_wait_ready(const fg_waiter *w) {
    return w->active && atomic_load_explicit(&w->done,memory_order_acquire);
}

static inline int fg_wait_take(fg_waiter *w, fg_fence_result *r) {
    if (!fg_wait_ready(w)) return 0;
    *r=w->result;
    w->active=0;
    return 1;
}

// Cancels an unclaimed request, never a running driver call. The caller
// still waits for the device to idle before discarding any in-flight work.
static inline void fg_wait_stop(fg_waiter *w) {
    if (w->started) {
        pthread_mutex_lock(&w->mu);
        w->stop=1;
        pthread_cond_signal(&w->cv);
        pthread_mutex_unlock(&w->mu);
        pthread_join(w->thread,NULL);
    }
    w->request=w->stop=w->started=w->failed=w->active=0;
}
