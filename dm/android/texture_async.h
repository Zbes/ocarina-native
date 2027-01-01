// Optional asynchronous staging for ordinary, packaged 2D textures.
// One process-lifetime worker, no guest addresses, object references or GPU
// objects on that worker. A pool can be torn down while a read is in flight:
// pread from the process-wide backing fd can yield stale bytes or holes.
// Consequently serial/shape only locate a candidate. After dirty protection
// all storage backing the requested levels must match before any of their
// bytes reach staging. Remaining layers of a large array are decoded as usual.
#pragma once
#include <pthread.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/mman.h>
#endif
#ifdef __ANDROID__
#include <sys/resource.h>
#endif
#include "../gfx/tex/nvn_deswizzle.h"
#include "texture_history.h"
#include "texture_scene.h"
#include "page_yield.h"
#ifndef UA_TEST_DISK
#include "texture_disk.h"
#endif

enum { UA_KEEP=7200, UA_DEEP_MAX=40u<<20 };
enum { UA_BASE=6, UA_PAIR=UA_BASE, UA_CHAIN=UA_PAIR+2, UA_TEMP=UA_CHAIN+2, UA_N=UA_TEMP+2,
       UA_STREAM_KEYS=128, UA_EXTRA=6*1024*1024, UA_MAX=8*1024*1024, UA_TTL=120 };
enum { UA_FREE, UA_PENDING, UA_WORKING, UA_DONE, UA_BORROWED };
enum { UA_LEADS=4, UA_READ_CHUNK=64*1024 };
enum { UA_SMALL_N=32, UA_SMALL_READ=128*1024 };
typedef struct {
    uint64_t serial, frame, lo, hi, pos, ticket;
    size_t left, read;
    int fd;
    unsigned mid, urgent, registered, mip, learned, new_head;
    uint64_t head_pos; // second half of a split page probe, not a guest address
} ua_small_job;
typedef int (*ua_advise_fn)(int, uint64_t, size_t);
typedef struct {
    uint64_t serial, frame, offset;
    size_t bytes, read;
    int fd;
    uint64_t early_offset;
    size_t early_left;
    ua_advise_fn issue;
} ua_file_lead;
// A demand hint lasts only while replay is uploading this array. The file
// descriptor is process-owned. No guest or staging address crosses threads.
typedef struct {
    _Atomic uint64_t live;
    uint64_t ticket, offset;
    size_t left;
    int fd;
    ua_advise_fn issue;
} ua_upload_hint;
typedef struct {
    _Atomic int state; // transitions under mu except BORROWED -> FREE
    _Atomic unsigned ready_layers, owners;
    nvn_texdesc d;
    uint64_t serial, frame, offset, key, yield_key;
    unsigned credit; // published on release: 0 neutral, 1 delivered, 2 dirty
    size_t bytes, total, span, capacity;
    unsigned layers;
    size_t stride[16];
    int fd;
    _Atomic int cancelled;
    unsigned rank, boosted, streaming, packaged, disk_hit, compact;
    unsigned disk_step, file_segment, skip_store, refill, priority, preview;
    unsigned extend; // completed first layer, next piece approved under mu
    uint64_t warm_after; // earliest idle revisit of this serial, under mu
    unsigned goal;   // immutable ceiling for a live, checked dedicated array
    unsigned wave; // 0 ordinary, 1 spare capacity reserved, 2 second group started
    _Atomic unsigned disk_mask;
    uint8_t *data;
    unsigned mip_borrow, demanded; // protected by mu
} up_async_slot;

typedef struct {
    unsigned ready, loaded, saved, queued, predicted, prepared, learned, late;
    unsigned history_imported, history_upgraded, history_count;
    unsigned priority_queued, priority_hits, priority_kib, priority_short;
    unsigned pair_reserved, pair_promoted, pair_deferred, pair_full, pair_partial, pair_failed;
    unsigned deep4, deep8, used4, used8, repeat, displaced, aged_out, ahead_kib, advice_error;
    unsigned warm_starts, warm_done, warm_kib;
    unsigned preview_queued, preview_blocked, refill_wait, reclaimed;
    unsigned hot_queued, hot_matched, hot_late, hot_kib;
    unsigned cold, failed, replaced, refused, store_errors;
    unsigned reused, changed, reused_kib;
    unsigned large_queued, large_prepared, large_reused, prefix_kib;
    unsigned compact_queued, compact_reused, disk_ready;
    unsigned cancelled, promoted, duplicates, stale_hits, budget_skip, slots_busy;
    unsigned transitions, boosted, boost_hits, guarded, burst_queued, trimmed;
    unsigned order_loaded, order_saved, order_promoted, order_errors, limited, slices, slice_hits;
    unsigned unused, throttled, rewarded, reserved, weak_order;
    unsigned allocated_kib, limit_kib, loading;
    unsigned stream_on, stream_demand, stream_queued, stream_reused;
    unsigned stream_kib, stream_fallback, stream_deferred;
    unsigned stream_headroom, stream_budget, stream_busy, stream_backoff;
    unsigned refill_saved, refill_queued, refill_hits, refill_expired, refill_demand;
    unsigned first_layers, file_segments, read_only_offers;
    unsigned relocated_segments, low_room, layer_limit, small_arrays;
    unsigned demand_lane, wide_slot, extra_kib, fault_queued, fault_matched;
    unsigned read_jobs, read_done, read_errors, read_cancel, read_kib, reserved_prefix;
    unsigned read_matched, read_before_kib;
    unsigned upload_queued, upload_done, upload_kib, upload_errors;
    unsigned early_queued, early_kib, early_errors, prep_yields;
    unsigned wave_armed, wave_started, wave_done, wave_failed, wave_used, wave_kib;
    unsigned wave_cold, wave_short, wave_slot, wave_policy;
    unsigned mip_tail_hits, mip_top_hits, mip_kib, mip_disk_kib, mip_changed, mip_late;
    unsigned stream_cooldown, stream_duplicate, stream_late, stream_released;
    unsigned tiny_queued, tiny_done, tiny_cancel, tiny_errors, tiny_reads, tiny_joined;
    unsigned head_used, head_late, head_issued, head_skipped, hot_skipped;
    uint64_t tiny_read_us, hot_read_us, head_read_us;
    unsigned tiny_matched, tiny_before_kib, tiny_kib, tiny_skipped;
    unsigned reg_pages, reg_promoted, reg_matched, reg_before_kib, reg_late;
    unsigned reg_heads, reg_joined, reg_deferred;
    unsigned page_mip_probes, page_mip_matched, page_mip_late, page_trimmed;
    unsigned mid_queued, mid_done, mid_matched, mid_before_kib, padded, overlap, pad_bytes;
    unsigned page_backoff, page_limited, large_first, large_extra_kib, low_value_disk;
} up_async_stats;

// Only immutable layout and checked file coordinates survive registration.
// Never retain guest memory, an fd owned by the caller or a decoded buffer.
enum { UA_REFILL_N=32, UA_REFILL_AGE=6, UA_REFILL_RETRY=2 };
typedef struct {
    nvn_texdesc d;
    uint64_t serial, frame, offset;
    size_t bytes;
    int fd;
    unsigned rank;
} ua_refill_job;

typedef struct {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    pthread_t thread;
    _Atomic int ready, pressure;
    _Atomic unsigned reused, changed, reused_kib;
    _Atomic unsigned large_reused, prefix_kib, stale_hits, boost_hits;
    _Atomic unsigned compact_reused, disk_ready;
    _Atomic unsigned slice_hits;
    _Atomic unsigned refill_hits, priority_hits, priority_kib;
    _Atomic unsigned pair_full, pair_partial;
    _Atomic unsigned used4, used8, repeat, ahead_kib, advice_error;
    _Atomic unsigned probes, cold_skip, cold_prefix, probe_errors;
    _Atomic uint64_t probe_us, compare_us, copy_us;
    uint64_t idle_tick, warm_tick, warm_after, warm_serial;
    size_t warm_cursor;
    unsigned idle_count;
    uint64_t deep_last, deep_window;
    size_t deep_spent;
    uint64_t pair_next; // at most one additional pair every 30 presents
    uint64_t lab_chain_next[UA_TEMP-UA_CHAIN];
    unsigned lab_v2; // immutable after the reader starts (Lab D/E only)
    page_yield learned_budget, head_budget; // under mu, reader work only
    _Atomic unsigned lab_disk_skipped;
    uint64_t history_next_save, preview_frame;
    unsigned preview_tick, preview_window, refill_window;
    ua_refill_job backlog[UA_REFILL_N];
    uint64_t refill_tick;
    uint32_t pending_mask;
    _Atomic unsigned wave_used, wave_kib;
    _Atomic unsigned mip_tail_hits, mip_top_hits, mip_kib, mip_disk_kib, mip_changed;
    uint64_t wave_frame, wave_last, wave_window;
    size_t wave_spent; // extra raw bytes per 30 presents, including cancellation
    int started, stop, dirty, purge, trim;
    unsigned saver;
    // Fixed, session-local demand hints only. Registration can look these
    // up before it has a file piece, without grabbing the worker lock.
    _Atomic uint64_t stream_keys[UA_STREAM_KEYS];
    _Atomic uint64_t verified_files[UA_STREAM_KEYS];
    _Atomic uint64_t verified_layouts[UA_STREAM_KEYS];
    uint64_t next_first_layer; // under mu
    _Atomic uint64_t fault_keys[64];
    _Atomic unsigned stream_demand, stream_reused, stream_kib;
    uint64_t stream_quiet_until, stream_mib; // protected by mu
    ua_file_lead lead[UA_LEADS];
    unsigned early_cursor;
    ua_upload_hint upload;
    ua_small_job tiny[UA_SMALL_N];
    uint64_t tiny_frame, tiny_counter;
    size_t tiny_spent, mid_spent;
    unsigned tiny_offers, fault_offers;
    unsigned reg_offers;
    size_t reg_spent;
    unsigned page_sample_done, page_sample_hits;
    unsigned page_mips;
    uint64_t next_page_trial;
    up_async_slot *preparing; // used only by the reader's thread-local disk callback
    uint64_t lead_frame;
    size_t lead_spent, early_extra;
    unsigned high_end, used_reserve;
    unsigned demand_offers;
    size_t demand_spent;
    uint64_t id, base, next_probe;
    size_t spent;
    unsigned offers;
    char dir[UP_HISTORY_PATH];
    up_shape_history history;
    up_order order;
    uint64_t order_next_save;
    unsigned order_dirty;
    up_yield_table yield_table;
    uint64_t last_frame;
    up_async_stats stats;
    up_async_slot slots[UA_N];
} up_async;
#define UP_ASYNC_INIT { .mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER }

// All metadata accesses are under mu. Serial collisions may lose a hint,
// never a transfer. Keep the demand and final-release paths constant time.
static inline int ua_burst_forget(up_async *a, uint64_t serial) {
    unsigned i=(unsigned)(serial % UA_REFILL_N);
    uint32_t bit=UINT32_C(1)<<i;
    if (!(a->pending_mask & bit) || a->backlog[i].serial!=serial) return 0;
    a->pending_mask &= ~bit;
    return 1;
}
static inline void ua_burst_save(up_async *a, const nvn_texdesc *d, size_t bytes,
                                 uint64_t serial, uint64_t frame, int fd, uint64_t offset,
                                 unsigned rank) {
    unsigned i=(unsigned)(serial % UA_REFILL_N);
    uint32_t bit=UINT32_C(1)<<i;
    ua_refill_job *j=&a->backlog[i];
    if (a->pending_mask & bit) {
        if (j->serial==serial || (frame>=j->frame && frame-j->frame<=UA_REFILL_AGE &&
                                  rank<=j->rank)) return;
        ++a->stats.refill_expired;
    }
    *j=(ua_refill_job){.d=*d,.serial=serial,.frame=frame,.offset=offset,
                       .bytes=bytes,.fd=fd,.rank=rank};
    a->pending_mask|=bit;
    ++a->stats.refill_saved;
}

static inline void up_async_set_saver(up_async *a, int saver) {
    if (!a->started) a->saver = saver==2 ? 2u : saver==1 ? 1u : 0u;
}
static inline size_t ua_slot_limit(const up_async *a, unsigned i) {
    // Raw + mip-major copies combined. Normal/saver tiers 31/16/8 MiB.
    // Only the large-device loading window adds two 6+6 MiB slots.
    // Dedicated slots are charged separately. Ordinary work cannot occupy one.
    if (i>=UA_PAIR && i<UA_TEMP) return 0;
    if (i>=UA_TEMP) return a->stats.loading ? UA_EXTRA : 0;
    // A padded 1775x1175 16-bit layer needs 4116 KiB, so previously
    // two nearby surfaces contended for the single 8 MiB slot. Move
    // 32 KiB from one small slot; keep the 31 MiB total and both saver
    // tiers unchanged. This limit is stable across memory polls.
    static const unsigned kib[3][UA_BASE]={
        {736,768,1024,1024,4128,8192},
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
        // Only the low nibble selects tile height for 2D storage. Retain
        // the full original descriptor in comparisons and layout validation.
        (d->pkg_block_h <= 6 || ((d->target==4 || d->levels==1) && d->pkg_block_h<=256 &&
                                 ((d->pkg_block_h-1)&15)<=5));
}
static inline unsigned ua_single_rank(const nvn_texdesc *d, size_t bytes) {
    if (d->levels!=1 || !ua_shape(d,bytes) || (d->flags&0x20)) return 0;
    int bw=0, bh=0, bpb=nvn_fmt_bpb(d->format,&bw,&bh);
    return scene_single_rank(bytes,d->width,d->height,d->depth,bw,bh,bpb);
}
static inline size_t ua_single_prefix(const nvn_texdesc *d, size_t bytes, uint64_t layer) {
    return d->target==4 && ua_single_rank(d,bytes) ?
        scene_single_prefix(bytes,layer,d->depth) : 0;
}
static inline uint64_t ua_stream_key(const nvn_texdesc *d, size_t bytes, uint64_t layer) {
    uint64_t key=up_history_key(d->width,d->height,d->depth,d->format,d->target,d->levels,bytes,layer);
    key=up_history_mix(key,((uint64_t)(uint32_t)d->flags<<32) | d->stride);
    key=up_history_mix(key,((uint64_t)(uint32_t)d->samples<<32) | (uint32_t)d->pkg_block_h);
    return key ? key : 1;
}
static inline int ua_stream_seen(const up_async *a, const nvn_texdesc *d, size_t bytes, uint64_t layer) {
    if (!a->stats.stream_on || bytes<=UA_MAX || d->target!=4) return 0;
    uint64_t key=ua_stream_key(d,bytes,layer);
    return atomic_load_explicit(&a->stream_keys[key%UA_STREAM_KEYS],memory_order_relaxed)==key;
}
// Match the grouped dispatch families. Never split a layer or pass
// a partial mip to the deswizzler, even when a single layer is too large.
static inline size_t ua_span(const up_async *a, const nvn_texdesc *d, size_t bytes, uint64_t layer) {
    size_t max = ua_slot_limit(a,UA_BASE-1);
    if (!layer || layer>max || !d->depth || layer*d->depth!=bytes) return 0;
    if (bytes<=max) return bytes;
    // Only an actual upload of this layout can extend the cold policy.
    // A shape hit is permission to try, never permission to skip validation.
    if (ua_stream_seen(a,d,bytes,layer))
        return scene_stream_span(bytes,layer,d->depth,max,max);
    if (d->target!=4 || !(d->levels>1 ? (d->depth>=64 && layer<=(1u<<20)) :
        (d->depth>=8 && d->depth<=32 && bytes>(16u<<20) && bytes<=(33u<<20)))) return 0;
    size_t prefix = max/2;
    return layer>prefix ? (size_t)layer : prefix/(size_t)layer*(size_t)layer;
}
// File-only sources must pass live replay verification before increasing
// their initial decode lead. A paced second read has a separate budget.
static inline int ua_layout_matched(const up_async *a, const nvn_texdesc *d,
                                    size_t bytes, uint64_t layer) {
    uint64_t key=ua_stream_key(d,bytes,layer);
    return atomic_load(&a->verified_layouts[key%UA_STREAM_KEYS])==key;
}
// Look up a file extent only. The actual amount is chosen under mu after
// checking credit and sampled RAM. A short mapping can still supply layers.
static inline size_t ua_file_span(const up_async *a, const nvn_texdesc *d, size_t bytes,
                                  uint64_t layer, int packaged) {
    if (!a->saver && bytes>(16u<<20) && ua_stream_seen(a,d,bytes,layer) &&
        (packaged || ua_layout_matched(a,d,bytes,layer)))
        return scene_layer_fit(bytes,layer,d->depth,SCENE_WIDE_SLOT,SCENE_WIDE_SLOT);
    size_t n=ua_span(a,d,bytes,layer);
    if (!n && !a->saver && a->stats.stream_on && d->target==4) {
        // Keep this file-only so ua_offer_checked still requires the
        // first-layer RAM headroom and cooldown before reading anything.
        size_t first=ua_single_prefix(d,bytes,layer);
        return first ? first : scene_first_layer(bytes,layer,d->depth);
    }
    return n;
}
static inline uint64_t ua_key(const nvn_texdesc *d, size_t bytes, uint64_t layer_size) {
    return up_history_key(d->width,d->height,d->depth,d->format,d->target,d->levels,bytes,layer_size);
}
// Persist only transitions confirmed by actual uploads on two occasions.
// A restart must see a fresh demand before it can predict anything. No
// serial, source location or in-flight registration enters this file.
enum { UA_ORDER_WORDS=3+3*UP_ORDER_CAP };
#define UA_ORDER_V1 UINT64_C(0x55414f5244455201)
static inline int ua_order_path(char *path,const char *root,const char *suffix) {
    if (!root || root[0]!='/' || !root[1]) return 0;
    int n=snprintf(path,UP_HISTORY_PATH,"%s/cache/textures-v1/order.v1%s",root,suffix);
    return n>0 && n<UP_HISTORY_PATH;
}
static inline uint64_t ua_order_check(const uint64_t *words) {
    uint64_t h=1;
    for (unsigned i=0;i<UA_ORDER_WORDS-1;i++) h=up_history_mix(h,words[i]);
    return h;
}
static int ua_order_save(const up_order *o,const char *dir,uint64_t id) {
    char path[UP_HISTORY_PATH], tmp[UP_HISTORY_PATH];
    if (!id || !ua_order_path(path,dir,"") || !ua_order_path(tmp,dir,".XXXXXX")) return 0;
    uint64_t words[UA_ORDER_WORDS]={UA_ORDER_V1,id};
    for (unsigned i=0;i<UP_ORDER_CAP;++i) {
        const up_order_edge *e=&o->edges[i];
        if (e->strength<2) continue;
        words[2+i*3]=e->from;
        words[3+i*3]=e->to;
        words[4+i*3]=e->strength;
    }
    words[UA_ORDER_WORDS-1]=ua_order_check(words);
    int fd=mkstemp(tmp);
    if (fd<0) return 0;
    size_t n=0;
    while (n<sizeof words) {
        ssize_t wrote=write(fd,(const uint8_t *)words+n,sizeof words-n);
        if (wrote<0 && errno==EINTR) continue;
        if (wrote<=0) break;
        n+=(size_t)wrote;
    }
    if (!close(fd) && n==sizeof words && !rename(tmp,path)) return 1;
    unlink(tmp);
    return 0;
}
static unsigned ua_order_load(up_order *o,const char *dir,uint64_t id) {
    *o=(up_order){0};
    char path[UP_HISTORY_PATH];
    if (!id || !ua_order_path(path,dir,"")) return 0;
    int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if (fd<0) return 0;
    struct stat st;
    uint64_t words[UA_ORDER_WORDS];
    size_t n=0;
    if (!fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_size==(off_t)sizeof words)
        while (n<sizeof words) {
            ssize_t got=read(fd,(uint8_t *)words+n,sizeof words-n);
            if (got<0 && errno==EINTR) continue;
            if (got<=0) break;
            n+=(size_t)got;
        }
    close(fd);
    if (n!=sizeof words || words[0]!=UA_ORDER_V1 || words[1]!=id ||
        words[UA_ORDER_WORDS-1]!=ua_order_check(words)) return 0;
    up_order restored={0};
    unsigned count=0;
    for (unsigned i=0;i<UP_ORDER_CAP;++i) {
        uint64_t from=words[2+i*3], to=words[3+i*3], strength=words[4+i*3];
        if (!from && !to && !strength) continue;
        if (!from || !to || from==to || from%UP_ORDER_CAP!=i || strength<2 || strength>3)
            return 0;
        restored.edges[i]=(up_order_edge){from,to,(unsigned)strength};
        ++count;
    }
    *o=restored;
    return count;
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

// File offsets belong to the process-lifetime texture backing file and
// are never recycled. A staging slot is unnecessary to warm its cache.
// The worker discards these bytes, including stale reads and holes.
static inline int ua_small_array(const nvn_texdesc *d, size_t bytes) {
    return d->target==4 && d->depth>=2 && d->depth<=8 && d->levels>=2 &&
           bytes<=(1u<<20) && ua_shape(d,bytes);
}
static inline int ua_tiny_shape(const nvn_texdesc *d, size_t bytes) {
    return bytes>=4096 && bytes<=(1u<<20) &&
        ((d->target==1 && d->depth==1) || ua_small_array(d,bytes)) &&
        d->width>=64 && d->width<=768 && d->height>=64 && d->height<=768 &&
        (d->width>=128 || d->height>=128) &&
        d->levels && d->levels<=16 && d->samples>=0 && d->samples<=1 &&
        !(d->flags&0x50) && d->pkg_block_h>=0 && d->pkg_block_h<=6;
}
static inline size_t ua_tiny_limit(const up_async *a) {
    return scene_small_budget(a->stream_mib,a->high_end,a->saver);
}
static inline size_t ua_mid_limit(const up_async *a) {
    return scene_mid_budget(a->stream_mib,a->high_end,a->saver);
}
static inline int ua_page_shape(const nvn_texdesc *d, size_t bytes) {
    return ua_tiny_shape(d,bytes) ||
        (bytes<=(4u<<20) && d->target==1 && d->width>=128 && d->width<=2048 &&
         d->height>=128 && d->height<=2048 && d->levels>=2 && ua_shape(d,bytes));
}
// A major fault may have hit either mapping. It earns a bounded trial of
// just the first source pages, never a decode slot or a persistent entry.
static inline uint64_t ua_fault_key(const nvn_texdesc *d, size_t bytes) {
    if (!bytes || bytes>(4u<<20) || ((d->target!=1 || d->depth!=1) && !ua_small_array(d,bytes)) ||
        !d->width || d->width>2048 || !d->height || d->height>2048 ||
        !d->levels || d->levels>16 || d->samples<0 || d->samples>1 ||
        (d->flags&0x50) || d->pkg_block_h<0 || d->pkg_block_h>6) return 0;
    return ua_stream_key(d,bytes,0);
}
static inline void ua_fault_note(up_async *a, const nvn_texdesc *d, size_t bytes) {
    if (!a->ready || !a->stats.stream_on || a->pressure || a->saver) return;
    uint64_t key=ua_fault_key(d,bytes);
    if (key) atomic_store_explicit(&a->fault_keys[key%64],key,memory_order_relaxed);
}
static inline int ua_fault_seen(const up_async *a, const nvn_texdesc *d, size_t bytes) {
    if (!a->ready || !a->stats.stream_on || a->saver) return 0;
    uint64_t key=ua_fault_key(d,bytes);
    return key && atomic_load_explicit(&a->fault_keys[key%64],memory_order_relaxed)==key;
}
static inline int ua_page_candidate(const up_async *a, const nvn_texdesc *d, size_t bytes) {
    return ua_page_shape(d,bytes) || ua_fault_seen(a,d,bytes);
}
static inline int ua_tiny_drop(up_async *a, uint64_t serial, uint64_t frame, int demand) {
    if (!a->tiny_counter) return 0;
    int found=0;
    for (unsigned i=0;i<UA_SMALL_N;++i) {
        ua_small_job *p=&a->tiny[i];
        if (!p->serial || (serial && p->serial!=serial)) continue;
        if (demand && p->learned && frame>=p->frame && frame-p->frame<=SCENE_RECENT) {
            if (p->read) {
                ++a->stats.hot_matched;
                a->stats.hot_kib+=(unsigned)(p->read>>10);
            } else ++a->stats.hot_late;
        }
        if (demand && p->mip && frame>=p->frame && frame-p->frame<=SCENE_RECENT) {
            if (p->read) ++a->stats.page_mip_matched;
            else ++a->stats.page_mip_late;
        }
        if (demand && p->registered && frame>=p->frame && frame-p->frame<=SCENE_RECENT) {
            if (p->new_head) {
                if (p->read) ++a->stats.head_used;
                else ++a->stats.head_late;
            }
            if (!p->read) ++a->stats.reg_late;
            else {
                ++a->stats.reg_matched;
                a->stats.reg_before_kib+=(unsigned)(p->read>>10);
            }
        }
        if (demand && p->read && frame>=p->frame && frame-p->frame<=SCENE_RECENT) {
            ++a->stats.tiny_matched;
            a->stats.fault_matched+=p->urgent;
            a->stats.tiny_before_kib+=(unsigned)(p->read>>10);
            if (p->mid) {
                ++a->stats.mid_matched;
                a->stats.mid_before_kib+=(unsigned)(p->read>>10);
            }
        }
        if (p->left) ++a->stats.tiny_cancel;
        *p=(ua_small_job){0};
        found=1;
    }
    return found;
}
// Re-evaluate after a batch of completed page reads, not on every miss.
// Count both tiny and medium pages. Hysteresis lets a different scene
// restore the original allowance. Never disable probing altogether.
static inline void ua_page_feedback(up_async *a) {
    unsigned done=a->stats.tiny_done-a->page_sample_done;
    if (done<64) return;
    unsigned hits=a->stats.tiny_matched-a->page_sample_hits;
    if (hits<done/8) a->stats.page_backoff=1;
    else if (hits>=done/4) a->stats.page_backoff=0;
    a->page_sample_done=a->stats.tiny_done;
    a->page_sample_hits=a->stats.tiny_matched;
}
// Mip 1 is the first range uploaded for a preview. For large registered
// chains or known stalls, divide the existing head allowance between it
// and mip 0. Use the actual tiled layout rather than an estimated fraction.
// Trigger only before any bytes of this job have been consumed.
static inline void ua_probe_mips(up_async *a, ua_small_job *p, const nvn_texdesc *d, size_t bytes) {
    if (!a->page_mips || (!p->urgent && !p->registered) || p->read ||
        p->left!=UA_READ_CHUNK || bytes<=(256u<<10) || bytes>(4u<<20) ||
        d->target!=1 || d->depth!=1 || d->levels<4 || d->levels>12 ||
        d->width<384 || d->height<384 || d->width>2048 || d->height>2048) return;
    nvn_row_layout r;
    const size_t part=UA_READ_CHUNK/2;
    if (nvn_prepare_rows(d,1,0,&r) || r.slices!=1 || r.base<part || r.base>bytes-part ||
        !r.row_bytes || !r.rows || r.rows>(bytes-r.base)/r.row_bytes) return;
    p->head_pos=p->pos;
    p->pos+=r.base;
    p->left=part;
    p->mip=1;
    ++a->stats.page_mip_probes;
}
// Queue only a range wholly inside one live file piece. No replay I/O,
// no guest pointer, and no consumption of the large decode-slot budget.
static inline int ua_offer_pages(up_async *a, const nvn_texdesc *d, uint64_t serial,
                                 uint64_t frame, int fd, uint64_t lo, uint64_t hi,
                                 uint64_t offset, size_t bytes, int registered) {
    if (!a->ready || !a->stats.stream_on || a->saver || a->pressure || !serial ||
        fd<0 || hi>INT64_MAX || offset<lo || offset>=hi || bytes>hi-offset ||
        !ua_page_candidate(a,d,bytes) || pthread_mutex_trylock(&a->mu)) return 0;
    unsigned urgent=ua_fault_seen(a,d,bytes);
    if (a->stop || a->purge || a->pressure || frame<a->tiny_frame ||
        (a->last_frame>frame && a->last_frame-frame>SCENE_RECENT)) goto skip;
    // Reset before choosing the first registration of a new budget window.
    if (frame-a->tiny_frame>=30) {
        a->tiny_frame=frame;
        a->mid_spent=a->tiny_spent=a->tiny_offers=0;
        a->fault_offers=a->reg_offers=0;
        a->reg_spent=0;
    }
    ua_page_feedback(a);
    // Reserve at least half the existing fault tickets for measured faults
    // in this run. A slow shape from a previous run can warm one head
    // before the next fault. Never issue the read on the registering thread.
    int learned=!urgent && registered && d->target==1 && d->depth==1 &&
        bytes<=(1u<<20) && a->fault_offers<4 && a->high_end && a->stream_mib>=2048 &&
        up_history_score(&a->history,ua_key(d,bytes,bytes))>=5;
    if (learned) urgent=1;
    // During low reuse, allow an unproven init-only chain once per recent
    // window. Preserve full reads for observed demand, predecessors and
    // measured stalls. A subsequent registration can always request a head.
    int trial=0;
    if (a->stats.page_backoff && !registered && !urgent && d->target==1 &&
        d->levels>=2 && bytes>UA_READ_CHUNK) {
        uint64_t key=ua_key(d,bytes,bytes);
        trial=!up_order_confident(&a->order,key,frame) &&
              up_history_score(&a->history,key)<2 && up_yield_score(&a->yield_table,key)<=0;
        if (trial && frame<a->next_page_trial) { ++a->stats.page_trimmed; goto skip; }
    }
    // On a fresh registration, fault in just the leading 64 KiB of a
    // larger mip chain. A full medium read may be too large or gated at
    // 2 GiB headroom. This shares the small registration allowance.
    size_t original=bytes;
    int head=registered && !urgent && d->target==1 && d->levels>=2 && bytes>(256u<<10) &&
        a->reg_offers<16 && a->reg_spent+UA_READ_CHUNK<=(512u<<10);
    if (head) bytes=UA_READ_CHUNK;
    unsigned mid=!urgent && !head && !ua_tiny_shape(d,bytes);
    size_t budget=mid ? ua_mid_limit(a) : ua_tiny_limit(a);
    size_t *spent=mid ? &a->mid_spent : &a->tiny_spent;
    if (!budget) goto skip;
    // A fresh texture ID is closer to first use than an init-only offer.
    // Spend up to 512 KiB of the existing 30-present allowance on small,
    // registered 2D surfaces. During backoff the unused half can serve
    // these registrations instead of more unproven initializations.
    unsigned near=registered && !urgent && !mid && d->target==1 &&
        bytes<=(256u<<10) && a->reg_offers<16 && a->reg_spent+bytes<=(512u<<10);
    if (near) {
        for (unsigned i=0;i<UA_SMALL_N;++i) {
            ua_small_job *p=&a->tiny[i];
            if (p->serial!=serial) continue;
            // Promotion never restarts a read or widens its range.
            if (!p->registered && !p->urgent && (!p->mid || head) && p->left &&
                p->fd==fd && p->lo==lo && p->hi==hi && p->pos-p->read==offset &&
                p->read+p->left==original && (!head || !p->read) &&
                frame>=p->frame && frame-p->frame<=SCENE_RECENT) {
                p->registered=1;
                if (head) { p->left=bytes; ++a->stats.reg_heads; }
                ++a->reg_offers;
                a->reg_spent+=p->left;
                if (head) {
                    ua_probe_mips(a,p,d,original);
                    // A pread issued at the old offset may still be in flight.
                    if (p->mip) p->ticket=++a->tiny_counter;
                }
                ++a->stats.reg_promoted;
                a->stats.reg_deferred+=!!a->upload.live;
                pthread_cond_signal(&a->cv);
                pthread_mutex_unlock(&a->mu);
                return 1;
            }
            goto skip;
        }
    }
    int limited=urgent ? a->fault_offers>=8 :
        a->tiny_offers>=64 || *spent+bytes>budget || (!near && (frame<a->stream_quiet_until ||
        (a->stats.page_backoff && (a->tiny_offers>=32 || (*spent && *spent+bytes>budget/2)))));
    // Keep the ticket during a real upload. The worker still checks
    // upload.live before every read and always services that demand first.
    if ((a->upload.live && !near && !(urgent && registered)) || limited) {
        ++a->stats.page_limited;
        goto skip;
    }
    if (urgent && bytes>UA_READ_CHUNK) bytes=UA_READ_CHUNK;
    for (unsigned i=0;i<UA_N;++i) {
        up_async_slot *s=&a->slots[i];
        if (s->state!=UA_FREE && !s->cancelled && s->serial==serial) goto skip;
    }
    ua_small_job *pick=NULL;
    for (unsigned i=0;i<UA_SMALL_N;++i) {
        ua_small_job *p=&a->tiny[i];
        if (p->serial==serial) goto skip;
        if (!p->left && (!pick || p->ticket<pick->ticket)) pick=p;
    }
    if (!pick) goto skip;
    // The two speculative sources have different hit rates. Apply separate
    // budgets only to *new* tickets, after deduplication. Skipping here
    // cannot convert a 64 KiB prediction into a larger reader request.
    if (a->lab_v2 && learned && !page_allow(&a->learned_budget,frame,SCENE_RECENT,
                                           a->stats.hot_matched,a->stats.hot_late)) {
        ++a->stats.hot_skipped;
        goto skip;
    }
    if (a->lab_v2 && head && !page_allow(&a->head_budget,frame,SCENE_RECENT,
                                        a->stats.head_used,a->stats.head_late)) {
        ++a->stats.head_skipped;
        goto skip;
    }
    if (head) ++a->stats.head_issued;
    *pick=(ua_small_job){.serial=serial,.frame=frame,.lo=lo,.hi=hi,.pos=offset,
                         .ticket=++a->tiny_counter,.left=bytes,.fd=fd,.mid=mid,.urgent=urgent,
                         .registered=near,.learned=learned,.new_head=head};
    if (learned) ++a->stats.hot_queued;
    ua_probe_mips(a,pick,d,original);
    if (trial) a->next_page_trial=frame+SCENE_RECENT;
    if (near) {
        ++a->reg_offers;
        a->reg_spent+=bytes;
        ++a->stats.reg_pages;
        a->stats.reg_heads+=head;
        a->stats.reg_deferred+=!!a->upload.live;
    }
    ++a->stats.tiny_queued;
    a->stats.small_arrays+=d->target==4;
    a->stats.mid_queued+=mid;
    if (urgent) {
        ++a->fault_offers;
        ++a->stats.fault_queued;
    } else {
        ++a->tiny_offers;
        *spent+=bytes;
    }
    pthread_cond_signal(&a->cv);
    pthread_mutex_unlock(&a->mu);
    return 1;
skip:
    ++a->stats.tiny_skipped;
    pthread_mutex_unlock(&a->mu);
    return 0;
}
static inline int up_async_tiny(up_async *a, const nvn_texdesc *d, uint64_t serial,
                                uint64_t frame, int fd, uint64_t lo, uint64_t hi,
                                uint64_t offset, size_t bytes) {
    return ua_offer_pages(a,d,serial,frame,fd,lo,hi,offset,bytes,0);
}
// Called with mu held. Reconsider decode jobs after each bounded read.
// Allow overlapped regions and up to 4 KiB of total alignment padding per
// call. Never read across a file piece. Charge gaps before releasing mu.
static inline uint64_t ua_now_us(void);
static inline int ua_read_pages(up_async *a, int priority_only) {
    if (!a->tiny_counter || !ua_tiny_limit(a) || a->upload.live || a->pressure || a->purge || a->stop) return 0;
    // A registration and a shape learned last run are still predictions.
    // During low reuse, let the active array get its first MiB before
    // these predictions. Keep measured faults eligible on every chunk.
    int large_first=0;
    if (priority_only && a->stats.page_backoff) {
        for (unsigned i=0;i<UA_LEADS;++i) {
            if (!a->lead[i].bytes) continue;
            large_first=a->lead[i].read<(1u<<20);
            break;
        }
    }
    ua_small_job *first=NULL;
    for (unsigned i=0;i<UA_SMALL_N;++i) {
        ua_small_job *p=&a->tiny[i];
        if (!p->serial || (priority_only && !p->urgent && !p->registered)) continue;
        if (a->last_frame>p->frame && a->last_frame-p->frame>SCENE_RECENT) {
            if (p->left) ++a->stats.tiny_cancel;
            *p=(ua_small_job){0};
        } else if (p->left && (!large_first || (p->urgent && !p->learned))) {
            if (!first) first=p;
            else if (p->urgent!=first->urgent) { if (p->urgent) first=p; }
            else if (p->registered!=first->registered) { if (p->registered) first=p; }
            else if ((p->mip && !p->read)!=(first->mip && !first->read)) {
                if (p->mip && !p->read) first=p;
            }
            else if (p->mid!=first->mid) { if (!p->mid) first=p; }
            else if (p->frame<first->frame || (p->frame==first->frame && p->pos<first->pos)) first=p;
        }
    }
    if (!first) return 0;
    // Limit each low-yield speculative surface to a head probe. Keep
    // the original budget charge so reduced reads do not admit more work.
    int probe=a->stats.page_backoff && !first->urgent && !first->registered;
    ua_small_job *batch[8], *next=first;
    uint64_t ticket[8], start=first->pos, end=start;
    unsigned count=0, padding=0;
    uint32_t selected=0;
    size_t *spent=first->mid ? &a->mid_spent : &a->tiny_spent;
    size_t budget=first->mid ? ua_mid_limit(a) : ua_tiny_limit(a);
    if (!budget) return 0;
    int fd=first->fd;
    while (next) {
        selected|=UINT32_C(1)<<(next-a->tiny);
        batch[count]=next;
        ticket[count++]=next->ticket;
        if (next->pos>end) {
            size_t gap=(size_t)(next->pos-end);
            *spent+=gap;
            padding+=(unsigned)gap;
            ++a->stats.padded;
            a->stats.pad_bytes+=(unsigned)gap;
        } else if (next->pos<end) ++a->stats.overlap;
        uint64_t limit=next->pos+next->left;
        size_t piece=(first->registered || probe) ? UA_READ_CHUNK : UA_SMALL_READ;
        if (limit>end) end=limit-start>piece ? start+piece : limit;
        if (count==8 || first->urgent || first->mip || (first->registered && end-start==piece)) break;
        next=NULL;
        for (unsigned i=0;i<UA_SMALL_N;++i) {
            ua_small_job *p=&a->tiny[i];
            if ((selected&(UINT32_C(1)<<i)) || !p->left || p->urgent || p->mip || p->registered!=first->registered ||
                p->fd!=fd || p->mid!=first->mid || p->lo!=first->lo || p->hi!=first->hi ||
                p->pos<start || p->pos-start>=piece) continue;
            // Only merge adjacent, complete registered surfaces. Preserve
            // the 64 KiB interruption point and never read an extra gap.
            if (first->registered && (p->pos!=end || p->left>piece-(end-start))) continue;
            uint64_t gap=p->pos>end ? p->pos-end : 0;
            if (gap>4096-padding || *spent+gap>budget) continue;
            if (!next || p->pos<next->pos) next=p;
        }
    }
    // Snapshot the initiating class before releasing mu. Other tickets
    // may be merged into the same syscall, so charge its duration once.
    unsigned was_hot=first->learned, was_head=first->new_head;
    pthread_mutex_unlock(&a->mu);
    uint8_t scratch[UA_SMALL_READ];
    uint64_t begin=a->lab_v2 ? ua_now_us() : 0;
    ssize_t got=pread(fd,scratch,(size_t)(end-start),(off_t)start);
    int retry=got<0 && errno==EINTR;
    uint64_t finish=begin ? ua_now_us() : 0;
    pthread_mutex_lock(&a->mu);
    if (finish>begin) {
        a->stats.tiny_read_us+=finish-begin;
        if (was_hot) a->stats.hot_read_us+=finish-begin;
        else if (was_head) a->stats.head_read_us+=finish-begin;
    }
    if (retry) return 1;
    ++a->stats.tiny_reads;
    if (got>0) a->stats.tiny_kib+=(unsigned)(got>>10);
    else ++a->stats.tiny_errors;
    for (unsigned i=0;i<count;++i) {
        ua_small_job *p=batch[i];
        // A demand, cancellation or replacement may have raced pread.
        if (p->ticket!=ticket[i]) continue;
        if (got<=0) { *p=(ua_small_job){0}; continue; }
        if (start+(uint64_t)got<=p->pos) continue;
        // Defer shortening until the read returns. In the meantime an
        // exact registration can still promote the original whole range.
        if (probe && !p->registered && !p->read && p->left>UA_READ_CHUNK) {
            p->left=UA_READ_CHUNK;
            ++a->stats.page_trimmed;
        }
        size_t n=(size_t)(start+(uint64_t)got-p->pos);
        if (n>p->left) n=p->left;
        if (i) {
            ++a->stats.tiny_joined;
            a->stats.reg_joined+=p->registered;
        }
        p->pos+=n;
        p->read+=n;
        p->left-=n;
        if (!p->left && p->mip && p->read==UA_READ_CHUNK/2) {
            p->pos=p->head_pos;
            p->left=UA_READ_CHUNK/2;
        }
        if (!p->left) {
            ++a->stats.tiny_done;
            a->stats.mid_done+=p->mid;
        }
    }
    return 1;
}
static inline int ua_read_tiny(up_async *a) { return ua_read_pages(a,0); }
static inline void ua_drop_lead(up_async *a, uint64_t serial) {
    for (unsigned i=0;i<UA_LEADS;++i) {
        ua_file_lead *p=&a->lead[i];
        if (!serial || p->serial==serial) {
            if (p->bytes) ++a->stats.read_cancel;
            p->bytes=0;
            p->read=0;
        }
    }
}
static inline size_t ua_lead_limit(const up_async *a) {
    return scene_read_budget(a->stream_mib,a->high_end,a->saver);
}
static inline int ua_large_file_only(const nvn_texdesc *d, size_t bytes, uint64_t layer) {
    return d->target==4 && d->depth>=8 && bytes>=(16u<<20) && bytes<=(128u<<20) &&
        layer && layer<=bytes && bytes%layer==0 && bytes/layer==d->depth;
}

// A speculative prefix stops at demand. While the CPU decodes successive
// layers, ask the existing reader for the array's file pages without any
// additional copy. Only replay can publish an active upload. The caller
// proves the whole range is inside a live file piece before publication.
enum { UA_UPLOAD_PIECE = 128u << 10 };
static inline uint64_t up_async_upload(up_async *a, int fd, uint64_t offset,
                                       size_t bytes, ua_advise_fn issue) {
    if (!a->ready || !a->stats.stream_on || a->saver || a->pressure || fd<0 ||
        !issue || bytes<UA_UPLOAD_PIECE || bytes>(128u<<20) ||
        offset>INT64_MAX-bytes || pthread_mutex_trylock(&a->mu)) return 0;
    uint64_t ticket=0;
    // 16/32/64/128 MiB only for the array being consumed. Keep the speculative
    // reader's free-memory thresholds and stop at the end of this upload.
    size_t cap=ua_lead_limit(a)*4;
    if (cap && !a->stop && !a->purge && !a->pressure) {
        ua_upload_hint *h=&a->upload;
        h->issue=issue;
        h->fd=fd;
        h->offset=offset;
        h->left=(bytes<cap ? bytes : cap) & ~(size_t)(UA_UPLOAD_PIECE-1);
        ticket=++h->ticket;
        atomic_store(&h->live,ticket);
        ++a->stats.upload_queued;
        pthread_cond_signal(&a->cv);
    }
    pthread_mutex_unlock(&a->mu);
    return ticket;
}
static inline void up_async_upload_end(up_async *a, uint64_t ticket) {
    if (ticket) atomic_compare_exchange_strong(&a->upload.live,&ticket,0);
}
// Called under mu. Never hold the mutex during advice. A replacement or
// cancellation may race the single outstanding chunk, never a later one.
static inline int ua_advise_upload(up_async *a) {
    ua_upload_hint *h=&a->upload;
    uint64_t ticket=atomic_load(&h->live);
    if (!ticket) return 0;
    if (a->pressure || a->purge || a->stop || !ua_lead_limit(a)) {
        up_async_upload_end(a,ticket);
        return 0;
    }
    int fd=h->fd;
    uint64_t offset=h->offset;
    ua_advise_fn issue=h->issue;
    pthread_mutex_unlock(&a->mu);
    int error=issue(fd,offset,UA_UPLOAD_PIECE);
    pthread_mutex_lock(&a->mu);
    if (error) ++a->stats.upload_errors;
    else a->stats.upload_kib+=UA_UPLOAD_PIECE>>10;
    if (atomic_load(&h->live)!=ticket) return 1;
    h->offset+=UA_UPLOAD_PIECE;
    h->left-=UA_UPLOAD_PIECE;
    if (error || !h->left) {
        if (!error) ++a->stats.upload_done;
        up_async_upload_end(a,ticket);
    }
    return 1;
}
static inline int ua_array_lead(up_async *a, uint64_t serial, uint64_t frame, int fd,
                                uint64_t offset, size_t bytes, uint64_t remaining,
                                ua_advise_fn issue, uint64_t shape) {
    if (!a->ready || !a->stats.stream_on || a->saver || a->pressure || !serial || fd<0 ||
        bytes>(128u<<20) || offset>INT64_MAX-bytes || pthread_mutex_trylock(&a->mu)) return 0;
    int sent=0;
    size_t budget=ua_lead_limit(a), skip=0;
    if (!budget || a->stop || a->purge || a->pressure || frame<a->lead_frame ||
        (frame<a->last_frame && a->last_frame-frame>SCENE_RECENT)) goto out;
    if (frame-a->lead_frame>=30) {
        a->lead_frame=frame;
        a->lead_spent=0;
        a->early_extra=0;
    }
    ua_file_lead *pick=NULL;
    for (unsigned i=0;i<UA_LEADS;++i) {
        ua_file_lead *p=&a->lead[i];
        if (p->serial==serial && (p->bytes || frame<=p->frame || frame-p->frame<30)) goto out;
        if (!p->bytes && (!pick || !p->serial || p->frame<pick->frame)) pick=p;
    }
    if (!pick) goto out;
    for (unsigned i=0;i<UA_N;++i) {
        up_async_slot *s=&a->slots[i];
        if (s->state!=UA_FREE && !s->cancelled && s->serial==serial &&
            s->fd==fd && s->offset==offset && s->bytes==bytes) {
            skip=s->span;
            // Do not warm the same bytes twice. The dedicated reader
            // prefetches its own contiguous layers as they are decoded.
            if (i>=UA_PAIR && i<UA_TEMP && s->goal>s->layers && s->layers)
                skip=(s->span/s->layers)*s->goal;
        }
    }
    size_t n=scene_read_range(bytes,skip,remaining,budget,a->lead_spent);
    if (!n) goto out;
    *pick=(ua_file_lead){.serial=serial,.frame=frame,.offset=offset+skip,.bytes=n,.fd=fd};
    // Issue page hints for the same reserved range before the first
    // blocking pread. No expansion of the 30-frame read budget. Align
    // inward for 4/16/64 KiB pages and never touch the skipped prefix.
    size_t pad=(-pick->offset)&(UA_READ_CHUNK-1);
    if (issue && bytes>=(16u<<20) && n>=pad+UA_UPLOAD_PIECE) {
        pick->early_offset=pick->offset+pad;
        pick->early_left=(n-pad)&~(size_t)(UA_UPLOAD_PIECE-1);
        // Previously expensive arrays often exceed the entire read budget.
        // Give cold arrays half the extension and previously slow arrays
        // the full allowance. Extend only nonblocking file hints,
        // never the actual pread or decoded buffer. The full backing range
        // was checked by scene_read_range. Cancel remaining hints at demand.
        if (shape && bytes>=(24u<<20)) {
            size_t limit=budget<(16u<<20) ? budget : (16u<<20);
            if (up_history_score(&a->history,shape)<6) limit/=2;
            size_t room=limit>a->early_extra ? limit-a->early_extra : 0;
            size_t left=bytes-skip-pad-pick->early_left;
            size_t extra=(left<room ? left : room)&~(size_t)(UA_UPLOAD_PIECE-1);
            pick->early_left+=extra;
            a->early_extra+=extra;
            a->stats.large_extra_kib+=(unsigned)(extra>>10);
        }
        pick->issue=issue;
        ++a->stats.early_queued;
    }
    a->lead_spent+=n;
    ++a->stats.read_jobs;
    sent=1;
    pthread_cond_signal(&a->cv);
out:
    pthread_mutex_unlock(&a->mu);
    return sent;
}

static inline int up_async_lead_hint(up_async *a, uint64_t serial, uint64_t frame, int fd,
                                     uint64_t offset, size_t bytes, uint64_t remaining,
                                     ua_advise_fn issue) {
    return ua_array_lead(a,serial,frame,fd,offset,bytes,remaining,issue,0);
}
static inline int up_async_lead(up_async *a, uint64_t serial, uint64_t frame, int fd,
                                uint64_t offset, size_t bytes, uint64_t remaining) {
    return up_async_lead_hint(a,serial,frame,fd,offset,bytes,remaining,NULL);
}

// Called with mu held. Alternate arrays so a pair registered together
// starts fetching in parallel. bytes==0 invalidates all outstanding work.
static inline int ua_advise_lead(up_async *a) {
    if (a->stop || a->purge || a->pressure || !ua_lead_limit(a)) return 0;
    for (unsigned i=0;i<UA_LEADS;++i) {
        unsigned index=(a->early_cursor+i)%UA_LEADS;
        ua_file_lead *p=&a->lead[index];
        if (!p->bytes || !p->early_left ||
            (a->last_frame>p->frame && a->last_frame-p->frame>SCENE_RECENT)) continue;
        ua_file_lead copy=*p;
        p->early_offset+=UA_UPLOAD_PIECE;
        p->early_left-=UA_UPLOAD_PIECE;
        a->early_cursor=(index+1)%UA_LEADS;
        pthread_mutex_unlock(&a->mu);
        int error=copy.issue(copy.fd,copy.early_offset,UA_UPLOAD_PIECE);
        pthread_mutex_lock(&a->mu);
        if (error) {
            ++a->stats.early_errors;
            if (p->serial==copy.serial && p->frame==copy.frame && p->fd==copy.fd &&
                p->early_offset==copy.early_offset+UA_UPLOAD_PIECE) p->early_left=0;
        } else a->stats.early_kib+=UA_UPLOAD_PIECE>>10;
        return 1;
    }
    return 0;
}

// Called with mu held. Yield after each chunk to new array decodes,
// memory pressure and demand. Only the numeric file range leaves mu.
static inline int ua_read_chunk(up_async *a) {
    for (unsigned i=0;i<UA_LEADS;++i) {
        ua_file_lead *p=&a->lead[i];
        if (!p->bytes) continue;
        if (!ua_lead_limit(a) || (a->last_frame>p->frame && a->last_frame-p->frame>SCENE_RECENT)) {
            p->bytes=0;
            ++a->stats.read_cancel;
            continue;
        }
        ua_file_lead copy=*p;
        pthread_mutex_unlock(&a->mu);
        uint8_t scratch[UA_READ_CHUNK];
        size_t n=copy.bytes<sizeof scratch ? copy.bytes : sizeof scratch;
        ssize_t got=pread(copy.fd,scratch,n,(off_t)copy.offset);
        int retry=got<0 && errno==EINTR;
        pthread_mutex_lock(&a->mu);
        if (!p->bytes || p->serial!=copy.serial || p->offset!=copy.offset || p->frame!=copy.frame) return 1;
        if (got>0) {
            p->offset+=(size_t)got;
            p->bytes-=(size_t)got;
            p->read+=(size_t)got;
            a->stats.read_kib+=(unsigned)got>>10;
            if (!p->bytes) ++a->stats.read_done;
        } else if (!retry) {
            p->bytes=0;
            ++a->stats.read_errors;
        }
        return 1;
    }
    return 0;
}

// A speculative decode can already be running when replay requests cold
// layers. Service that real upload between I/O chunks or row stripes on
// this same reader. Do not take the lock on the ordinary decode path.
static inline void ua_yield_to_upload(up_async *a) {
    if (!atomic_load(&a->upload.live)) return;
    pthread_mutex_lock(&a->mu);
    uint64_t ticket=a->upload.ticket;
    if (ua_advise_upload(a)) {
        ++a->stats.prep_yields;
        while (a->upload.ticket==ticket && ua_advise_upload(a)) {}
    }
    pthread_mutex_unlock(&a->mu);
}
static inline int ua_disk_checkpoint(void *ctx) {
    up_async *a=ctx;
    ua_yield_to_upload(a);
    return a->pressure || (a->preparing && a->preparing->cancelled);
}
// A running decoder owns its slot until it exits. If replay borrows an
// immutable prefix, the last of the two owners releases it. Neither waits.
static inline void ua_release_owner(up_async_slot *s) {
    if (atomic_fetch_sub(&s->owners,1)==1) atomic_store(&s->state,UA_FREE);
}
static inline uint64_t ua_disk_piece(const up_async_slot *s, uint64_t layer,
                                     unsigned first,unsigned count,size_t span) {
    uint64_t h=ua_stream_key(&s->d,s->bytes,layer);
    h=up_history_mix(h,count);
    h=up_history_mix(h,span);
    h=up_history_mix(h,nvn_gob_switch2!=0);
    for (unsigned l=0; l<s->d.levels; ++l) h=up_history_mix(h,s->stride[l]);
    // Keep 1.6 identities for a whole texture or a matching first prefix.
    if (first) h=up_history_mix(h,UINT64_C(0x5345470000000000)|first);
    return h ? h : 1;
}
static inline uint64_t ua_disk_shape(const up_async_slot *s, uint64_t layer) {
    return ua_disk_piece(s,layer,0,s->layers,s->span);
}

// The worker stores each piece mip-major, consecutively in the existing
// slot. Only its own immutable source layers enter its cache identity.
// A miss, eviction or bad payload rewrites *all* mips of that piece.
static inline int ua_decode_piece(up_async *a,up_async_slot *s,const nvn_row_layout *rows,
                                  size_t layer,unsigned first,unsigned count,uint8_t *decoded) {
    unsigned chunk=count;
    if (a->stats.stream_on && s->span<s->bytes && count>1) {
        chunk=(unsigned)((512u<<10)/layer);
        if (!chunk) chunk=1;
    }
    for (unsigned begin=0;begin<count;begin+=chunk) {
        unsigned limit=begin+chunk<count ? begin+chunk : count;
        size_t base=0;
        for (unsigned l=0;l<s->d.levels;++l) {
            nvn_row_layout r=rows[l];
            size_t stride=s->stride[l];
            // Keep the same base pointer for every GOB-aligned stripe.
            unsigned step=r.rows;
            if (a->stats.stream_on && stride>(256u<<10)) {
                step=((256u<<10)/r.row_bytes)&~7u;
                if (!step) step=8;
            }
            for (unsigned y=begin;y<limit;++y) for (unsigned row=0;row<r.rows;) {
                ua_yield_to_upload(a);
                if (s->cancelled || a->pressure) return -1;
                unsigned end=r.rows-row>step ? row+step : r.rows;
                if (nvn_deswizzle_rows(&r,s->data+(first+y)*layer,decoded+base+y*stride,
                                       r.row_bytes,row,end)) return 0;
                row=end;
            }
            base+=stride*count;
        }
        if (first+limit<s->layers) atomic_store(&s->ready_layers,first+limit);
    }
    return 1;
}
// File-only images may be written by the GPU. The fingerprint is a
// session-local admission hint, never evidence of current content. Only
// the reader's original file bytes can enter the disk cache. Replay still
// checks every byte of every claimed layer against the live source.
static inline uint64_t ua_file_id(const up_async_slot *s) {
    if (s->fd<0 || s->packaged || s->bytes<=UA_MAX || !s->layers) return 0;
    uint64_t id=ua_stream_key(&s->d,s->bytes,s->span/s->layers);
    id=up_history_mix(up_history_mix(id,(unsigned)s->fd),s->offset);
    return id ? id : 1;
}
static inline int ua_file_verified(const up_async *a,const up_async_slot *s) {
    uint64_t id=ua_file_id(s);
    return id && atomic_load(&a->verified_files[id%UA_STREAM_KEYS])==id;
}
// A backing offset can change between registrations. A successful live
// transfer earns this layout a trial at its *new* location. The cache key
// still hashes the new file bytes, and replay compares the live prefix.
static inline int ua_file_layout_known(const up_async *a,const up_async_slot *s) {
    if (!ua_file_id(s)) return 0;
    return ua_layout_matched(a,&s->d,s->bytes,s->span/s->layers);
}
static inline void ua_file_feedback(up_async *a,up_async_slot *s,int matched) {
    // A byte mismatch makes a long lead wasteful. Late or cancelled work
    // stays neutral, and a delivered preview keeps its one positive credit.
    if (!matched && s->streaming && !s->credit) s->credit=2;
    uint64_t id=ua_file_id(s);
    if (!id) return;
    uint64_t key=ua_stream_key(&s->d,s->bytes,s->span/s->layers);
    _Atomic uint64_t *file=&a->verified_files[id%UA_STREAM_KEYS];
    _Atomic uint64_t *layout=&a->verified_layouts[key%UA_STREAM_KEYS];
    if (matched) {
        atomic_store(file,id);
        atomic_store(layout,key);
    } else {
        (void)atomic_compare_exchange_strong(file,&id,0);
        (void)atomic_compare_exchange_strong(layout,&key,0);
    }
}
// The reader owns allocation. A completed first layer remains consumable
// during growth: swap pointers under mu only if replay has not borrowed it.
static inline int ua_grow_pair(up_async *a, up_async_slot *s) {
    if (!s->priority || s->layers!=2 || s->span>SCENE_WIDE_SLOT ||
        !s->data || s->capacity<s->span/2 || s->total>s->span) return 0;
    uint8_t *next=malloc(2*s->span);
    if (!next) return 0;
    memcpy(next,s->data,s->span/2);
    memcpy(next+s->span,s->data+s->capacity,s->total/2);
    pthread_mutex_lock(&a->mu);
    int live=s->state==UA_WORKING && !s->cancelled && !a->pressure && !a->purge && !a->stop;
    if (live) {
        uint8_t *old=s->data;
        s->data=next;
        s->capacity=s->span;
        next=old;
    }
    pthread_mutex_unlock(&a->mu);
    free(next);
    return live ? 1 : -1;
}
static inline void ua_account_slots(up_async *a) {
    a->stats.allocated_kib=a->stats.extra_kib=0;
    for (unsigned i=0;i<UA_N;++i) {
        size_t cap=a->slots[i].capacity, limit=ua_slot_limit(a,i);
        a->stats.allocated_kib+=(unsigned)(2*cap>>10);
        if (cap>limit) a->stats.extra_kib+=(unsigned)(2*(cap-limit)>>10);
    }
}
// Only the reader allocates protected buffers. Let two mip prefixes use
// unspent space from the two raw + decoded surface reservations. A large
// surface can reclaim idle storage, then the oldest finished prefix.
// Count both copies by limiting their common capacity to 2 * UA_DEEP_MAX.
static inline int ua_protected_room(up_async *a, unsigned index, size_t reserve) {
    size_t needed=reserve;
    for (unsigned i=UA_PAIR;i<UA_TEMP;++i)
        if (i!=index) needed+=a->slots[i].capacity;
    if (needed<=2u*UA_DEEP_MAX) return 1;
    uint8_t *discard[UA_TEMP-UA_PAIR];
    unsigned count=0;
    pthread_mutex_lock(&a->mu);
    // Do not evict a useful result if an outstanding borrow would still
    // prevent the larger reservation. The initial pair may already fit.
    size_t fixed=reserve;
    for (unsigned i=UA_PAIR;i<UA_TEMP;++i) {
        up_async_slot *p=&a->slots[i];
        if (i!=index && p->state!=UA_FREE &&
            !(index<UA_CHAIN && i>=UA_CHAIN && p->state==UA_DONE)) fixed+=p->capacity;
    }
    if (fixed>2u*UA_DEEP_MAX) {
        pthread_mutex_unlock(&a->mu);
        return 0;
    }
    while (needed>2u*UA_DEEP_MAX) {
        up_async_slot *victim=NULL;
        for (unsigned i=UA_PAIR;i<UA_TEMP;++i) {
            up_async_slot *p=&a->slots[i];
            if (i==index || !p->capacity) continue;
            if (p->state==UA_FREE) { victim=p; break; }
            if (index<UA_CHAIN && i>=UA_CHAIN && p->state==UA_DONE &&
                (!victim || p->frame<victim->frame)) victim=p;
        }
        if (!victim) break;
        if (victim->state==UA_DONE) ++a->stats.displaced;
        victim->state=UA_FREE;
        discard[count++]=victim->data;
        victim->data=NULL;
        needed-=victim->capacity;
        victim->capacity=0;
    }
    pthread_mutex_unlock(&a->mu);
    for (unsigned i=0;i<count;++i) free(discard[i]);
    return needed<=2u*UA_DEEP_MAX;
}
static int ua_prepare(up_async *a, up_async_slot *s, unsigned index) {
    nvn_texlayout lay;
    nvn_tex_layout(&s->d, &lay);
    // Loading can end during the read. Only the fixed limit is immutable.
    size_t max=index<UA_BASE ? ua_slot_limit(a,index) : UA_EXTRA;
    if (index==UA_BASE-1 && !a->saver && ((s->streaming && (s->packaged || s->priority)) || s->wave) && s->fd>=0)
        max=SCENE_WIDE_SLOT;
    if (s->priority && !a->saver && s->streaming && s->fd>=0 && s->layers==2)
        max=SCENE_WIDE_SLOT;
    int dedicated=index>=UA_PAIR && index<UA_CHAIN && s->priority && !a->saver &&
        s->streaming && s->fd>=0 && s->d.levels==1 && s->goal>=2 && s->goal<=8;
    if (dedicated && s->layers<=s->goal) max=UA_DEEP_MAX;
    if (s->span>max || lay.size!=s->bytes || !lay.bpb ||
        lay.layers!=s->d.depth || !lay.layer_size || lay.layer_size>s->span ||
        !s->layers || s->layers>lay.layers || lay.layer_size*s->layers!=s->span) return 0;
    if (s->fd<0 && (!s->data || s->capacity<s->span)) return 0;
    // Preserve the published prefix and its strides across an extension.
    // The worker does any allocation and copying outside the slot lock.
    int extending=s->wave==2;
    if (extending && s->capacity<s->span) {
        int resized=ua_grow_pair(a,s);
        if (resized!=1) return resized;
    }
    size_t reserve=s->wave==1 && s->span<=max/2 ? 2*s->span : s->span;
    // Reserve the final layout once on the reader. No moving a published
    // prefix, and no resident cost for pages that have not been touched.
    if (dedicated && s->goal<=lay.layers && lay.layer_size<=max/s->goal)
        reserve=s->goal*lay.layer_size;
    if (!extending && a->lab_v2 && index>=UA_PAIR && index<UA_TEMP &&
        s->capacity<reserve && !ua_protected_room(a,index,reserve)) {
        // A borrowed prefix cannot be taken away from replay. The initial
        // pair may still fit even when reserving eight layers would not.
        if (reserve==s->span || !ua_protected_room(a,index,s->span)) return 0;
        reserve=s->span;
    }
    if (!extending && (s->capacity<reserve ||
        (s->capacity>UA_MAX && reserve<=UA_MAX && s->fd>=0))) {
        free(s->data);
        s->capacity=0;
        s->data=malloc(2*reserve);
        if (!s->data && reserve>s->span) {
            reserve=s->span;
            s->data=malloc(2*reserve);
        }
        if (!s->data) return 0;
        s->capacity=reserve;
    }
    nvn_row_layout rows[16];
    size_t total=0;
    for (unsigned l=0; l<s->d.levels; ++l) {
        nvn_row_layout r;
        if (nvn_prepare_rows(&s->d,l,0,&r) || r.slices!=1 || r.base>=lay.layer_size ||
            !r.row_bytes || !r.rows || r.rows>(lay.layer_size-r.base)/r.row_bytes) return 0;
        size_t stride=(size_t)r.row_bytes*r.rows;
        if (stride>(s->span-total)/s->layers) return 0;
        rows[l]=r;
        if (!extending) s->stride[l]=stride;
        else if (stride!=s->stride[l]) return 0;
        total+=stride*s->layers;
    }
    if (!extending) s->total=total;
    else if (total!=s->total) return 0;
    if (s->cancelled || a->pressure) return -1;
    int disk=(s->packaged || s->file_segment) && s->fd>=0 && tdc_enabled();
    // An unproven, read-only offer still had to hash, open and check its
    // backing file. Keep the decoder but avoid that pass during a load.
    // The next useful or measured expensive shape can use the cache again.
    if (a->lab_v2 && disk && s->skip_store && s->bytes<=UA_MAX) {
        disk=0;
        atomic_fetch_add(&a->lab_disk_skipped,1);
    }
    if (!extending) {
        s->disk_step=disk && s->bytes>UA_MAX ? tdc_segment_layers(lay.layer_size) : 0;
        // Publish the first complete layer even with the disk cache off.
        if (s->priority && s->layers==2) s->disk_step=1;
        s->disk_mask=0;
    }
    unsigned step=s->disk_step ? s->disk_step : s->layers;
    if ((s->layers-1u)/step>=32) return 0;
    for (unsigned first=extending ? s->layers/2 : 0;first<s->layers;first+=step) {
        unsigned count=s->layers-first<step ? s->layers-first : step;
        size_t span=count*lay.layer_size, start=first*lay.layer_size;
        size_t bytes=count*(total/s->layers);
        uint8_t *raw=s->data+start;
        uint8_t *decoded=s->data+s->capacity+first*(total/s->layers);
        // Read only this group before publication. Replay can already
        // claim it while the remaining file pages are still cold.
        for (size_t n=0;s->fd>=0 && n<span;) {
            ua_yield_to_upload(a);
            if (s->cancelled || a->pressure) return -1;
            // Issue bounded read-ahead for the *next* part of this validated
            // layer. Do not wait for file advice or touch guest memory on replay.
#ifdef POSIX_FADV_WILLNEED
            if (dedicated && !(n & ((1u<<20)-1)) && span-n>UA_UPLOAD_PIECE) {
                size_t ahead=span-n-UA_UPLOAD_PIECE;
                if (ahead>(1u<<20)) ahead=1u<<20;
                if (posix_fadvise(s->fd,(off_t)(s->offset+start+n+UA_UPLOAD_PIECE),
                                  (off_t)ahead,POSIX_FADV_WILLNEED))
                    atomic_fetch_add(&a->advice_error,1);
                else atomic_fetch_add(&a->ahead_kib,(unsigned)(ahead>>10));
            }
#endif
            size_t chunk=span-n;
            if (chunk>(256u<<10)) chunk=256u<<10;
            ssize_t got=pread(s->fd,raw+n,chunk,(off_t)(s->offset+start+n));
            if (got<0 && errno==EINTR) continue;
            if (got<=0) return 0;
            n+=(size_t)got;
        }
        uint64_t key=!disk ? 0 : !s->disk_step ? ua_disk_shape(s,lay.layer_size) :
            ua_disk_piece(s,lay.layer_size,first,count,span);
        if (key && (s->disk_step ? tdc_lookup(key,raw,span,decoded,bytes,1) :
                                   tdc_get(key,raw,span,decoded,bytes))) {
            if (s->disk_step) atomic_fetch_or(&s->disk_mask,1u<<(first/step));
            else s->disk_hit=1;
            atomic_store(&s->ready_layers,first+count);
            continue;
        }
        int ok=ua_decode_piece(a,s,rows,lay.layer_size,first,count,decoded);
        if (ok!=1) return ok;
        if (key && !s->cancelled && !a->pressure) {
            atomic_store(&s->ready_layers,first+count);
            if (!s->skip_store) tdc_put(key,raw,span,decoded,bytes);
        }
    }
    return 1;
}
// Under mu on the existing reader. A later present grants at most one
// extra group, after pending textures and urgent page requests have run.
// Reuse segmented replay's mip-major layout. The existing first group
// remains claimable throughout the second read, including a disk lookup.
// The worker may add one group per present and at most 24 MiB of extra
// source data per 30 presents. Admission never expands the mapped extent.
// Every completed layer stays available to replay while the rest is read.
static inline int ua_can_deepen(const up_async *a, const up_async_slot *s) {
    return s->state==UA_DONE && !s->cancelled && s->priority && !s->extend &&
        a->high_end && !a->saver && s->layers>=2 && s->layers<=4 &&
        s->layers*2<=s->goal && s->capacity>=2*s->span &&
        a->stream_mib>=(s->layers==2 ? 2304u : 2816u) &&
        a->wave_frame>s->frame && a->wave_frame-s->frame<=UA_TTL;
}
static inline unsigned ua_pick_deep(up_async *a) {
    if (a->stop || a->purge || a->trim || a->pressure || a->upload.live ||
        a->wave_frame<=a->deep_last) return UA_N;
    if (a->wave_frame-a->deep_window>=30) {
        a->deep_window=a->wave_frame;
        a->deep_spent=0;
    }
    for (unsigned i=UA_PAIR;i<UA_TEMP;++i) {
        up_async_slot *s=&a->slots[i];
        if (!ua_can_deepen(a,s) || s->span>(24u<<20)-a->deep_spent) continue;
        a->deep_last=a->wave_frame;
        a->deep_spent+=s->span;
        s->wave=2;
        s->disk_step=1;
        atomic_store(&s->ready_layers,s->layers);
        s->layers*=2;
        s->span*=2;
        s->total*=2;
        return i;
    }
    return UA_N;
}
static inline unsigned ua_pick_wave(up_async *a) {
    if (a->stop || a->purge || a->trim || a->pressure || a->upload.live ||
        a->wave_frame<=a->wave_last) return UA_N;
    size_t cap=scene_wave_budget(a->stream_mib,a->high_end,a->saver);
    if (a->wave_frame-a->wave_window>=30) {
        a->wave_window=a->wave_frame;
        a->wave_spent=0;
    }
    if (a->wave_spent>=cap) return UA_N;
    for (unsigned i=0;i<UA_BASE;++i) {
        up_async_slot *s=&a->slots[i];
        if (s->state!=UA_DONE || s->wave!=1 || s->cancelled || s->capacity<2*s->span ||
            s->span>cap-a->wave_spent || s->frame>=a->wave_frame ||
            a->wave_frame-s->frame>SCENE_RECENT || s->disk_hit ||
            (s->disk_step && s->disk_step<s->layers)) continue;
        a->wave_spent+=s->span;
        a->wave_last=a->wave_frame;
        ++a->stats.wave_started;
        s->wave=2;
        s->disk_step=s->layers;
        atomic_store(&s->ready_layers,s->layers);
        s->layers*=2;
        s->span*=2;
        s->total*=2;
        return i;
    }
    return UA_N;
}
static inline void ua_begin_decode(up_async_slot *s) {
    if (s->extend) {
        // Only the worker may advance a completed prefix. A take
        // before this point still gets the original single layer.
        s->extend=0;
        s->wave=2;
        s->disk_step=1;
        s->ready_layers=1;
        s->layers=2;
        s->span*=2;
        s->total*=2;
    }
    s->state = UA_WORKING;
}
// Dedicated slots. Keep a slow array across unrelated loads for up to
// 7200 presents. An explicit unregister, low memory or purge always wins.
static inline int ua_pair_trim(const up_async *a, const up_async_slot *p) {
    if (!a->high_end || a->saver || a->stream_mib<2048) return 1;
    return a->last_frame>p->frame && a->last_frame-p->frame>
        (p->state==UA_FREE ? UA_TTL : UA_KEEP);
}
static inline unsigned ua_trim_start(const up_async *a) {
    for (unsigned i=UA_PAIR;i<UA_TEMP;++i)
        if (ua_pair_trim(a,&a->slots[i])) return i;
    return UA_TEMP;
}
// A repeat can fault on both private buffers even when the lookup hit.
// Residency is a scheduling hint only. Never trust a page in lieu of
// comparing its bytes, and never query a guest mapping on this path.
static inline size_t ua_page_bytes(void) {
    long n=sysconf(_SC_PAGESIZE);
    return n>=4096 && n<=65536 && !(n&(n-1)) ? (size_t)n : 4096u;
}
static inline int ua_resident(const uint8_t *ptr, size_t n, size_t page) {
#if defined(__linux__)
    unsigned char bits[1024];
    size_t missing=0, skip=(uintptr_t)ptr%page;
    uintptr_t pos=(uintptr_t)ptr-skip;
    size_t pages=(n+skip+page-1)/page;
    while (pages) {
        size_t k=pages>sizeof(bits) ? sizeof(bits) : pages;
        if (mincore((void *)pos,k*page,bits)) return -1;
        for (size_t j=0;j<k;j++)
            if (!(bits[j]&1) && (missing+=page)>(64u<<10)) return 0;
        pages-=k;
        pos+=k*page;
    }
#else
    (void)ptr; (void)n; (void)page;
    return -1;
#endif
    return 1;
}
typedef int (*ua_probe_fn)(const uint8_t *,size_t,size_t);
static inline unsigned ua_hot_prefix(const up_async_slot *s, unsigned layers,
                                     size_t page, ua_probe_fn probe, int *unknown) {
    // Only independent single-level layers can be split here. Unavailable
    // platform telemetry retains the original path and all byte checks.
    size_t in=s->span/s->layers, out=s->total/s->layers;
    for (unsigned y=0;y<layers;y+=2) {
        unsigned k=layers-y>=2 ? 2 : 1;
        int live=probe(s->data+in*y,in*k,page);
        if (live>0) live=probe(s->data+s->capacity+out*y,out*k,page);
        if (live<0) { *unknown=1; break; }
        if (!live) return y;
    }
    return layers;
}
static inline uint64_t ua_now_us(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC,&t)) return 0;
    return (uint64_t)t.tv_sec*1000000u+(unsigned)t.tv_nsec/1000u;
}

// Called with mu held. After a busy scene gives way to a quiet stretch,
// revisit just one already used array on the existing file reader. Prefer
// the older of the two. No persistent pins or new allocations.
static inline void ua_idle_tick(up_async *a, uint64_t frame, int quiet) {
    if (frame<=a->idle_tick) return;
    a->idle_tick=frame;
    if (!quiet || !a->stats.stream_on || a->pressure || a->purge || a->trim ||
        !a->high_end || a->saver || a->stream_mib<2176) {
        a->idle_count=0;
        a->warm_serial=0;
        return;
    }
    if (a->idle_count<6) ++a->idle_count;
    if (a->idle_count<6) return;
    if (!a->warm_serial && frame>=a->warm_after) {
        up_async_slot *pick=NULL;
        for (unsigned i=UA_PAIR;i<UA_TEMP;++i) {
            up_async_slot *s=&a->slots[i];
            if (s->state!=UA_DONE || s->credit!=1 || !s->priority || s->cancelled || frame<s->warm_after ||
                s->layers<4 || s->d.levels!=1 || frame<s->frame || frame-s->frame<120 ||
                ua_pair_trim(a,s) || !s->data || !s->total || s->total>s->span ||
                s->span>s->capacity || s->capacity>UA_DEEP_MAX) continue;
            if (!pick || s->frame<pick->frame) pick=s;
        }
        if (!pick) return;
        a->warm_serial=pick->serial;
        pick->warm_after=frame+240;
        a->warm_after=frame+48;
        a->warm_cursor=0;
        ++a->stats.warm_starts;
    }
    if (a->warm_serial) pthread_cond_signal(&a->cv);
}

// One bounded slice per quiet present. Only this worker owns the backing
// allocations of the dedicated slots. Cancellation and reuse can change
// metadata while unlocked, but neither frees nor writes to them until the
// worker returns. Concurrent replay only reads the published bytes.
static inline int ua_warm_slice(up_async *a) {
    if (!a->warm_serial || a->warm_tick==a->idle_tick || a->upload.live ||
        a->stop || a->pressure || a->trim || a->purge || a->saver ||
        a->stream_mib<2176 || a->idle_count<6) return 0;
    up_async_slot *s=NULL;
    for (unsigned i=UA_PAIR;i<UA_TEMP;++i)
        if (a->slots[i].state==UA_DONE && a->slots[i].serial==a->warm_serial) s=&a->slots[i];
    if (!s || s->cancelled || !s->priority || s->credit!=1 || ua_pair_trim(a,s) ||
        !s->data || !s->total || s->total>s->span || s->span>s->capacity ||
        s->capacity>UA_DEEP_MAX || a->warm_cursor>=s->span+s->total) {
        a->warm_serial=0;
        return 0;
    }
    a->warm_tick=a->idle_tick;
    uint64_t serial=s->serial;
    size_t off=a->warm_cursor, combined=s->span+s->total;
    size_t n=(off<s->span ? s->span : combined)-off;
    if (n>(2u<<20)) n=2u<<20;
    const uint8_t *p=s->data+(off<s->span ? off : s->capacity+off-s->span);
    pthread_mutex_unlock(&a->mu);
    size_t page=ua_page_bytes();
    uint64_t start=ua_now_us();
    size_t used=0;
    while (used<n) {
        // One read per page, even across a non-aligned first/last page.
        (void)*(volatile const uint8_t *)(p+used);
        size_t step=page-(uintptr_t)(p+used)%page;
        used+=step<n-used ? step : n-used;
        if (used<n && ((uintptr_t)(p+used)%(page*32)==0) &&
            (a->pressure || ua_now_us()-start>=1800)) break;
    }
    pthread_mutex_lock(&a->mu);
    a->stats.warm_kib+=(unsigned)(used>>10);
    if (a->warm_serial==serial && a->warm_cursor==off) {
        a->warm_cursor+=used;
        if (a->warm_cursor==combined) {
            ++a->stats.warm_done;
            a->warm_serial=0;
        }
    }
    return 1;
}
static void *ua_run(void *arg) {
    up_async *a = arg;
#ifdef __ANDROID__
    (void)setpriority(PRIO_PROCESS,0,6);
#endif
    up_shape_history snapshot;
    int loaded = up_history_restore(&snapshot,a->dir,a->id);
    tdc_open(a->dir);
    tdc_set_yield(ua_disk_checkpoint,a);
    up_order order={0};
    uint64_t order_id=up_history_id("ocarina-native","order-v1");
    unsigned learned=tdc_enabled() ? ua_order_load(&order,a->dir,order_id) : 0;
    pthread_mutex_lock(&a->mu);
    a->history = snapshot;
    a->order=order;
    a->stats.order_loaded=learned;
    a->stats.loaded = loaded ? snapshot.count : 0;
    a->stats.history_imported=loaded==UP_HISTORY_IMPORTED || loaded==UP_HISTORY_IMPORT_UNSAVED;
    a->stats.history_upgraded=loaded==UP_HISTORY_IMPORTED;
    if (loaded==UP_HISTORY_IMPORT_UNSAVED) { ++a->stats.store_errors; a->dirty=1; }
    for (unsigned i=0; i<UA_N; ++i) a->stats.limit_kib+=(unsigned)(2*ua_slot_limit(a,i)>>10);
    a->stats.ready = 1;
    atomic_store(&a->ready,1);
    for (;;) {
        if (a->purge || a->stop || a->trim) {
            unsigned first=(a->purge || a->stop) ? 0 : ua_trim_start(a);
            if (!first) {
                ua_drop_lead(a,0);
                ua_tiny_drop(a,0,0,0);
            }
            // A concurrent pressure request during a trim must still
            // trigger a full pass. Extra slots stay disabled until done.
            for (unsigned i=first; i<UA_N; ++i) {
                up_async_slot *s = &a->slots[i];
                if (first && i<UA_TEMP && !ua_pair_trim(a,s)) continue;
                if (s->state==UA_DONE && i>=UA_PAIR && i<UA_TEMP) ++a->stats.aged_out;
                if (s->state == UA_BORROWED) {
                    if (s->mip_borrow) s->cancelled=1;
                    continue;
                }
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
            ua_account_slots(a);
            a->trim=0;
            if (!first) a->purge = 0;
            if (a->purge || (a->stop && first)) continue;
        }
        // Real uploads take priority over speculative decodes and tiny reads.
        if (ua_advise_upload(a)) continue;
        unsigned best = UA_N;
        if (!a->stop && !a->pressure)
            for (unsigned i=0; i<(a->stats.loading ? UA_N : UA_TEMP); ++i)
                if ((a->slots[i].state==UA_PENDING ||
                     (a->slots[i].state==UA_DONE && a->slots[i].extend)) &&
                    (best == UA_N || a->slots[i].rank > a->slots[best].rank)) best=i;
        // A measured fault can precede speculative 2D decodes. Never
        // preempt an upload, a promoted transition or a layered texture.
        if ((a->fault_offers || a->reg_offers) && (best==UA_N || (!a->slots[best].boosted &&
            a->slots[best].d.target==1 && a->slots[best].rank<40)) &&
            ua_read_pages(a,1)) continue;
        // Bound speculative page bursts when a decoder is waiting.
        if (best==UA_N) {
            if (ua_advise_lead(a)) continue;
        } else if (!a->slots[best].boosted && !a->slots[best].streaming) {
            for (unsigned n=0;n<4 && !a->upload.live && ua_advise_lead(a);++n) {}
            if (a->upload.live || a->pressure || a->purge || a->stop || a->trim ||
                a->slots[best].state!=UA_PENDING) continue;
        }
        // Give a large source the first 1 MiB before unproven 2D work.
        // Pending decodes of actual arrays or promoted shapes keep priority.
        if (best<UA_N && !a->stop && !a->pressure && !a->slots[best].boosted &&
            a->slots[best].d.target==1 && a->slots[best].rank<40) {
            int first=0;
            for (unsigned i=0;i<UA_LEADS;++i) {
                if (!a->lead[i].bytes) continue;
                first=a->lead[i].read<(1u<<20);
                break;
            }
            if (first && ua_read_chunk(a)) { ++a->stats.large_first; continue; }
        }
        if (best==UA_N) best=ua_pick_deep(a);
        if (best==UA_N) best=ua_pick_wave(a);
        if (best < UA_N) {
            up_async_slot *s = &a->slots[best];
            ua_begin_decode(s);
            pthread_mutex_unlock(&a->mu);
            a->preparing=s;
            int ok = ua_prepare(a,s,best);
            a->preparing=NULL;
            pthread_mutex_lock(&a->mu);
            ua_account_slots(a);
            if (s->state==UA_BORROWED) {
                // A preview may return this slot to the queue for TOP.
                // Publish the last file-only group only after success.
                if (s->mip_borrow && ok>0) atomic_store(&s->ready_layers,s->layers);
                ua_release_owner(s);
                continue;
            } else if (ok<0 || s->cancelled || a->pressure || a->purge) {
                a->stats.cancelled++;
                s->state=UA_FREE;
            } else if (s->wave==2) {
                if (ok) {
                    if (!s->priority) ++a->stats.wave_done;
                    else if (s->layers==4) ++a->stats.deep4;
                    else if (s->layers==8) ++a->stats.deep8;
                }
                else {
                    // A truncated second group never costs the first one.
                    s->layers/=2;
                    s->span/=2;
                    s->total/=2;
                    s->wave=0;
                    atomic_store(&s->ready_layers,s->layers);
                    if (s->priority) {
                        s->goal=s->layers;
                        ++a->stats.pair_failed;
                    }
                    else ++a->stats.wave_failed;
                }
                s->state=UA_DONE;
            } else if (!ok) {
                a->stats.failed++;
                if (s->priority) ++a->stats.pair_failed;
                s->state=UA_FREE;
            } else {
                s->state=UA_DONE;
                a->stats.prepared++;
                if (s->span<s->bytes) a->stats.large_prepared++;
            }
        } else if (!a->stop && !a->pressure && (ua_read_chunk(a) || ua_read_tiny(a))) {
            continue;
        } else if (ua_warm_slice(a)) {
            continue;
        } else if (a->dirty && (a->stop || a->last_frame>=a->history_next_save)) {
            snapshot = a->history;
            a->dirty = 0;
            // Coalesce rapid observations. Stop always drains the last snapshot.
            a->history_next_save=a->last_frame+30;
            pthread_mutex_unlock(&a->mu);
            int ok = up_history_save(&snapshot,a->dir,a->id);
            pthread_mutex_lock(&a->mu);
            if (ok) a->stats.saved++;
            else a->stats.store_errors++;
        } else if (a->order_dirty && (a->stop || (!a->pressure && a->last_frame>=a->order_next_save))) {
            order=a->order;
            a->order_dirty=0;
            a->order_next_save=a->last_frame+120;
            pthread_mutex_unlock(&a->mu);
            int ok=ua_order_save(&order,a->dir,order_id);
            pthread_mutex_lock(&a->mu);
            if (ok) ++a->stats.order_saved;
            else ++a->stats.order_errors;
        } else if (a->stop) break;
        else if (!a->purge && !a->trim) pthread_cond_wait(&a->cv,&a->mu);
    }
    pthread_mutex_unlock(&a->mu);
    tdc_set_yield(NULL,NULL);
    return NULL;
}
// Called once from automatic upload initialization, never from texture init.
static inline int up_async_start(up_async *a, const char *dir, uint64_t id) {
    if (a->started) return 0;
    const char *mode=getenv("DM_VK_SCENE_PREP");
    a->stats.stream_on=mode && !strcmp(mode,"1");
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
    // Extra slots can disappear between registration and the next present.
    // Preserve only short-lived metadata while base slots are still safe.
    if (!enabled && (a->pressure || a->saver || !a->high_end || a->stream_mib<2048))
        a->pending_mask=0;
    if (a->stats.loading!=enabled) {
        a->stats.loading=enabled;
        a->stats.limit_kib=0;
        for (unsigned i=0;i<UA_N;++i) a->stats.limit_kib+=(unsigned)(2*ua_slot_limit(a,i)>>10);
    }
    for (unsigned i=ua_trim_start(a);i<(enabled ? UA_TEMP : UA_N);++i) {
        up_async_slot *s=&a->slots[i];
        if (i<UA_TEMP && !ua_pair_trim(a,s)) continue;
        int state=s->state;
        if (state==UA_WORKING) s->cancelled=1;
        if (state!=UA_FREE || s->capacity) {
            a->trim=1;
            pthread_cond_signal(&a->cv);
        }
    }
}
static inline void ua_scene_window(up_async *a, uint64_t frame, uint64_t available_mib,
                                   int high_end, int busy_loading, int quiet) {
    if (!a->ready || pthread_mutex_trylock(&a->mu)) return;
    if (a->last_frame<=frame) {
        size_t previous=ua_lead_limit(a), small=ua_tiny_limit(a), mid=ua_mid_limit(a);
        a->stream_mib=available_mib;
        a->high_end=!!high_end;
        if (ua_lead_limit(a)<previous) {
            ua_drop_lead(a,0);
            atomic_store(&a->upload.live,0);
        }
        if (ua_tiny_limit(a)<small || ua_mid_limit(a)<mid) ua_tiny_drop(a,0,0,0);
    }
    if (a->last_frame<frame) a->last_frame=frame;
    if (a->dirty && frame>=a->history_next_save) pthread_cond_signal(&a->cv);
    unsigned enabled=!a->saver && high_end && busy_loading && !a->pressure &&
        !a->purge && !a->trim && frame>=a->base &&
        available_mib>=(a->stats.loading ? 2560u : 2816u);
    ua_loading(a,enabled);
    if (frame>=a->last_frame) ua_idle_tick(a,frame,quiet);
    if (frame>a->wave_frame) {
        a->wave_frame=frame;
        for (unsigned i=0;i<UA_TEMP;++i) {
            up_async_slot *s=&a->slots[i];
            if ((i>=UA_PAIR && ua_can_deepen(a,s)) ||
                (s->state==UA_DONE && s->wave==1 && frame>s->frame &&
                 frame-s->frame<=SCENE_RECENT)) {
                pthread_cond_signal(&a->cv);
                break;
            }
        }
    }
    pthread_mutex_unlock(&a->mu);
}
static inline void up_async_window(up_async *a, uint64_t frame, uint64_t available_mib,
                                   int high_end, int busy_loading) {
    ua_scene_window(a,frame,available_mib,high_end,busy_loading,0);
}
static inline void up_async_demand(up_async *a, const nvn_texdesc *d, size_t bytes,
                                   uint64_t layer_size, uint64_t frame) {
    if (!a->ready || a->pressure || !ua_shape(d,bytes) || !layer_size) return;
    int stream=a->stats.stream_on && d->target==4 &&
        scene_stream_span(bytes,layer_size,d->depth,ua_slot_limit(a,UA_BASE-1),UA_MAX);
    if (stream) {
        // Learn even when the worker is busy at the exact upload boundary.
        uint64_t key=ua_stream_key(d,bytes,layer_size);
        atomic_store_explicit(&a->stream_keys[key%UA_STREAM_KEYS],key,memory_order_relaxed);
        atomic_fetch_add_explicit(&a->stream_demand,1,memory_order_relaxed);
    }
    if (pthread_mutex_trylock(&a->mu)) return;
    if (stream) a->stream_quiet_until=frame+2;
    up_order_edge *edge=&a->order.edges[a->order.previous%UP_ORDER_CAP];
    unsigned prior=edge->strength;
    if (up_order_note(&a->order,ua_key(d,bytes,layer_size),frame)) {
        ++a->stats.transitions;
        if (tdc_enabled() && a->dir[0] && prior!=edge->strength && (prior>=2 || edge->strength>=2))
            a->order_dirty=1;
    }
    if (a->last_frame<frame) a->last_frame=frame;
    if (a->order_dirty && a->last_frame>=a->order_next_save) pthread_cond_signal(&a->cv);
    // The successor may already have been registered before this upload.
    // Promote pending work only. Never steal a completed or borrowed slot.
    for (unsigned i=0;i<UA_N;++i) {
        up_async_slot *s=&a->slots[i];
        if (s->state==UA_PENDING && !s->boosted && frame>=s->frame &&
            !ua_expired(s,frame) && up_order_confident(&a->order,s->key,frame)) {
            s->boosted=1;
            s->rank+=12;
            ++a->stats.boosted;
            ++a->stats.order_promoted;
        }
    }
    pthread_mutex_unlock(&a->mu);
}
static inline void up_async_pressure(up_async *a, int high) {
    if (!a->ready) return;
    if (!high) { atomic_store(&a->pressure,0); return; }
    // Never wait for the worker. Retry the purge at the next pressure poll.
    atomic_store(&a->pressure,1);
    atomic_store(&a->upload.live,0);
    if (pthread_mutex_trylock(&a->mu)) return;
    ua_loading(a,0);
    a->purge=1;
    pthread_cond_signal(&a->cv);
    pthread_mutex_unlock(&a->mu);
}
static inline void up_async_observe(up_async *a, const nvn_texdesc *d, size_t bytes,
                                    uint64_t layer_size, uint64_t ns, long major) {
    if (!a->ready || a->pressure || (!ua_shape(d,bytes) &&
        !(a->stats.stream_on && !a->saver && bytes<32768 && ua_tiny_shape(d,bytes))) ||
        pthread_mutex_trylock(&a->mu)) return;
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
    if (d->levels==1) return ua_single_rank(d,bytes);
    if (d->levels<7) return 0;
    if (d->target==4 && bytes>=512*1024) return 5;
    if (d->format==0x7b && d->width>=768 && d->levels>=10) return 5;
    if (d->format==0x49 && d->width==256 && d->height==256) return 4;
    if (bytes>=1024*1024) return 4;
    return bytes>=128*1024 ? 1 : 0;
}
// The consumer need not reacquire mu to report a successful transfer.
// A FREE slot cannot become BORROWED again while the producer holds mu.
static inline void ua_credit(up_async *a, up_async_slot *s) {
    if (s->state==UA_FREE && s->credit) {
        up_yield_record(&a->yield_table,s->yield_key,s->credit==1,a->last_frame);
        s->credit=0;
    }
}
static inline void ua_unused(up_async *a, up_async_slot *s) {
    // A late preview can finish before eviction. It was demanded, even
    // if replay never had a second opportunity to consume this prefix.
    if (s->state==UA_DONE && !s->demanded && !s->credit && !a->pressure && !a->purge) {
        up_yield_record(&a->yield_table,s->yield_key,0,a->last_frame);
        ++a->stats.unused;
    }
}
// Drop speculative work on final release. The worker alone owns its file
// read and allocation. Borrowed staging data cannot be invalidated here.
static inline int up_async_cancel(up_async *a, uint64_t serial) {
    if (!serial || !a->ready || pthread_mutex_trylock(&a->mu)) return 0;
    int dropped=ua_burst_forget(a,serial);
    ua_drop_lead(a,serial);
    int found=dropped | ua_tiny_drop(a,serial,0,0);
    for (unsigned i=0; i<UA_N; ++i) {
        up_async_slot *s=&a->slots[i];
        int state=s->state;
        if (state==UA_FREE || (state==UA_BORROWED && !s->mip_borrow) || s->serial!=serial) continue;
        if (s->streaming && !s->cancelled) ++a->stats.stream_released;
        if (state==UA_WORKING || state==UA_BORROWED) s->cancelled=1;
        else {
            if (!s->streaming) ua_unused(a,s);
            s->state=UA_FREE;
            a->stats.cancelled++;
        }
        found=1;
        break;
    }
    pthread_mutex_unlock(&a->mu);
    return found;
}
enum { UA_REFILL_OFFER=2, UA_PREVIEW_OFFER=3 };
// Caller owns mu. Reclaim only finished, unused 2D speculation that
// survived a whole retry window. Never take a layer, a borrowed result,
// an actual preview waiting for TOP or a job the worker still owns.
static inline int ua_reclaimable(const up_async_slot *s, uint64_t frame) {
    return s->state==UA_DONE && s->d.target==1 && !s->boosted &&
        !s->demanded && !s->credit && !s->priority && !s->streaming &&
        frame>=s->frame && frame-s->frame>UA_REFILL_AGE;
}
// Keep these decisions tied to the texture serial, not to a global last
// failure. The caller logs after releasing mu. No offsets or handles leave.
typedef struct {
    const char *reason;
    unsigned score, mapped, retry, selected;
    int balance;
    unsigned full_trial, goal;
} ua_pair_trace;

// A full first-use image needs every layer in a single live piece. Only
// plain tiled 2D arrays supported by the incremental Vulkan copier may
// spend a dedicated ticket without a prior high-cost observation. This
// gives the reader permission to try, never permission to adopt bytes.
static inline int ua_lab_full_trial(const up_async *a, const nvn_texdesc *d,
                                    size_t bytes, size_t mapped, int balance) {
    if (!a->lab_v2 || !a->high_end || a->saver || a->stream_mib<2816 ||
        a->pressure || a->purge || a->trim || balance<0 || mapped!=bytes ||
        d->target!=4 || d->levels!=1 || d->depth!=8 || bytes>UA_DEEP_MAX ||
        bytes%8 || !scene_priority_shape(bytes,bytes/8,d->depth,d->levels) ||
        (d->flags & 0x78)) return 0; // compressible, linear, sparse, linear RT
    int bw=0,bh=0,b=nvn_fmt_bpb(d->format,&bw,&bh);
    return bw==1 && bh==1 && (b==1 || b==2 || b==4);
}

// A deep mip chain cannot be adopted as a single-mip Vulkan image.
// Give two independent serials their own bounded groups of whole layers.
// Duplicate offers share work, never bytes across serials. The normal
// mip-major reader, live comparison and suffix decoder handle each group.
static inline int ua_lab_chain_admit(up_async *a,const nvn_texdesc *d,size_t bytes,
                                    size_t layer,size_t mapped,uint64_t serial,uint64_t frame,
                                    int fd,uint64_t offset,int packaged,uint64_t key,
                                    uint64_t sk,ua_pair_trace *tr) {
    tr->mapped=(unsigned)(mapped/layer);
    tr->balance=up_yield_score(&a->yield_table,sk);
    for (unsigned i=0;i<UA_N;++i) {
        up_async_slot *s=&a->slots[i];
        if (s->state!=UA_FREE && s->serial==serial) {
            tr->reason="chain_existing";
            tr->selected=s->layers;
            ++a->stats.duplicates;
            return 0;
        }
    }
    // At boot, missing telemetry is temporary. Use the existing bounded
    // live-map probes. An ordinary early offer would block its own retry.
    if (!a->saver && (!a->stream_mib || (a->high_end && a->trim))) {
        tr->reason="chain_wait"; tr->retry=1; return 0;
    }
    if (!a->high_end || a->saver || a->stream_mib<2304) {
        tr->reason="chain_memory"; return -1;
    }
    if (tr->balance<0 || up_yield_defer(&a->yield_table,sk,frame)) {
        tr->reason="chain_yield"; return -1;
    }
    unsigned i=UA_CHAIN;
    for (;i<UA_TEMP;++i)
        if (a->slots[i].state==UA_FREE && frame>=a->lab_chain_next[i-UA_CHAIN]) break;
    if (i==UA_TEMP) {
        tr->reason="chain_busy"; return -1;
    }
    up_async_slot *s=&a->slots[i];
    size_t limit=mapped<UA_EXTRA ? mapped : UA_EXTRA;
    unsigned layers=(unsigned)(limit/layer);
    if (layers<2) { tr->reason="chain_short"; return -1; }
    ua_credit(a,s);
    s->serial=serial; s->frame=frame; s->d=*d; s->key=key;
    s->bytes=bytes; s->span=layers*layer; s->layers=s->goal=layers;
    s->fd=fd; s->offset=offset; s->packaged=packaged;
    s->ready_layers=0; s->cancelled=0; s->disk_hit=0;
    s->mip_borrow=s->demanded=s->credit=s->extend=0;
    s->refill=s->preview=s->compact=s->boosted=0;
    s->priority=s->wave=0; s->warm_after=0;
    s->streaming=1; s->rank=220; s->yield_key=sk;
    s->file_segment=!packaged && ua_file_layout_known(a,s);
    s->skip_store=tr->balance==0;
    if (s->file_segment) ++a->stats.file_segments;
    if (s->skip_store) ++a->stats.read_only_offers;
    tr->selected=tr->goal=layers; tr->reason="chain_prefix";
    s->state=UA_PENDING;
    a->lab_chain_next[i-UA_CHAIN]=frame+30;
    ++a->stats.stream_queued; ++a->stats.large_queued;
    ++a->stats.queued; ++a->stats.cold;
    up_yield_probe(&a->yield_table,sk,frame);
    pthread_cond_signal(&a->cv);
    return 1;
}

// Admission only. The reader allocates, validates the layout and decodes.
// One separate two-layer ticket per 30 presents survives a saturated queue.
// A second hot array can still use the ordinary streaming budget.
static inline int ua_pair_admit(up_async *a, const nvn_texdesc *d, size_t bytes,
                                size_t layer, uint64_t serial, uint64_t frame,
                                int fd, uint64_t offset, int packaged, uint64_t key,
                                uint64_t sk, ua_pair_trace *trace) {
    up_async_slot *s=&a->slots[UA_PAIR];
    for (unsigned i=0;i<UA_N;++i) {
        up_async_slot *old=&a->slots[i];
        int state=old->state;
        if (state==UA_FREE || old->serial!=serial) continue;
        if (state==UA_BORROWED || old->cancelled || old->demanded || old->fd!=fd ||
            old->offset!=offset || old->bytes!=bytes || !ua_same(d,&old->d) ||
            frame<old->frame || old->packaged!=(unsigned)packaged) {
            trace->reason="different_or_taken";
            return 0;
        }
        trace->selected=old->layers;
        if (old->layers>=2 || old->extend) {
            trace->selected=old->extend ? 2 : old->layers;
            trace->reason="already_reserved";
            return 0;
        }
        if (old->layers!=1 || old->span!=layer) {
            trace->reason="layout";
            return 0;
        }
        if (state==UA_WORKING || i>=UA_TEMP) {
            trace->reason=state==UA_WORKING ? "reader_busy" : "temporary";
            trace->retry=state==UA_WORKING;
            return 0;
        }
        if (old->disk_hit) { trace->reason="whole_disk_hit"; return 0; }
        if (frame<a->pair_next) {
            trace->reason="pair_budget";
            trace->retry=a->pair_next-frame<=SCENE_TRIES;
            return 0;
        }
        // The old piece is still valid until the reader starts the
        // continuation. Never modify a working or borrowed descriptor.
        s=old;
        ++a->stats.pair_promoted;
        if (state==UA_DONE) {
            s->extend=1;
            trace->reason="extend_ready";
        } else {
            s->span=2*layer;
            s->layers=2;
            trace->reason="extend_pending";
        }
        goto admitted;
    }
    // A ready high-cost surface can be used thousands of presents later.
    // Prefer empty entries. Only displace a lower-ranked, non-recent one
    // while a long-lived reservation is outstanding.
    s=NULL;
    for (unsigned i=UA_PAIR;i<UA_CHAIN;++i) {
        up_async_slot *p=&a->slots[i];
        if (p->state==UA_FREE) { s=p; break; }
        if (p->state!=UA_DONE || p->extend || frame<=p->frame ||
            frame-p->frame<=SCENE_RECENT) continue;
        if (frame-p->frame<=UA_KEEP &&
            (p->rank>256+trace->score || (p->rank==256+trace->score && !p->credit))) continue;
        if (!s || p->rank<s->rank || (p->rank==s->rank && p->frame<s->frame)) s=p;
    }
    if (frame<a->pair_next || !s) {
        trace->reason=frame<a->pair_next ? "pair_budget" : "pair_busy";
        return -1;
    }
    if (s->state==UA_DONE) {
        ++a->stats.displaced;
        if (s->credit) up_yield_record(&a->yield_table,s->yield_key,s->credit==1,a->last_frame);
    }
    ua_unused(a,s);
    // The previous allocation belongs to the worker. Reuse its capacity.
    s->serial=serial; s->frame=frame; s->d=*d; s->key=key;
    s->bytes=bytes; s->span=2*layer; s->layers=2;
    // Only a verified file extent grants extra complete layers. A short
    // extent, a lower RAM tier or the ordinary queue retains the pair.
    s->goal=2;
    if (a->stream_mib>=2304 && trace->mapped>=4 && layer<=UA_DEEP_MAX/4)
        s->goal=4;
    if (a->stream_mib>=2816 && trace->mapped>=8 &&
        (trace->score>=10 || trace->full_trial) && layer<=UA_DEEP_MAX/8)
        s->goal=8;
    s->fd=fd; s->offset=offset; s->packaged=packaged;
    s->ready_layers=0; s->cancelled=0; s->disk_hit=0;
    s->mip_borrow=s->demanded=s->credit=s->extend=0;
    s->refill=s->preview=s->compact=s->skip_store=s->boosted=0;
    s->file_segment=!packaged && ua_file_layout_known(a,s);
    if (s->file_segment) ++a->stats.file_segments;
    trace->reason=packaged || s->file_segment ? "reserved" : "compare_only";
    s->state=UA_PENDING;
    ++a->stats.pair_reserved;
    ++a->stats.stream_queued;
    ++a->stats.large_queued;
    ++a->stats.queued;
    ++a->stats.predicted;
admitted:
    s->warm_after=0;
    s->wave=0; s->priority=1; s->streaming=1; s->rank=256+trace->score;
    s->yield_key=sk;
    a->pair_next=frame+30;
    up_yield_probe(&a->yield_table,sk,frame);
    ++a->stats.priority_queued;
    if (2*layer>UA_MAX) ++a->stats.wide_slot;
    trace->selected=2;
    trace->goal=s->goal;
    pthread_cond_signal(&a->cv);
    return 1;
}
static inline int ua_offer_traced(up_async *a, const nvn_texdesc *d, size_t bytes,
                                    uint64_t layer_size, uint64_t serial, uint64_t frame,
                                    int fd, uint64_t offset, int registered, size_t span,
                                    const void *owned_source, int packaged, uint64_t remaining, ua_pair_trace *trace) {
    *trace=(ua_pair_trace){0};
    int watch=d && d->target==4 && scene_priority_shape(bytes,layer_size,d->depth,d->levels);
    if (watch) trace->reason="ineligible";
    if (owned_source && (fd!=-1 || d->target!=4 || span!=layer_size ||
        span>(1u<<20) || bytes<=UA_MAX || a->saver)) return 0;
    if (!a->ready || a->pressure || (!owned_source && fd<0) || !serial || !ua_shape(d,bytes) ||
        offset > INT64_MAX-bytes) return 0;
    // Only the live file lookup supplies an extent. Legacy and owned
    // callers cannot widen their original prefix by implication.
    size_t mapped=remaining ? scene_wave_extent(remaining,bytes,layer_size) : span;
    if (mapped<span) return 0;
    size_t max=ua_file_span(a,d,bytes,layer_size,packaged);
    if (!span || span>max || !layer_size || span%layer_size) return 0;
    int chain=a->lab_v2 && span<bytes && remaining && a->stats.stream_on && fd>=0 && !owned_source &&
        d->target==4 && d->levels>=7 && d->depth>=64 && layer_size<=(1u<<20) &&
        bytes>=(32u<<20) && layer_size*d->depth==bytes && !(d->flags&0x20);
    if (pthread_mutex_trylock(&a->mu)) {
        if ((watch || chain) && remaining && !a->saver && a->stats.stream_on) {
            trace->reason="lock_busy";
            trace->retry=1;
        }
        return 0;
    }
    int ok=0, preview=registered==UA_PREVIEW_OFFER;
    if (frame<a->base || a->purge || a->pressure || a->stop) goto out;
    int refill=registered==UA_REFILL_OFFER;
    if (preview && (!a->page_mips || !a->stats.stream_on || !a->high_end ||
        a->stream_mib<2048 || a->saver || a->stop || a->trim || owned_source ||
        !packaged || d->target!=1 || d->levels<4 || d->levels>12 || span!=bytes ||
        remaining<bytes || bytes<(128u<<10) || bytes>(1u<<20))) goto out;
    if (refill) {
        // Recheck after dropping mu in the scheduler. A foreground
        // upload, unregister or memory event may have won the race.
        const ua_refill_job *hint=&a->backlog[serial % UA_REFILL_N];
        if (!a->high_end || a->saver || a->stream_mib<2048 || a->stop || a->trim || a->upload.live ||
            hint->serial!=serial || hint->offset!=offset || hint->fd!=fd ||
            hint->bytes!=bytes || frame<=hint->frame || frame-hint->frame>UA_REFILL_AGE ||
            !ua_same(&hint->d,d) || !(a->pending_mask & (UINT32_C(1)<<(serial%UA_REFILL_N)))) goto out;
    }
    if (a->last_frame<frame) a->last_frame=frame;
    for (unsigned i=0;i<UA_N;++i) ua_credit(a,&a->slots[i]);
    uint64_t key=ua_key(d,bytes,layer_size);
    unsigned score=up_history_score(&a->history,key);
    int wide=span<bytes;
    // Work from validated layout cost, even before this process has seen
    // its first demand. A previous score never validates texture bytes.
    uint64_t sk=wide ? ua_stream_key(d,bytes,layer_size) : 0;
    size_t priority=0;
    if (chain) {
        int admitted=ua_lab_chain_admit(a,d,bytes,layer_size,mapped,serial,frame,
                                       fd,offset,packaged,key,sk,trace);
        if (admitted>=0) { ok=admitted; goto out; }
    }
    if (watch && wide && remaining && a->stats.stream_on && fd>=0 && !owned_source) {
        trace->score=score;
        trace->mapped=(unsigned)(mapped/layer_size);
        trace->balance=up_yield_score(&a->yield_table,sk);
        int known=packaged || ua_layout_matched(a,d,bytes,layer_size);
        // A file-only surface may have no layout match yet after launch.
        // A costly shape can trial the live file piece in RAM. This never
        // marks it as a package or bypasses the byte comparison on take.
        int trial=!known && score>=5 && mapped>=2*layer_size;
        priority=scene_priority_prefix(bytes,layer_size,d->depth,d->levels,
            a->stream_mib,a->high_end,a->saver,trace->balance,score,known || trial);
        if (ua_lab_full_trial(a,d,bytes,mapped,trace->balance)) {
            trace->full_trial=1;
            priority=2*layer_size;
            if (!known) trial=1;
        }
        if (!a->high_end || a->saver || a->stream_mib<2048) trace->reason="memory";
        else if (trace->balance<0) trace->reason="low_reuse";
        else if (mapped<2*layer_size) {
            trace->reason="short_map";
            if (score>=5 || priority) { ++a->stats.priority_short; trace->retry=1; }
            priority=0;
        } else if (!priority) trace->reason="cost";
        if (priority && (span<=priority || trace->full_trial)) {
            int admitted=ua_pair_admit(a,d,bytes,layer_size,serial,frame,fd,offset,
                                      packaged,key,sk,trace);
            if (admitted>=0) {
                if (!admitted) ++a->stats.duplicates;
                ok=admitted;
                goto out;
            }
            // Keep file-only trials inside the reserved quota. Ordinary
            // jobs may use their previous single-layer or staged path.
            if (trial) priority=0;
            else span=priority;
        }
    }
    int stream=wide && (priority || ua_stream_seen(a,d,bytes,layer_size));
    int first_layer=wide && !stream && !ua_span(a,d,bytes,layer_size);
    if (first_layer && (owned_source || frame<a->next_first_layer ||
        !scene_first_room(a->stream_mib,layer_size,a->high_end,a->saver))) goto full;
    // ua_file_span is the lookup ceiling; only under mu do we know the
    // exact amount that past transfers and current headroom justify.
    uint64_t yield_key=stream ? sk : key;
    int balance=up_yield_score(&a->yield_table,yield_key);
    int useful=balance>0;
    if (stream) {
        max=scene_demand_lead(bytes,layer_size,d->depth,ua_slot_limit(a,UA_BASE-1),
                              a->stream_mib,a->saver,balance,score,a->high_end,packaged);
        if (priority>max) max=priority;
        if (!max) {
            ++a->stats.stream_headroom;
            if (a->stream_mib && a->stream_mib<2048) ++a->stats.low_room;
            else ++a->stats.layer_limit;
            ++a->stats.stream_deferred;
            goto full;
        }
        if (span>max) span=max;
    }
    unsigned boosted=up_order_predict(&a->order,key,frame);
    if (boosted && !wide && !useful && !up_order_confident(&a->order,key,frame)) {
        ++a->stats.weak_order;
        boosted=0;
    }
    unsigned rank=score>=2 ? 6+score : ua_cold_rank(d,bytes);
    if (wide) rank+=96;
    if (stream) rank+=32;
    if (priority) rank+=64;
    if (useful) rank+=40;
    if (boosted) rank+=12;
    if (preview && rank<48) rank=48;
    // A registration burst of tiny, unproven single levels must not
    // bypass the six-frame probe spacing. Real demand still promotes.
    if (registered && rank && !(d->levels==1 && rank==1)) rank+=8;
    if (frame-a->base>=30) {
        a->base=frame;
        a->spent=0;
        a->offers=0;
        a->next_probe=0;
        a->used_reserve=0;
        a->demand_spent=a->demand_offers=0;
        a->preview_window=a->refill_window=0;
    }
    if (preview) {
        if (a->preview_frame!=frame) { a->preview_frame=frame; a->preview_tick=0; }
        if (a->preview_tick>=2 || a->preview_window>=4) goto full;
    }
    if (refill && a->refill_window>=4) goto full;
    if (!rank || (rank==1 && frame<a->next_probe)) goto out;
    // Small unproven shapes may not occupy the last full-size slot.
    int small=!preview && !refill && !wide && !useful && score<6 && span<=ua_slot_limit(a,3);
    // A first encounter used to pass only one prefix as its mapping
    // limit. Permit a second bounded file read on the next present even
    // without a history hit. This never authorizes a disk entry or
    // skips the live byte comparison at demand.
    int pace=wide && a->stats.stream_on && fd>=0 && !owned_source && balance>=0 &&
        (remaining || (stream && (packaged || ua_layout_matched(a,d,bytes,layer_size)))) &&
        scene_wave_budget(a->stream_mib,a->high_end,a->saver);
    unsigned best=UA_N, victim=UA_N, guarded=0, reserved=0, recent=0;
    unsigned compact=UA_N;
    size_t compact_span=0;
    unsigned extra=a->stats.loading ? 8u : 0;
    unsigned tickets=12-3*a->saver+extra;
    size_t budget=(size_t)(12-4*a->saver+extra)<<20;
    // Many ordinary registrations can consume the normal window before
    // the first chunky array. Permit one extra complete prefix in an
    // existing slot. Do not increase the resident buffer limit.
    size_t normal_budget=budget;
    unsigned normal_tickets=tickets;
    if (wide && a->stats.stream_on && !a->used_reserve && ua_lead_limit(a)) {
        budget+=6u<<20;
        ++tickets;
    }
    size_t room=a->spent<budget ? budget-a->spent : 0;
    // A registration burst may exhaust even the ordinary array reserve.
    // Keep a bounded second allowance exclusively for actual demand shapes.
    // This grants no extra slots and cannot override yield or pressure.
    size_t cap=(a->stream_mib>=2560 && useful) ? SCENE_WIDE_SLOT : 6u<<20;
    if (priority>cap) cap=priority;
    int lane=stream && registered && !owned_source && !a->saver && a->high_end &&
        a->stream_mib>=2048 && a->demand_offers<2 && a->demand_spent<cap &&
        (a->offers>=tickets || room<layer_size ||
         (priority && room<priority && cap-a->demand_spent>=priority));
    if (lane) room=cap-a->demand_spent;
    size_t best_span=0, victim_span=0;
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
        if ((i>=UA_PAIR && i<UA_TEMP) || state==UA_WORKING || state==UA_BORROWED) continue;
        if (preview || refill) {
            if (i==UA_BASE-1 || (preview && i==UA_BASE-2)) continue;
            if (state!=UA_FREE) {
                if (victim==UA_N && ua_slot_limit(a,i)>=span && ua_reclaimable(s,frame)) {
                    victim=i; victim_span=span;
                }
                continue;
            }
        }
        size_t limit=ua_slot_limit(a,i);
        if (stream && (packaged || priority) && span>UA_MAX && i==UA_BASE-1) limit=SCENE_WIDE_SLOT;
        // A first encounter normally needs a 4 MiB slot. When both are
        // busy, use only free 1 MiB slots for registered layered arrays.
        // Keep the two small slots for ordinary textures. No evictions,
        // extra tickets, or extra bytes beyond the normal window. Before
        // the first memory sample, try at most one of the two slots.
        if (!stream && wide && registered && !owned_source && !a->saver &&
            a->stats.stream_on && (a->stream_mib ? ua_lead_limit(a)!=0 : i==2) && state==UA_FREE &&
            limit==(1u<<20) && limit<span && a->spent<normal_budget &&
            a->offers<normal_tickets) {
            size_t n=scene_stream_span(bytes,layer_size,d->depth,limit,normal_budget-a->spent);
            if (n>compact_span) { compact=i; compact_span=n; }
        }
        size_t fit=stream ? scene_layer_fit(bytes,layer_size,d->depth,limit<span ? limit : span,room) : span;
        if (!fit || fit>limit) continue;
        if (i==UA_BASE-1 && (small || (a->stats.stream_on && !wide &&
             span<=ua_slot_limit(a,UA_BASE-2)))) { reserved=1; continue; }
        if (state==UA_FREE || ua_expired(s,frame)) {
            if (fit>best_span || (pace && fit==best_span && i==UA_BASE-1 &&
                fit>ua_slot_limit(a,best)/2 &&
                scene_wave_fit(bytes,fit,mapped,SCENE_WIDE_SLOT,d->depth,(unsigned)(fit/layer_size)))) {
                best=i; best_span=fit;
            }
        } else if (!first_layer && (s->rank<rank || (s->rank==rank && frame-s->frame>=16))) {
            // Bursts of unrelated registrations used to evict reads that
            // just finished. Give replay a chance before replacing them.
            if (state==UA_DONE && !useful && !wide &&
                frame-s->frame < (s->boosted ? 30u : 16u)) { guarded=1; continue; }
            if (stream && s->span<s->bytes && frame-s->frame<16 &&
                (s->streaming || !registered || frame<=s->frame+1)) continue;
            if (victim==UA_N || fit>victim_span || (fit==victim_span &&
                (s->rank<a->slots[victim].rank || (s->rank==a->slots[victim].rank &&
                 s->frame<a->slots[victim].frame)))) { victim=i; victim_span=fit; }
        }
    }
    if (best==UA_N && victim==UA_N && guarded) ++a->stats.guarded;
    // Completed but unused speculative arrays used to bypass the normal
    // backoff until the first real upload. Likewise, a burst of duplicate
    // unregistered small shapes should leave a slot for proven requests.
    if (a->stats.stream_on && !stream && !useful &&
        ((wide && up_yield_defer(&a->yield_table,key,frame)) ||
         (!wide && !registered && !boosted && score<6 && recent>=(balance<0 ? 1u : 2u)))) {
        ++a->stats.limited;
        goto full;
    }
    // Always admit duplicate promotions above, without re-reading. Wide
    // prefixes have a separate high priority even on their first encounter.
    // Leave the foreground upload bandwidth for two presents. Existing
    // work can still be promoted, and demand-proven jobs remain eligible.
    int cooldown=stream && up_yield_defer(&a->yield_table,yield_key,frame);
    if ((!preview && !wide && !useful && !boosted && frame<a->stream_quiet_until) ||
        cooldown || (stream && !useful && recent>=2)) {
        if (stream) {
            ++a->stats.stream_backoff;
            if (cooldown) ++a->stats.stream_cooldown;
            else ++a->stats.stream_duplicate;
        }
        ++a->stats.stream_deferred;
        goto full;
    }
    if (!preview && !wide && (up_yield_defer(&a->yield_table,key,frame) ||
        (registered && !useful && score<6 && recent>=2))) {
        ++a->stats.throttled;
        goto full;
    }
    // Set aside tickets for registration and wide arrays. Unregistered
    // texture probes cannot exhaust the whole window on scene entry.
    if (stream) {
        if (priority && best_span<priority && victim_span>=priority &&
            a->slots[victim].state==UA_DONE && !a->slots[victim].demanded &&
            !a->slots[victim].credit && !a->slots[victim].priority) {
            best=victim;
            best_span=victim_span;
        }
        if (best==UA_N && victim!=UA_N) { best=victim; best_span=victim_span; }
        if (!best_span || (!lane && a->offers>=tickets)) {
            ++a->stats.stream_deferred;
            if (room<layer_size || (!lane && a->offers>=tickets)) {
                ++a->stats.stream_budget;
                ++a->stats.budget_skip;
            } else {
                ++a->stats.stream_busy;
                ++a->stats.slots_busy;
            }
            goto full;
        }
        span=best_span;
    }
    if (best==UA_N && compact!=UA_N) {
        best=compact;
        span=compact_span;
    }
    if (small) {
        tickets-=2;
        budget-=(4u<<20)>>a->saver;
    } else if (!registered && !boosted && span==bytes) {
        tickets-=2;
        budget-=(2u<<20)>>a->saver;
    }
    if (!lane && (a->offers>=tickets || a->spent+span>budget)) {
        a->stats.budget_skip++;
        if (small && registered==1 && packaged && !owned_source && a->stats.loading &&
            a->stats.stream_on && !a->saver && d->target==1 && a->offers<normal_tickets &&
            a->spent+span<=normal_budget && (score>=2 || boosted || d->levels==1))
            ua_burst_save(a,d,bytes,serial,frame,fd,offset,rank);
        goto full;
    }
    if (best==UA_N) best=victim;
    if (best==UA_N) {
        if (reserved) ++a->stats.reserved;
        a->stats.slots_busy++;
        // Decode a bounded set of registered textures as slots become
        // available across presents. Share the original ticket/byte
        // limits and keep the final large slot reserved for arrays.
        if (!wide && registered==1 && packaged && fd>=0 && !owned_source &&
            a->stats.loading && a->stats.stream_on && !a->saver && a->high_end &&
            d->target==1 && bytes<=(2u<<20) && (useful || boosted || score>=2 || d->levels==1))
            ua_burst_save(a,d,bytes,serial,frame,fd,offset,rank);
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
    if ((preview || refill) && s->state==UA_DONE) ++a->stats.reclaimed;
    ua_burst_forget(a,serial);
    s->extend=0;
    s->refill=refill;
    s->preview=preview;
    if (preview) { ++a->stats.preview_queued; ++a->preview_tick; ++a->preview_window; }
    if (refill) ++a->refill_window;
    s->priority=priority && span>=priority;
    if (s->priority) ++a->stats.priority_queued;
    if (watch) {
        trace->selected=(unsigned)(span/layer_size);
        if (s->priority) trace->reason="normal_pair";
        else if (priority) { trace->reason="single_only"; trace->retry=1; }
    }
    if (refill) ++a->stats.refill_queued;
    if (s->credit) {
        // A useful preview may still be resident when replaced.
        up_yield_record(&a->yield_table,s->yield_key,s->credit==1,a->last_frame);
        s->credit=0;
    }
    s->demanded=preview;
    s->mip_borrow=0;
    if (ua_page_candidate(a,d,bytes)) ua_tiny_drop(a,serial,0,0);
    if (!wide || stream || a->stats.stream_on) up_yield_probe(&a->yield_table,yield_key,frame);
    s->streaming=stream;
    if (first_layer) { a->next_first_layer=frame+8; ++a->stats.first_layers; }
    s->compact=best==compact;
    if (s->compact) ++a->stats.compact_queued;
    if (stream) {
        ++a->stats.stream_queued;
        if (span<max) ++a->stats.stream_fallback;
    }
    if (useful) ++a->stats.rewarded;
    s->key=key; s->yield_key=yield_key;
    if (s->state!=UA_FREE) a->stats.replaced++;
    s->d=*d; s->serial=serial; s->frame=frame; s->bytes=bytes; s->rank=rank;
    s->boosted=boosted;
    s->packaged=packaged && !preview && !owned_source && fd>=0;
    s->skip_store=s->packaged && a->stats.stream_on && a->stats.loading &&
        !wide && !boosted && !useful && score<2 && span<=(a->lab_v2 ? 1u<<20 : 512u<<10);
    if (s->skip_store) ++a->stats.read_only_offers;
    if (s->packaged && !wide && !boosted && score<4 && balance<0 &&
        span<=(1u<<20) && a->stats.stream_on) {
        // Keep preparing the requested bytes. Skip the extra disk pass for
        // cheap shapes that were repeatedly prepared but never consumed.
        s->packaged=0;
        ++a->stats.low_value_disk;
    }
    s->ready_layers=0;
    s->disk_hit=0;
    if (boosted) ++a->stats.boosted;
    if (a->stats.loading) ++a->stats.burst_queued;
    s->span=span; s->layers=(unsigned)(span/layer_size);
    s->offset=offset; s->fd=fd; s->cancelled=0;
    s->file_segment=0;
    if (a->stats.stream_on && a->high_end && !a->saver && !owned_source && !packaged && wide) {
        s->file_segment=ua_file_verified(a,s);
        if (!s->file_segment && a->stream_mib>=2048 && ua_file_layout_known(a,s)) {
            ++a->stats.relocated_segments;
            s->file_segment=1;
        }
    }
    if (s->file_segment) ++a->stats.file_segments;
    s->wave=!s->priority && pace && best<UA_BASE && scene_wave_fit(bytes,span,mapped,
        best==UA_BASE-1 ? SCENE_WIDE_SLOT : ua_slot_limit(a,best),d->depth,s->layers);
    a->stats.wave_armed+=s->wave;
    if (wide && remaining && bytes>=(24u<<20) && d->depth>=8) {
        if (s->wave) a->stats.wave_cold+=!stream;
        else if (!pace) ++a->stats.wave_policy;
        else if (mapped/2<span) ++a->stats.wave_short;
        else ++a->stats.wave_slot;
    }
    s->state=UA_PENDING;
    if (span>UA_MAX) ++a->stats.wide_slot;
    if (lane) {
        a->demand_spent+=span;
        ++a->demand_offers;
        ++a->stats.demand_lane;
    } else {
        if (wide && (a->offers>=normal_tickets || a->spent+span>normal_budget)) {
            a->used_reserve=1;
            ++a->stats.reserved_prefix;
        }
        a->spent+=span;
        a->offers++;
    }
    if (rank==1) a->next_probe=frame+6;
    a->stats.queued++;
    if (span<bytes) a->stats.large_queued++;
    if (score>=2) a->stats.predicted++; else a->stats.cold++;
    pthread_cond_signal(&a->cv);
    ok=1;
    goto out;
full:
    if (watch && priority) {
        trace->reason=room<layer_size || (!lane && a->offers>=tickets) ? "budget" : "slots";
        trace->retry=1;
    }
    if (preview) ++a->stats.preview_blocked;
    if (refill) ++a->stats.refill_wait;
    a->stats.refused++;
out:
    if (trace->retry) ++a->stats.pair_deferred;
    pthread_mutex_unlock(&a->mu);
    return ok;
}
static inline int ua_offer_checked(up_async *a, const nvn_texdesc *d, size_t bytes,
                                    uint64_t layer_size, uint64_t serial, uint64_t frame,
                                    int fd, uint64_t offset, int registered, size_t span,
                                    const void *owned_source, int packaged, uint64_t remaining) {
    ua_pair_trace trace;
    return ua_offer_traced(a,d,bytes,layer_size,serial,frame,fd,offset,registered,span,
                           owned_source,packaged,remaining,&trace);
}
// Poll once per present after active requests. No file I/O here. Select
// jobs in rank order, fitting only existing free slots. Misses at demand
// always fall through to the normal replay path.
static inline void ua_burst_pump(up_async *a, uint64_t frame) {
    if (!a->ready || a->pressure || pthread_mutex_trylock(&a->mu)) return;
    if (!a->pending_mask || !a->high_end || a->saver || a->stream_mib<2048 || a->refill_tick>=frame ||
        a->upload.live || a->trim || a->purge || a->stop) {
        pthread_mutex_unlock(&a->mu);
        return;
    }
    a->refill_tick=frame;
    ua_refill_job jobs[UA_REFILL_RETRY];
    unsigned n=0;
    uint32_t pending=a->pending_mask;
    size_t room=2u<<20;
    size_t free_bytes[UA_N]={0};
    for (unsigned i=0; i<UA_N; ++i)
        if (i!=UA_BASE-1 && (a->slots[i].state==UA_FREE || ua_reclaimable(&a->slots[i],frame)))
            free_bytes[i]=ua_slot_limit(a,i);
    while (pending && n<UA_REFILL_RETRY) {
        size_t fit=0;
        for (unsigned i=0; i<UA_N; ++i)
            if (free_bytes[i]>fit) fit=free_bytes[i];
        unsigned best=UA_REFILL_N;
        for (unsigned i=0; i<UA_REFILL_N; ++i) {
            uint32_t bit=UINT32_C(1)<<i;
            if (!(pending & bit)) continue;
            const ua_refill_job *j=&a->backlog[i];
            if (frame<j->frame || frame-j->frame>UA_REFILL_AGE) {
                ++a->stats.refill_expired;
                a->pending_mask&=~bit;
                pending&=~bit;
                continue;
            }
            if (frame==j->frame || j->bytes>room || j->bytes>fit) continue;
            if (best==UA_REFILL_N || j->rank>a->backlog[best].rank ||
                (j->rank==a->backlog[best].rank && j->frame<a->backlog[best].frame)) best=i;
        }
        if (best==UA_REFILL_N) break;
        // The decoder chooses the first free fit. Do not plan two
        // requests for the same slot or discard the second hint.
        for (unsigned i=0;i<UA_N;++i)
            if (free_bytes[i]>=a->backlog[best].bytes) { free_bytes[i]=0; break; }
        jobs[n++]=a->backlog[best];
        room-=a->backlog[best].bytes;
        pending&=~(UINT32_C(1)<<best);
    }
    pthread_mutex_unlock(&a->mu);
    for (unsigned i=0;i<n;++i) {
        const ua_refill_job *j=&jobs[i];
        ua_offer_checked(a,&j->d,j->bytes,j->bytes,j->serial,frame,j->fd,j->offset,
                         UA_REFILL_OFFER,j->bytes,NULL,1,j->bytes);
    }
}

// A valid mapping can arrive while the only suitable slot is owned by
// replay or the reader. Reuse the map retry ring for this short interval.
// Never enqueue duplicate jobs or extend an unsuccessful yield trial.
static inline int ua_demand_retry(up_async *a, const nvn_texdesc *d, size_t bytes,
                                   uint64_t layer, uint64_t serial, uint64_t frame) {
    if (!a->ready || a->saver || a->pressure || !ua_stream_seen(a,d,bytes,layer)) return 0;
    if (pthread_mutex_trylock(&a->mu)) return 1;
    int retry=0;
    if (!a->stop && !a->purge && a->high_end && a->stream_mib>=2048 &&
        !up_yield_defer(&a->yield_table,ua_stream_key(d,bytes,layer),frame)) {
        for (unsigned i=0;i<UA_N;++i) {
            up_async_slot *s=&a->slots[i];
            int state=s->state;
            if (state==UA_FREE) continue;
            if (s->serial==serial) { retry=0; break; }
            if ((state==UA_WORKING || state==UA_BORROWED) && ua_slot_limit(a,i)>=layer)
                retry=1;
        }
    }
    pthread_mutex_unlock(&a->mu);
    return retry;
}
static inline int ua_offer_source(up_async *a, const nvn_texdesc *d, size_t bytes,
                                    uint64_t layer_size, uint64_t serial, uint64_t frame,
                                    int fd, uint64_t offset, int registered, size_t span,
                                    const void *owned_source) {
    return ua_offer_checked(a,d,bytes,layer_size,serial,frame,fd,offset,registered,span,owned_source,0,0);
}
static inline int up_async_offer_package(up_async *a,const nvn_texdesc *d,size_t bytes,
                                    uint64_t layer_size,uint64_t serial,uint64_t frame,
                                    int fd,uint64_t offset,int registered,size_t span,int packaged) {
    return ua_offer_checked(a,d,bytes,layer_size,serial,frame,fd,offset,registered,span,NULL,packaged,0);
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

static inline void ua_take_lead(up_async *a, uint64_t serial, uint64_t frame, size_t bytes) {
    if (bytes>UA_MAX) {
        // Count only bytes already read when replay asks for that serial.
        // This measures a head start, not cache residency or time saved.
        for (unsigned i=0;i<UA_LEADS;++i) {
            const ua_file_lead *p=&a->lead[i];
            if (p->serial==serial && p->read && frame>=p->frame && frame-p->frame<=SCENE_RECENT) {
                ++a->stats.read_matched;
                a->stats.read_before_kib+=(unsigned)(p->read>>10);
            }
        }
        ua_drop_lead(a,serial);
    }
}

// Count one successful preparation per ticket, including a preview
// followed by multiple TOP slices or a full upload after invalidation.
// Byte counters reflect only the data actually delivered at each take.
static inline void ua_transfer(up_async *a, up_async_slot *s, uint64_t frame, size_t copied) {
    if (!s->credit) {
        if (s->refill) atomic_fetch_add(&a->refill_hits,1);
        if (s->priority) atomic_fetch_add(&a->priority_hits,1);
        if (s->compact) atomic_fetch_add(&a->compact_reused,1);
        if (s->boosted) atomic_fetch_add(&a->boost_hits,1);
        if (s->streaming) atomic_fetch_add(&a->stream_reused,1);
        if (s->span<s->bytes) atomic_fetch_add(&a->large_reused,1);
        if (ua_expired(s,frame)) atomic_fetch_add(&a->stale_hits,1);
        atomic_fetch_add(&a->reused,1);
        s->credit=1;
    }
    unsigned kib=(unsigned)(copied>>10);
    if (s->priority) atomic_fetch_add(&a->priority_kib,kib);
    atomic_fetch_add(&a->reused_kib,kib);
    if (s->streaming) atomic_fetch_add(&a->stream_kib,kib);
    if (s->span<s->bytes) atomic_fetch_add(&a->prefix_kib,kib);
}

// Only a single-mip image is contiguous across independent destination
// groups. Check every slice before borrowing or touching the first one.
enum { UA_GROUPS=4 };
typedef struct {
    unsigned count;
    struct { uint8_t *dst; size_t bytes; } piece[UA_GROUPS];
} ua_flat_groups;
static inline unsigned ua_take_checked(up_async *a, const nvn_texdesc *d, size_t bytes, uint64_t serial,
                                    uint64_t frame, const void *src, void *dst, size_t total,
                                    unsigned group_layers, int partial, const ua_flat_groups *flat,
                                    ua_probe_fn resident) {
    if (flat) {
        if (!partial || !d || d->levels!=1 || !total || !group_layers ||
            group_layers!=d->depth || total%group_layers || !flat->count || flat->count>UA_GROUPS)
            return 0;
        size_t left=total;
        for (unsigned k=0;k<flat->count;++k) {
            size_t n=flat->piece[k].bytes;
            if (!flat->piece[k].dst || !n || n>left || n%(total/group_layers)) return 0;
            left-=n;
        }
        if (left) return 0;
    }
    if (!a->ready || a->pressure || !src || !dst || !serial ||
        (!ua_shape(d,bytes) && !ua_page_candidate(a,d,bytes)) || !group_layers || group_layers>d->depth ||
        pthread_mutex_trylock(&a->mu)) return 0;
    if (ua_burst_forget(a,serial)) ++a->stats.refill_demand;
    if (ua_page_candidate(a,d,bytes)) ua_tiny_drop(a,serial,frame,1);
    if (bytes<32768) {
        pthread_mutex_unlock(&a->mu);
        return 0;
    }
    ua_take_lead(a,serial,frame,bytes);
    for (unsigned i=0; i<UA_N; ++i) {
        up_async_slot *s=&a->slots[i];
        int state=s->state;
        if (state==UA_FREE || state==UA_BORROWED || s->serial!=serial) continue;
        // The release-store of ready_layers publishes the validated
        // layout, raw bytes and all mips of these completed layers only.
        unsigned ready=(state==UA_WORKING && !s->cancelled) ?
            atomic_load(&s->ready_layers) : 0;
        if (!partial && ready!=s->layers) ready=0;
        if (state==UA_PENDING || (state==UA_WORKING && !ready)) {
            if (s->streaming && !s->cancelled && !s->demanded) ++a->stats.stream_late;
            if (state==UA_PENDING) { s->state=UA_FREE; a->stats.cancelled++; }
            else s->cancelled=1;
            a->stats.late++;
            break;
        }
        unsigned layers=ready ? ready : s->layers;
        if (partial && layers<=s->layers && layers>group_layers) layers=group_layers;
        if (frame<s->frame || s->bytes!=bytes || !layers || layers>s->layers || layers>group_layers ||
            (!partial && s->span!=bytes) || s->total%s->layers ||
            (s->total/s->layers)*group_layers!=total ||
            !ua_same(d,&s->d) || a->pressure || a->purge) {
            if (ready) s->cancelled=1;
            else s->state=UA_FREE;
            break;
        }
        if (ready) {
            ++a->stats.slices;
            atomic_store(&s->owners,2);
            // A complete disk result has no more decoding to cancel.
            if (ready<s->layers) s->cancelled=1;
        }
        int chain=i>=UA_CHAIN && i<UA_TEMP;
        int retain=!ready && i>=UA_PAIR && i<UA_TEMP && frame-s->frame<=UA_KEEP &&
            (chain || (s->priority && s->layers>=4 && layers==s->layers));
        s->mip_borrow=retain;
        s->state=UA_BORROWED;
        pthread_mutex_unlock(&a->mu);
        unsigned taken=0;
        int probe=retain && s->credit==1 && s->d.levels==1;
        if (probe) {
            uint64_t start=ua_now_us();
            int unknown=0;
            unsigned hot=ua_hot_prefix(s,layers,ua_page_bytes(),resident,&unknown);
            atomic_fetch_add(&a->probes,1);
            atomic_fetch_add(&a->probe_us,ua_now_us()-start);
            if (unknown) atomic_fetch_add(&a->probe_errors,1);
            if (hot<layers) {
                // Never bring both cold snapshots back on the replay thread.
                // All unclaimed layers use the ordinary live-source decoder.
                layers=partial ? hot : 0;
                if (layers) atomic_fetch_add(&a->cold_prefix,1);
                else atomic_fetch_add(&a->cold_skip,1);
            }
        }
        size_t verified=(s->span/s->layers)*layers;
        size_t copied=(s->total/s->layers)*layers;
        uint64_t before=probe ? ua_now_us() : 0;
#if defined(__ANDROID__) && defined(OCN_SCENE_LAB)
        // Time both first deliveries and repeats. A cache lookup includes
        // separate reads of the live texture and the prepared staging data.
        struct rusage lab_r0,lab_r1,lab_r2;
        int lab_record=layers && (lab_surface(d->target,d->levels,d->depth,bytes) ||
                       (a->lab_v2 && d->target==4 && d->levels>=7 && d->depth>=64 &&
                        bytes>=(32u<<20))) &&
                       !getrusage(RUSAGE_THREAD,&lab_r0);
        int lab_event=lab_record ? lab_trace_begin("OCN compare source") : 0;
        uint64_t lab_t0=lab_record ? ua_now_us() : 0, lab_t1=0;
#endif
        int match=layers && !memcmp(src,s->data,verified);
#if defined(__ANDROID__) && defined(OCN_SCENE_LAB)
        if (lab_record) {
            lab_t1=ua_now_us();
            lab_trace_end(lab_event);
            lab_record=!getrusage(RUSAGE_THREAD,&lab_r1);
            lab_event=match && lab_record ? lab_trace_begin("OCN copy snapshot") : 0;
        }
#endif
        if (probe) {
            uint64_t after=ua_now_us();
            atomic_fetch_add(&a->compare_us,after-before);
            before=after;
        }
        if (match) {
            const uint8_t *from=s->data+s->capacity;
            if (flat) {
                size_t left=copied;
                for (unsigned k=0;k<flat->count && left;++k) {
                    size_t n=flat->piece[k].bytes;
                    if (n>left) n=left;
                    memcpy(flat->piece[k].dst,from,n);
                    from+=n;
                    left-=n;
                }
            } else if (s->disk_step && s->disk_step<s->layers) {
                unsigned step=s->disk_step;
                for (unsigned first=0;first<layers;first+=step) {
                    unsigned count=s->layers-first<step ? s->layers-first : step;
                    unsigned used=layers-first<count ? layers-first : count;
                    uint8_t *to=dst;
                    for (unsigned l=0;l<d->levels;++l) {
                        memcpy(to+first*s->stride[l],from,used*s->stride[l]);
                        from+=s->stride[l]*count;
                        to+=s->stride[l]*group_layers;
                    }
                }
            } else if (layers==s->layers && layers==group_layers) memcpy(dst,from,total);
            else {
                uint8_t *to=dst;
                for (unsigned l=0; l<d->levels; ++l) {
                    size_t n=s->stride[l]*layers;
                    memcpy(to,from,n);
                    from+=s->stride[l]*s->layers;
                    to+=s->stride[l]*group_layers;
                }
            }
#if defined(__ANDROID__) && defined(OCN_SCENE_LAB)
            if (lab_record) {
                uint64_t lab_end=ua_now_us();
                lab_trace_end(lab_event);
                if (!getrusage(RUSAGE_THREAD,&lab_r2))
                    LOG("[perf] lab_cpu mode=%c frame=%llu tex_ref=%u layers=%u compare_us=%llu copy_us=%llu "
                        "compare_majflt=%ld copy_majflt=%ld repeat=%d",
                        lab_mode(),(unsigned long long)frame,(unsigned)(serial&0xffffffu),layers,
                        (unsigned long long)(lab_t1-lab_t0),(unsigned long long)(lab_end-lab_t1),
                        lab_r1.ru_majflt-lab_r0.ru_majflt,lab_r2.ru_majflt-lab_r1.ru_majflt,(int)probe);
            }
#endif
            if (probe) atomic_fetch_add(&a->copy_us,ua_now_us()-before);
            taken=layers;
            if (!s->priority && s->wave==2 && layers>s->disk_step) {
                atomic_fetch_add(&a->wave_used,1);
                atomic_fetch_add(&a->wave_kib,
                    (unsigned)(((layers-s->disk_step)*(s->total/s->layers))>>10));
            }
            ua_file_feedback(a,s,1);
            if (s->disk_hit) tdc_reused(copied);
            if (s->disk_step && atomic_load(&s->disk_mask))
                tdc_segments_reused(atomic_load(&s->disk_mask),s->disk_step,
                                    layers,s->total/s->layers);
            if (ready==s->layers) atomic_fetch_add(&a->disk_ready,1);
            if (ready) atomic_fetch_add(&a->slice_hits,1);
            if (s->priority) {
                if (taken>=2) atomic_fetch_add(&a->pair_full,1);
                else atomic_fetch_add(&a->pair_partial,1);
                if (taken>=8) atomic_fetch_add(&a->used8,1);
                else if (taken>=4) atomic_fetch_add(&a->used4,1);
            }
            if ((s->priority || chain) && s->credit==1) atomic_fetch_add(&a->repeat,1);
            ua_transfer(a,s,frame,copied);
        } else if (layers) {
            ua_file_feedback(a,s,0);
            atomic_fetch_add(&a->changed,1);
        }
        // Retain only dedicated ready entries. Recheck the
        // complete source on every use. Release/pressure wins even if it
        // arrived during memcpy. Never keep a live worker's borrowed data.
        if (retain && taken && !pthread_mutex_trylock(&a->mu)) {
            if (!a->stop && !a->purge && !a->pressure && !s->cancelled &&
                !ua_pair_trim(a,s)) {
                s->mip_borrow=0;
                s->state=UA_DONE;
                pthread_mutex_unlock(&a->mu);
                return taken;
            }
            pthread_mutex_unlock(&a->mu);
        }
        if (ready) ua_release_owner(s);
        else atomic_store(&s->state,UA_FREE);
        return taken;
    }
    pthread_mutex_unlock(&a->mu);
    return 0;
}
static inline unsigned ua_take_into(up_async *a, const nvn_texdesc *d, size_t bytes, uint64_t serial,
                                    uint64_t frame, const void *src, void *dst, size_t total,
                                    unsigned group_layers, int partial, const ua_flat_groups *flat) {
    return ua_take_checked(a,d,bytes,serial,frame,src,dst,total,group_layers,partial,flat,ua_resident);
}
// A preview, or one TOP slice, can leave additional prepared pixels useful
// for subsequent presents. Restore the existing slot only under mu. If the
// decoder is still running it resumes sole ownership. If it exited while
// borrowed, only a complete publication can become DONE. On contention,
// release, pressure or trim use the ordinary last-owner discard instead.
static inline void ua_return_mips(up_async *a, up_async_slot *s, int working, int keep) {
    if (keep && !pthread_mutex_trylock(&a->mu)) {
        int running=working && atomic_load(&s->owners)==2;
        if (!a->stop && !a->purge && !a->pressure && !s->cancelled &&
            (s<a->slots+UA_BASE || (s>=a->slots+UA_CHAIN && s<a->slots+UA_TEMP ?
                !ua_pair_trim(a,s) : a->stats.loading)) &&
            (!working || running || atomic_load(&s->ready_layers)==s->layers)) {
            if (working) atomic_store(&s->owners,0);
            s->mip_borrow=0;
            s->state=running ? UA_WORKING : UA_DONE;
            pthread_mutex_unlock(&a->mu);
            return;
        }
        pthread_mutex_unlock(&a->mu);
    }
    if (working) {
        s->cancelled=1;
        ua_release_owner(s);
    } else atomic_store(&s->state,UA_FREE);
}

// The packed slot contains independent mip-major segments. The staging
// image is mip-major across the requested layer interval, even when only
// a prefix of that interval was prepared. Leave all missing layers alone.
static inline size_t ua_copy_mips(const up_async_slot *s, uint8_t *dst, unsigned first,
                                  unsigned used, unsigned count, unsigned lo, unsigned hi,
                                  size_t stride) {
    const unsigned step=s->disk_step ? s->disk_step : s->layers;
    unsigned mask=atomic_load(&s->disk_mask);
    size_t disk=0;
    for (unsigned y=first;y<first+used;) {
        unsigned piece=y/step, base=piece*step;
        unsigned length=s->layers-base<step ? s->layers-base : step;
        unsigned n=base+length-y;
        if (n>first+used-y) n=first+used-y;
        const uint8_t *from=s->data+s->capacity+base*(s->total/s->layers);
        size_t off=0;
        for (unsigned l=0;l<hi;++l) {
            if (l>=lo) {
                memcpy(dst+off+(y-first)*s->stride[l],from+(y-base)*s->stride[l],n*s->stride[l]);
                off+=count*s->stride[l];
            }
            from+=length*s->stride[l];
        }
        // Count only bytes actually delivered by this transfer.
        if (s->disk_step && (mask&(1u<<piece))) {
            tdc_segments_reused(1u,n,n,stride);
            disk+=n*stride;
        }
        y+=n;
    }
    if (s->disk_hit) {
        disk=used*stride;
        tdc_reused(disk);
    }
    return disk;
}

// src starts at guest layer zero. Return a count relative to first_layer.
// Never wait for a file read, or touch level zero just to validate a tail.
static inline unsigned up_async_take_mips(up_async *a, const nvn_texdesc *d, size_t bytes,
        uint64_t serial, uint64_t frame, const void *src, void *dst, size_t total,
        unsigned first_layer, unsigned count, unsigned first_level, unsigned end_level) {
    if (!a->ready || a->pressure || !src || !dst || !serial || !d || !ua_shape(d,bytes) ||
        d->levels<2 || !count || first_layer>=d->depth || count>d->depth-first_layer ||
        !((first_level==1 && end_level==d->levels) || (!first_level && end_level==1)) ||
        pthread_mutex_trylock(&a->mu)) return 0;
    if (ua_burst_forget(a,serial)) ++a->stats.refill_demand;
    if (ua_page_candidate(a,d,bytes)) ua_tiny_drop(a,serial,frame,1);
    ua_take_lead(a,serial,frame,bytes);
    for (unsigned i=0;i<UA_N;++i) {
        up_async_slot *s=&a->slots[i];
        int state=s->state, working=state==UA_WORKING;
        if (state==UA_FREE || state==UA_BORROWED || s->serial!=serial) continue;
        if (s->cancelled || frame<s->frame || s->bytes!=bytes || !ua_same(d,&s->d) ||
            a->pressure || a->purge || !s->layers || s->layers>d->depth) break;
        unsigned ready=working ? atomic_load(&s->ready_layers) : state==UA_DONE ? s->layers : 0;
        if (first_layer>=ready) {
            // Missing this deadline need not cost a future TOP slice.
            if (state!=UA_DONE && first_layer<s->layers) {
                if (s->streaming && !s->demanded) ++a->stats.stream_late;
                ++a->stats.mip_late;
                s->demanded=1;
            }
            break;
        }
        size_t layer=bytes/d->depth;
        if (ready>s->layers || layer*d->depth!=bytes || s->span!=s->layers*layer ||
            !s->data || s->capacity<s->span || s->total>s->span ||
            (s->disk_step && (s->layers-1u)/s->disk_step>=32)) break;
        unsigned used=ready-first_layer<count ? ready-first_layer : count;
        size_t all=0, stride=0;
        for (unsigned l=0;l<d->levels;++l) {
            if (!s->stride[l] || s->stride[l]>layer-all) { all=0; break; }
            all+=s->stride[l];
            if (l>=first_level && l<end_level) stride+=s->stride[l];
        }
        if (!all || all*s->layers!=s->total || !stride || stride*count!=total) break;
        // The decoder uses the same NVN layout. A 2D layer stores level
        // zero followed by its tail, including alignment and tile padding.
        nvn_row_layout tail;
        if (nvn_prepare_rows(d,1,0,&tail) || tail.base<s->stride[0] ||
            tail.base>=layer || all-s->stride[0]>layer-tail.base) break;
        size_t start=first_level ? (size_t)tail.base : 0;
        size_t length=first_level ? layer-start : (size_t)tail.base;
        s->mip_borrow=s->demanded=1;
        if (working) atomic_store(&s->owners,2);
        s->state=UA_BORROWED;
        pthread_mutex_unlock(&a->mu);
        // Validate the entire claimed interval before any staging write.
        for (unsigned y=first_layer;y<first_layer+used;++y) {
            size_t off=layer*y+start;
            if (memcmp((const uint8_t *)src+off,s->data+off,length)) {
                ua_file_feedback(a,s,0);
                atomic_fetch_add(&a->mip_changed,1);
                atomic_fetch_add(&a->changed,1);
                ua_return_mips(a,s,working,0);
                return 0;
            }
        }
        size_t copy=stride*used;
        size_t disk=ua_copy_mips(s,dst,first_layer,used,count,first_level,end_level,stride);
        if (first_level) atomic_fetch_add(&a->mip_tail_hits,1);
        else atomic_fetch_add(&a->mip_top_hits,1);
        atomic_fetch_add(&a->mip_kib,(unsigned)(copy>>10));
        atomic_fetch_add(&a->mip_disk_kib,(unsigned)(disk>>10));
        ua_transfer(a,s,frame,copy);
        ua_return_mips(a,s,working,first_level || first_layer+used<s->layers ||
                       (i>=UA_CHAIN && i<UA_TEMP && frame-s->frame<=UA_KEEP));
        return used;
    }
    pthread_mutex_unlock(&a->mu);
    return 0;
}
static inline unsigned up_async_take_prefix(up_async *a, const nvn_texdesc *d, size_t bytes,
                                           uint64_t serial, uint64_t frame, const void *src,
                                           void *first_dst, size_t first_dst_bytes, unsigned first_group_layers) {
    return ua_take_into(a,d,bytes,serial,frame,src,first_dst,first_dst_bytes,first_group_layers,1,NULL);
}
static inline int up_async_take(up_async *a, const nvn_texdesc *d, size_t bytes, uint64_t serial,
                                uint64_t frame, const void *src, void *dst, size_t total) {
    return ua_take_into(a,d,bytes,serial,frame,src,dst,total,d->depth,0,NULL)!=0;
}
static inline up_async_stats up_async_read(up_async *a) {
    up_async_stats r={0};
    if (a->ready && !pthread_mutex_trylock(&a->mu)) {
        r=a->stats;
        r.limit_kib+=r.extra_kib;
        r.reused=a->reused;
        r.refill_hits=a->refill_hits;
        r.priority_hits=a->priority_hits;
        r.priority_kib=a->priority_kib;
        r.pair_full=a->pair_full;
        r.pair_partial=a->pair_partial;
        r.used4=a->used4; r.used8=a->used8; r.repeat=a->repeat;
        r.ahead_kib=a->ahead_kib; r.advice_error=a->advice_error;
        r.history_count=a->history.count;
        r.reused_kib=a->reused_kib;
        r.changed=a->changed;
        r.large_reused=a->large_reused;
        r.compact_reused=a->compact_reused;
        r.disk_ready=a->disk_ready;
        r.prefix_kib=a->prefix_kib;
        r.stale_hits=a->stale_hits;
        r.boost_hits=a->boost_hits;
        r.stream_demand=a->stream_demand;
        r.stream_reused=a->stream_reused;
        r.stream_kib=a->stream_kib;
        r.slice_hits=a->slice_hits;
        r.wave_used=a->wave_used;
        r.wave_kib=a->wave_kib;
        r.mip_tail_hits=a->mip_tail_hits;
        r.mip_top_hits=a->mip_top_hits;
        r.mip_kib=a->mip_kib;
        r.mip_disk_kib=a->mip_disk_kib;
        r.mip_changed=a->mip_changed;
        pthread_mutex_unlock(&a->mu);
    }
    return r;
}
