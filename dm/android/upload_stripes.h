// One process-lifetime helper for large block-linear uploads. Only the CPU copy
// is shared. The replay thread owns both buffers, all guest synchronization and
// the Vulkan commands on either side of the copy.
#pragma once
#include <pthread.h>
#include <stdatomic.h>
#include "../gfx/tex/nvn_deswizzle.h"

typedef struct {
    nvn_row_layout layout;
    const void *src;
    void *dst;
    size_t pitch;
    uint32_t step, count;
    _Atomic uint32_t next;
    uint64_t helper_bytes;
    int helper_error;
} up_stripes;

typedef struct { uint64_t jobs, bytes, helper_bytes; } up_strip_stats;
static pthread_mutex_t up_strip_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t up_strip_work = PTHREAD_COND_INITIALIZER;
static pthread_cond_t up_strip_done = PTHREAD_COND_INITIALIZER;
static up_stripes *up_strip_pending;
static int up_strip_busy, up_strip_running, up_strip_started;

// The mutex publishes the descriptor and synchronizes completion. Tickets only
// allocate disjoint ranges. A late helper never owns a reserved half of the mip.
static int up_strip_take(up_stripes *j, int helper) {
    uint32_t rows = j->layout.rows;
    for (;;) {
        uint32_t ticket = atomic_fetch_add_explicit(&j->next, 1, memory_order_relaxed);
        if (ticket >= j->count) return 0;
        uint32_t first = ticket * j->step;
        uint32_t limit = rows - first > j->step ? first + j->step : rows;
        if (nvn_deswizzle_rows(&j->layout, j->src, j->dst, j->pitch, first, limit)) return -1;
        if (helper) j->helper_bytes += (uint64_t)(limit - first) * j->layout.row_bytes;
    }
}

static void *up_strip_thread(void *unused) {
    (void)unused;
#ifdef __ANDROID__
    pthread_setname_np(pthread_self(), "vk-tex");
#endif
    pthread_mutex_lock(&up_strip_mu);
    for (;;) {
        while (!up_strip_pending) pthread_cond_wait(&up_strip_work, &up_strip_mu);
        up_stripes *j = up_strip_pending;
        up_strip_pending = NULL;
        up_strip_running = 1;
        pthread_mutex_unlock(&up_strip_mu);
        j->helper_error = up_strip_take(j, 1);
        pthread_mutex_lock(&up_strip_mu);
        up_strip_running = 0;
        pthread_cond_signal(&up_strip_done);
    }
    return NULL;
}

static int up_strip_offer(up_stripes *j) {
    pthread_mutex_lock(&up_strip_mu);
    if (!up_strip_started) {
        pthread_t thread;
        if (pthread_create(&thread, NULL, up_strip_thread, NULL)) up_strip_started = -1;
        else { pthread_detach(thread); up_strip_started = 1; }
    }
    int offer = up_strip_started > 0 && !up_strip_busy;
    if (offer) {
        up_strip_busy = 1;
        up_strip_pending = j;
        pthread_cond_signal(&up_strip_work);
    }
    pthread_mutex_unlock(&up_strip_mu);
    return offer;
}

static int up_strip_decode(const nvn_texdesc *d, unsigned l, unsigned layer, const void *src,
                           void *dst, size_t pitch, size_t size, int enabled, up_strip_stats *stats) {
    if (!enabled || !nvn_gob_switch2 || size < 512 * 1024 || d->target == 2)
        return nvn_deswizzle(d, l, layer, src, dst, pitch);

    up_stripes j = {.src = src, .dst = dst, .pitch = pitch};
    if (nvn_prepare_rows(d, l, layer, &j.layout) || pitch < j.layout.row_bytes) return -1;
    uint32_t rows = j.layout.rows, width = j.layout.row_bytes;
    if (width < 64 || rows < 16 || (uint64_t)width * rows < 512 * 1024)
        return nvn_deswizzle_rows(&j.layout, src, dst, pitch, 0, rows);
    // Aim for 128 KiB, rounding up to a whole GOB row. Tail columns and the
    // final partial GOB row use exactly the same copy code as serial decoding.
    j.step = 8 * (1 + (128 * 1024 - 1) / 8 / width);
    j.count = 1 + (rows - 1) / j.step;
    atomic_init(&j.next, 0);
    if (!up_strip_offer(&j)) return nvn_deswizzle_rows(&j.layout, src, dst, pitch, 0, rows);
    int error = up_strip_take(&j, 0);
    pthread_mutex_lock(&up_strip_mu);
    up_strip_pending = NULL;   // cancel an unclaimed offer without waiting for a wakeup
    while (up_strip_running) pthread_cond_wait(&up_strip_done, &up_strip_mu);
    up_strip_busy = 0;
    pthread_mutex_unlock(&up_strip_mu);
    stats->jobs++;
    stats->bytes += (uint64_t)width * rows;
    stats->helper_bytes += j.helper_bytes;
    return error || j.helper_error ? -1 : 0;
}
