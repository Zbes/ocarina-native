// One process-lifetime helper for large block-linear uploads. Only the CPU copy
// is shared. The replay thread owns both buffers, all guest synchronization and
// the Vulkan commands on either side of the copy.
#pragma once
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>
#include "../gfx/tex/nvn_deswizzle.h"

typedef struct {
    nvn_row_layout layout;
    const void *src;
    void *dst;
    size_t pitch;
    size_t src_stride, dst_stride;
    uint32_t step, count, per_layer;
    _Atomic uint32_t next;
    uint64_t helper_bytes;
    int helper_error;
} up_stripes;

typedef struct { uint64_t jobs, bytes, helper_bytes, wait_ns; } up_strip_stats;
static uint64_t up_strip_clock(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + t.tv_nsec;
}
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
        uint32_t layer = j->src_stride ? ticket / j->per_layer : 0;
        uint32_t first = (ticket - layer * j->per_layer) * j->step;
        uint32_t limit = rows - first > j->step ? first + j->step : rows;
        const uint8_t *src = (const uint8_t *)j->src + layer * j->src_stride;
        uint8_t *dst = (uint8_t *)j->dst + layer * j->dst_stride;
        if (nvn_deswizzle_rows(&j->layout, src, dst, j->pitch, first, limit)) return -1;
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

static int up_strip_run(up_stripes *job, uint32_t layers, up_strip_stats *stats) {
    uint32_t rows = job->layout.rows, width = job->layout.row_bytes;
    // Aim for 128 KiB, rounding up to a whole GOB row. Tail columns and the
    // final partial GOB row use exactly the same copy code as serial decoding.
    job->step = 8 * (1 + (128 * 1024 - 1) / 8 / width);
    job->per_layer = 1 + (rows - 1) / job->step;
    // Leave enough space for both participants' final, out-of-range ticket.
    if (job->per_layer > (UINT32_MAX - 2u) / layers) return -1;
    job->count = job->per_layer * layers;
    atomic_init(&job->next, 0);
    if (!up_strip_offer(job)) {
        for (uint32_t y = 0; y < layers; y++) {
            const uint8_t *src = (const uint8_t *)job->src + y * job->src_stride;
            uint8_t *dst = (uint8_t *)job->dst + y * job->dst_stride;
            if (nvn_deswizzle_rows(&job->layout, src, dst, job->pitch, 0, rows)) return -1;
        }
        return 0;
    }
    int error = up_strip_take(job, 0);
    uint64_t join_start = up_strip_clock();
    pthread_mutex_lock(&up_strip_mu);
    up_strip_pending = NULL;   // cancel an unclaimed offer without waiting for a wakeup
    while (up_strip_running) pthread_cond_wait(&up_strip_done, &up_strip_mu);
    up_strip_busy = 0;
    pthread_mutex_unlock(&up_strip_mu);
    stats->wait_ns += up_strip_clock() - join_start;
    stats->jobs++;
    stats->bytes += (uint64_t)width * rows * layers;
    stats->helper_bytes += job->helper_bytes;
    return error || job->helper_error ? -1 : 0;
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
    return up_strip_run(&j, 1, stats);
}

// The input advances by an entire tiled mip chain per layer, the output
// by one tightly packed level. A single offer covers all faces at this mip.
// Return 0 to use the per-layer path, 1 for a completed batch, -1 on error.
static int up_strip_layers(const nvn_texdesc *d, unsigned l, uint32_t layers, const void *src,
                           void *dst, size_t pitch, size_t size, int enabled, up_strip_stats *stats) {
    if (!enabled || !nvn_gob_switch2 || layers < 2 || !size || size > SIZE_MAX / layers ||
        size * layers < 512 * 1024 || (d->target != 4 && d->target != 8 && d->target != 9))
        return 0;
    nvn_texlayout t;
    nvn_tex_layout(d, &t);
    if (layers != t.layers || !t.layer_size || t.layer_size > SIZE_MAX / layers) return 0;
    up_stripes j = {.src = src, .dst = dst, .pitch = pitch,
                    .src_stride = (size_t)t.layer_size, .dst_stride = size};
    if (nvn_prepare_rows(d, l, 0, &j.layout) || j.layout.slices != 1 || j.layout.rows < 8 ||
        j.layout.row_bytes < 64 || j.layout.row_bytes != pitch ||
        size / pitch != j.layout.rows || size % pitch) return 0;
    return up_strip_run(&j, layers, stats) ? -1 : 1;
}
