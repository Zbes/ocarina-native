// Optional asynchronous staging for ordinary, packaged 2D textures.
// One process-lifetime worker, no guest addresses, object references or GPU
// objects on that worker. A pool can be torn down while a read is in flight:
// pread from the process-wide backing fd can yield stale bytes or holes.
// Consequently serial/shape only locate a candidate. After dirty protection
// all storage backing the prepared layers must match before any of their
// bytes reach staging. Remaining layers of a large array are decoded as usual.
#pragma once
#include <pthread.h>
#include <stdatomic.h>
#include <string.h>
#include <stdint.h>
#ifdef __ANDROID__
#include <sys/resource.h>
#endif
#include "../gfx/tex/nvn_deswizzle.h"
#include "texture_history.h"

enum { UA_BASE=6, UA_N=8, UA_EXTRA=6*1024*1024, UA_MAX=8*1024*1024, UA_TTL=120 };
enum { UA_FREE, UA_PENDING, UA_WORKING, UA_DONE, UA_BORROWED };
typedef struct {
    _Atomic int state; // transitions under mu except BORROWED -> FREE
    nvn_texdesc d;
    uint64_t serial, frame, offset, key;
    unsigned credit; // replay publishes only with BORROWED -> FREE
    size_t bytes, total, span, capacity;
    unsigned layers;
    size_t stride[16];
    int fd;
    _Atomic int cancelled;
    unsigned rank, boosted;
    uint8_t *data;
} up_async_slot;

typedef struct {
    unsigned ready, loaded, saved, queued, predicted, prepared, learned, late;
    unsigned cold, failed, replaced, refused, store_errors;
    unsigned reused, changed, reused_kib;
    unsigned large_queued, large_prepared, large_reused, prefix_kib;
    unsigned cancelled, promoted, duplicates, stale_hits, budget_skip, slots_busy;
    unsigned transitions, boosted, boost_hits, guarded, burst_queued, trimmed;
    unsigned unused, throttled, rewarded, reserved, weak_order;
    unsigned allocated_kib, limit_kib, loading;
} up_async_stats;

typedef struct {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    pthread_t thread;
    _Atomic int ready, pressure;
    _Atomic unsigned reused, changed, reused_kib;
    _Atomic unsigned large_reused, prefix_kib, stale_hits, boost_hits;
    int started, stop, dirty, purge, trim;
    unsigned saver;
    uint64_t id, base, next_probe;
    size_t spent;
    unsigned offers;
    char dir[UP_HISTORY_PATH];
    up_shape_history history;
    up_order order;
    up_yield_table yield_table;
    uint64_t last_frame;
    up_async_stats stats;
    up_async_slot slots[UA_N];
} up_async;
#define UP_ASYNC_INIT { .mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER }

static inline void up_async_set_saver(up_async *a, int saver) {
    if (!a->started) a->saver = saver==2 ? 2u : saver==1 ? 1u : 0u;
}
static inline size_t ua_slot_limit(const up_async *a, unsigned i) {
    // Raw + mip-major copies combined. Normal/saver tiers 31/16/8 MiB.
    // Only the large-device loading window adds two 6+6 MiB slots.
    if (i>=UA_BASE) return a->stats.loading ? UA_EXTRA : 0;
    static const unsigned kib[3][UA_BASE]={
        {768,768,1024,1024,4096,8192},
        {512,512,512,512,2048,4096},
        {256,256,256,256,1024,2048}
    };
    return kib[a->saver][i]*1024u;
}
static inline int ua_shape(const nvn_texdesc *d, size_t bytes) {
    return bytes >= 32768 && bytes <= (128u<<20) &&
        ((d->target == 1 && d->depth == 1 && bytes<=UA_MAX) ||
         (d->target == 4 && d->depth && d->depth <= 2048)) &&
        d->samples >= 0 && d->samples <= 1 && !(d->flags & 0x50) &&
        d->width && d->width <= 8192 && d->height && d->height <= 8192 &&
        d->levels && d->levels <= 16 && d->pkg_block_h >= 0 &&
        // Only the low nibble selects tile height for a 2D array. Retain
        // the full original descriptor in comparisons and layout validation.
        (d->pkg_block_h <= 6 || (d->target==4 && d->pkg_block_h<=256 &&
                                 ((d->pkg_block_h-1)&15)<=5));
}
// Match the grouped dispatch families. Never split a layer or pass
// a partial mip to the deswizzler, even when a single layer is too large.
static inline size_t ua_span(const up_async *a, const nvn_texdesc *d, size_t bytes, uint64_t layer) {
    size_t max = ua_slot_limit(a,UA_BASE-1);
    if (!layer || layer>max || !d->depth || layer*d->depth!=bytes) return 0;
    if (bytes<=max) return bytes;
    if (d->target!=4 || !(d->levels>1 ? (d->depth>=64 && layer<=(1u<<20)) :
        (d->depth>=8 && d->depth<=32 && bytes>(16u<<20) && bytes<=(33u<<20)))) return 0;
    size_t prefix = max/2;
    return layer>prefix ? (size_t)layer : prefix/(size_t)layer*(size_t)layer;
}
static inline uint64_t ua_key(const nvn_texdesc *d, size_t bytes, uint64_t layer_size) {
    return up_history_key(d->width,d->height,d->depth,d->format,d->target,d->levels,bytes,layer_size);
}
static inline int ua_same(const nvn_texdesc *a, const nvn_texdesc *b) {
    return a->width == b->width && a->height == b->height && a->depth == b->depth &&
        a->target == b->target && a->format == b->format && a->flags == b->flags &&
        a->samples == b->samples && a->levels == b->levels && a->stride == b->stride &&
        a->pkg_block_h == b->pkg_block_h;
}
static inline int ua_expired(const up_async_slot *s, uint64_t frame) {
    return frame < s->frame || frame - s->frame > UA_TTL;
}

static int ua_prepare(up_async *a, up_async_slot *s, unsigned index) {
    nvn_texlayout lay;
    nvn_tex_layout(&s->d, &lay);
    // Loading can end during the read. Only the fixed limit is immutable.
    size_t max=index<UA_BASE ? ua_slot_limit(a,index) : UA_EXTRA;
    if (s->span>max || lay.size!=s->bytes || !lay.bpb ||
        lay.layers!=s->d.depth || !lay.layer_size || lay.layer_size>s->span ||
        !s->layers || s->layers>lay.layers || lay.layer_size*s->layers!=s->span) return 0;
    if (s->fd<0 && (!s->data || s->capacity<s->span)) return 0;
    if (s->capacity<s->span) {
        free(s->data);
        s->capacity=0;
        s->data=malloc(2*s->span);
        if (!s->data) return 0;
        s->capacity=s->span;
    }
    for (size_t n=0; s->fd>=0 && n<s->span;) {
        if (s->cancelled || a->pressure) return -1;
        size_t chunk=s->span-n;
        if (chunk>(256u<<10)) chunk=256u<<10;
        ssize_t got=pread(s->fd,s->data+n,chunk,(off_t)(s->offset+n));
        if (got<0 && errno==EINTR) continue;
        if (got<=0) return 0;
        n+=(size_t)got;
    }
    size_t total=0;
    for (unsigned l=0; l<s->d.levels; ++l) {
        nvn_row_layout r;
        if (nvn_prepare_rows(&s->d,l,0,&r) || r.slices!=1 || r.base>=lay.layer_size ||
            !r.row_bytes || !r.rows || r.rows>(lay.layer_size-r.base)/r.row_bytes) return 0;
        size_t stride=(size_t)r.row_bytes*r.rows;
        if (stride>(s->span-total)/s->layers) return 0;
        s->stride[l]=stride;
        for (unsigned y=0; y<s->layers; ++y) {
            if (s->cancelled || a->pressure) return -1;
            if (nvn_deswizzle_rows(&r,s->data+y*lay.layer_size,s->data+s->capacity+total,
                                    r.row_bytes,0,r.rows)) return 0;
            total+=stride;
        }
    }
    s->total=total;
    return 1;
}
static void *ua_run(void *arg) {
    up_async *a = arg;
#ifdef __ANDROID__
    (void)setpriority(PRIO_PROCESS,0,6);
#endif
    up_shape_history snapshot;
    int loaded = up_history_load(&snapshot,a->dir,a->id);
    pthread_mutex_lock(&a->mu);
    a->history = snapshot;
    a->stats.loaded = loaded ? snapshot.count : 0;
    for (unsigned i=0; i<UA_N; ++i) a->stats.limit_kib+=(unsigned)(2*ua_slot_limit(a,i)>>10);
    a->stats.ready = 1;
    atomic_store(&a->ready,1);
    for (;;) {
        if (a->purge || a->stop || a->trim) {
            unsigned first=(a->purge || a->stop) ? 0 : UA_BASE;
            // A concurrent pressure request during a trim must still
            // trigger a full pass. Extra slots stay disabled until done.
            for (unsigned i=first; i<UA_N; ++i) {
                up_async_slot *s = &a->slots[i];
                if (s->state == UA_BORROWED) continue;
                uint8_t *p = s->data;
                s->data = NULL;
                s->capacity = 0;
                s->state = UA_FREE;
                if (p) {
                    if (first) ++a->stats.trimmed;
                    pthread_mutex_unlock(&a->mu);
                    free(p);
                    pthread_mutex_lock(&a->mu);
                }
            }
            a->stats.allocated_kib=0;
            for (unsigned i=0;i<UA_N;++i) a->stats.allocated_kib+=(unsigned)(2*a->slots[i].capacity>>10);
            a->trim=0;
            if (!first) a->purge = 0;
            if (a->purge || (a->stop && first)) continue;
        }
        unsigned best = UA_N;
        if (!a->stop && !a->pressure)
            for (unsigned i=0; i<(a->stats.loading ? UA_N : UA_BASE); ++i)
                if (a->slots[i].state == UA_PENDING &&
                    (best == UA_N || a->slots[i].rank > a->slots[best].rank)) best=i;
        if (best < UA_N) {
            up_async_slot *s = &a->slots[best];
            s->state = UA_WORKING;
            pthread_mutex_unlock(&a->mu);
            int ok = ua_prepare(a,s,best);
            pthread_mutex_lock(&a->mu);
            a->stats.allocated_kib=0;
            for (unsigned i=0;i<UA_N;++i) a->stats.allocated_kib+=(unsigned)(2*a->slots[i].capacity>>10);
            if (ok<0 || s->cancelled || a->pressure || a->purge) {
                a->stats.cancelled++;
                s->state=UA_FREE;
            } else if (!ok) {
                a->stats.failed++;
                s->state=UA_FREE;
            } else {
                s->state=UA_DONE;
                a->stats.prepared++;
                if (s->span<s->bytes) a->stats.large_prepared++;
            }
        } else if (a->dirty) {
            snapshot = a->history;
            a->dirty = 0;
            pthread_mutex_unlock(&a->mu);
            int ok = up_history_save(&snapshot,a->dir,a->id);
            pthread_mutex_lock(&a->mu);
            if (ok) a->stats.saved++;
            else a->stats.store_errors++;
        } else if (a->stop) break;
        else if (!a->purge && !a->trim) pthread_cond_wait(&a->cv,&a->mu);
    }
    pthread_mutex_unlock(&a->mu);
    return NULL;
}
// Called once from automatic upload initialization, never from texture init.
static inline int up_async_start(up_async *a, const char *dir, uint64_t id) {
    if (a->started) return 0;
    a->id = id;
    if (dir && strlen(dir) < sizeof a->dir) strcpy(a->dir,dir);
    if (pthread_create(&a->thread,NULL,ua_run,a)) return 0;
    a->started = 1;
    return 1;
}
// For a quiescent owner only, after producers and replay have stopped.
static inline void up_async_stop(up_async *a) {
    if (!a->started) return;
    pthread_mutex_lock(&a->mu);
    a->stop=1;
    for (unsigned i=0;i<UA_N;++i) if (a->slots[i].state==UA_WORKING) a->slots[i].cancelled=1;
    pthread_cond_signal(&a->cv);
    pthread_mutex_unlock(&a->mu);
    pthread_join(a->thread,NULL);
    atomic_store(&a->ready,0);
    pthread_cond_destroy(&a->cv);
    pthread_mutex_destroy(&a->mu);
}
// Called under mu. A slot borrowed by replay is never freed until
// replay publishes UA_FREE. Retry reclamation from the next present.
static inline void ua_loading(up_async *a, unsigned enabled) {
    if (a->stats.loading!=enabled) {
        a->stats.loading=enabled;
        a->stats.limit_kib=0;
        for (unsigned i=0;i<UA_N;++i) a->stats.limit_kib+=(unsigned)(2*ua_slot_limit(a,i)>>10);
    }
    if (!enabled) for (unsigned i=UA_BASE;i<UA_N;++i) {
        up_async_slot *s=&a->slots[i];
        int state=s->state;
        if (state==UA_WORKING) s->cancelled=1;
        if (state!=UA_FREE || s->capacity) {
            a->trim=1;
            pthread_cond_signal(&a->cv);
        }
    }
}
static inline void up_async_window(up_async *a, uint64_t frame, uint64_t available_mib,
                                   int high_end, int busy_loading) {
    if (!a->ready || pthread_mutex_trylock(&a->mu)) return;
    if (a->last_frame<frame) a->last_frame=frame;
    unsigned enabled=!a->saver && high_end && busy_loading && !a->pressure &&
        !a->purge && !a->trim && frame>=a->base &&
        available_mib>=(a->stats.loading ? 2560u : 2816u);
    ua_loading(a,enabled);
    pthread_mutex_unlock(&a->mu);
}
static inline void up_async_demand(up_async *a, const nvn_texdesc *d, size_t bytes,
                                   uint64_t layer_size, uint64_t frame) {
    if (!a->ready || a->pressure || !ua_shape(d,bytes) || !layer_size ||
        pthread_mutex_trylock(&a->mu)) return;
    if (up_order_note(&a->order,ua_key(d,bytes,layer_size),frame)) ++a->stats.transitions;
    pthread_mutex_unlock(&a->mu);
}
static inline void up_async_pressure(up_async *a, int high) {
    if (!a->ready) return;
    if (!high) { atomic_store(&a->pressure,0); return; }
    // Never wait for the worker. Retry the purge at the next pressure poll.
    atomic_store(&a->pressure,1);
    if (pthread_mutex_trylock(&a->mu)) return;
    ua_loading(a,0);
    a->purge=1;
    pthread_cond_signal(&a->cv);
    pthread_mutex_unlock(&a->mu);
}
static inline void up_async_observe(up_async *a, const nvn_texdesc *d, size_t bytes,
                                    uint64_t layer_size, uint64_t ns, long major) {
    if (!a->ready || a->pressure || !ua_shape(d,bytes) || pthread_mutex_trylock(&a->mu)) return;
    if (up_history_observe(&a->history,ua_key(d,bytes,layer_size),ns,major)) {
        a->stats.learned++;
        if (a->dir[0] && a->id) {
            a->dirty=1;
            pthread_cond_signal(&a->cv);
        }
    }
    pthread_mutex_unlock(&a->mu);
}

// Seed the first run from the families that faulted on scene transitions.
// No scene names, fixed file offsets or precomputed texture data.
static inline unsigned ua_cold_rank(const nvn_texdesc *d, size_t bytes) {
    if (d->levels==1 && bytes>=1536*1024) return 6;
    if (d->levels<7) return 0;
    if (d->target==4 && bytes>=512*1024) return 5;
    if (d->format==0x7b && d->width>=768 && d->levels>=10) return 5;
    if (d->format==0x49 && d->width==256 && d->height==256) return 4;
    if (bytes>=1024*1024) return 4;
    return bytes>=128*1024 ? 1 : 0;
}
// The consumer never reacquires mu to report a successful transfer.
// A FREE slot cannot become BORROWED again while the producer holds mu.
static inline void ua_credit(up_async *a, up_async_slot *s) {
    if (s->state==UA_FREE && s->credit) {
        up_yield_record(&a->yield_table,s->key,1,a->last_frame);
        s->credit=0;
    }
}
static inline void ua_unused(up_async *a, up_async_slot *s) {
    if (s->state==UA_DONE && !a->pressure && !a->purge) {
        up_yield_record(&a->yield_table,s->key,0,a->last_frame);
        ++a->stats.unused;
    }
}
// Drop speculative work on final release. The worker alone owns its file
// read and allocation. Borrowed staging data cannot be invalidated here.
static inline int up_async_cancel(up_async *a, uint64_t serial) {
    if (!serial || !a->ready || pthread_mutex_trylock(&a->mu)) return 0;
    int found=0;
    for (unsigned i=0; i<UA_N; ++i) {
        up_async_slot *s=&a->slots[i];
        int state=s->state;
        if (state==UA_FREE || state==UA_BORROWED || s->serial!=serial) continue;
        if (state==UA_WORKING) s->cancelled=1;
        else { ua_unused(a,s); s->state=UA_FREE; a->stats.cancelled++; }
        found=1;
        break;
    }
    pthread_mutex_unlock(&a->mu);
    return found;
}
static inline int ua_offer_source(up_async *a, const nvn_texdesc *d, size_t bytes,
                                    uint64_t layer_size, uint64_t serial, uint64_t frame,
                                    int fd, uint64_t offset, int registered, size_t span, const void *owned_source) {
    if (owned_source && (fd!=-1 || d->target!=4 || span!=layer_size ||
        span>(1u<<20) || bytes<=UA_MAX || a->saver)) return 0;
    if (!a->ready || a->pressure || (!owned_source && fd<0) || !serial || !ua_shape(d,bytes) ||
        offset > INT64_MAX-bytes) return 0;
    size_t max=ua_span(a,d,bytes,layer_size);
    if (!span || span>max || span%layer_size || pthread_mutex_trylock(&a->mu)) return 0;
    int ok=0;
    if (frame<a->base || a->purge || a->pressure) goto out;
    if (a->last_frame<frame) a->last_frame=frame;
    for (unsigned i=0;i<UA_N;++i) ua_credit(a,&a->slots[i]);
    uint64_t key=ua_key(d,bytes,layer_size);
    unsigned score=up_history_score(&a->history,key);
    int useful=up_yield_score(&a->yield_table,key)>0;
    int wide=span<bytes;
    unsigned boosted=up_order_predict(&a->order,key,frame);
    if (boosted && !wide && !useful && !up_order_confident(&a->order,key,frame)) {
        ++a->stats.weak_order;
        boosted=0;
    }
    unsigned rank=score>=2 ? 6+score : ua_cold_rank(d,bytes);
    if (wide) rank+=96;
    if (useful) rank+=40;
    if (boosted) rank+=12;
    if (registered && rank) rank+=8;
    if (frame-a->base>=30) {
        a->base=frame;
        a->spent=0;
        a->offers=0;
        a->next_probe=0;
    }
    if (!rank || (rank==1 && frame<a->next_probe)) goto out;
    // Small unproven shapes may not occupy the last full-size slot.
    int small=!wide && !useful && score<6 && span<=ua_slot_limit(a,3);
    unsigned best=UA_N, victim=UA_N, guarded=0, reserved=0, recent=0;
    for (unsigned i=0; i<UA_N; ++i) {
        up_async_slot *s=&a->slots[i];
        int state=s->state;
        if (state!=UA_FREE && s->serial==serial) {
            // Registration is a stronger signal than construction. Reuse
            // the work already under way without paying for a second read.
            a->stats.duplicates++;
            if ((registered || boosted) && state!=UA_BORROWED && !s->cancelled && s->fd==fd &&
                s->offset==offset && s->bytes==bytes && ua_same(d,&s->d) &&
                frame>=s->frame && (s->rank<rank || ua_expired(s,frame))) {
                if (s->rank<rank) s->rank=rank;
                if (boosted && !s->boosted) { ++a->stats.boosted; s->boosted=1; }
                s->frame=frame;
                a->stats.promoted++;
            }
            goto out;
        }
        if (state!=UA_FREE && state!=UA_BORROWED && s->key==key &&
            frame>=s->frame && frame-s->frame<16) ++recent;
        if (span>ua_slot_limit(a,i) || state==UA_WORKING || state==UA_BORROWED) continue;
        if (small && i==UA_BASE-1) { reserved=1; continue; }
        if (state==UA_FREE || ua_expired(s,frame)) {
            if (best==UA_N) best=i;
        } else if (s->rank<rank || (s->rank==rank && frame-s->frame>=16)) {
            // Bursts of unrelated registrations used to evict reads that
            // just finished. Give replay a chance before replacing them.
            if (state==UA_DONE && !useful && !wide &&
                frame-s->frame < (s->boosted ? 30u : 16u)) { guarded=1; continue; }
            if (victim==UA_N || s->rank<a->slots[victim].rank ||
                (s->rank==a->slots[victim].rank && s->frame<a->slots[victim].frame)) victim=i;
        }
    }
    if (best==UA_N && victim==UA_N && guarded) ++a->stats.guarded;
    // Always admit duplicate promotions above, without re-reading. Wide
    // prefixes have a separate high priority even on their first encounter.
    if (!wide && (up_yield_defer(&a->yield_table,key,frame) ||
        (registered && !useful && score<6 && recent>=2))) {
        ++a->stats.throttled;
        goto full;
    }
    // Set aside tickets for registration and wide arrays. Unregistered
    // texture probes cannot exhaust the whole window on scene entry.
    unsigned extra=a->stats.loading ? 8u : 0;
    unsigned tickets=12-3*a->saver+extra;
    size_t budget=(size_t)(12-4*a->saver+extra)<<20;
    if (small) {
        tickets-=2;
        budget-=(4u<<20)>>a->saver;
    } else if (!registered && !boosted && span==bytes) {
        tickets-=2;
        budget-=(2u<<20)>>a->saver;
    }
    if (a->offers>=tickets || a->spent+span>budget) {
        a->stats.budget_skip++;
        goto full;
    }
    if (best==UA_N) best=victim;
    if (best==UA_N) {
        if (reserved) ++a->stats.reserved;
        a->stats.slots_busy++;
        goto full;
    }
    up_async_slot *s=&a->slots[best];
    if (owned_source) {
        // Only a just-written packaged source can enter here. Copy at most
        // one whole layer before returning to the builder. Never publish
        // guest addresses. Slots in use by replay or by the worker are
        // excluded above. The slot remains charged to the normal cap.
        if (s->capacity<span) {
            uint8_t *buf=malloc(2*span);
            if (!buf) goto full;
            free(s->data);
            s->data=buf;
            s->capacity=span;
        }
        memcpy(s->data,owned_source,span);
    }
    // A borrower may have finished between credit collection and the
    // slot search. Drain this slot before overwriting its old shape key.
    ua_credit(a,s);
    ua_unused(a,s);
    if (!wide) up_yield_probe(&a->yield_table,key,frame);
    if (useful) ++a->stats.rewarded;
    s->key=key;
    if (s->state!=UA_FREE) a->stats.replaced++;
    s->d=*d; s->serial=serial; s->frame=frame; s->bytes=bytes; s->rank=rank;
    s->boosted=boosted;
    if (boosted) ++a->stats.boosted;
    if (a->stats.loading) ++a->stats.burst_queued;
    s->span=span; s->layers=(unsigned)(span/layer_size);
    s->offset=offset; s->fd=fd; s->cancelled=0; s->state=UA_PENDING;
    a->spent+=span;
    a->offers++;
    if (rank==1) a->next_probe=frame+6;
    a->stats.queued++;
    if (span<bytes) a->stats.large_queued++;
    if (score>=2) a->stats.predicted++; else a->stats.cold++;
    pthread_cond_signal(&a->cv);
    ok=1;
    goto out;
full:
    a->stats.refused++;
out:
    pthread_mutex_unlock(&a->mu);
    return ok;
}
static inline int up_async_offer_span(up_async *a, const nvn_texdesc *d, size_t bytes,
                                    uint64_t layer_size, uint64_t serial, uint64_t frame,
                                    int fd, uint64_t offset, int registered, size_t span) {
    return ua_offer_source(a,d,bytes,layer_size,serial,frame,fd,offset,registered,span,NULL);
}
static inline int up_async_offer_ex(up_async *a, const nvn_texdesc *d, size_t bytes,
                                    uint64_t layer_size, uint64_t serial, uint64_t frame,
                                    int fd, uint64_t offset, int registered) {
    if (!a->ready || !ua_shape(d,bytes)) return 0;
    return up_async_offer_span(a,d,bytes,layer_size,serial,frame,fd,offset,registered,
                               ua_span(a,d,bytes,layer_size));
}
static inline int up_async_offer(up_async *a, const nvn_texdesc *d, size_t bytes,
                                 uint64_t layer_size, uint64_t serial, uint64_t frame,
                                 int fd, uint64_t offset) {
    return up_async_offer_ex(a,d,bytes,layer_size,serial,frame,fd,offset,0);
}

// The first destination group is packed mip-major. For each mip the
// remaining layers stay untouched for the ordinary replay stripe workers.
// Verify *every* bound and source byte before the first destination write.
static inline unsigned ua_take(up_async *a, const nvn_texdesc *d, size_t bytes, uint64_t serial,
                               uint64_t frame, const void *src, void *dst, size_t total,
                               unsigned group_layers, int partial) {
    if (!a->ready || a->pressure || !src || !dst || !serial ||
        !ua_shape(d,bytes) || !group_layers || group_layers>d->depth ||
        pthread_mutex_trylock(&a->mu)) return 0;
    for (unsigned i=0; i<UA_N; ++i) {
        up_async_slot *s=&a->slots[i];
        int state=s->state;
        if (state==UA_FREE || state==UA_BORROWED || s->serial!=serial) continue;
        if (state==UA_PENDING || state==UA_WORKING) {
            if (state==UA_PENDING) { s->state=UA_FREE; a->stats.cancelled++; }
            else s->cancelled=1;
            a->stats.late++;
            break;
        }
        if (frame<s->frame || s->bytes!=bytes || !s->layers || s->layers>group_layers ||
            (!partial && s->span!=bytes) || s->total%s->layers ||
            (s->total/s->layers)*group_layers!=total ||
            !ua_same(d,&s->d) || a->pressure || a->purge) { s->state=UA_FREE; break; }
        s->state=UA_BORROWED;
        pthread_mutex_unlock(&a->mu);
        unsigned taken=0;
        if (!memcmp(src,s->data,s->span)) {
            const uint8_t *from=s->data+s->capacity;
            if (s->layers==group_layers) memcpy(dst,from,total);
            else {
                uint8_t *to=dst;
                for (unsigned l=0; l<d->levels; ++l) {
                    size_t n=s->stride[l]*s->layers;
                    memcpy(to,from,n);
                    from+=n;
                    to+=s->stride[l]*group_layers;
                }
            }
            taken=s->layers;
            s->credit=1;
            if (s->boosted) atomic_fetch_add(&a->boost_hits,1);
            atomic_fetch_add(&a->reused,1);
            atomic_fetch_add(&a->reused_kib,(unsigned)(s->total>>10));
            if (s->span<bytes) {
                atomic_fetch_add(&a->large_reused,1);
                atomic_fetch_add(&a->prefix_kib,(unsigned)(s->total>>10));
            }
            // TTL chooses replacement victims, never overrides a successful
            // serial + geometry + current byte-for-byte validation.
            if (ua_expired(s,frame)) atomic_fetch_add(&a->stale_hits,1);
        } else atomic_fetch_add(&a->changed,1);
        atomic_store(&s->state,UA_FREE);
        return taken;
    }
    pthread_mutex_unlock(&a->mu);
    return 0;
}
static inline unsigned up_async_take_prefix(up_async *a, const nvn_texdesc *d, size_t bytes,
                                           uint64_t serial, uint64_t frame, const void *src,
                                           void *first_dst, size_t first_dst_bytes, unsigned first_group_layers) {
    return ua_take(a,d,bytes,serial,frame,src,first_dst,first_dst_bytes,first_group_layers,1);
}
static inline int up_async_take(up_async *a, const nvn_texdesc *d, size_t bytes, uint64_t serial,
                                uint64_t frame, const void *src, void *dst, size_t total) {
    return ua_take(a,d,bytes,serial,frame,src,dst,total,d->depth,0)!=0;
}
static inline up_async_stats up_async_read(up_async *a) {
    up_async_stats r={0};
    if (a->ready && !pthread_mutex_trylock(&a->mu)) {
        r=a->stats;
        r.reused=a->reused;
        r.reused_kib=a->reused_kib;
        r.changed=a->changed;
        r.large_reused=a->large_reused;
        r.prefix_kib=a->prefix_kib;
        r.stale_hits=a->stale_hits;
        r.boost_hits=a->boost_hits;
        pthread_mutex_unlock(&a->mu);
    }
    return r;
}
