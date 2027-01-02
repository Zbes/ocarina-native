#include "nvn_capture.h"
#include "nvn_hmap.h"
#include "nvn_replay_stats.h"

void *objc_autoreleasePoolPush(void);
void objc_autoreleasePoolPop(void *);
// DroidPlay Core: Metal enqueues its presents and paces them elsewhere, so it has nothing to do here; Android's Vulkan replay defines its own (gfx_vk.c)
__attribute__((weak)) void mtl_present_pace(void) {}
// DroidPlay Core: called before the first continuation a queue runs after passing an event or sync wait. A wait released at its producer's encoding relies on the GPU running
// the producer first, as Metal's one ordered queue does; a Vulkan queue orders nothing between commands without a barrier, so the Vulkan replay takes this as the game's
// barrier for the work that follows (gfx_vk.c)
__attribute__((weak)) void mtl_queue_waited(void) {}

// Ready continuations of NVN queues share the renderer's one ordered Metal queue.
// An unresolved wait parks its queue, never the submitting CPU or another queue.
// encoded exposes the physical target only to CPU clients. published is
// the original replay turn, required by NQ_SYNC and queue teardown.
typedef struct nq_receipt { unsigned refs; uint8_t published, encoded; uint64_t fence, present; } nq_receipt;
enum { NQ_COMMANDS, NQ_EVENT, NQ_SYNC, NQ_FENCE, NQ_PRESENT };
typedef struct nq_node {
    struct nq_node *next;
    uint8_t *bytes; size_t length, capacity;
    unsigned kind, mode, closed, waiting; volatile uint32_t *event; uint32_t value;
    uint64_t wait_fence, event_predecessor; unsigned wait_kind; const sync_t *sync_source; nq_receipt *receipt;
#if DM_ANDROID
    // A continuation holds command bytes OR a present texture. Preserve
    // malloc alignment for payloads and never move this node after capture.
    union { tex_t texture; _Alignas(16) uint8_t inline_bytes[128]; };
#else
    tex_t texture;
#endif
    double period; int crop[4];
#if DM_ANDROID
    union { uint64_t queued_ns; uintptr_t mapped_word; uint8_t *sizes; };  // present, event or capture
    union { uint64_t queued_epoch; uint64_t mapped_wait_ns; struct nq_node *sync_next; };
    const uint8_t *spec_at; unsigned spec_state;   // DM_NVN_LATCH_SPEC: 0 none, 1 the slice's final segment (resume at spec_at, NULL: whole), 2 judged not worth, 3 a chain's earlier segment or crossed wait, already encoded or passed in order
#endif
} nq_node;
#if DM_ANDROID
#include "nvn_cmd_cache.h"
static int nq_inline_commands, nq_reuse_cmd;  // immutable after pthread_once
static nq_cmd_cache nq_retired;
static nq_cmd_spares nq_spares;
static int nq_capture_fast;
static int nq_snapshot_pages;
static int nq_short_copy, nq_check_progress;  // set once before starting replay
static int nq_producer, nq_plan_enabled;  // published under nq_mu during pthread_once
// Producer-only under g_nvn_capture_mu. The worker touches only the free slots.
typedef struct {
    uint64_t bytes, hits, fresh, reallocs, reserve_ns, publish_wait_ns, pooled, jumps;
    uint64_t local_hits, local_new, overflow, map_hits, recycled, recycled_bytes;
    uint64_t planned, growth_saved;
    uint64_t page_objs, page_blocks, page_reused, page_fallback, sync_visits, short_copies;
} nq_cmd_perf;
static nq_cmd_perf nq_cmd_current;
// Per-queue submission and continuation ordinals, under g_nvn_capture_mu.
// Keep only the last two size classes, never a command pointer or payload.
// A collision, gap or out-of-order frame discards the entire old prediction.
enum { NQ_PLAN_QUEUES=16, NQ_PLAN_JOBS=4, NQ_PLAN_PARTS=32 };
typedef struct {
    uint64_t serial, frame;
    unsigned jobs;
    uint8_t size[NQ_PLAN_JOBS][NQ_PLAN_PARTS];
} nq_plan;
static nq_plan nq_plans[NQ_PLAN_QUEUES];
static uint8_t *nq_sizes(uint64_t serial,uint64_t frame) {
    if (!nq_plan_enabled || !serial) return NULL;
    nq_plan *p=&nq_plans[serial % NQ_PLAN_QUEUES];
    if (p->serial!=serial || frame<p->frame || frame-p->frame>1)
        *p=(nq_plan){.serial=serial};
    if (frame!=p->frame) { p->frame=frame; p->jobs=0; }
    return p->jobs<NQ_PLAN_JOBS ? p->size[p->jobs++] : NULL;
}
static void nq_size_note(uint8_t *sizes,size_t used) {
    unsigned i=0;
    if (used>4096 && used<=131072)
        i=(unsigned)(8*sizeof(unsigned)-__builtin_clz((unsigned)used-1)-NQ_CMD_BASE);
    *sizes=(uint8_t)((*sizes << 4) | i);
}
// Only borrow a detached block of the exact predicted class on the first
// spill. On a miss do ordinary growth. No speculative malloc or new cache.
static uint8_t *nq_plan_take(uint8_t sizes,size_t *capacity) {
    unsigned i=sizes & 15;
    if (!i || i>5 || i!=(sizes>>4)) return NULL;
    size_t wanted=(size_t)1 << (NQ_CMD_BASE+i);
    if (wanted<=*capacity || !atomic_load_explicit(&nq_retired.slot[i],memory_order_relaxed)) return NULL;
    uint8_t *p=atomic_exchange_explicit(&nq_retired.slot[i],NULL,memory_order_acquire);
    if (p) {
        ++nq_cmd_current.planned;
        nq_cmd_current.growth_saved+=i-(unsigned)nq_cmd_index(*capacity);
        *capacity=wanted;
    }
    return p;
}
static inline int nq_in_node(const nq_node *n) {
    return n->kind == NQ_COMMANDS && n->bytes == n->inline_bytes;
}
#endif
static void nq_node_free(nq_node *n) {
#if DM_ANDROID
    if (!nq_in_node(n) && !(nq_reuse_cmd && n->kind == NQ_COMMANDS &&
                            (nq_cmd_retire(&nq_retired, n->bytes, n->capacity) ||
                             (nq_producer && nq_spare_retire(&nq_spares, n->bytes, n->capacity)))))
#endif
        free(n->bytes);
    free(n);
}
typedef struct nq_owned { struct nq_owned *next; unsigned kind, in_page; uint64_t data[]; } nq_owned;
#if DM_ANDROID
// A submission owns its pages until all of its programs and textures have
// been unpinned. Only then may capture take a detached page from the worker.
// Limit idle storage to 256 KiB and never move a live snapshot.
enum { NQ_PAGE_BYTES = 16384, NQ_PAGE_SLOTS = 16 };
typedef struct nq_page {
    struct nq_page *next;
    size_t used;
    _Alignas(16) unsigned char bytes[];
} nq_page;
static _Atomic(nq_page *) nq_pages_idle[NQ_PAGE_SLOTS];
static nq_page *nq_page_take(void) {
    nq_page *p = NULL;
    for (unsigned i=0; i<NQ_PAGE_SLOTS; ++i) {
        if (!atomic_load_explicit(&nq_pages_idle[i], memory_order_relaxed)) continue;
        p=atomic_exchange_explicit(&nq_pages_idle[i], NULL, memory_order_acquire);
        if (p) { ++nq_cmd_current.page_reused; break; }
    }
    if (!p) p=malloc(NQ_PAGE_BYTES);
    if (p) ++nq_cmd_current.page_blocks;
    return p;
}
static void nq_page_retire(nq_page *p) {
    for (unsigned i=0; i<NQ_PAGE_SLOTS; ++i) {
        if (atomic_load_explicit(&nq_pages_idle[i], memory_order_relaxed)) continue;
        nq_page *empty=NULL;
        if (atomic_compare_exchange_strong_explicit(&nq_pages_idle[i], &empty, p,
                                                     memory_order_release, memory_order_relaxed)) return;
    }
    free(p);
}
#endif
typedef struct nq_job { struct nq_job *next; nq_node *first, *last; nq_receipt *receipt; nq_owned *owned; nvn_hmap objects; uint64_t frame; uint64_t seq; struct nq_job *live_prev, *live_next;
#if DM_ANDROID
    int signal_turn;
    nq_page *pages;
    int spec_deferred;              // DM_NVN_LATCH_SPEC: a chain crossed this job; publish/free deferred to its final commit
    struct nq_job *spec_next;       // the deferred list (nq_spec_deferred)
#endif
} nq_job;
static nq_owned *nq_owned_alloc(nq_job *j, size_t bytes) {
#if DM_ANDROID
    const size_t capacity=NQ_PAGE_BYTES-sizeof(nq_page);
    // bytes is sizeof(tex_t) or sizeof(prog_t). Both payloads are fully
    // populated below. Keep the zero-initialized program copy contract.
    if (nq_snapshot_pages && bytes<=capacity-sizeof(nq_owned)) {
        size_t stride=(sizeof(nq_owned)+bytes+15u)&~(size_t)15;
        nq_page *p=j->pages;
        if (!p || stride>capacity-p->used) {
            p=nq_page_take();
            if (p) { p->next=j->pages; j->pages=p; p->used=0; }
        }
        if (p) {
            nq_owned *o=(nq_owned *)(void *)(p->bytes+p->used);
            p->used+=stride;
            o->in_page=1;
            ++nq_cmd_current.page_objs;
            return o;
        }
    }
    ++nq_cmd_current.page_fallback;
#else
    (void)j;
#endif
    return calloc(1,sizeof(nq_owned)+bytes);
}
// DroidPlay Core: every job from its creation to its end, in creation order, so the first-touch list (hle_nvn.c ft_del) knows when no job made before a texture's Finalize can
// still name it. Queues are replayed round-robin and a parked one waits, so a job made later can end first: the oldest live job says it, not the one replaying. A job is
// listed before its commands are flattened, where it copies the texture objects they name. nq_live_mu is a leaf lock: nothing else is taken while it is held
static pthread_mutex_t nq_live_mu = PTHREAD_MUTEX_INITIALIZER; static nq_job *nq_live_first, *nq_live_last; static uint64_t nq_seq;
static nq_job *nq_job_new(void) {
    nq_job *j=calloc(1,sizeof *j); if(!j) return NULL;
    pthread_mutex_lock(&nq_live_mu); j->seq=++nq_seq; j->live_prev=nq_live_last; if(nq_live_last) nq_live_last->live_next=j; else nq_live_first=j; nq_live_last=j; pthread_mutex_unlock(&nq_live_mu);
    return j;
}
static uint64_t nvn_jobs_newest(void) { pthread_mutex_lock(&nq_live_mu); uint64_t s=nq_live_last?nq_seq:0; pthread_mutex_unlock(&nq_live_mu); return s; }   // 0: no job in flight
static uint64_t nvn_jobs_oldest(void) { pthread_mutex_lock(&nq_live_mu); uint64_t s=nq_live_first?nq_live_first->seq:UINT64_MAX; pthread_mutex_unlock(&nq_live_mu); return s; }
static void nq_job_free(nq_job *j) {
    pthread_mutex_lock(&nq_live_mu);
    if(j->live_prev) j->live_prev->live_next=j->live_next; else nq_live_first=j->live_next;
    if(j->live_next) j->live_next->live_prev=j->live_prev; else nq_live_last=j->live_prev;
    pthread_mutex_unlock(&nq_live_mu);
    for(nq_owned *o=j->owned,*next;o;o=next) { next=o->next; if(o->kind==CAP_K_PROG) mtl_prog_unpin((prog_t *)o->data); else if(o->kind==CAP_K_TEX) mtl_tex_unpin(((tex_t *)o->data)->serial); if(!o->in_page) free(o); }
#if DM_ANDROID
    for (nq_page *p=j->pages,*next; p; p=next) { next=p->next; nq_page_retire(p); }
#endif
    free(j->objects.keys); free(j->objects.vals); free(j);
}
// The job owns every snapshot until replay retires it. Only the producer
// touches this scratch index, while holding g_nvn_capture_mu. Reset just the
// per-capture occupancy bytes. Stale pointers outside each occupied prefix
// are never read, even if a previous job has been freed during capture.
#if DM_ANDROID
enum { NQ_CAPTURE_BITS = 9, NQ_CAPTURE_SETS = 1 << NQ_CAPTURE_BITS, NQ_CAPTURE_WAYS = 4 };
typedef struct { uint64_t address; nq_owned *copy; } nq_capture_entry;
_Alignas(64) static nq_capture_entry nq_capture_sets[NQ_CAPTURE_SETS][NQ_CAPTURE_WAYS];
static inline unsigned nq_capture_index(uint64_t address, unsigned kind) {
    // Use high product bits so even page-aligned descriptors spread out.
    return (unsigned)(((address ^ kind) * UINT64_C(0x9e3779b97f4a7c15)) >> (64 - NQ_CAPTURE_BITS));
}
#endif
typedef struct {
    nq_job *job;
#if DM_ANDROID
    uint8_t used[NQ_CAPTURE_SETS];
    nq_node *first_sync, *last_sync;
    uint8_t *sizes;
    unsigned part;
#endif
} nq_capture;
static int nq_snapshot_address(void *ctx,uint64_t *field,uint64_t len,int writable) { (void)ctx;(void)field;(void)len;(void)writable;return 1; }
static int nq_snapshot_object(void *ctx,int kind,uint64_t *field,uint8_t *payload,uint32_t size) {
    (void)payload; (void)size;
    if (!*field || (kind!=CAP_K_PROG && kind!=CAP_K_TEX)) return 1;
    nq_capture *capture = ctx;
    nq_job *j = capture->job;
    uint64_t key[2] = {*field, (unsigned)kind};
    nq_owned *o = NULL;
#if DM_ANDROID
    unsigned set = 0;
    nq_capture_entry *local = NULL;
    if (nq_capture_fast) {
        set = nq_capture_index(*field, (unsigned)kind);
        unsigned used = capture->used[set];
        nq_capture_entry *bucket = nq_capture_sets[set];
        for (unsigned i=0; i<used; ++i) {
            if (bucket[i].address == *field && bucket[i].copy->kind == (unsigned)kind) {
                ++nq_cmd_current.local_hits;
                *field = (uintptr_t)bucket[i].copy->data;
                return 1;
            }
        }
        // Never evict. Once full, the set stays full, so every spilled
        // key always goes through the exact map and can only be pinned once.
        if (used < NQ_CAPTURE_WAYS) local = bucket + used;
        else ++nq_cmd_current.overflow;
    }
    if (!local)
#endif
        o = nvn_hm_get(&j->objects, key);
#if DM_ANDROID
    if (o) ++nq_cmd_current.map_hits;
#endif
    if(!o) {
        size_t bytes=kind==CAP_K_PROG?sizeof(prog_t):sizeof(tex_t); o=nq_owned_alloc(j,bytes); if(!o) die("queue descriptor allocation failed");
        o->kind=kind; o->next=j->owned; j->owned=o;
        if(kind==CAP_K_PROG && o->in_page) memset(o->data,0,bytes);
        if(kind==CAP_K_PROG) mtl_prog_snapshot((prog_t *)o->data,(const prog_t *)(uintptr_t)*field);
        else { memcpy(o->data,(const void *)(uintptr_t)*field,bytes); mtl_tex_pin(((tex_t *)o->data)->serial); }
#if DM_ANDROID
        if (local) {
            *local = (nq_capture_entry){*field, o};
            ++capture->used[set];
            ++nq_cmd_current.local_new;
        } else
#endif
            nvn_hm_put(&j->objects,key,o);
    }
    *field=(uintptr_t)o->data;return 1;
}
static const cap_ops nq_snapshot_ops={nq_snapshot_address,nq_snapshot_object};
typedef struct nq_queue {
    struct nq_queue *next; uint64_t serial, physical, present; int origin, waited;   // waited: an event or sync wait was passed since its last continuation ran (mtl_queue_waited)
    nq_job *first, *last; nq_receipt *tail;
#if DM_ANDROID
    nq_multi_history mapped_history;
    uint64_t checked_issue;  // absence of a pending writer for this mapped head
#endif
} nq_queue;
static pthread_mutex_t nq_mu = PTHREAD_MUTEX_INITIALIZER;
// Only the replay worker can publish a receipt. Waking every client on
// every enqueue, GPU progress notification and completed node just makes
// the clients compete for nq_mu before their receipt can possibly be ready.
static pthread_cond_t nq_cv = PTHREAD_COND_INITIALIZER;   // client receipts
#if DM_ANDROID
#include "receipt_filter.h"
static nq_filter nq_target;
static uint64_t nq_filtered;
// Both client wait paths register with the same mutex as the predicate
// and the broadcast. Count across the atomic unlock/sleep/relock only.
static unsigned nq_clients;
static uint64_t nq_quiet, nq_receipt_ns;
static int nq_prompt;
static uint64_t nq_prompt_end, nq_prompt_head, nq_prompt_seen;
static _Atomic uint64_t nq_fence_ns;
#endif
static void nq_wait_for(uint64_t left, uintptr_t receipt, const sync_t *sync) {   // nq_mu held, predicate checked
#if DM_ANDROID
    nq_target=nq_filter_begin(nq_clients,receipt,(uintptr_t)sync);
    ++nq_clients;
#else
    (void)receipt; (void)sync;
#endif
    if (left==UINT64_MAX) pthread_cond_wait(&nq_cv,&nq_mu);
    else {
        struct timespec ts={(time_t)(left/1000000000ull),(long)(left%1000000000ull)};
        pthread_cond_timedwait_relative_np(&nq_cv,&nq_mu,&ts);
    }
#if DM_ANDROID
    --nq_clients;
    nq_target=(nq_filter){0};
#endif
}
static void nq_wait_client(uint64_t left) { nq_wait_for(left,0,NULL); }
static void nq_wake_clients(const nq_receipt *r) {   // nq_mu held
#if DM_ANDROID
    if (nq_producer && !nq_clients) { ++nq_quiet; return; }
    if (nq_producer && nq_filter_skip(nq_target,nq_clients,(uintptr_t)r)) {
        ++nq_filtered;
        return;
    }
#else
    (void)r;
#endif
    pthread_cond_broadcast(&nq_cv);
}
static pthread_cond_t nq_ready_cv = PTHREAD_COND_INITIALIZER;   // single worker
static pthread_once_t nq_once = PTHREAD_ONCE_INIT;
static nq_queue *nq_queues;
#if DM_ANDROID
// Set once before publishing the worker. Callback state is under nq_mu.
static int nq_handoff;
static nq_node *nq_single_park;
static uint64_t nq_single_published;
static unsigned nq_park_reasons;
static int nq_multi_parked, nq_multi_submit, nq_multi_added;
static uint64_t nq_multi_published;
// Snapshot only the first successful publisher under nq_mu. A later
// callback, even on another CPU thread, must not replace its history.
static nq_client_history nq_multi_history_snapshot;
static int nq_multi_from_gpu;
static int nq_signal_tuned;
static nq_wake_state nq_wake;
static void nq_ready_signal(int progress) {
    unsigned source = progress ? NQ_WAKE_PROGRESS : nq_multi_published ? NQ_WAKE_READY : NQ_WAKE_OTHER;
    if (!nq_multi_parked || nq_wake_note(&nq_wake, source))
        pthread_cond_signal(&nq_ready_cv);
}
// First matching publication or newly runnable queue, under nq_mu. An
// append behind a blocked head cannot make that queue runnable by itself.
static void nq_multi_notify(int submit) {
    if (!nq_multi_parked) return;
    // Keep the first wake for attribution. A later enqueue can invalidate
    // the saved order even when the first notification was a callback.
    if (submit) nq_multi_added=1;
    if (!nq_multi_published) {
        nq_multi_published = now_ns();
        nq_multi_submit = submit;
    }
}
#endif
// Move a consumed turn to the back, including a post-signal bookkeeping turn.
static void nq_rotate(nq_queue *q) {
    if (!q->next) return;
    nq_queue **link=&nq_queues;
    while (*link!=q) link=&(*link)->next;
    *link=q->next;
    nq_queue *tail=nq_queues;
    while (tail->next) tail=tail->next;
    tail->next=q;
    q->next=NULL;
}
static int nq_test_held;   // nvn_queue_test_hold: replay takes no queued work while set (unit tests only)
// The last GPU write of each event word not yet landed: its submission's fence, and for a WRITE signal the value it leaves (exact). A wait the queued value satisfies needs no
// completion: its continuation is encoded after the writer's on the one ordered Metal queue, as the next submission of one NVN queue is, and memory the writer's completion lands
// on the CPU (reports, render-target readbacks) is that same in-flight case. An ADD's result depends on the writes landing before it, so such a wait still waits for them
typedef struct nq_event_write {
    struct nq_event_write *next;
#if DM_ANDROID
    struct nq_event_write *prev, *bucket_next;
#endif
    volatile uint32_t *word;
    uint64_t fence;
    uint32_t value;
    int exact;
} nq_event_write;
static nq_event_write *nq_event_writes;
#if DM_ANDROID
// Under nq_mu. The same active record is indexed by its exact word for
// queue waits and ordered by physical fence for completion. A new write
// to a word replaces its predecessor and must move to the newer fence.
enum { NQ_EVENT_SLOTS=64 };
static int nq_retire;
static nq_event_write *nq_event_tail, *nq_event_free, *nq_buckets[NQ_EVENT_SLOTS];
static unsigned nq_event_spares;
typedef struct { uint64_t fresh, reused, retired, stopped, progress_quiet; } nq_event_counts;
static nq_event_counts nq_events;
static nq_event_write **nq_event_slot(volatile uint32_t *word) {
    uintptr_t x=(uintptr_t)word>>2;
    return &nq_buckets[(x^(x>>8)) & (NQ_EVENT_SLOTS-1)];
}
static void nq_event_detach(nq_event_write *w) {
    if (w->prev) w->prev->next=w->next; else nq_event_writes=w->next;
    if (w->next) w->next->prev=w->prev; else nq_event_tail=w->prev;
}
static void nq_event_order(nq_event_write *w) {
    // Usually a single comparison. Keep the invariant even if a backend
    // hands back an older fence for an empty continuation.
    nq_event_write *p=nq_event_tail;
    while (p && p->fence>w->fence) p=p->prev;
    w->prev=p;
    w->next=p ? p->next : nq_event_writes;
    if (p) p->next=w; else nq_event_writes=w;
    if (w->next) w->next->prev=w; else nq_event_tail=w;
}
static void nq_event_retire(uint64_t done) {
    while (nq_event_writes) {
        nq_event_write *w=nq_event_writes;
        if (w->fence>done) { ++nq_events.stopped; break; }
        nq_event_detach(w);
        nq_event_write **slot=nq_event_slot(w->word);
        while (*slot!=w) slot=&(*slot)->bucket_next;
        *slot=w->bucket_next;
        ++nq_events.retired;
        if (nq_event_spares<NQ_EVENT_SLOTS) {
            w->next=nq_event_free;
            nq_event_free=w;
            ++nq_event_spares;
        } else free(w);
    }
}
#endif
static nq_event_write *nq_event_write_of(volatile uint32_t *word) {
#if DM_ANDROID
    if (nq_retire) {
        nq_event_write *w=*nq_event_slot(word);
        while (w && w->word!=word) w=w->bucket_next;
        return w;
    }
#endif
    nq_event_write *w=nq_event_writes;
    while(w && w->word!=word) w=w->next;
    return w;
}
static uint64_t nq_event_pending(volatile uint32_t *word) {
    nq_event_write *w=nq_event_write_of(word);
    return w ? w->fence : 0;
}
#if DM_ANDROID
// Only nq_event_issued can add a pending write or replace its value.
// A prior miss for the same still-blocked head remains a miss until
// then. Completion only removes entries. Never cache a writer pointer,
// and always reload the actual mapped word on an ordinary scan.
static uint64_t nq_issue;
static nq_event_write *nq_wait_writer(const nq_queue *q, const nq_node *n, int enabled, nq_replay_frame *f) {
    if (!nq_event_writes) return NULL;
    if (enabled && n->waiting && n->mapped_word == (uintptr_t)n->event &&
        q->checked_issue == nq_issue && nq_issue != UINT64_MAX) {
        ++f->lookup_skips;
        return NULL;
    }
    return nq_event_write_of(n->event);
}
#endif
static void nq_event_issued(volatile uint32_t *word,uint64_t fence,unsigned mode,uint32_t value) {
#if DM_ANDROID
    if (nq_issue != UINT64_MAX) ++nq_issue;
#endif
    nq_event_write *w=nq_event_write_of(word);
#if DM_ANDROID
    if (nq_retire) {
        if (w) nq_event_detach(w);
        else {
            if (nq_event_free) {
                w=nq_event_free;
                nq_event_free=w->next;
                --nq_event_spares;
                ++nq_events.reused;
            } else {
                w=malloc(sizeof *w);
                if (!w) die("event ordering allocation failed");
                ++nq_events.fresh;
            }
            w->word=word;
            nq_event_write **slot=nq_event_slot(word);
            w->bucket_next=*slot;
            *slot=w;
        }
        w->fence=fence; w->value=value; w->exact=mode==0;
        nq_event_order(w);
        return;
    }
#endif
    if(!w) { w=calloc(1,sizeof *w); if(!w) die("event ordering allocation failed"); w->word=word; w->next=nq_event_writes; nq_event_writes=w; }
    w->fence=fence; w->value=value; w->exact=mode==0;
}

static nq_receipt *nq_new(void) { nq_receipt *r=calloc(1,sizeof *r); if(!r) die("queue receipt allocation failed"); r->refs=1; return r; }
static void nq_put(nq_receipt *r) { if(r && !--r->refs) free(r); }
static void nq_set_sync(sync_t *s,nq_receipt *r) {
#if DM_ANDROID
    nq_filter_rebind(&nq_target,(uintptr_t)s,(uintptr_t)r);
#endif
    if(s->fenced==3) nq_put((nq_receipt *)(uintptr_t)s->fence);
    r->refs++; s->fence=(uintptr_t)r; s->fenced=3;
}
void nvn_sync_release(sync_t *s) {
    pthread_mutex_lock(&nq_mu);
#if DM_ANDROID
    nq_filter_rebind(&nq_target,(uintptr_t)s,0);
#endif
    if(s->fenced==3) nq_put((nq_receipt *)(uintptr_t)s->fence);
    s->fenced=0; s->fence=0; pthread_mutex_unlock(&nq_mu);
}
static nq_queue *nq_get(queue_t *q) {
    nq_queue *p=nq_queues; while(p && p->serial!=q->serial) p=p->next;
    if(!p) { p=calloc(1,sizeof *p); if(!p) die("queue state allocation failed"); p->serial=q->serial; p->origin=q->origin_ll; p->next=nq_queues; nq_queues=p; }
    return p;
}
static void nq_publish(nq_receipt *r,uint64_t fence) { r->fence=fence; r->encoded=r->published=1; nq_wake_clients(r); }
#if DM_ANDROID
// Only the worker, under nq_mu, after incorporating the finished node's
// physical dependency. No lookahead through another command, wait or
// presentation. Neither a queue turn nor a reference is consumed here.
static void nq_prompt_client(const nq_queue *q, const nq_job *j) {
    if (!nq_prompt || nq_test_held) return;
    const nq_node *head=j->first;
    if (head && head->kind!=NQ_FENCE) return;
    nq_receipt *r=head ? head->receipt : j->receipt;
    if (r->refs<=1 || r->encoded) return;   // private turn / no external holder
    r->fence=q->physical;
    r->encoded=1;
    if (head) ++nq_prompt_head; else ++nq_prompt_end;
    // The worker and queue tail can both own this receipt. Neither is
    // a CPU waiter. Keep it encoded for any client that arrives later.
    if (nq_clients && r->refs > 1u + (q->tail == r)) nq_wake_clients(r);
}
#endif
static int nq_predicate(uint32_t current,unsigned mode,uint32_t target) { return mode==0 ? current==target : (uint32_t)(current-target)<0x80000000u; }
static int nq_sync_encoded(const sync_t *s,uint64_t *fence) {
    if(s->fenced==3) {
        nq_receipt *r=(nq_receipt *)(uintptr_t)s->fence;
        if(!r->encoded) return 0;
#if DM_ANDROID
        if (!r->published) ++nq_prompt_seen;
#endif
        *fence=r->fence; return 1;
    }
    if(!s->fenced) return 0; *fence=s->fence; return 1;
}
#if DM_ANDROID
#include "nvn_latch_spec.h"
// Mapped-latch speculative encoding (nvn_latch_spec.h; DM_NVN_LATCH_SPEC=<ms>, off by default): while every
// queue head is parked on a mapped word, a bounded slice of the continuation behind one latch is encoded and
// its chunk held unsubmitted until the latch releases. The replay's side is gfx_vk.c's dm_latch_spec_* hooks;
// the weak forms here keep a backend without them (the unit test's) encoding whole, unheld. Worker-only state
// apart from the latch word's snapshot, which the slice's walk polls (dm_latch_spec_ready) and a publication
// sets (nq_event_publish).
static unsigned nq_spec_ms;                 // the slice budget, 0 off (read once in nq_worker)
static nq_spec_guard nq_spec_guard_state;
static nq_node *nq_spec_node;               // the chain's final segment, whose slice is held, NULL none
static unsigned nq_spec_waits_left;         // waits the held chain crossed not yet consumed in order (the first latch's included)
static uint64_t nq_spec_since, nq_spec_gen; // the slice's end, and the guest-write generation then
static uint64_t nq_spec_frame_done;         // one slice a frame at most
static uint64_t nq_spec_slices, nq_spec_slice_ns, nq_spec_held_ns, nq_spec_refused, nq_spec_early;
static uint64_t nq_spec_tiny, nq_spec_enqueues;   // tiny chains skipped; runnable jobs queued (nq_enqueue)
static uint64_t nq_spec_heads, nq_spec_prefix;     // heads judged at a matured park; slices capped at a refused op
static unsigned nq_spec_cand_ops_max; static uint64_t nq_spec_cand_bytes_max;   // the largest chain judged
static unsigned nq_spec_seg_ops_max; static uint64_t nq_spec_seg_bytes_max;     // the largest first segment judged (1.9.18's candidate)
static uint64_t nq_spec_stop[NQ_SPEC_STOP_COUNT];  // judged chains by what stopped them (nvn_latch_spec.h)
static uint64_t nq_spec_chains, nq_spec_chain_segs, nq_spec_chain_waits;   // slices spanning segments, and their totals
static unsigned nq_spec_chain_segs_max;
static unsigned nq_spec_judged_segs_max, nq_spec_judged_waits_max;   // the largest chain judged (1.9.20)
static uint64_t nq_spec_judged_multi, nq_spec_judged_job_cross;      // judged chains spanning segments / a job boundary
static uint64_t nq_spec_job_chains, nq_spec_chain_jobs;              // slices spanning a job boundary, and their job totals
static unsigned nq_spec_chain_jobs_max;
static uint64_t nq_spec_refused_op[NQ_SPEC_REFUSED_COUNT];           // judged chains by the refused op that stopped them
static unsigned nq_spec_refused_rest_ops_max; static uint64_t nq_spec_refused_rest_bytes_max;   // work behind that op
// Why a chain that reached a boundary stopped there (1.9.20), splitting stop_job_end: end_null is a
// segment with nothing after it and no next job; end_event_noncmd is a run of event waits leading to
// something that is not commands; the rest name the next job's shape or why it was not crossed.
enum nq_spec_end_reason {
    NQ_SPEC_END_NONE = 0,
    NQ_SPEC_END_NULL,
    NQ_SPEC_END_EVENT_NONCMD,
    NQ_SPEC_END_AT_PRESENT,
    NQ_SPEC_END_NEXT_PRESENT,
    NQ_SPEC_END_NEXT_FENCE,
    NQ_SPEC_END_NEXT_SYNC,
    NQ_SPEC_END_NEXT_EMPTY,
    NQ_SPEC_END_NEXT_FRAME,
    NQ_SPEC_END_RECEIPT_REFS,
    NQ_SPEC_END_SPEC_STATE,
    NQ_SPEC_END_WAITS,
    NQ_SPEC_END_REASON_COUNT
};
static uint64_t nq_spec_end_reason[NQ_SPEC_END_REASON_COUNT];
// The next job a judged chain met at a boundary (1.9.20): its first commands segment's size where it
// has one (directly or behind event waits), and how often each shape appeared.
static uint64_t nq_spec_next_none, nq_spec_next_commands, nq_spec_next_event_commands;
static uint64_t nq_spec_next_present, nq_spec_next_fence, nq_spec_next_sync, nq_spec_next_other;
static unsigned nq_spec_next_ops_max; static uint64_t nq_spec_next_bytes_max;
static nq_job *nq_spec_deferred;       // crossed jobs awaiting the chain's final commit (below)
static nq_node *nq_spec_deferred_final; // that final segment; its commit retires them
// One judged chain (1.9.20): the segments a slice would encode in order, each segment's job and clean
// op cap, every event wait crossed to reach it (waits[], with seg_waits[k] the count crossed before
// segment k, the parked head's run included), and what stopped the walk.
typedef struct {
    nq_node *seg[NQ_SPEC_MAX_SEGS], *waits[NQ_SPEC_MAX_WAITS];
    nq_job *job[NQ_SPEC_MAX_SEGS];
    unsigned cap[NQ_SPEC_MAX_SEGS], seg_waits[NQ_SPEC_MAX_SEGS];
    unsigned nseg, nwait, njob, ops, seg_ops;
    size_t bytes, seg_bytes;
    int stop, end_reason, refused_op;
    unsigned refused_rest_ops; size_t refused_rest_bytes;
    int crossed_job;
} nq_spec_chain;
// The first commands segment of a job, behind any event waits: its clean-run size, for the next-job
// counters. Nothing is marked; a segment a slice already took still counts as the shape met.
static void nq_spec_next_note(nq_job *next) {
    if (!next) { ++nq_spec_next_none; return; }
    nq_node *n = next->first;
    unsigned waits = 0;
    while (n && n->kind == NQ_EVENT) { ++waits; n = n->next; }
    if (!n || n->kind != NQ_COMMANDS) {
        if (next->first && next->first->kind == NQ_PRESENT) ++nq_spec_next_present;
        else if (next->first && next->first->kind == NQ_FENCE) ++nq_spec_next_fence;
        else if (next->first && next->first->kind == NQ_SYNC) ++nq_spec_next_sync;
        else ++nq_spec_next_other;
        return;
    }
    if (waits) ++nq_spec_next_event_commands; else ++nq_spec_next_commands;
    unsigned ops; size_t bytes; int ended, refused;
    nq_spec_scan_run(n->bytes, n->length, NQ_SPEC_MAX_OPS, &ops, &bytes, &ended, &refused);
    if (ops > nq_spec_next_ops_max) nq_spec_next_ops_max = ops;
    if (bytes > nq_spec_next_bytes_max) nq_spec_next_bytes_max = bytes;
}
// Walk from a parked head: its run of event waits, then consecutive commands segments, crossing
// further wait runs and -- same queue, same frame, private receipt, no present/fence/sync at the
// boundary -- job boundaries (nvn_latch_spec.h). Stops before a refused op, a fence or sync node, a
// present, a segment or wait a slice already took, and the caps. nq_mu held; nothing is marked.
static void nq_spec_chain_walk(nq_queue *q, nq_job *job, nq_node *ev, nq_spec_chain *c) {
    (void)q;
    *c = (nq_spec_chain){.stop = NQ_SPEC_STOP_JOB_END, .refused_op = -1};
    nq_node *n = ev;
    while (n && n->kind == NQ_EVENT) {
        if (n->spec_state == 1 || n->spec_state == 3 || c->nwait >= NQ_SPEC_MAX_WAITS) {
            c->end_reason = c->nwait >= NQ_SPEC_MAX_WAITS ? NQ_SPEC_END_WAITS : NQ_SPEC_END_SPEC_STATE;
            return;
        }
        c->waits[c->nwait++] = n;
        n = n->next;
    }
    if (!n || n->kind != NQ_COMMANDS) { c->end_reason = NQ_SPEC_END_EVENT_NONCMD; return; }
    for (;;) {
        if (n->spec_state == 1 || n->spec_state == 3) { c->end_reason = NQ_SPEC_END_SPEC_STATE; return; }
        unsigned ops; size_t bytes; int ended, refused;
        unsigned room = NQ_SPEC_MAX_OPS - c->ops;
        int ok = nq_spec_scan_run(n->bytes, n->length, room, &ops, &bytes, &ended, &refused);
        c->seg[c->nseg] = n; c->job[c->nseg] = job; c->cap[c->nseg] = ops;
        c->seg_waits[c->nseg] = c->nwait; c->nseg++;
        if (c->nseg == 1) { c->seg_ops = ops; c->seg_bytes = bytes; c->njob = 1; }
        else if (job != c->job[c->nseg - 2]) c->njob++;
        c->ops += ops; c->bytes += bytes;
        if (!ok) { c->stop = NQ_SPEC_STOP_BROKEN; return; }
        if (refused >= 0) {
            c->stop = nq_spec_stop_of_op(refused);
            c->refused_op = refused;
            // The work behind the refused op, counted only: where its record ends is the clean
            // run's end plus its own size.
            op_hdr h; memcpy(&h, n->bytes + bytes, sizeof h);
            nq_spec_scan_rest(n->bytes, n->length, bytes + h.size, NQ_SPEC_MAX_OPS,
                              &c->refused_rest_ops, &c->refused_rest_bytes);
            return;
        }
        if (!ended) { c->stop = NQ_SPEC_STOP_CAP; return; }   // ran to the op cap
        // The segment ended clean. What follows it, in this job or the next?
        nq_node *next = n->next;
        unsigned waits = 0;
        while (next && next->kind == NQ_EVENT) { ++waits; next = next->next; }
        if (next) {
            if (next->kind == NQ_FENCE || next->kind == NQ_SYNC) {
                if (waits) c->end_reason = NQ_SPEC_END_EVENT_NONCMD;
                c->stop = next->kind == NQ_FENCE ? NQ_SPEC_STOP_FENCE : NQ_SPEC_STOP_SYNC;
                return;
            }
            if (next->kind != NQ_COMMANDS) {
                c->end_reason = waits ? NQ_SPEC_END_EVENT_NONCMD : NQ_SPEC_END_AT_PRESENT;
                return;
            }
            if (c->nseg >= NQ_SPEC_MAX_SEGS) { c->stop = NQ_SPEC_STOP_SEGS; return; }
            if (c->nwait + waits > NQ_SPEC_MAX_WAITS) { c->end_reason = NQ_SPEC_END_WAITS; return; }
            nq_node *w = n->next;
            for (unsigned i = 0; i < waits; i++, w = w->next) {
                if (w->spec_state == 1 || w->spec_state == 3) { c->end_reason = NQ_SPEC_END_SPEC_STATE; return; }
                c->waits[c->nwait++] = w;
            }
            n = next;
            continue;
        }
        // The job's end. The next job is the chain's to take only on the terms in the header.
        nq_job *next_job = job->next;
        nq_spec_next_note(next_job);
        if (!next_job) { c->end_reason = waits ? NQ_SPEC_END_EVENT_NONCMD : NQ_SPEC_END_NULL; return; }
        if (next_job->frame != job->frame) { c->end_reason = NQ_SPEC_END_NEXT_FRAME; return; }
        if (!job->receipt || job->receipt->refs != 1) { c->end_reason = NQ_SPEC_END_RECEIPT_REFS; return; }
        nq_node *first = next_job->first;
        unsigned next_waits = 0;
        while (first && first->kind == NQ_EVENT) { ++next_waits; first = first->next; }
        if (!first || first->kind != NQ_COMMANDS) {
            c->end_reason = !next_job->first ? NQ_SPEC_END_NEXT_EMPTY
                : next_job->first->kind == NQ_PRESENT ? NQ_SPEC_END_NEXT_PRESENT
                : next_job->first->kind == NQ_FENCE ? NQ_SPEC_END_NEXT_FENCE
                : next_job->first->kind == NQ_SYNC ? NQ_SPEC_END_NEXT_SYNC
                : NQ_SPEC_END_EVENT_NONCMD;
            return;
        }
        if (c->nseg >= NQ_SPEC_MAX_SEGS) { c->stop = NQ_SPEC_STOP_SEGS; return; }
        if (c->nwait + waits + next_waits > NQ_SPEC_MAX_WAITS) { c->end_reason = NQ_SPEC_END_WAITS; return; }
        nq_node *w = n->next;
        for (unsigned i = 0; i < waits; i++, w = w->next) {
            if (w->spec_state == 1 || w->spec_state == 3) { c->end_reason = NQ_SPEC_END_SPEC_STATE; return; }
            c->waits[c->nwait++] = w;
        }
        w = next_job->first;
        for (unsigned i = 0; i < next_waits; i++, w = w->next) {
            if (w->spec_state == 1 || w->spec_state == 3) { c->end_reason = NQ_SPEC_END_SPEC_STATE; return; }
            c->waits[c->nwait++] = w;
        }
        c->crossed_job = 1;
        job = next_job;
        n = first;
    }
}
static nq_spec_park nq_spec_park_state;            // the park episode's quiet timer (nvn_latch_spec.h)
static int nq_spec_overran;                       // the held slice overran its budget (noted at its finish)
static _Atomic uintptr_t nq_spec_word;
static _Atomic unsigned nq_spec_mode, nq_spec_value;
static _Atomic int nq_spec_released;
int dm_latch_spec_ready(void) {   // the slice's walk: stop as soon as the latch it waits on has released
    uintptr_t w = atomic_load_explicit(&nq_spec_word, memory_order_acquire);
    if (!w || atomic_load_explicit(&nq_spec_released, memory_order_acquire)) return 1;
    return nq_predicate(atomic_load_explicit((_Atomic uint32_t *)w, memory_order_acquire),
                        atomic_load_explicit(&nq_spec_mode, memory_order_relaxed),
                        atomic_load_explicit(&nq_spec_value, memory_order_relaxed));
}
__attribute__((weak)) void dm_latch_spec_hold(int on) { (void)on; }
// A backend without the slice hooks (the unit test's): encodes what it is given whole, but still reports
// where a slice capped at max_ops would resume (NULL when the end is inside the cap), so the queue's
// prefix resume is exercised there too. The real backend (gfx_vk.c) stops at the cap itself.
__attribute__((weak)) const uint8_t *dm_latch_spec_exec(const uint8_t *p, uint64_t budget_ns, unsigned max_ops) {
    (void)budget_ns;
    const uint8_t *resume = NULL;
    const uint8_t *at = p;
    for (unsigned i = 0; i < max_ops; i++) {
        op_hdr h; memcpy(&h, at, sizeof h);
        if (h.op == OP_END) break;
        at += h.size;
        if (i + 1 == max_ops) resume = at;
    }
    if (resume) { op_hdr h; memcpy(&h, resume, sizeof h); if (h.op == OP_END) resume = NULL; }
    mtl_exec(p);
    return resume;
}
__attribute__((weak)) void dm_latch_spec_pause(void) {}    // the slice ends: the backend lock goes back
__attribute__((weak)) void dm_latch_spec_resume(void) {}   // the continuation resumes under it again
__attribute__((weak)) void dm_latch_spec_release(void) { dm_latch_spec_hold(0); }   // the latch released: the held chunk goes to the GPU
__attribute__((weak)) int dm_latch_spec_violated(void) { return 0; }   // how the replay ended the hold (nq_spec_end), 0 none
__attribute__((weak)) uint64_t nvn_dirty_now(void) { return 0; }   // nvn_dirty.c's guest-write generation
// The held slice is over: release its chunk and feed the guard, once, with how it ended. Worker only, nq_mu
// not held (the release takes the backend lock). end is the queue's reason (other work, a present, clean);
// the replay's own reason, when it has one, is the truer one and wins: a commit or an external read over the
// held chunk is hard, an internal submit wait soft (nvn_latch_spec.h). A soft trip pauses slices for the
// cooldown and says so once; a hard end disables the experiment for the session.
static void nq_spec_finish(int end) {
    if (!nq_spec_node) return;
    uint64_t held = now_ns() - nq_spec_since;
    int guest_wrote = nvn_dirty_now() != nq_spec_gen;
    int violated = dm_latch_spec_violated();
    if (violated) end = violated;
    dm_latch_spec_release();
    nq_spec_held_ns += held;
    unsigned trips = nq_spec_guard_state.soft_trips;
    int was_off = nq_spec_guard_state.off;
    nq_spec_guard_note(&nq_spec_guard_state, end, guest_wrote, held > NQ_SPEC_LONG_NS, nq_spec_overran, now_ns());
    nq_spec_overran = 0;
    if (nq_spec_guard_state.off && !was_off)
        LOG("[RED] [nvn] DM_NVN_LATCH_SPEC off for this session: %s over a held slice (slices %llu, other-work %u, present %u, submit-wait %u, commit %u, external-read %u, guest-write parks %u, long %u, overruns %u)",
            nq_spec_end_name(end), (unsigned long long)nq_spec_slices,
            nq_spec_guard_state.forced_other, nq_spec_guard_state.forced_present,
            nq_spec_guard_state.submit_waits, nq_spec_guard_state.hard_commit,
            nq_spec_guard_state.hard_external, nq_spec_guard_state.guest_writes,
            nq_spec_guard_state.long_total, nq_spec_guard_state.overrun_total);
    else if (nq_spec_guard_state.soft_trips != trips)
        LOG("[nvn] DM_NVN_LATCH_SPEC cooling down for %llu ms after soft ends (last %s; slices %llu, other-work %u, present %u, submit-wait %u, long %u, overruns %u), then it retries",
            (unsigned long long)(NQ_SPEC_COOLDOWN_NS / 1000000ull), nq_spec_end_name(end),
            (unsigned long long)nq_spec_slices, nq_spec_guard_state.forced_other,
            nq_spec_guard_state.forced_present, nq_spec_guard_state.submit_waits,
            nq_spec_guard_state.long_total, nq_spec_guard_state.overrun_total);
    nq_spec_node = NULL;
    nq_spec_waits_left = 0;
    nq_spec_park_reset(&nq_spec_park_state);
    atomic_store_explicit(&nq_spec_word, 0, memory_order_release);
}
// Under nq_mu, only after verifying that the saved replay order still
// covers every nonempty queue. A plain store can satisfy a head before
// the first latched one. Always reload its word with acquire semantics.
static unsigned nq_watch_ready(nq_queue *const *watch, unsigned count) {
    for (unsigned i=0; i<count; ++i) {
        const nq_node *n=watch[i]->first->first;
        if (!n->event || nq_predicate(atomic_load_explicit((_Atomic uint32_t *)n->event,
                memory_order_acquire),n->mode,n->value)) return i;
    }
    return count;
}
// A trained multi-queue park has no runnable work. Under nq_mu, only the
// parked worker could dequeue a head or issue another GPU writer. A progress
// callback may still expose a plain store: check each actual word, never just
// its callback history. Bail out on any uncertainty or a long queue list.
// This is only a wake filter. Replay alone consumes waits and orders fences.
static int nq_still_mapped(const nq_queue *q) {
    unsigned heads=0, seen=0;
    for (; q; q=q->next) {
        if (++seen>8) return 0;
        if (!q->first) continue;
        const nq_node *n=q->first->first;
        if (!n || n->kind!=NQ_EVENT || !n->waiting || !n->event ||
            n->mapped_word!=(uintptr_t)n->event || q->checked_issue!=nq_issue ||
            nq_issue==UINT64_MAX) return 0;
        uint32_t word=atomic_load_explicit((_Atomic uint32_t *)n->event,memory_order_acquire);
        if (nq_predicate(word,n->mode,n->value)) return 0;
        ++heads;
    }
    return heads>1;
}
static int nq_quiet_progress(void) {
    return nq_check_progress && nq_multi_parked && nq_wake.trained && !nq_wake.first &&
           !nq_multi_published && nq_still_mapped(nq_queues);
}
#endif
void nvn_queue_gpu_progress(void) {
    pthread_mutex_lock(&nq_mu); uint64_t done=mtl_completed_fence(); nq_event_write **p=&nq_event_writes;
#if DM_ANDROID
    if (nq_retire) nq_event_retire(done);
    else
#endif
    while(*p) { nq_event_write *w=*p; if(w->fence<=done) { *p=w->next; free(w); } else p=&w->next; }
    // Never silence an eligible plain write or a mixed/GPU wait. Keep the
    // bounded timed rescan even when this particular notification is quiet.
#if DM_ANDROID
    if (nq_quiet_progress()) ++nq_events.progress_quiet;
    else if (!nq_handoff || (nq_park_reasons & (NQ_WAIT_MAPPED | NQ_WAIT_GPU_EVENT)))
        nq_ready_signal(1);
#else
    pthread_cond_signal(&nq_ready_cv);
#endif
    pthread_mutex_unlock(&nq_mu);
}
static void nq_event_publish(volatile uint32_t *word,unsigned mode,uint32_t value,uint64_t gpu_fence) {
    pthread_mutex_lock(&nq_mu);
    if(mode==1) atomic_fetch_add_explicit((_Atomic uint32_t *)word,value,memory_order_release);
    else atomic_store_explicit((_Atomic uint32_t *)word,value,memory_order_release);
    atomic_thread_fence(memory_order_seq_cst);
    // Latch waits already reached: a subsequent signal must not erase a release.
    for(nq_queue *q=nq_queues;q;q=q->next) if(q->first && q->first->first) {
        nq_node *n=q->first->first;
        if(n->kind==NQ_EVENT && n->waiting && n->event==word && (gpu_fence ? gpu_fence>=n->event_predecessor : nq_event_pending(word)<=mtl_completed_fence()) && nq_predicate(atomic_load_explicit((_Atomic uint32_t *)word,memory_order_acquire),n->mode,n->value)) {
            n->event=NULL;
            n->wait_fence=gpu_fence;
#if DM_ANDROID
            if (n == nq_single_park) nq_single_published=now_ns();
            if (nq_multi_parked && !nq_multi_published) {
                nq_multi_from_gpu=gpu_fence!=0;
                if (!nq_multi_from_gpu) nq_multi_history_snapshot=*nq_signal_thread();
            }
            nq_multi_notify(0);
            if ((uintptr_t)word == atomic_load_explicit(&nq_spec_word, memory_order_relaxed))
                atomic_store_explicit(&nq_spec_released, 1, memory_order_release);
#endif
        }
    }
#if DM_ANDROID
    if (!nq_handoff || (nq_park_reasons & (NQ_WAIT_MAPPED | NQ_WAIT_GPU_EVENT)))
        nq_ready_signal(0);
#else
    pthread_cond_signal(&nq_ready_cv);
#endif
    pthread_mutex_unlock(&nq_mu);
}
void nvn_event_publish(volatile uint32_t *word,unsigned mode,uint32_t value) { nq_event_publish(word,mode,value,0); }
void nvn_event_publish_gpu(volatile uint32_t *word,unsigned mode,uint32_t value,uint64_t fence) { nq_event_publish(word,mode,value,fence); }
static void nq_snapshot_sync(nq_node *n,const sync_t *s) {
    n->wait_kind=s->fenced; n->wait_fence=s->fence;
    if(s->fenced==3) { n->receipt=(nq_receipt *)(uintptr_t)s->fence; n->receipt->refs++; }
}
#if DM_ANDROID
#include "nvn_submit_stats.h"

static void nq_replay_detail(const char *kind, const nq_replay_peak *d) {
    const nq_phase_cost *p = &d->phases;
    LOG("[perf] replay_peak queued_frame=%llu kind=%s interval_ms=%.3f age_ms=%.3f "
        "packets=%llu cmd_cpu_ms=%.3f enter_ms=%.3f begin_ms=%.3f poll_ms=%.3f exec_ms=%.3f "
        "commit_ms=%.3f present_ms=%.3f pace_ms=%.3f empty_ms=%.3f blocked_ms=%.3f "
        "feed_ms=%.3f latch_ms=%.3f",
        (unsigned long long)d->queued_frame, kind, d->interval*1e-6, d->age*1e-6,
        (unsigned long long)p->packets, d->cmd_cpu*1e-6, p->enter*1e-6, p->begin*1e-6,
        p->poll*1e-6, p->execute*1e-6, p->commit*1e-6, d->present*1e-6,
        d->pace*1e-6, d->empty*1e-6, d->blocked*1e-6, d->feed*1e-6, d->latch*1e-6);
}
static void nq_replay_log(uint64_t frame, const nq_replay_window *w) {
    const nq_replay_frame *s = &w->sum;
    double ms = w->samples ? 1e-6 / w->samples : 0;
    const nq_phase_cost *p = &s->phases;
    LOG("[perf] replay_phases frame=%llu packets=%llu inline_packets=%llu enter_ms=%.3f begin_ms=%.3f "
        "poll_ms=%.3f exec_ms=%.3f commit_ms=%.3f oldest_frame=%llu oldest_ms=%.3f",
        (unsigned long long)frame, (unsigned long long)p->packets, (unsigned long long)p->in_node,
        p->enter*ms, p->begin*ms, p->poll*ms, p->execute*ms, p->commit*ms,
        (unsigned long long)w->oldest_frame, w->queue_peak*1e-6);
    if (w->peak.interval) nq_replay_detail("window", &w->peak);
    LOG("[perf] replay_window frame=%llu samples=%u missed=%u interval_ms=%.3f "
        "cmd_cpu_ms=%.3f cmd_offcpu_ms=%.3f present_cpu_ms=%.3f present_offcpu_ms=%.3f "
        "pace_ms=%.3f pace_cpu_ms=%.3f empty_ms=%.3f blocked_ms=%.3f queue_age_ms=%.3f queue_peak_ms=%.3f "
        "mapped_ms=%.3f gpu_event_ms=%.3f receipt_ms=%.3f mixed_ms=%.3f poll_timeouts=%llu",
        (unsigned long long)frame, w->samples, w->missed, w->elapsed*ms,
        s->commands_cpu*ms, nq_offcpu(s->commands, s->commands_cpu)*ms,
        s->present_cpu*ms, nq_offcpu(s->present, s->present_cpu)*ms,
        s->pace*ms, s->pace_cpu*ms, s->empty*ms, s->blocked*ms,
        w->queue_age*ms, w->queue_peak*1e-6, s->mapped*ms, s->gpu_event*ms,
        s->receipt*ms, s->mixed*ms, (unsigned long long)s->poll_timeouts);
    LOG("[perf] mapped_wake frame=%llu progress_wakes=%llu extra_wakes=%llu "
        "filtered_signals=%llu merged_signals=%llu lookup_skips=%llu",
        (unsigned long long)frame, (unsigned long long)s->progress_wakes, (unsigned long long)s->extra_wakes,
        (unsigned long long)s->filtered_signals, (unsigned long long)s->merged_signals,
        (unsigned long long)s->lookup_skips);
    LOG("[perf] mapped_events frame=%llu mapped_api=%llu mapped_gpu=%llu mapped_ordered=%llu "
        "mapped_scan=%llu mapped_scan_timeout=%llu mapped_fast=%llu mapped_relaxed=%llu",
        (unsigned long long)frame, (unsigned long long)s->mapped_api,
        (unsigned long long)s->mapped_gpu, (unsigned long long)s->mapped_ordered,
        (unsigned long long)s->mapped_scan, (unsigned long long)s->mapped_scan_timeout,
        (unsigned long long)s->mapped_fast, (unsigned long long)s->mapped_relaxed);
    LOG("[perf] event_handoff frame=%llu signal_turns_saved=%llu api_park_ms=%.3f gpu_park_ms=%.3f "
        "ordered_park_ms=%.3f scan_park_ms=%.3f wake_count=%llu wake_us=%.1f",
        (unsigned long long)frame, (unsigned long long)s->turns_saved,
        s->mapped_api_ns*ms, s->mapped_gpu_ns*ms, s->mapped_ordered_ns*ms, s->mapped_scan_ns*ms,
        (unsigned long long)s->wake_count, s->wake_count ? s->wake_ns*1e-3/s->wake_count : 0.0);
    LOG("[perf] mapped_multi frame=%llu multi_ms=%.3f multi_parks=%llu multi_heads=%llu "
        "multi_timeouts=%llu multi_relaxed=%llu multi_wakes=%llu multi_submits=%llu multi_wake_us=%.1f "
        "multi_rechecks=%llu multi_hits=%llu multi_direct=%llu feed_ms=%.3f latch_ms=%.3f notified_polls=%llu",
        (unsigned long long)frame, s->multi_ns*ms, (unsigned long long)s->multi_parks,
        (unsigned long long)s->multi_heads, (unsigned long long)s->multi_timeouts,
        (unsigned long long)s->multi_relaxed, (unsigned long long)s->multi_wakes,
        (unsigned long long)s->multi_submits, s->multi_wakes ? s->multi_wake_ns*1e-3/s->multi_wakes : 0.0,
        (unsigned long long)s->multi_rechecks, (unsigned long long)s->multi_hits,
        (unsigned long long)s->multi_direct, s->multi_feed_ns*ms, s->multi_latch_ns*ms,
        (unsigned long long)s->multi_notified);
    const nq_signal_cost *sig=&s->signal;
    LOG("[perf] lab_sync frame=%llu tuned=%d api=%llu gpu=%llu api_lead_ms=%.3f gpu_lead_ms=%.3f "
        "publisher_receipt_ms=%.3f publisher_fence_ms=%.3f publisher_acquire_ms=%.3f "
        "long_parks=%llu long_timeouts=%llu long_scans=%llu",
        (unsigned long long)frame,nq_signal_tuned,(unsigned long long)sig->api,
        (unsigned long long)sig->callback,sig->api_ns*ms,sig->callback_ns*ms,
        sig->receipt*ms,sig->fence*ms,sig->acquire*ms,(unsigned long long)sig->relaxed,
        (unsigned long long)sig->expired,(unsigned long long)sig->scanned);
    if (nq_spec_ms) LOG("[perf] latch_spec frame=%llu budget_ms=%u off=%d cooldown=%d slices=%llu slice_ms=%.3f held_ms=%.3f "
        "early=%llu refused=%llu tiny=%llu heads=%llu prefix=%llu cand_ops_max=%u cand_bytes_max=%llu "
        "seg_ops_max=%u seg_bytes_max=%llu chains=%llu chain_segs=%llu chain_segs_max=%u chain_waits=%llu "
        "stop_job_end=%llu stop_signal=%llu stop_update=%llu stop_copy=%llu stop_other_op=%llu "
        "stop_broken=%llu stop_fence=%llu stop_sync=%llu stop_cap=%llu stop_segs=%llu "
        "judged_segs_max=%u judged_waits_max=%u judged_multi=%llu judged_job_cross=%llu "
        "job_chains=%llu chain_jobs=%llu chain_jobs_max=%u "
        "end_null=%llu end_event_noncmd=%llu end_present=%llu end_next_present=%llu "
        "end_next_fence=%llu end_next_sync=%llu end_next_empty=%llu end_next_frame=%llu "
        "end_receipt_refs=%llu end_spec_state=%llu end_waits=%llu "
        "refused_signal=%llu refused_update=%llu refused_copy=%llu refused_clear=%llu "
        "refused_report=%llu refused_reset=%llu refused_render_cond=%llu refused_dlss=%llu "
        "refused_fence_sync=%llu refused_wait=%llu refused_nested=%llu refused_other=%llu "
        "refused_rest_ops_max=%u refused_rest_bytes_max=%llu "
        "next_none=%llu next_commands=%llu next_event_commands=%llu next_present=%llu "
        "next_fence=%llu next_sync=%llu next_other=%llu next_ops_max=%u next_bytes_max=%llu "
        "forced_other=%u forced_present=%u submit_waits=%u hard_commit=%u "
        "hard_external=%u guest_write_parks=%u long=%u overruns=%u clean=%u soft_trips=%u (cumulative)",
        (unsigned long long)frame, nq_spec_ms, nq_spec_guard_state.off,
        !nq_spec_guard_ready(&nq_spec_guard_state, now_ns()) && !nq_spec_guard_state.off,
        (unsigned long long)nq_spec_slices, nq_spec_slices ? nq_spec_slice_ns*1e-6/nq_spec_slices : 0.0,
        nq_spec_slices ? nq_spec_held_ns*1e-6/nq_spec_slices : 0.0,
        (unsigned long long)nq_spec_early, (unsigned long long)nq_spec_refused,
        (unsigned long long)nq_spec_tiny, (unsigned long long)nq_spec_heads,
        (unsigned long long)nq_spec_prefix, nq_spec_cand_ops_max,
        (unsigned long long)nq_spec_cand_bytes_max, nq_spec_seg_ops_max,
        (unsigned long long)nq_spec_seg_bytes_max, (unsigned long long)nq_spec_chains,
        (unsigned long long)nq_spec_chain_segs, nq_spec_chain_segs_max,
        (unsigned long long)nq_spec_chain_waits,
        (unsigned long long)nq_spec_stop[NQ_SPEC_STOP_JOB_END],
        (unsigned long long)nq_spec_stop[NQ_SPEC_STOP_SIGNAL],
        (unsigned long long)nq_spec_stop[NQ_SPEC_STOP_UPDATE],
        (unsigned long long)nq_spec_stop[NQ_SPEC_STOP_COPY],
        (unsigned long long)nq_spec_stop[NQ_SPEC_STOP_OTHER_OP],
        (unsigned long long)nq_spec_stop[NQ_SPEC_STOP_BROKEN],
        (unsigned long long)nq_spec_stop[NQ_SPEC_STOP_FENCE],
        (unsigned long long)nq_spec_stop[NQ_SPEC_STOP_SYNC],
        (unsigned long long)nq_spec_stop[NQ_SPEC_STOP_CAP],
        (unsigned long long)nq_spec_stop[NQ_SPEC_STOP_SEGS],
        nq_spec_judged_segs_max, nq_spec_judged_waits_max,
        (unsigned long long)nq_spec_judged_multi, (unsigned long long)nq_spec_judged_job_cross,
        (unsigned long long)nq_spec_job_chains, (unsigned long long)nq_spec_chain_jobs,
        nq_spec_chain_jobs_max,
        (unsigned long long)nq_spec_end_reason[NQ_SPEC_END_NULL],
        (unsigned long long)nq_spec_end_reason[NQ_SPEC_END_EVENT_NONCMD],
        (unsigned long long)nq_spec_end_reason[NQ_SPEC_END_AT_PRESENT],
        (unsigned long long)nq_spec_end_reason[NQ_SPEC_END_NEXT_PRESENT],
        (unsigned long long)nq_spec_end_reason[NQ_SPEC_END_NEXT_FENCE],
        (unsigned long long)nq_spec_end_reason[NQ_SPEC_END_NEXT_SYNC],
        (unsigned long long)nq_spec_end_reason[NQ_SPEC_END_NEXT_EMPTY],
        (unsigned long long)nq_spec_end_reason[NQ_SPEC_END_NEXT_FRAME],
        (unsigned long long)nq_spec_end_reason[NQ_SPEC_END_RECEIPT_REFS],
        (unsigned long long)nq_spec_end_reason[NQ_SPEC_END_SPEC_STATE],
        (unsigned long long)nq_spec_end_reason[NQ_SPEC_END_WAITS],
        (unsigned long long)nq_spec_refused_op[NQ_SPEC_REFUSED_SIGNAL],
        (unsigned long long)nq_spec_refused_op[NQ_SPEC_REFUSED_UPDATE],
        (unsigned long long)nq_spec_refused_op[NQ_SPEC_REFUSED_COPY],
        (unsigned long long)nq_spec_refused_op[NQ_SPEC_REFUSED_CLEAR],
        (unsigned long long)nq_spec_refused_op[NQ_SPEC_REFUSED_REPORT],
        (unsigned long long)nq_spec_refused_op[NQ_SPEC_REFUSED_RESET],
        (unsigned long long)nq_spec_refused_op[NQ_SPEC_REFUSED_RENDER_COND],
        (unsigned long long)nq_spec_refused_op[NQ_SPEC_REFUSED_DLSS],
        (unsigned long long)nq_spec_refused_op[NQ_SPEC_REFUSED_FENCE_SYNC],
        (unsigned long long)nq_spec_refused_op[NQ_SPEC_REFUSED_WAIT],
        (unsigned long long)nq_spec_refused_op[NQ_SPEC_REFUSED_NESTED],
        (unsigned long long)nq_spec_refused_op[NQ_SPEC_REFUSED_OTHER],
        nq_spec_refused_rest_ops_max, (unsigned long long)nq_spec_refused_rest_bytes_max,
        (unsigned long long)nq_spec_next_none, (unsigned long long)nq_spec_next_commands,
        (unsigned long long)nq_spec_next_event_commands, (unsigned long long)nq_spec_next_present,
        (unsigned long long)nq_spec_next_fence, (unsigned long long)nq_spec_next_sync,
        (unsigned long long)nq_spec_next_other, nq_spec_next_ops_max,
        (unsigned long long)nq_spec_next_bytes_max,
        nq_spec_guard_state.forced_other,
        nq_spec_guard_state.forced_present, nq_spec_guard_state.submit_waits,
        nq_spec_guard_state.hard_commit, nq_spec_guard_state.hard_external,
        nq_spec_guard_state.guest_writes, nq_spec_guard_state.long_total,
        nq_spec_guard_state.overrun_total, nq_spec_guard_state.clean, nq_spec_guard_state.soft_trips);
}
#endif
typedef struct { uint64_t wall, cpu, instr, cycles, sys; } nq_cost;
static nq_cost nq_cost_begin(void) {
    nq_cost c={.wall=now_ns(),.cpu=clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID)};
#if !DM_ANDROID
    // Android's thread_selfcounts is a stub. Its thread_info reports zero
    // system time, after reading the very CPU clock we just sampled.
    c.sys=thr_sys_ns();
    thr_counts(&c.instr,&c.cycles);
#endif
    return c;
}
static nq_cost nq_cost_end(nq_cost c) {
    uint64_t dw=now_ns()-c.wall, dc=clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID)-c.cpu;
    atomic_fetch_add(&g_nvn_ns,dw); atomic_fetch_add(&g_sub_wall_ns,dw); atomic_fetch_add(&g_cum_sub_wall_ns,dw);
    atomic_fetch_add(&g_sub_cpu_ns,dc); atomic_fetch_add(&g_cum_sub_cpu_ns,dc);
#if !DM_ANDROID
    uint64_t ins, cyc; thr_counts(&ins,&cyc);
    atomic_fetch_add(&g_sub_instr,ins-c.instr); atomic_fetch_add(&g_cum_sub_instr,ins-c.instr);
    atomic_fetch_add(&g_cum_sub_cyc,cyc-c.cycles); atomic_fetch_add(&g_cum_sub_sys_ns,thr_sys_ns()-c.sys);
#endif
    return (nq_cost){.wall=dw,.cpu=dc};
}
// Ocarina Native: how long the replay waited for queued work before its next continuation, and for what (bit 0: no queue had any, the game's next submission;
// bit 1: a queue's next node waited on an event or sync), for the Android backend's frame timeline (gfx_vk.c tl_chunk), which takes and clears them
uint64_t nq_idle_ns; int nq_idle_kind;
#if DM_ANDROID
// The mapped parks' position in the frame, for gfx_vk.c's chain
// window: cumulative parks whose sleep was purely a mapped wait,
// their start offset from the frame boundary (the pace sleep's end)
// and their duration. The worker writes, the replay reads (same
// thread in practice); atomics keep it honest either way.
static _Atomic uint64_t nq_mapped_parks, nq_mapped_at_ns, nq_mapped_park_ns;
static uint64_t nq_frame_start;   // the worker's: the last pace sleep's end
void dm_mapped_park_totals(uint64_t *parks, uint64_t *at_ns, uint64_t *park_ns) {
    *parks=atomic_load_explicit(&nq_mapped_parks,memory_order_relaxed);
    *at_ns=atomic_load_explicit(&nq_mapped_at_ns,memory_order_relaxed);
    *park_ns=atomic_load_explicit(&nq_mapped_park_ns,memory_order_relaxed);
}
#endif
static void *nq_worker(void *unused) {
    (void)unused; pthread_setname_np("NVN queue replay");
    nvn_stage_thread();   // its CPU time a frame is a cost term of the unlocked pacer (hle_nvn.c ul_tick)
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE,0);
    uint64_t frame=UINT64_MAX;
#if DM_ANDROID
    nq_replay_stats replay = {0};
    nq_replay_window report;
    nq_poll_history history = {0};
    const char *poll_setting = getenv("DM_NVN_MAPPED_POLL");
    int tune_poll = !(poll_setting && *poll_setting == '0');
    const char *multi_setting = getenv("DM_NVN_MULTI_WAIT");
    int tune_multi = tune_poll && !(multi_setting && *multi_setting == '0') && !getenv("DM_VK_SAFE");
    const char *wake_setting = getenv("DM_NVN_EVENT_WAKE");
    int tune_wake = tune_multi && nq_handoff && !(wake_setting && *wake_setting == '0');
    nq_signal_tuned=tune_wake && nq_signal_lab(getenv("DM_SCENE_LAB"));
    nq_spec_ms = getenv("DM_VK_SAFE") ? 0 : nq_spec_budget_ms(getenv("DM_NVN_LATCH_SPEC"));
    if (nq_spec_ms) LOG("[nvn] DM_NVN_LATCH_SPEC=%u: a %u ms slice of the largest worth chain behind a mapped latch (consecutive segments across event-wait runs and same-frame job boundaries with a private receipt, stopping before a signal/update/copy, a present, a fence or sync node) is encoded during a sustained park with no new runnable work queued, its chunk held until every crossed wait has passed in order (nvn_latch_spec.h; soft ends cool down and retry, a commit or external read over the held chunk turns it off for the session)", nq_spec_ms, nq_spec_ms);
    unsigned notified=0;
#endif
    for(;;) {
#if DM_ANDROID
        int report_ready = 0;
        uint64_t mapped_since = 0;
        nq_node *expired_head = NULL;
#endif
        pthread_mutex_lock(&nq_mu); nq_queue *q=NULL; nq_node *n=NULL; nq_job *j=NULL; uint64_t idle0=0;
        for(;;) {
        scan_again:;
            if(nq_test_held) { pthread_cond_wait(&nq_ready_cv,&nq_mu); continue; }
            unsigned reasons=0;
#if DM_ANDROID
            nq_node *mapped_head=NULL;
            // Every mapped head whose continuation is in the same job: the speculative slice's
            // candidates, judged whole at a matured park (the largest worth one is sliced)
            enum { NQ_SPEC_HEADS = 16 };
            struct { nq_queue *q; nq_job *j; nq_node *ev, *cmd; } spec_cand[NQ_SPEC_HEADS];
            unsigned spec_ncand=0;
            unsigned mapped_count=0;
            int all_ready=tune_multi;
            nq_queue *watch[NQ_RECHECK_MAX];
            uint64_t watch_issue=nq_issue;
            int known=tune_wake;
#endif
            for(q=nq_queues;q;q=q->next) {
                j=q->first; if(!j) continue;
#if DM_ANDROID
                // This turn used to publish a receipt held only by an
                // internal NQ_FENCE. Keep round-robin position, including
                // at the end of a job. No client can observe that receipt.
                if(j->signal_turn) {
                    j->signal_turn=0;
                    nq_rotate(q);
                    ++replay.frame.turns_saved;
                    goto scan_again;
                }
#endif
                n=j->first;
#if DM_ANDROID
                if(!n && j->spec_deferred) {   // crossed by a held chain: publish/free at its final commit
                    q->first=j->next; if(!q->first) q->last=NULL;
                    goto scan_again;
                }
#endif
                if(!n) { nq_publish(j->receipt,q->physical); q->first=j->next; if(!q->first) q->last=NULL; nq_put(j->receipt);
                    pthread_mutex_unlock(&nq_mu); pthread_mutex_lock(&g_sub_mu); void *pool=objc_autoreleasePoolPush(); nq_job_free(j); objc_autoreleasePoolPop(pool); pthread_mutex_unlock(&g_sub_mu); pthread_mutex_lock(&nq_mu); goto scan_again; }
                if(n->kind==NQ_EVENT && n->event) {
#if DM_ANDROID
                    nq_event_write *queued=nq_wait_writer(q,n,tune_wake,&replay.frame);
#else
                    nq_event_write *queued=nq_event_write_of(n->event);
#endif
                    uint64_t predecessor=queued ? queued->fence : 0;
                    if(!n->waiting) n->event_predecessor=predecessor;
                    // The queued GPU write satisfies the wait: the GPU runs this continuation after it (nq_event_write). Ocarina of Time waits on about 25 events a frame; each wait
                    // for the writer's completion left the GPU idle while the host encoded the next submission, 2 ms of its 14.5 ms frame, which its dynamic resolution read as work
                    if(predecessor && predecessor>mtl_completed_fence()) {
                        // A fence behind this wait must still wait for the writer.
                        if(queued->exact && nq_predicate(queued->value,n->mode,n->value)) { n->wait_fence=predecessor; break; }
                        n->waiting=1; reasons|=NQ_WAIT_GPU_EVENT; continue;
                    }
                    if(!nq_predicate(atomic_load_explicit((_Atomic uint32_t *)n->event,memory_order_acquire),n->mode,n->value)) {
#if DM_ANDROID
                        if(tune_wake) q->checked_issue=queued ? UINT64_MAX : nq_issue;
                        n->mapped_word=(uintptr_t)n->event;
                        mapped_head=n;
                        if (queued || mapped_count >= NQ_RECHECK_MAX) known=0;
                        else watch[mapped_count]=q;
                        ++mapped_count;
                        if(all_ready) all_ready=nq_multi_ready(&q->mapped_history,n->mapped_word);
                        if(spec_ncand < NQ_SPEC_HEADS) {
                            nq_node *cmd=n;
                            while(cmd && cmd->kind==NQ_EVENT) cmd=cmd->next;
                            if(cmd && cmd->kind==NQ_COMMANDS && cmd->spec_state!=1 && cmd->spec_state!=3) {
                                spec_cand[spec_ncand].q=q; spec_cand[spec_ncand].j=j;
                                spec_cand[spec_ncand].ev=n; spec_cand[spec_ncand].cmd=cmd;
                                ++spec_ncand;
                            }
                        }
#endif
                        n->waiting=1; reasons|=NQ_WAIT_MAPPED; continue;
                    }
                }
                if(n->kind==NQ_SYNC) {
                    if(n->receipt && !n->receipt->published) { reasons|=NQ_WAIT_RECEIPT; continue; }
                    // Targets are immutable snapshots. One Metal queue orders an encoded producer before this continuation. A sync not yet fenced when the wait was submitted
                    // (wait_kind 0) is a snapshot of nothing to wait for, and the wait passes. Sparking! ZERO, on one NVN queue, waits on a sync before that queue's own first
                    // fence of it at its first load, which runs on the console; parked here, the fence behind the wait never published and its SyncWait stalled the game (#1808)
                }
                break;
            }
            if(q) break;
#if DM_ANDROID
            // Every head is parked on a mapped word: encode a bounded slice behind one latch instead of only
            // sleeping (nvn_latch_spec.h). One slice a frame, only while no other slice is held, only once
            // this park episode has held for NQ_SPEC_PARK_MIN_NS with no new runnable work queued (a brief
            // park in a light scene is not the stretch the slice exists for, and other work arriving inside
            // it forced the 1.9.16 slice out), and only a continuation the scan clears and that is not tiny.
            // Every head is judged then and the largest worth one is sliced. The candidate is a chain
            // of the job's consecutive segments across event waits (1.9.19: the segment right behind a
            // head is structurally tiny -- 46 ops at most in the 1.9.18 log -- so judging it alone
            // sliced nothing; the chain stops before a refused op, a fence or sync node, or the job's
            // end, and the tiny rule judges its total). The chunk stays unsubmitted
            // (dm_latch_spec_hold) and no receipt, fence or event is published for it until every wait
            // the chain crossed has been consumed in order and the final segment is reached.
            {
                int spec_eligible = nq_spec_ms && !nq_spec_node && !nq_test_held &&
                    reasons==NQ_WAIT_MAPPED && spec_ncand &&
                    nq_spec_guard_ready(&nq_spec_guard_state, now_ns());
                if (spec_eligible) {   // one slice a frame: some candidate's frame must still be open
                    spec_eligible = 0;
                    for (unsigned i = 0; i < spec_ncand; i++)
                        if (spec_cand[i].j->frame != nq_spec_frame_done) spec_eligible = 1;
                }
                if (nq_spec_park_ready(&nq_spec_park_state, spec_eligible, nq_spec_enqueues, now_ns())) {
                    nq_spec_park_reset(&nq_spec_park_state);
                    int best = -1;
                    nq_spec_chain best_chain = {0};
                    for (unsigned i = 0; i < spec_ncand; i++) {
                        nq_node *cmd = spec_cand[i].cmd;
                        if (spec_cand[i].j->frame == nq_spec_frame_done) continue;
                        nq_spec_chain chain;
                        nq_spec_chain_walk(spec_cand[i].q, spec_cand[i].j, spec_cand[i].ev, &chain);
                        if (!chain.nseg) continue;
                        ++nq_spec_heads;
                        ++nq_spec_stop[chain.stop];
                        if (chain.end_reason) ++nq_spec_end_reason[chain.end_reason];
                        if (chain.nseg > nq_spec_judged_segs_max) nq_spec_judged_segs_max = chain.nseg;
                        if (chain.nwait > nq_spec_judged_waits_max) nq_spec_judged_waits_max = chain.nwait;
                        if (chain.nseg > 1) ++nq_spec_judged_multi;
                        if (chain.crossed_job) ++nq_spec_judged_job_cross;
                        if (chain.refused_op >= 0) {
                            ++nq_spec_refused_op[nq_spec_refused_of_op(chain.refused_op)];
                            if (chain.refused_rest_ops > nq_spec_refused_rest_ops_max)
                                nq_spec_refused_rest_ops_max = chain.refused_rest_ops;
                            if (chain.refused_rest_bytes > nq_spec_refused_rest_bytes_max)
                                nq_spec_refused_rest_bytes_max = chain.refused_rest_bytes;
                        }
                        if (chain.ops > nq_spec_cand_ops_max) nq_spec_cand_ops_max = chain.ops;
                        if (chain.bytes > nq_spec_cand_bytes_max) nq_spec_cand_bytes_max = chain.bytes;
                        if (chain.seg_ops > nq_spec_seg_ops_max) nq_spec_seg_ops_max = chain.seg_ops;
                        if (chain.seg_bytes > nq_spec_seg_bytes_max) nq_spec_seg_bytes_max = chain.seg_bytes;
                        if (!nq_spec_chain_worth(chain.ops, chain.bytes, chain.stop)) {
                            cmd->spec_state=2;
                            // A refused op stopped a chain too small to slice: refused, by its
                            // reason above. A boundary did: the chain is simply tiny.
                            if (chain.stop >= NQ_SPEC_STOP_SIGNAL && chain.stop <= NQ_SPEC_STOP_BROKEN)
                                ++nq_spec_refused;
                            else ++nq_spec_tiny;
                            continue;
                        }
                        if (best < 0 || nq_spec_bigger(chain.ops, chain.bytes,
                                                       best_chain.ops, best_chain.bytes)) {
                            best = (int)i; best_chain = chain;
                        }
                    }
                    if (best >= 0) {
                        nq_queue *spec_q = spec_cand[best].q;
                        nq_job *spec_j = spec_cand[best].j;
                        nq_node *spec_ev = spec_cand[best].ev;
                        if (best_chain.stop >= NQ_SPEC_STOP_SIGNAL &&
                            best_chain.stop <= NQ_SPEC_STOP_OTHER_OP) ++nq_spec_prefix;
                        nq_spec_frame_done=spec_j->frame;
                        atomic_store_explicit(&nq_spec_mode, spec_ev->mode, memory_order_relaxed);
                        atomic_store_explicit(&nq_spec_value, spec_ev->value, memory_order_relaxed);
                        atomic_store_explicit(&nq_spec_released, 0, memory_order_relaxed);
                        atomic_store_explicit(&nq_spec_word, (uintptr_t)spec_ev->event, memory_order_release);
                        pthread_mutex_unlock(&nq_mu);
                        dm_host_mutex_lock(&g_sub_mu); void *pool=objc_autoreleasePoolPush();
                        dm_host_work++; mtl_prepare(); dm_host_work--;
                        gfx_enter();
                        if (frame!=spec_j->frame) { frame=spec_j->frame; mtl_set_frame(frame); }
                        mtl_queue_activate(spec_q->serial); mtl_set_queue_origin_lower_left(spec_q->origin);
                        mtl_queue_waited();   // the wait's barrier, as when the latch has released
                        uint64_t handle=(uintptr_t)best_chain.seg[0]->bytes;
                        mtl_sub_begin();
                        ft_del_drain(); nvn_ft_poll(); mtl_sub_index(&handle,1);
                        dm_latch_spec_hold(1);
                        uint64_t slice0=now_ns();
                        uint64_t budget_ns=(uint64_t)nq_spec_ms*1000000ull;
                        unsigned encoded=0;
                        for (unsigned k = 0; k < best_chain.nseg; k++) {
                            uint64_t spent=now_ns()-slice0;
                            if (k && spent >= budget_ns) break;   // the budget is the chain's whole
                            if (k && best_chain.seg_waits[k] > best_chain.seg_waits[k-1]) {
                                // The crossed waits' barrier and guest-copy generation, as
                                // passing it in order would (mtl_queue_waited takes the backend
                                // lock, so the slice pauses around it), then the texture poll
                                // the segment's own turn would have run.
                                dm_latch_spec_pause();
                                mtl_queue_waited();
                                dm_latch_spec_resume();
                                ft_del_drain(); nvn_ft_poll();
                            }
                            nq_node *seg=best_chain.seg[k];
                            seg->spec_at=dm_latch_spec_exec(seg->bytes,
                                budget_ns > spent ? budget_ns - spent : 1, best_chain.cap[k]);
                            encoded=k+1;
                            if (seg->spec_at) break;   // budget spent or the latch released inside it
                        }
                        uint64_t slice_ns=now_ns()-slice0;
                        dm_latch_spec_pause();
                        gfx_leave(); objc_autoreleasePoolPop(pool); pthread_mutex_unlock(&g_sub_mu);
                        // Mark what was encoded, under nq_mu again: earlier segments and the waits
                        // crossed to reach them are consumed in order with no commit of their own;
                        // the final segment resumes where the slice stopped (NULL: whole) and its
                        // commit publishes the chain. A segment the budget never reached stays
                        // untouched for its own turn.
                        pthread_mutex_lock(&nq_mu);
                        unsigned waits_crossed = best_chain.seg_waits[encoded-1];
                        for (unsigned k = 0; k < waits_crossed; k++)
                            best_chain.waits[k]->spec_state=3;
                        nq_spec_waits_left=waits_crossed;
                        for (unsigned k = 0; k + 1 < encoded; k++)
                            best_chain.seg[k]->spec_state=3;
                        nq_node *spec_cmd=best_chain.seg[encoded-1];
                        spec_cmd->spec_state=1;
                        nq_spec_node=spec_cmd;
                        // Jobs the encoded chain left behind: their publish and retirement wait
                        // for the final segment's commit (nvn_latch_spec.h), so their snapshots
                        // stay pinned while the held chunk is unsubmitted. Their receipts are
                        // private (refs == 1 was checked at each boundary), so no client stalls.
                        unsigned jobs_crossed = 1;
                        for (unsigned k = 0; k + 1 < encoded; k++) {
                            if (best_chain.job[k] == best_chain.job[k+1]) continue;
                            ++jobs_crossed;
                            nq_job *crossed = best_chain.job[k];
                            if (!crossed->spec_deferred) {
                                crossed->spec_deferred = 1;
                                crossed->spec_next = NULL;
                                nq_job **tail = &nq_spec_deferred;
                                while (*tail) tail = &(*tail)->spec_next;
                                *tail = crossed;
                            }
                        }
                        if (nq_spec_deferred) nq_spec_deferred_final = spec_cmd;
                        ++nq_spec_slices; nq_spec_slice_ns+=slice_ns;
                        if (encoded > 1) {
                            ++nq_spec_chains;
                            nq_spec_chain_segs+=encoded;
                            if (waits_crossed > 1) nq_spec_chain_waits+=waits_crossed-1;
                            if (encoded > nq_spec_chain_segs_max) nq_spec_chain_segs_max=encoded;
                        }
                        if (jobs_crossed > 1) {
                            ++nq_spec_job_chains;
                            nq_spec_chain_jobs+=jobs_crossed;
                            if (jobs_crossed > nq_spec_chain_jobs_max) nq_spec_chain_jobs_max=jobs_crossed;
                        }
                        if (dm_latch_spec_ready()) ++nq_spec_early;
                        nq_spec_overran = slice_ns > (uint64_t)nq_spec_ms*2000000ull + 1000000ull;
                        nq_spec_since=now_ns();
                        nq_spec_gen=nvn_dirty_now();
                        goto scan_again;
                    }
                }
            }
            uint64_t prior_park=0, first_park=0;
            unsigned checked=0;
        repark:;
#endif
            // NVN events can also be changed by plain stores through mapped pool memory.
            // A bounded notification poll only while such a word is awaited complements API/callback wakes.
            uint64_t parked=now_ns();
            if(!idle0) idle0=parked;
            nq_idle_kind|=reasons?2:1;
            struct timespec tick={0,1000000};
#if DM_ANDROID
            if(!(reasons & NQ_WAIT_MAPPED)) mapped_since=0;
            else if(!mapped_since) mapped_since=parked;
            tick.tv_nsec=nq_poll_ns(reasons,parked-mapped_since);
            if(tune_poll && reasons==NQ_WAIT_MAPPED && mapped_count==1)
                tick.tv_nsec=nq_word_poll_ns(&history,&replay.frame,mapped_head->mapped_word,parked-mapped_since);
            nq_multi_parked=reasons==NQ_WAIT_MAPPED && mapped_count>1;
            if(nq_multi_parked) {
                if (!checked) first_park=parked;
                nq_wake=(nq_wake_state){.trained=tune_wake && all_ready};
                int safe=tune_wake && nq_same_heads(mapped_count,known,nq_test_held,watch_issue,nq_issue);
                long base=nq_event_poll_ns(&replay.frame,all_ready,safe,notified,parked-mapped_since);
                tick.tv_nsec=nq_signal_poll_ns(base,nq_signal_tuned,all_ready,safe,notified,checked);
            }
            nq_park_reasons=reasons;
            nq_single_park=(reasons==NQ_WAIT_MAPPED && mapped_count==1) ? mapped_head : NULL;
            nq_single_published=0;
#endif
            int rc;
            if(reasons & (NQ_WAIT_MAPPED | NQ_WAIT_GPU_EVENT))
                rc=pthread_cond_timedwait_relative_np(&nq_ready_cv,&nq_mu,&tick);
            else rc=pthread_cond_wait(&nq_ready_cv,&nq_mu);
#if DM_ANDROID
            uint64_t resumed=now_ns();
            nq_replay_park(&replay.frame,reasons,resumed-parked,rc==ETIMEDOUT);
            if (reasons==NQ_WAIT_MAPPED && nq_frame_start && parked>nq_frame_start &&
                parked-nq_frame_start<200000000ull) {
                atomic_fetch_add_explicit(&nq_mapped_parks,1,memory_order_relaxed);
                atomic_fetch_add_explicit(&nq_mapped_at_ns,parked-nq_frame_start,memory_order_relaxed);
                atomic_fetch_add_explicit(&nq_mapped_park_ns,resumed-parked,memory_order_relaxed);
            }
            int recheck=nq_multi_parked && !nq_multi_added && nq_can_recheck(mapped_count,known,rc==ETIMEDOUT,
                nq_test_held,nq_multi_published,watch_issue,nq_issue);
            int direct=nq_multi_parked && nq_can_dispatch(mapped_count,known,nq_test_held,
                nq_multi_published,nq_multi_added,watch_issue,nq_issue);
            if(nq_multi_parked) {
                if (tick.tv_nsec>1000000) {
                    ++replay.frame.signal.relaxed;
                    if (rc==ETIMEDOUT) ++replay.frame.signal.expired;
                }
                if (nq_multi_published && !nq_multi_submit && nq_multi_published<=resumed)
                    nq_signal_cost_add(&replay.frame.signal,first_park,nq_multi_published,
                                       nq_multi_from_gpu ? NULL : &nq_multi_history_snapshot);
                nq_wake_stats(&replay.frame,&nq_wake);
                nq_multi_lead(&replay.frame,prior_park,parked,resumed,nq_multi_published,nq_multi_submit);
                nq_multi_park(&replay.frame,mapped_count,parked,resumed,rc==ETIMEDOUT,
                              nq_multi_published,nq_multi_submit);
                nq_multi_parked=0;
                nq_multi_published=0;
                nq_multi_added=0;
            }
            if(nq_single_park) {
                nq_single_park->mapped_wait_ns+=resumed-parked;
                if(nq_single_published && resumed>=nq_single_published) {
                    replay.frame.wake_ns+=resumed-nq_single_published;
                    ++replay.frame.wake_count;
                }
            }
            nq_single_park=NULL;
            nq_park_reasons=0;
            // The only consumer is this worker. No head can be retired
            // while the worker sleeps. Attribute only unambiguous timeouts.
            expired_head = rc==ETIMEDOUT && mapped_count==1 ? mapped_head : NULL;
            // A matching callback preserves the saved queue order unless
            // a previously empty queue was populated before we got the
            // mutex back. Reuse the scan on that wake as well as timeout.
            // Keep receipt, wait_fence, rotation and GPU barriers below.
            if (recheck || direct) {
                if (recheck) ++replay.frame.multi_rechecks;
                unsigned i=nq_watch_ready(watch,mapped_count);
                if (i==mapped_count) {
                    // A matured speculative park is judged on a full scan: the recheck shortcut below
                    // would otherwise repark past it for the whole multi-head park (1.9.18)
                    if (recheck && nq_spec_ms && !nq_spec_node && !nq_test_held && spec_ncand &&
                        nq_spec_guard_ready(&nq_spec_guard_state, now_ns())) {
                        int open = 0;
                        for (unsigned k = 0; k < spec_ncand; k++)
                            if (spec_cand[k].j->frame != nq_spec_frame_done) open = 1;
                        if (open && nq_spec_park_ready(&nq_spec_park_state, 1, nq_spec_enqueues, now_ns()))
                            goto scan_again;
                    }
                    if (recheck) { ++checked; prior_park+=resumed-parked; goto repark; }
                    continue;   // unexpected wake, rebuild the full scan
                }
                q=watch[i]; j=q->first; n=j->first;
                if (tick.tv_nsec>1000000 && n->event) ++replay.frame.signal.scanned;
                if (direct) ++replay.frame.multi_direct;
                else { ++replay.frame.multi_hits; notified=0; }
                break;
            }
#else
            (void)rc;
#endif
        }
        if(idle0) nq_idle_ns+=now_ns()-idle0;   // (Ocarina Native: the timeline above)
#if DM_ANDROID
        if(n->kind==NQ_EVENT && n->mapped_word) {
            notified=nq_event_sample(notified,!n->event,n->wait_fence);
            nq_mapped_release(&history,&replay.frame,n->mapped_word,!n->event,n->wait_fence,n==expired_head);
            if(tune_multi) nq_multi_release(&q->mapped_history,n->mapped_word,!n->event,n->wait_fence);
            nq_wait_cost(&replay.frame,!n->event,n->wait_fence,n->mapped_wait_ns);
        }
        if(nq_handoff && n->kind==NQ_COMMANDS && n->event) j->signal_turn=1;
#endif
        j->first=n->next; if(!j->first) j->last=NULL;
        // Round-robin ready queues: a continually fed independent producer cannot starve another queue.
        nq_rotate(q);
        if(n->kind==NQ_SYNC || n->kind==NQ_EVENT) { uint64_t f=n->receipt?n->receipt->fence:n->wait_fence; if(f>q->physical) q->physical=f; q->waited=1; }
        if(n->kind==NQ_FENCE) nq_publish(n->receipt,q->physical);
#if DM_ANDROID
        if(n->kind==NQ_SYNC || n->kind==NQ_EVENT || n->kind==NQ_FENCE) nq_prompt_client(q,j);
#endif
        // Only sync/fence nodes own a receipt. Its last use is above, so
        // retiring a wait no longer requires a second trip through nq_mu.
        if(n->receipt) nq_put(n->receipt);
        pthread_mutex_unlock(&nq_mu);
#if DM_ANDROID
        nq_spec_park_reset(&nq_spec_park_state);   // the park ended; the next episode times its own
        // A held speculative slice ends here. Its chain's own nodes do not end it: a crossed wait
        // consumed in order counts down the waits the chain speculated past, and an earlier segment
        // is already encoded in the held chunk, so its turn encodes and commits nothing (below).
        // The final segment releases it clean, submitting the slice before its rest encodes, as
        // does any node once every crossed wait has been consumed. Other work or a present that
        // must encode first forces the held chunk out ahead of it (a soft end: the guard cools
        // down after a run of them and retries) -- but never merely because the first latch
        // released while a later crossed wait is still shut: submitting then would execute the
        // chain's later segments before that wait's producer, which is the order the chain exists
        // to keep.
        if (nq_spec_node && n->spec_state==3 && n->kind==NQ_EVENT && nq_spec_waits_left)
            --nq_spec_waits_left;
        else if (nq_spec_node && n!=nq_spec_node && n->spec_state!=3 &&
                 (n->kind==NQ_COMMANDS || n->kind==NQ_PRESENT || !nq_spec_waits_left))
            nq_spec_finish(!nq_spec_waits_left ||
                           (nq_spec_waits_left==1 && dm_latch_spec_ready()) ? NQ_SPEC_END_CLEAN
                               : n->kind==NQ_PRESENT ? NQ_SPEC_END_PRESENT : NQ_SPEC_END_OTHER_WORK);
        else if (nq_spec_node && n==nq_spec_node)
            nq_spec_finish(NQ_SPEC_END_CLEAN);
#endif
        uint64_t fence=0, present=0;
#if DM_ANDROID
        uint64_t node_start = (n->kind == NQ_COMMANDS || n->kind == NQ_PRESENT) ? now_ns() : 0;
#endif
#if DM_ANDROID
        // A chain's earlier segment: already encoded into the held chunk, and committing it here
        // would submit that chunk before the waits the chain crossed have passed. Its turn is
        // bookkeeping only; the final segment's commit publishes the whole chain.
        if (n->kind==NQ_COMMANDS && n->spec_state==3) { /* encoded in the held slice */ }
        else
#endif
        if(n->kind==NQ_COMMANDS || n->kind==NQ_PRESENT) {
            dm_host_mutex_lock(&g_sub_mu); void *pool=objc_autoreleasePoolPush();
            dm_host_work++; mtl_prepare(); dm_host_work--;
            gfx_enter(); nq_cost cost=nq_cost_begin();
#if DM_ANDROID
            if (cost.wall >= node_start) replay.frame.phases.enter += cost.wall - node_start;
#endif
            if(frame!=j->frame) { frame=j->frame; mtl_set_frame(frame); }
            mtl_queue_activate(q->serial); mtl_set_queue_origin_lower_left(q->origin);
            if(n->kind==NQ_COMMANDS) {
                if(q->waited) { q->waited=0; mtl_queue_waited(); }
                uint64_t handle=(uintptr_t)n->bytes;
#if DM_ANDROID
                // A speculative slice of this node is already encoded and submitted (nq_spec_finish): resume
                // under the backend lock where it stopped, or commit alone when it encoded the whole node
                int spec_resume = n->spec_state==1;
                if (spec_resume) dm_latch_spec_resume(); else
#endif
                mtl_sub_begin();
#if DM_ANDROID
                uint64_t poll = now_ns();
#endif
                ft_del_drain(); nvn_ft_poll(); mtl_sub_index(&handle,1);
#if DM_ANDROID
                uint64_t execute = now_ns();
#endif
                mtl_exec_rest(NULL,0);
#if DM_ANDROID
                if (!spec_resume) mtl_exec(n->bytes);
                else if (n->spec_at) mtl_exec(n->spec_at);
#else
                mtl_exec(n->bytes);
#endif
#if DM_ANDROID
                uint64_t commit = now_ns();
#endif
                fence=mtl_sub_commit();
                nq_cost done=nq_cost_end(cost);
#if DM_ANDROID
                nq_command_split(&replay.frame.phases, cost.wall, poll, execute, commit, done.wall,
                                 nq_in_node(n));
                replay.frame.commands += done.wall;
                replay.frame.commands_cpu += done.cpu;
#else
                (void)done;
#endif
            } else {
                present=mtl_present(&n->texture,n->period,n->crop); mtl_tex_unpin(n->texture.serial);
                cost=nq_cost_end(cost);
#if DM_ANDROID
                replay.frame.present = cost.wall;
                replay.frame.present_cpu = cost.cpu;
                replay.frame.queued_frame = j->frame;
#endif
            }
            gfx_leave(); objc_autoreleasePoolPop(pool); pthread_mutex_unlock(&g_sub_mu);
        }
        if (n->kind == NQ_PRESENT) {
#if DM_ANDROID
            nq_cost pace = nq_cost_begin();
#endif
            mtl_present_pace();   // a pacing sleep outside g_sub_mu (nvn_obj.h)
#if DM_ANDROID
            uint64_t end = now_ns(), cpu = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
            nq_frame_start = end;   // the chain window's frame boundary
            replay.frame.pace = end - pace.wall;
            replay.frame.pace_cpu = cpu - pace.cpu;
            uint64_t epoch = atomic_load_explicit(&g_caller_epoch, memory_order_relaxed);
            report_ready = nq_replay_finish(&replay, epoch, end, n->queued_epoch == epoch ? n->queued_ns : 0,
                                            node_start, &report);
#endif
        }
        if(n->kind==NQ_PRESENT || fence) {
            pthread_mutex_lock(&nq_mu);
            if(n->kind==NQ_PRESENT) { q->present=present; j->receipt->present=present; }
            if(fence) { q->physical=fence; if(n->event) nq_event_issued(n->event,fence,n->mode,n->value); }
#if DM_ANDROID
            // Present pacing and the display ticket are already complete.
            // Commands with no commit ticket use the ordinary turn.
            nq_prompt_client(q,j);
#endif
            pthread_mutex_unlock(&nq_mu);
        }
#if DM_ANDROID
        if (nq_spec_deferred && n == nq_spec_deferred_final) {
            // The chain's final segment committed and the queue's physical fence is current:
            // the crossed jobs publish with it and retire now, in the order they were crossed.
            pthread_mutex_lock(&nq_mu);
            nq_job *deferred = nq_spec_deferred;
            nq_spec_deferred = NULL; nq_spec_deferred_final = NULL;
            for (nq_job *d = deferred; d; d = d->spec_next) {
                nq_publish(d->receipt, q->physical);
                nq_put(d->receipt);
            }
            pthread_mutex_unlock(&nq_mu);
            dm_host_mutex_lock(&g_sub_mu); void *pool=objc_autoreleasePoolPush();
            while (deferred) { nq_job *d = deferred; deferred = d->spec_next; nq_job_free(d); }
            objc_autoreleasePoolPop(pool); pthread_mutex_unlock(&g_sub_mu);
        }
#endif
        // The worker detached n before replay. No queue user can reach it now.
        // A large command allocation can require an unmap, outside nq_mu.
        nq_node_free(n);
#if DM_ANDROID
        if (replay.stall.interval) {
            nq_replay_detail("stall", &replay.stall);
            replay.stall.interval = 0;
        }
        if (report_ready) nq_replay_log(frame, &report);
#endif
    }
    return NULL;
}
static void nq_start(void) {
#if DM_ANDROID
    const char *capture=getenv("DM_NVN_CAPTURE_FAST");
    nq_capture_fast=!(capture && *capture=='0') && !getenv("DM_VK_SAFE");
    const char *pages=getenv("DM_NVN_SNAPSHOT_PAGES");
    nq_snapshot_pages=!(pages && *pages=='0') && !getenv("DM_VK_SAFE");
    const char *small=getenv("DM_NVN_INLINE_COMMANDS");
    nq_inline_commands=!(small && *small=='0') && !getenv("DM_VK_SAFE");
    const char *reuse=getenv("DM_NVN_CMD_CACHE");
    nq_reuse_cmd=!(reuse && *reuse=='0') && !getenv("DM_VK_SAFE");
    const char *e=getenv("DM_NVN_EVENT_HANDOFF");
    const char *retire=getenv("DM_NVN_EVENT_RETIRE");
    int optimized=!getenv("DM_VK_SAFE");
    nq_short_copy=optimized && nq_capture_fast;
    pthread_mutex_lock(&nq_mu);
    nq_retire=!(retire && *retire=='0') && !getenv("DM_VK_SAFE");
    const char *producer=getenv("DM_NVN_PRODUCER");
    nq_producer=nq_reuse_cmd && !(producer && *producer=='0');
    const char *plan=getenv("DM_NVN_CAPTURE_PLAN");
    nq_plan_enabled=nq_producer && !(plan && *plan=='0');
    nq_handoff=!(e && *e=='0') && !getenv("DM_VK_SAFE");
    const char *prompt=getenv("DM_NVN_PROMPT_RECEIPT");
    nq_prompt=optimized && !(prompt && *prompt=='0');
    nq_check_progress=optimized && nq_handoff;
    pthread_mutex_unlock(&nq_mu);
#endif
    pthread_t t; if(pthread_create(&t,NULL,nq_worker,NULL)) die("NVN queue worker failed"); pthread_detach(t);
}
static nq_node *nq_append(nq_job *j,unsigned kind) { nq_node *n=calloc(1,sizeof *n); if(!n) die("queue continuation allocation failed"); n->kind=kind; if(j->last) j->last->next=n; else j->first=n; j->last=n; return n; }
// DroidPlay Core: a continuation's commands grow by doubling. Grown to the next page, a submission was copied again at every page it grew by, and on Android each copy
// went to a new mapping (scudo's realloc of a large block maps, copies and unmaps): 46% of Pokémon Brilliant Diamond's render thread on a Retroid Pocket 5
#if DM_ANDROID
static void nq_bytes_general(nq_node *n,const void *bytes,size_t length) {
#else
static void nq_bytes(nq_node *n,const void *bytes,size_t length) {
#endif
    if (length > SIZE_MAX - n->length) die("queue commands length overflow");
    size_t need = n->length + length;
#if DM_ANDROID
    if (!n->capacity && nq_inline_commands && need <= sizeof n->inline_bytes) {
        n->bytes = n->inline_bytes;
        n->capacity = sizeof n->inline_bytes;
    }
#endif
    if (need > n->capacity) {
        size_t c = n->capacity > 4096 ? n->capacity : 4096;
        while (c < need) {
            if (c > SIZE_MAX / 2) die("queue commands capacity overflow");
            c *= 2;
        }
        uint8_t *p;
#if DM_ANDROID
        uint64_t start = now_ns();
        int heap = n->bytes && !nq_in_node(n);
        // Keep realloc's in-place growth for small heap buffers. For larger
        // requests a retired block can avoid a mapping and later doublings.
        p = !heap && n->sizes ? nq_plan_take(*n->sizes,&c) : NULL;
        if (!p && nq_reuse_cmd && (!heap || c >= 65536)) p = nq_cmd_take(&nq_retired, &c);
        if (!p && nq_producer) {
            size_t requested = c;
            p = nq_spare_take(&nq_spares, &c);
            if (p) {
                nq_cmd_current.pooled++;
                nq_cmd_current.jumps += c > requested;
            }
        }
        if (p) {
            if (n->length) memcpy(p, n->bytes, n->length);
            if (heap) {
                // The replacement is already populated, and this node has
                // never been published. Only detached storage is returned
                // to an empty slot, never an inline or realloc source.
                if (nq_capture_fast && nq_producer && nq_cmd_retire(&nq_retired, n->bytes, n->capacity)) {
                    ++nq_cmd_current.recycled;
                    nq_cmd_current.recycled_bytes += n->capacity;
                } else free(n->bytes);
            }
            nq_cmd_current.hits++;
        } else if (heap) {
            p = realloc(n->bytes, c);
            nq_cmd_current.reallocs++;
        } else {
            p = malloc(c);
            if (p && n->length) memcpy(p, n->bytes, n->length);
            nq_cmd_current.fresh++;
        }
        nq_cmd_current.reserve_ns += now_ns() - start;
#else
        p = realloc(n->bytes, c);
#endif
        if (!p) die("queue commands allocation failed");
        n->bytes = p;
        n->capacity = c;
    }
    memcpy(n->bytes + n->length, bytes, length);
    n->length = need;
}
#if DM_ANDROID
// Let ARM64 capture common records as constant-sized register transfers
// without calling the general growth/copy routine for every append. The
// source is guest storage or a local terminator, never the destination.
// No wider reads at a segment boundary, including short and unaligned spans.
static inline void nq_bytes(nq_node *n,const void *bytes,size_t length) {
    if (nq_short_copy && length && length<=64 && !(length&7)) {
        if (n->length>n->capacity) die("queue commands invalid size");
        if (!n->capacity && nq_inline_commands) {
            n->bytes=n->inline_bytes;
            n->capacity=sizeof n->inline_bytes;
        }
        if (length>n->capacity-n->length) {
            nq_bytes_general(n,bytes,length);
            return;
        }
        uint8_t *dst=n->bytes+n->length;
        switch (length) {
            case 8:  __builtin_memcpy(dst,bytes,8);  break;
            case 16: __builtin_memcpy(dst,bytes,16); break;
            case 24: __builtin_memcpy(dst,bytes,24); break;
            case 32: __builtin_memcpy(dst,bytes,32); break;
            case 40: __builtin_memcpy(dst,bytes,40); break;
            case 48: __builtin_memcpy(dst,bytes,48); break;
            case 56: __builtin_memcpy(dst,bytes,56); break;
            case 64: __builtin_memcpy(dst,bytes,64); break;
        }
        n->length+=length;
        ++nq_cmd_current.short_copies;
        return;
    }
    nq_bytes_general(n,bytes,length);
}
#endif
static void nq_end(nq_job *j) {
    nq_node *n = j->last;
    if (!n || n->kind != NQ_COMMANDS || n->closed) return;
    op_hdr end = {OP_END,8};
    nq_bytes(n, &end, 8);
    n->closed = 1;
#if DM_ANDROID
    if (n->sizes) {
        nq_size_note(n->sizes,n->length);
        n->sizes=NULL;   // prediction data never reaches replay
    }
    nq_cmd_current.bytes += n->length;
#endif
}
static void nq_flatten(nq_capture *capture,const uint8_t *p,unsigned depth) {
    nq_job *j = capture->job;
    if(depth>64) die("NVN command call nesting exceeds64");
    for(;;) {
        op_hdr h; memcpy(&h,p,8); if(h.size<8 || h.size&7) die("invalid NVN command size"); const uint8_t *a=p+8;
        if(h.op==OP_END) return;
        if(h.op==OP_JUMP) { memcpy(&p,a,8); continue; }
        if(h.op==OP_CALL) { const uint8_t *called; memcpy(&called,a,8); nq_flatten(capture,called,depth+1); p+=h.size; continue; }
        if(h.op==OP_WAIT_EVENT || h.op==OP_WAIT_SYNC || h.op==OP_FENCE_SYNC) {
            nq_end(j); nq_node *n=nq_append(j,h.op==OP_WAIT_EVENT?NQ_EVENT:h.op==OP_WAIT_SYNC?NQ_SYNC:NQ_FENCE);
            if(h.op==OP_WAIT_EVENT) { memcpy(&n->event,a,8); memcpy(&n->mode,a+8,4); memcpy(&n->value,a+12,4); }
            else { memcpy(&n->sync_source,a,8); if(h.op==OP_FENCE_SYNC) n->receipt=nq_new(); }
#if DM_ANDROID
            // Nested OP_CALLs share the capture. Preserve the order of explicit
            // sync actions, excluding events and internal turn receipts.
            if (nq_snapshot_pages && n->sync_source) {
                if (capture->last_sync) capture->last_sync->sync_next=n;
                else capture->first_sync=n;
                capture->last_sync=n;
            }
#endif
        } else {
            nq_node *n=j->last;
            if(!n || n->kind!=NQ_COMMANDS || n->closed) {
                n=nq_append(j,NQ_COMMANDS);
#if DM_ANDROID
                if (capture->sizes && capture->part<NQ_PLAN_PARTS)
                    n->sizes=&capture->sizes[capture->part++];
#endif
            }
            size_t run=cap_queue_run(p,h);
            if(run) { nq_bytes(n,p,run); p+=run; continue; }
            size_t offset=n->length; nq_bytes(n,p,h.size);
            if(!cap_rec_fields(h.op,n->bytes+offset+8,h.size,&nq_snapshot_ops,capture)) die("queue snapshot: unknown command %u",h.op);
            if(h.op==OP_SIGNAL_EVENT) { memcpy(&n->event,a,8); memcpy(&n->mode,a+8,4); memcpy(&n->value,a+12,4); nq_end(j);
                // Retain the actual commit, queued write and dependency.
                // Only the private turn between continuations is implicit.
#if DM_ANDROID
                if(!nq_handoff || !n->event)
#endif
                    nq_append(j,NQ_FENCE)->receipt=nq_new();
            }
        }
        p+=h.size;
    }
}
static void nq_enqueue(nq_queue *q,nq_job *j) {
#if DM_ANDROID
    // New runnable work: a speculative slice's park must hold without it, so only a job that actually
    // becomes runnable restarts its quiet timer -- it lands at the head of an empty queue and its first
    // node can run now (commands, a present or a fence outright; a sync whose receipt is already
    // published; a wait whose word already reads met; an empty job, which retires at once). A job queued
    // behind a parked head, or one that only parks behind another latch or an unpublished receipt, does
    // not: the producer queueing the next frame behind the latch is the normal heavy-scene shape, and
    // counting it restarted the timer every frame so the park never matured (1.9.18).
    if (nq_spec_ms && !q->first) {
        nq_node *n = j->first;
        if (!n || n->kind == NQ_COMMANDS || n->kind == NQ_PRESENT || n->kind == NQ_FENCE ||
            (n->kind == NQ_SYNC && (!n->receipt || n->receipt->published)) ||
            (n->kind == NQ_EVENT && (!n->event || nq_predicate(
                atomic_load_explicit((_Atomic uint32_t *)n->event, memory_order_acquire),
                n->mode, n->value))))
            ++nq_spec_enqueues;
    }
#endif
    if(q->last) q->last->next=j;
    else {
        q->first=j;
#if DM_ANDROID
        nq_multi_notify(1);
#endif
    }
    q->last=j; nq_put(q->tail); q->tail=j->receipt; q->tail->refs++;
#if DM_ANDROID
    nq_ready_signal(0);
#else
    pthread_cond_signal(&nq_ready_cv);
#endif
}
void nvn_queue_submit(queue_t *q,int count,const uint64_t *handles) {
    pthread_once(&nq_once,nq_start); nq_job *j=nq_job_new(); if(!j) die("queue job allocation failed"); j->receipt=nq_new();
    j->objects.klen=16; j->frame=dm_nvn_frame_count();
    // No scheduler lock while copying descriptors or resolving shader libraries.
    // Android captures only into this job. The worker never sees its objects
    // until publication under nq_mu, after every snapshot and pin is complete.
    uint64_t w0=now_ns(); dm_host_mutex_lock(&g_nvn_capture_mu);
    uint64_t wait=now_ns()-w0; t_host_wait+=wait;
    void *pool=objc_autoreleasePoolPush(); dm_host_work++; mtl_prepare(); dm_host_work--; nq_cost cost=nq_cost_begin();
#if DM_ANDROID
    nq_cmd_current=(nq_cmd_perf){0};
#endif
    nq_capture capture = {.job = j};
#if DM_ANDROID
    capture.sizes=nq_sizes(q->serial,j->frame);
#endif
    for(int i=0;i<count;i++) nq_flatten(&capture,(const uint8_t *)(uintptr_t)handles[i],0); nq_end(j);
    cost=nq_cost_end(cost);
#if DM_ANDROID
    static nq_submit_stats totals;
    nq_submit_stats sample;
    uint64_t frame=j->frame;
    int report=nq_submit_sample(&totals,frame,wait,cost.wall,cost.cpu,&sample);
    dm_android_submit_note(wait,cost.wall,cost.cpu);
#endif
    objc_autoreleasePoolPop(pool);
#if !DM_ANDROID
    pthread_mutex_unlock(&g_nvn_capture_mu);
#else
    uint64_t publish_start=now_ns();
#endif
    pthread_mutex_lock(&nq_mu);
#if DM_ANDROID
    nq_cmd_current.publish_wait_ns=now_ns()-publish_start;
    uint64_t quiet=0, receipt=0, physical_wait=0, filtered=0;
    uint64_t prompt_end=0, prompt_head=0, prompt_seen=0;
    nq_event_counts events={0};
    if (report) {
        events=nq_events;
        nq_events=(nq_event_counts){0};
        quiet=nq_quiet;
        filtered=nq_filtered;
        nq_filtered=0;
        receipt=nq_receipt_ns;
        nq_quiet=nq_receipt_ns=0;
        prompt_end=nq_prompt_end; prompt_head=nq_prompt_head; prompt_seen=nq_prompt_seen;
        nq_prompt_end=nq_prompt_head=nq_prompt_seen=0;
        physical_wait=atomic_exchange_explicit(&nq_fence_ns, 0, memory_order_relaxed);
    }
#endif
    // Read and publish sync objects only under nq_mu. Skip scanning ordinary
    // commands there when capture has already indexed the relevant nodes.
    nq_node *node=j->first;
#if DM_ANDROID
    if (nq_snapshot_pages) node=capture.first_sync;
#endif
    while(node) {
        nq_node *next=node->next;
#if DM_ANDROID
        ++nq_cmd_current.sync_visits;
        if (nq_snapshot_pages) { next=node->sync_next; node->sync_next=NULL; }
#endif
        if(node->sync_source) {
            if(node->kind==NQ_FENCE) nq_set_sync((sync_t *)node->sync_source,node->receipt); else nq_snapshot_sync(node,node->sync_source);
            node->sync_source=NULL;
        }
        node=next;
    }
    nq_enqueue(nq_get(q),j); pthread_mutex_unlock(&nq_mu);
#if DM_ANDROID
    // Align with submit_frames. The boundary submission enters the next window.
    static nq_cmd_perf running;
    nq_cmd_perf commands = {0};
    if (report) {
        commands = running;
        running = (nq_cmd_perf){0};
    }
    running.planned += nq_cmd_current.planned;
    running.growth_saved += nq_cmd_current.growth_saved;
    running.local_hits += nq_cmd_current.local_hits;
    running.local_new += nq_cmd_current.local_new;
    running.overflow += nq_cmd_current.overflow;
    running.map_hits += nq_cmd_current.map_hits;
    running.page_objs += nq_cmd_current.page_objs;
    running.page_blocks += nq_cmd_current.page_blocks;
    running.page_reused += nq_cmd_current.page_reused;
    running.page_fallback += nq_cmd_current.page_fallback;
    running.sync_visits += nq_cmd_current.sync_visits;
    running.short_copies += nq_cmd_current.short_copies;
    running.recycled += nq_cmd_current.recycled;
    running.recycled_bytes += nq_cmd_current.recycled_bytes;
    running.bytes += nq_cmd_current.bytes;
    running.hits += nq_cmd_current.hits;
    running.pooled += nq_cmd_current.pooled;
    running.jumps += nq_cmd_current.jumps;
    running.fresh += nq_cmd_current.fresh;
    running.reallocs += nq_cmd_current.reallocs;
    running.reserve_ns += nq_cmd_current.reserve_ns;
    running.publish_wait_ns += nq_cmd_current.publish_wait_ns;
    // Keep capture order through enqueue. nq_mu never nests a capture lock.
    // The worker may already have retired j, so use only the local sample.
    pthread_mutex_unlock(&g_nvn_capture_mu);
    if (report) {
        uint64_t n=frame-sample.first;
        LOG("[perf] submit_frames=%llu submit_calls=%llu lock_ms_per_frame=%.3f copy_ms_per_frame=%.3f "
            "copy_cpu_ms_per_frame=%.3f lock_peak_ms=%.3f copy_peak_ms=%.3f capture_lock=1",
            (unsigned long long)n, (unsigned long long)sample.calls, sample.wait_ns/1e6/n,
            sample.wall_ns/1e6/n, sample.cpu_ns/1e6/n, sample.wait_peak_ns/1e6, sample.wall_peak_ns/1e6);
        // Reserve wall time is inside copy time. Publication lock wait is outside it.
        LOG("[perf] cmd_cache frame=%llu enabled=%d hits=%llu fresh=%llu reallocs=%llu "
            "cmd_kib_per_frame=%.2f reserve_ms_per_frame=%.4f publish_wait_ms_per_frame=%.4f "
            "plan_hits=%llu plan_steps=%llu",
            (unsigned long long)frame, nq_reuse_cmd, (unsigned long long)commands.hits,
            (unsigned long long)commands.fresh, (unsigned long long)commands.reallocs,
            commands.bytes/1024.0/n, commands.reserve_ns/1e6/n, commands.publish_wait_ns/1e6/n,
            (unsigned long long)commands.planned, (unsigned long long)commands.growth_saved);
        LOG("[perf] queue_opt frame=%llu short_copy=%d short_copies=%llu check_progress=%d progress_quiet=%llu",
            (unsigned long long)frame, nq_short_copy, (unsigned long long)commands.short_copies,
            nq_check_progress, (unsigned long long)events.progress_quiet);
        LOG("[perf] capture_fast frame=%llu enabled=%d local_hits=%llu local_new=%llu overflow=%llu "
            "recycled=%llu recycled_kib=%llu map_hits=%llu pages=%d page_objs=%llu page_blocks=%llu "
            "page_reused=%llu page_fallback=%llu sync_visits=%llu",
            (unsigned long long)frame, nq_capture_fast, (unsigned long long)commands.local_hits,
            (unsigned long long)commands.local_new, (unsigned long long)commands.overflow,
            (unsigned long long)commands.recycled, (unsigned long long)(commands.recycled_bytes/1024),
            (unsigned long long)commands.map_hits, nq_snapshot_pages, (unsigned long long)commands.page_objs,
            (unsigned long long)commands.page_blocks, (unsigned long long)commands.page_reused,
            (unsigned long long)commands.page_fallback, (unsigned long long)commands.sync_visits);
        // Wait wall times across callers for nonzero nvn_sync_wait only.
        // They can overlap. Pooled is part of hits, jumps part of pooled.
        LOG("[perf] cmd_producer frame=%llu enabled=%d pooled=%llu jumps=%llu quiet=%llu receipt_ms=%.3f fence_ms=%.3f "
            "event_order=%d event_fresh=%llu event_reused=%llu event_retired=%llu event_stops=%llu "
            "prompt=%d prompt_end=%llu prompt_head=%llu prompt_seen=%llu receipt_filtered=%llu",
            (unsigned long long)frame, nq_producer, (unsigned long long)commands.pooled,
            (unsigned long long)commands.jumps, (unsigned long long)quiet, receipt*1e-6, physical_wait*1e-6,
            nq_retire, (unsigned long long)events.fresh, (unsigned long long)events.reused,
            (unsigned long long)events.retired, (unsigned long long)events.stopped, nq_prompt,
            (unsigned long long)prompt_end, (unsigned long long)prompt_head, (unsigned long long)prompt_seen,
            (unsigned long long)filtered);
    }
#endif
}
// The window retains this logical receipt until it reacquires or finalizes that image.
// Only replay turns it into a physical display ticket; present never waits on the guest thread.
uint64_t nvn_queue_present(queue_t *q,const tex_t *t,double period,const int crop[4]) {
    pthread_once(&nq_once,nq_start); nq_job *j=nq_job_new(); if(!j) die("queue present allocation failed");
    j->receipt=nq_new(); j->frame=dm_nvn_frame_count(); nq_node *n=nq_append(j,NQ_PRESENT);
    n->texture=*t; mtl_tex_pin(t->serial); n->period=period; if(crop) memcpy(n->crop,crop,sizeof n->crop);
    pthread_mutex_lock(&nq_mu); j->receipt->refs++; uint64_t ticket=(uintptr_t)j->receipt;
#if DM_ANDROID
    n->queued_epoch = atomic_load_explicit(&g_caller_epoch, memory_order_relaxed);
    n->queued_ns = now_ns();
#endif
    nq_enqueue(nq_get(q),j); pthread_mutex_unlock(&nq_mu); return ticket;
}
void nvn_queue_test_hold(int on) { pthread_mutex_lock(&nq_mu); nq_test_held=on; pthread_cond_signal(&nq_ready_cv); pthread_mutex_unlock(&nq_mu); }
void nvn_queue_present_release(uint64_t ticket) {
    if(!ticket) return; pthread_mutex_lock(&nq_mu); nq_put((nq_receipt *)(uintptr_t)ticket); pthread_mutex_unlock(&nq_mu);
}
void nvn_queue_present_wait(uint64_t ticket) {
    if(!ticket) return; nq_receipt *r=(nq_receipt *)(uintptr_t)ticket;
    pthread_mutex_lock(&nq_mu);
    while(!r->encoded) nq_wait_for(UINT64_MAX,(uintptr_t)r,NULL);
#if DM_ANDROID
    if (!r->published) ++nq_prompt_seen;
#endif
    uint64_t physical=r->present; pthread_mutex_unlock(&nq_mu);
    if(physical) mtl_present_wait(physical);
}
void nvn_queue_fence(queue_t *q,sync_t *s) {
    pthread_mutex_lock(&nq_mu); nq_queue *p=nq_get(q);
    if(p->tail) nq_set_sync(s,p->tail); else { if(s->fenced==3) nq_put((nq_receipt *)(uintptr_t)s->fence); s->fenced=1; s->fence=p->physical; }
    // Binding an already published tail (or an idle queue) can itself
    // satisfy a client waiting for this sync. No future publish is owed.
    if(!p->tail || p->tail->encoded) nq_wake_clients(NULL);
    pthread_mutex_unlock(&nq_mu);
}
static int nq_wait_phases(const sync_t *s,uint64_t timeout,uint64_t *physical_ns) {
    if (physical_ns) *physical_ns = 0;
#if DM_ANDROID
    // A zero-time client probe has no budget to compute. Keep both the
    // receipt check under nq_mu and the backend's physical fence test.
    if (!timeout && !physical_ns) {
        uint64_t target=0;
        pthread_mutex_lock(&nq_mu);
        int encoded=nq_sync_encoded(s,&target);
        pthread_mutex_unlock(&nq_mu);
        return encoded && mtl_wait(target,0);
    }
#endif
    uint64_t start=now_ns(),fence=0; pthread_mutex_lock(&nq_mu);
    while(!nq_sync_encoded(s,&fence)) {
        uint64_t elapsed=now_ns()-start;
        if(timeout!=UINT64_MAX && elapsed>=timeout) {
#if DM_ANDROID
            if (timeout) nq_receipt_ns+=elapsed;
#endif
            pthread_mutex_unlock(&nq_mu); return 0;
        }
        uint64_t left=timeout==UINT64_MAX ? timeout : timeout-elapsed;
        if (s->fenced==3) nq_wait_for(left,(uintptr_t)s->fence,s);
        else nq_wait_client(left);
    }
#if DM_ANDROID
    if (timeout) nq_receipt_ns+=now_ns()-start;
#endif
    pthread_mutex_unlock(&nq_mu); uint64_t elapsed=now_ns()-start;
    int ok=mtl_wait(fence,timeout==UINT64_MAX?timeout:elapsed>=timeout?0:timeout-elapsed);
#if DM_ANDROID
    if (timeout || physical_ns) {
        uint64_t physical = now_ns() - (start + elapsed);
        if (timeout) atomic_fetch_add_explicit(&nq_fence_ns, physical, memory_order_relaxed);
        if (physical_ns) *physical_ns = physical;
    }
#endif
    return ok;
}
int nvn_sync_wait(const sync_t *s,uint64_t timeout) {
    return nq_wait_phases(s, timeout, NULL);
}
void nvn_queue_wait_sync(queue_t *q,const sync_t *s) {
    pthread_once(&nq_once,nq_start); nq_job *j=nq_job_new(); if(!j) die("queue wait allocation failed"); j->receipt=nq_new();
    pthread_mutex_lock(&nq_mu); nq_snapshot_sync(nq_append(j,NQ_SYNC),s); nq_enqueue(nq_get(q),j); pthread_mutex_unlock(&nq_mu);
}
void nvn_queue_finish(queue_t *q) { sync_t s={0}; nvn_queue_fence(q,&s); nvn_sync_wait(&s,UINT64_MAX);
    pthread_mutex_lock(&nq_mu);
    // Queue destruction follows finish. Keep the tail reference until
    // the worker has removed the job, even if the GPU already finished.
    if(s.fenced==3) {
        nq_receipt *r=(nq_receipt *)(uintptr_t)s.fence;
        while(!r->published) nq_wait_for(UINT64_MAX,(uintptr_t)r,NULL);
        nq_put(r);
    }
    uint64_t present=nq_get(q)->present; pthread_mutex_unlock(&nq_mu);
    if(present) mtl_present_wait(present);
}
void nvn_queue_forget(queue_t *q) { nvn_queue_finish(q); pthread_mutex_lock(&nq_mu); nq_queue **p=&nq_queues; while(*p && (*p)->serial!=q->serial) p=&(*p)->next; if(*p) { nq_queue *old=*p; *p=old->next; nq_put(old->tail); free(old); } pthread_mutex_unlock(&nq_mu); }
// A state dump's view of the scheduler (crash_dump_now, DM_CTL "dump"; the Vulkan replay's wait dump calls it): each queue's head, what it waits on and whether that is met,
// the GPU writes of event words not yet landed, and the jobs in flight. A game stopped in nvnSyncWait waits for a receipt one of these queues has not reached. nq_mu is tried
// for a while and the state read without it after that (a dump of a stuck replay must not get stuck itself; its values may then be torn)
static const char *nq_kind_name(unsigned k) { static const char *n[]={"commands","event wait","sync wait","fence","present"}; return k<5?n[k]:"?"; }
void nvn_queue_dump(void) {
    int locked=0; for(int i=0;i<200 && !(locked=!pthread_mutex_trylock(&nq_mu));i++) { struct timespec t={0,1000000}; nanosleep(&t,NULL); }
    uint64_t done=mtl_completed_fence(), sub=mtl_last_fence();
    fprintf(stderr,"[dm] [nvn queues] GPU: submitted %llu, completed %llu; jobs in flight: oldest %llu, newest %llu%s\n",(unsigned long long)sub,(unsigned long long)done,
            (unsigned long long)nvn_jobs_oldest(),(unsigned long long)nvn_jobs_newest(),locked?"":" (read without the scheduler's lock: it stayed held 200 ms)");
    for(nq_queue *q=nq_queues;q;q=q->next) {
        int jobs=0; for(nq_job *j=q->first;j;j=j->next) jobs++;
        nq_job *j=q->first; nq_node *n=j?j->first:NULL;
        char w[300]="";
        if(n && n->kind==NQ_EVENT && n->event) { uint32_t cur=atomic_load_explicit((_Atomic uint32_t *)n->event,memory_order_acquire); nq_event_write *qw=nq_event_write_of(n->event);
            snprintf(w,sizeof w,": word %p is %#x, wants %s %#x (%s); its last GPU write %s%llu%s, waiting %u",(void *)n->event,cur,n->mode?">=":"==",n->value,nq_predicate(cur,n->mode,n->value)?"met":"not met",
                     qw?"at fence ":"none",(unsigned long long)(qw?qw->fence:0),qw?(qw->fence>done?" (not landed)":" (landed)"):"",n->waiting); }
        else if(n && n->kind==NQ_SYNC) snprintf(w,sizeof w,": receipt %s, fence %llu (sync kind %u)",n->receipt?(n->receipt->published?"published":"not published"):"none",(unsigned long long)(n->receipt?n->receipt->fence:n->wait_fence),n->wait_kind);
        fprintf(stderr,"[dm] [nvn queues] queue %llu: %d job%s queued, physical fence %llu, present %llu; head: %s%s\n",(unsigned long long)q->serial,jobs,jobs==1?"":"s",(unsigned long long)q->physical,
                (unsigned long long)q->present,n?nq_kind_name(n->kind):(j?"a job with nothing left":"nothing"),w);
    }
    int nw=0; for(nq_event_write *e=nq_event_writes;e;e=e->next) if(e->fence>done && nw++<8) fprintf(stderr,"[dm] [nvn queues] GPU event write not landed: word %p = %#x at fence %llu\n",(void *)e->word,e->value,(unsigned long long)e->fence);
    if(locked) pthread_mutex_unlock(&nq_mu);
}
