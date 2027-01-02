// Run the real NVN submitter, scheduler, descriptor walk and worker with a
// synthetic backend. Stop the first replay *inside* its critical section:
// capture of later work must still return and its fence must not signal.
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "../../gfx/nvn/nvn_capture.h"

#define DM_ANDROID 1
static pthread_mutex_t g_sub_mu = PTHREAD_MUTEX_INITIALIZER;
#include "../../gfx/nvn/nvn_capture_lock.h"
static _Atomic uint64_t g_nvn_ns, g_sub_wall_ns, g_cum_sub_wall_ns, g_sub_cpu_ns, g_cum_sub_cpu_ns;
static __thread uint64_t t_host_wait;
static _Atomic uint64_t g_caller_epoch;
static __thread int dm_host_work;
static unsigned submit_calls;
static void dm_android_submit_note(uint64_t wait, uint64_t wall, uint64_t cpu) {
    (void)wait; (void)wall; (void)cpu;
    ++submit_calls;   // the submitting thread only
}
static __thread uint64_t clock_reads;
static uint64_t clock_gettime_nsec_np(clockid_t clock_id) {
    ++clock_reads;
    struct timespec ts;
    assert(clock_gettime(clock_id, &ts) == 0);
    return (uint64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
}
#define now_ns() clock_gettime_nsec_np(CLOCK_MONOTONIC)
#define die(...) abort()
#define LOG(...) fprintf(stderr, __VA_ARGS__)
#define pthread_setname_np(name) ((void)0)
#define pthread_set_qos_class_self_np(q, p) ((void)0)
#define dm_host_mutex_lock pthread_mutex_lock
static _Atomic unsigned short_parks, regular_parks, first_tick, signal_parks;
static int pthread_cond_timedwait_relative_np(pthread_cond_t *cv, pthread_mutex_t *mu, const struct timespec *t) {
    // Client waits below use only zero/infinite timeouts. Observe the
    // worker entering real timed sleeps, without relying on wall time.
    if (t->tv_nsec == 125000 || t->tv_nsec == 250000 || t->tv_nsec == 500000) ++short_parks;
    if (t->tv_nsec == 1000000) ++regular_parks;
    if (t->tv_nsec == 2000000) ++signal_parks;
    unsigned armed = 1;
    atomic_compare_exchange_strong(&first_tick, &armed, (unsigned)t->tv_nsec);
    struct timespec end;
    assert(clock_gettime(CLOCK_REALTIME, &end) == 0);
    end.tv_sec += t->tv_sec;
    end.tv_nsec += t->tv_nsec;
    if (end.tv_nsec >= 1000000000) { ++end.tv_sec; end.tv_nsec -= 1000000000; }
    return pthread_cond_timedwait(cv, mu, &end);
}
static uint64_t dm_nvn_frame_count(void) { return 1; }
static void nvn_stage_thread(void) {}
static void ft_del_drain(void) {}
static void nvn_ft_poll(void) {}
static void gfx_enter(void) {}
static void gfx_leave(void) {}
static void mtl_prepare(void) {}
static void mtl_queue_activate(uint64_t serial) { assert(serial == 77 || serial == 79); }
static void mtl_set_queue_origin_lower_left(int origin) { (void)origin; }
static void mtl_sub_begin(void) {}
static _Atomic uint64_t submitted;
static uint64_t mtl_sub_commit(void) { return ++submitted; }
static uint64_t mtl_last_fence(void) { return submitted; }
static _Atomic uint64_t hold_fence;
static uint64_t mtl_completed_fence(void) {
    uint64_t cap = hold_fence;
    return cap ? cap - 1 : submitted;
}
static int mtl_wait(uint64_t f, uint64_t timeout) { (void)timeout; return f <= mtl_completed_fence(); }
#include "../../gfx/nvn/nvn_queue.inc"

void *objc_autoreleasePoolPush(void) { return NULL; }
void objc_autoreleasePoolPop(void *p) { (void)p; }
void mtl_set_frame(uint64_t f) { assert(f == 1); }
void mtl_sub_index(const uint64_t *h, int n) { assert(h && n == 1); }
void mtl_exec_rest(const uint64_t *h, int n) { assert(!h && !n); }
void mtl_present_wait(uint64_t ticket) { (void)ticket; abort(); }
uint64_t mtl_present(const tex_t *t, double period, const int crop[4]) {
    (void)t; (void)period; (void)crop; abort();
}

enum { JOBS = 32 };
static _Atomic unsigned pins, releases;
static unsigned seen;
static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int stalled, proceed;
static prog_t program;
static tex_t texture;
void mtl_prog_snapshot(prog_t *dst, const prog_t *src) {
    assert(pthread_mutex_trylock(&g_nvn_capture_mu) == EBUSY);
    *dst = *src;
}
void mtl_prog_unpin(prog_t *p) { assert(p->serial == ++releases); }
void mtl_tex_pin(uint64_t serial) { assert(serial == 42); ++pins; }
void mtl_tex_unpin(uint64_t serial) { assert(serial == 42 && atomic_fetch_sub(&pins, 1) > 0); }

typedef struct {
    op_hdr bind;
    p_bind_program bp;
    op_hdr clear;
    p_clear_tex ct;
    op_hdr end;
} records;

static _Atomic unsigned spec_execs;   // test_latch_spec's bind+barrier continuation
static _Atomic unsigned tiny_execs, spec_signal_execs;   // a barrier-only continuation; a signal op
void mtl_exec(const uint8_t *handle) {
    if (!seen) {
        pthread_mutex_lock(&gate);
        stalled = 1;
        pthread_cond_signal(&changed);
        while (!proceed) pthread_cond_wait(&changed, &gate);
        pthread_mutex_unlock(&gate);
    }
    op_hdr h;
    memcpy(&h, handle, sizeof h);
    if (h.op == OP_BARRIER) { ++tiny_execs; return; }   // test_latch_spec_heads' tiny continuation
    if (h.op == OP_SIGNAL_EVENT) {
        ++spec_signal_execs;
        assert(h.size == 24);
        memcpy(&h, handle + 24, sizeof h);
        assert(h.op == OP_END);
        return;
    }
    if (h.op == OP_BIND_PROGRAM) {   // test_latch_spec: bind, barrier, end
        op_hdr second;
        memcpy(&second, handle + h.size, sizeof second);
        if (second.op == OP_BARRIER) { ++spec_execs; return; }
    }
    const records *r = (const records *)handle;
    ++seen;
    assert(r->bind.op == OP_BIND_PROGRAM && r->clear.op == OP_CLEAR_TEX && r->end.op == OP_END);
    assert(r->bp.prog != &program && r->bp.prog->serial == seen);
    assert(r->ct.tex != &texture && r->ct.tex->serial == 42 && r->ct.tex->off == 100 + seen);
    assert(r->ct.mask == (int)seen);
}

// The guest command can end at an allocation boundary. For each short
// width, use unaligned addresses and an exact-fit destination with guards.
static void test_short_copies(void) {
    int optimized=!getenv("DM_VK_SAFE");
    assert(nq_short_copy==(optimized && nq_capture_fast));
    assert(nq_check_progress==(optimized && nq_handoff));
    uint64_t before=nq_cmd_current.short_copies;
    for (size_t len=1; len<=128; ++len) {
        uint8_t *src=malloc(len+1);
        assert(src);
        for (size_t i=0; i<len; ++i) src[i+1]=(uint8_t)(len+i*11);
        uint8_t dst[132];
        memset(dst,0xe3,sizeof dst);
        nq_node n={.kind=NQ_COMMANDS,.bytes=dst,.length=3,.capacity=3+len};
        nq_bytes(&n,src+1,len);
        assert(n.bytes==dst && n.length==n.capacity && !memcmp(dst+3,src+1,len));
        assert(dst[0]==0xe3 && dst[1]==0xe3 && dst[2]==0xe3 && dst[len+3]==0xe3);
        free(src);
    }
    assert(nq_cmd_current.short_copies-before==(nq_short_copy ? 8u : 0u));
    puts(nq_short_copy ? "PASS: bounded short command copies and exact tails"
                       : "PASS: original command copy fallback");
}

// Run after nq_start, with the same capture policy as the worker. Check
// literal byte preservation through inline spill and normal heap growth.
static void test_command_storage(void) {
    const char *setting = getenv("DM_NVN_INLINE_COMMANDS");
    int enabled = !(setting && *setting == '0') && !getenv("DM_VK_SAFE");
    assert(enabled == nq_inline_commands);
    uint8_t data[8320];
    for (size_t i = 0; i < sizeof data; ++i) data[i] = (uint8_t)(i*57 + (i>>7));
    for (unsigned start = 120; start <= 136; start += 8) {
        nq_job j = {0};
        nq_node *n = nq_append(&j, NQ_COMMANDS);
        nq_bytes(n, data, start);
        assert(nq_in_node(n) == (enabled && start <= 128));
        assert(!((uintptr_t)n->bytes & 15));
        nq_end(&j);
        nq_end(&j);
        assert(n->closed && n->length == start + 8 && n->capacity >= n->length);
        assert(nq_in_node(n) == (enabled && start == 120));
        assert(!memcmp(n->bytes, data, start));
        op_hdr end;
        memcpy(&end, n->bytes+start, sizeof end);
        assert(end.op == OP_END && end.size == 8);
        nq_node_free(n);
    }
    nq_job j = {0};
    nq_node *n = nq_append(&j, NQ_COMMANDS);
    for (size_t i = 0; i < sizeof data; i += 64) nq_bytes(n, data+i, 64);
    assert(!nq_in_node(n) && n->length == sizeof data && n->capacity >= n->length);
    assert(!memcmp(n->bytes, data, sizeof data));
    nq_node_free(n);
    puts("PASS: inline command alignment, exact fit, terminator spill and heap growth");

    // The worker is still held in the first replay. A long command captured
    // after a different job must overwrite all readable bytes, including END.
    setting = getenv("DM_NVN_CMD_CACHE");
    enabled = !(setting && *setting == '0') && !getenv("DM_VK_SAFE");
    assert(enabled == nq_reuse_cmd);
    static uint8_t large[98304];
    memset(large, 0x5d, sizeof large);
    nq_job old = {0}, next = {0};
    n = nq_append(&old, NQ_COMMANDS);
    nq_bytes(n, large, sizeof large);
    nq_end(&old);
    assert(n->capacity == 131072);
    nq_node_free(n);
    memset(large, 0xc7, 32768);
    memset(large+32768, 0x3b, 8192);
    n = nq_append(&next, NQ_COMMANDS);
    nq_bytes(n, large, 32768);
    uint64_t retired = nq_cmd_current.recycled;
    uint64_t before = nq_cmd_current.hits;
    nq_bytes(n, large+32768, 8192);
    nq_end(&next);
    assert(nq_cmd_current.hits == before + (unsigned)enabled);
    assert(nq_cmd_current.recycled == retired + (unsigned)(nq_capture_fast && nq_producer));
    assert(n->capacity == (enabled ? 131072u : 65536u));
    assert(n->length == 40968 && !memcmp(large, n->bytes, 40960));
    op_hdr end;
    memcpy(&end, n->bytes+40960, sizeof end);
    assert(end.op == OP_END && end.size == 8);
    nq_node_free(n);
    puts("PASS: retired command allocation, new payload and rollback");

    setting=getenv("DM_NVN_PRODUCER");
    enabled=enabled && !(setting && *setting=='0');
    assert(enabled==nq_producer);
    nq_node *burst[6];
    for (int round=0; round<2; ++round) {
        uint64_t pooled=nq_cmd_current.pooled;
        for (unsigned k=0; k<6; ++k) {
            nq_job job={0};
            burst[k]=nq_append(&job,NQ_COMMANDS);
            memset(data,(int)k+round*10,1024);
            nq_bytes(burst[k],data,1024);
            nq_end(&job);
        }
        if (round) assert(nq_cmd_current.pooled-pooled==(enabled ? 5u : 0u));
        for (unsigned k=0; k<6; ++k) {
            memset(data,(int)k+round*10,1024);
            assert(burst[k]->length==1032 && !memcmp(data,burst[k]->bytes,1024));
            nq_node_free(burst[k]);
        }
    }
    puts("PASS: simultaneous command capture burst and disabled fallback");
}

// Two equal captures can borrow a retired block on the next spill.
// The worker is held. Change both sides of a JUMP each frame to rule
// out reusing any old payload, then shorten the same logical job.
static void test_capture_plan(void) {
    const char *setting=getenv("DM_NVN_CAPTURE_PLAN");
    assert(nq_plan_enabled==(nq_producer && !(setting && *setting=='0')));
    if (!nq_plan_enabled) { assert(!nq_sizes(123,1)); return; }
    pthread_mutex_lock(&g_nvn_capture_mu);
    uint8_t sizes=0;
    nq_size_note(&sizes,4096); assert(!sizes);
    nq_size_note(&sizes,4097); assert(sizes==1);
    nq_size_note(&sizes,8192); assert(sizes==0x11);
    nq_size_note(&sizes,131072); assert(sizes==0x15);
    nq_size_note(&sizes,131073); assert(sizes==0x50);
    struct { op_hdr h; uint8_t data[8184]; op_hdr end; } tail={{OP_DRAW,8192},{0},{OP_END,8}};
    struct { op_hdr h; uint8_t data[128]; op_hdr jump; uintptr_t dest; }
        head={{OP_DRAW,136},{0},{OP_JUMP,16},(uintptr_t)&tail};
    for (unsigned f=1; f<=4; ++f) {
        nq_job job={0};
        nq_capture cap={.job=&job,.sizes=nq_sizes(123,f)};
        if (f>=3 && !atomic_load(&nq_retired.slot[2])) {
            uint8_t *storage=malloc(16384);
            assert(storage && nq_cmd_retire(&nq_retired,storage,16384));
        }
        if (f==4) head.jump=(op_hdr){OP_END,8};
        memset(head.data,0x20+f,sizeof head.data);
        memset(tail.data,0xa0+f,sizeof tail.data);
        uint64_t before=nq_cmd_current.planned;
        nq_flatten(&cap,(const uint8_t *)&head,0);
        nq_end(&job);
        nq_node *n=job.first;
        assert(n==job.last && !n->sizes && n->closed && n->length==(f==4 ? 144u : 8336u));
        assert(!memcmp(n->bytes,&head,136));
        if (f!=4) assert(!memcmp(n->bytes+136,&tail,8192));
        assert(!memcmp(n->bytes+n->length-8,&tail.end,8));
        assert(nq_cmd_current.planned-before==(unsigned)(f>=3));
        if (f>=3) assert(n->capacity==16384);
        if (f==4) assert(cap.sizes[0]==0x20);
        nq_node_free(n);
    }
    for (unsigned j=1; j<NQ_PLAN_JOBS; ++j) assert(nq_sizes(123,4));
    assert(!nq_sizes(123,4));
    assert(!nq_sizes(123+NQ_PLAN_QUEUES,5)[0]);
    assert(!nq_sizes(123,5)[0]);
    nq_sizes(123,6)[0]=0x11;
    assert(!nq_sizes(123,8)[0]);
    pthread_mutex_unlock(&g_nvn_capture_mu);
    puts("PASS: queue capture sizing, detached blocks, payload replacement and changed lengths");
}

static void *receipt_client(void *arg) {
    sync_t s={0};
    s.fenced=3;
    s.fence=(uintptr_t)arg;
    assert(nvn_sync_wait(&s,UINT64_MAX));
    return NULL;
}
static void *present_client(void *arg) {
    nvn_queue_present_wait((uintptr_t)arg);
    return NULL;
}
static void test_client_notifications(void) {
    nq_receipt idle={0},r={0};
    pthread_mutex_lock(&nq_mu);
    assert(!nq_clients);
    uint64_t before=nq_quiet;
    nq_publish(&idle,0);
    assert(idle.published && nq_quiet-before==(unsigned)nq_producer);
    pthread_mutex_unlock(&nq_mu);
    pthread_t a,b;
    assert(!pthread_create(&a,NULL,receipt_client,&r));
    assert(!pthread_create(&b,NULL,present_client,&r));
    for (;;) {
        pthread_mutex_lock(&nq_mu);
        if (nq_clients==2) break;
        pthread_mutex_unlock(&nq_mu);
        nanosleep(&(struct timespec){0,100000},NULL);
    }
    before=nq_quiet;
    nq_publish(&r,0);
    assert(nq_quiet==before);
    pthread_mutex_unlock(&nq_mu);
    assert(!pthread_join(a,NULL));
    assert(!pthread_join(b,NULL));
    pthread_mutex_lock(&nq_mu);
    assert(!nq_clients && nq_receipt_ns>0);
    pthread_mutex_unlock(&nq_mu);
    puts("PASS: quiet empty receipt and concurrent sync and present clients");
}

static void wait_for_park(_Atomic unsigned *counter, unsigned before) {
    while (atomic_load(counter) == before) nanosleep(&(struct timespec){0, 100000}, NULL);
    // The clock adapter increments the counter under nq_mu. Synchronize
    // with its release so the test never signals before the worker parks.
    pthread_mutex_lock(&nq_mu);
    pthread_mutex_unlock(&nq_mu);
}

// Park replay at another queue's command, between the consumers' last
// executed node and their next scheduler turn. No clock race or fake
// completion: the backend still gets the full target on every client wait.
static void test_prompt_receipts(void) {
    const char *setting=getenv("DM_NVN_PROMPT_RECEIPT");
    int enabled=!getenv("DM_VK_SAFE") && !(setting && *setting=='0');
    assert(nq_prompt==enabled);
    queue_t writer={.serial=79}, dependent={.serial=80}, end={.serial=81}, head={.serial=82};
    uint64_t prior=submitted;
    assert(prior);
    sync_t source={0}, tail={0}, explicit_fence={0}, later={0};
    source.fenced=1;
    source.fence=prior;
    _Atomic uint32_t word=0;
    struct {
        op_hdr header; uintptr_t event; uint32_t mode, value; op_hdr end;
    } signal={{OP_SIGNAL_EVENT,24},(uintptr_t)&word,0,7,{OP_END,8}};
    struct {
        op_hdr wait; uintptr_t source; op_hdr fence; uintptr_t target; op_hdr end;
    } list={{OP_WAIT_SYNC,16},(uintptr_t)&source,{OP_FENCE_SYNC,16},(uintptr_t)&explicit_fence,{OP_END,8}};
    uint64_t write=(uintptr_t)&signal, handle=(uintptr_t)&list;
    nvn_queue_test_hold(1);
    nvn_queue_submit(&writer,1,&write);
    pthread_mutex_lock(&nq_mu);
    nq_node *command=nq_get(&writer)->first->first;
    assert(command && command->kind==NQ_COMMANDS);
    nq_get(&dependent);    // new queues are prepended, so it runs after both readers
    pthread_mutex_unlock(&nq_mu);
    nvn_queue_wait_sync(&end,&source);
    nvn_queue_fence(&end,&tail);
    nvn_queue_submit(&head,1,&handle);
    nvn_queue_fence(&head,&later);
    nvn_queue_wait_sync(&dependent,&tail);
    pthread_mutex_lock(&g_sub_mu);
    hold_fence=prior;
    nvn_queue_test_hold(0);
    for (;;) {
        pthread_mutex_lock(&nq_mu);
        if (nq_get(&writer)->first->first!=command) break;
        pthread_mutex_unlock(&nq_mu);
        nanosleep(&(struct timespec){0,100000},NULL);
    }
    nq_receipt *a=(nq_receipt *)(uintptr_t)tail.fence;
    nq_receipt *b=(nq_receipt *)(uintptr_t)explicit_fence.fence;
    assert(!a->published && !b->published);
    assert(a->encoded==enabled && b->encoded==enabled);
    if (enabled) assert(a->fence==prior && b->fence==prior);
    assert(nq_get(&dependent)->first->first->kind==NQ_SYNC);
    assert(nq_get(&head)->first->first->kind==NQ_FENCE);
    pthread_mutex_unlock(&nq_mu);
    assert(!nvn_sync_wait(&tail,0) && !nvn_sync_wait(&explicit_fence,0));
    hold_fence=0;
    assert(nvn_sync_wait(&tail,0)==enabled && nvn_sync_wait(&explicit_fence,0)==enabled);
    assert(!nvn_sync_wait(&later,0));   // no lookahead beyond the explicit fence
    pthread_mutex_unlock(&g_sub_mu);
    nvn_queue_forget(&end);
    nvn_queue_forget(&head);
    nvn_queue_forget(&dependent);
    nvn_queue_forget(&writer);
    assert(nvn_sync_wait(&tail,0) && nvn_sync_wait(&explicit_fence,0) && nvn_sync_wait(&later,0));
    assert(submitted==prior+1);
    nvn_event_publish_gpu((volatile uint32_t *)&word,0,7,prior+1);
    nvn_queue_gpu_progress();
    nvn_sync_release(&tail);
    nvn_sync_release(&explicit_fence);
    nvn_sync_release(&later);
    puts("PASS: prompt client receipts preserve physical waits, queue turns and retirement");
}

static void test_queue_waits(queue_t *q) {
    _Atomic uint32_t word = 0;
    struct {
        op_hdr wait;
        uintptr_t event;
        uint32_t mode, value;
        op_hdr end;
    } rec = {{OP_WAIT_EVENT, 24}, (uintptr_t)&word, 0, 1, {OP_END, 8}};
    uint64_t handle = (uintptr_t)&rec;
    sync_t done = {0}, dependent = {0};
    queue_t other = {.serial = 78};

    // The first mapped check is short. An unnotified guest store must
    // eventually release a parked queue even after the poll backs off.
    nvn_queue_submit(q, 1, &handle);
    nvn_queue_fence(q, &done);
    wait_for_park(&short_parks, 0);
    wait_for_park(&regular_parks, 0);
    uint64_t physical_ns = UINT64_MAX;
    assert(!nq_wait_phases(&done, 0, &physical_ns) && physical_ns == 0);
    atomic_store_explicit(&word, 1, memory_order_release);
    uint64_t started = now_ns();
    assert(nq_wait_phases(&done, UINT64_MAX, &physical_ns));
    assert(physical_ns <= now_ns() - started);

    // A matching signal must stay latched even if a second store overwrites
    // the word before the worker resumes. Learn the callback path, then
    // switch the same word back to a direct writer with no notification.
    for (unsigned i = 0; i < 4; ++i) {
        unsigned start = short_parks;
        atomic_store(&word, 0);
        nvn_queue_submit(q, 1, &handle);
        nvn_queue_fence(q, &done);
        wait_for_park(&short_parks, start);
        assert(!nvn_sync_wait(&done, 0));
        if (i < 3) {
            nvn_queue_test_hold(1);
            nvn_event_publish((volatile uint32_t *)&word, 0, 1);
            nvn_event_publish((volatile uint32_t *)&word, 0, 0);
            nvn_queue_test_hold(0);
        } else atomic_store_explicit(&word, 1, memory_order_release);
        assert(nvn_sync_wait(&done, UINT64_MAX));
    }

    // The stale word matches, but an unresolved ADD prevents bypass.
    // Another queue snapshots this receipt before its owner releases it.
    uint64_t next = submitted + 1;
    pthread_mutex_lock(&nq_mu);
    nq_event_issued((volatile uint32_t *)&word, next, 1, 0);
    pthread_mutex_unlock(&nq_mu);
    unsigned before = regular_parks, initial = short_parks;
    nvn_queue_submit(q, 1, &handle);
    nvn_queue_fence(q, &done);
    nvn_queue_wait_sync(&other, &done);
    nvn_queue_fence(&other, &dependent);
    wait_for_park(&regular_parks, before);
    assert(short_parks == initial);
    assert(!nvn_sync_wait(&done, 0) && !nvn_sync_wait(&dependent, 0));
    nvn_sync_release(&done);
    nvn_event_publish_gpu((volatile uint32_t *)&word, 1, 0, next);
    submitted = next;
    nvn_queue_gpu_progress();
    assert(nvn_sync_wait(&dependent, UINT64_MAX));
    nvn_sync_release(&dependent);
    nvn_queue_forget(&other);

    // An exact queued WRITE may be followed at encoding time, but a
    // following client fence must still carry the writer's physical fence.
    next = submitted + 1;
    atomic_store(&word, 0);
    pthread_mutex_lock(&nq_mu);
    nq_event_issued((volatile uint32_t *)&word, next, 0, 1);
    pthread_mutex_unlock(&nq_mu);
    nvn_queue_submit(q, 1, &handle);
    nvn_queue_fence(q, &done);
    uint64_t physical = 0;
    pthread_mutex_lock(&nq_mu);
    while (!nq_sync_encoded(&done, &physical)) nq_wait_client(UINT64_MAX);
    pthread_mutex_unlock(&nq_mu);
    assert(physical == next && !nvn_sync_wait(&done, 0));
    nvn_event_publish_gpu((volatile uint32_t *)&word, 0, 1, next);
    submitted = next;
    nvn_queue_gpu_progress();
    assert(nvn_sync_wait(&done, 0));
    nvn_sync_release(&done);
}

// DM_NVN_LATCH_SPEC (nvn_latch_spec.h): with it on, the continuation behind a mapped latch is encoded
// during the sustained park, but its commit and fence stay behind the latch; with it off, encoding waits
// too. The continuation clears the tiny rule (bind and 64 barriers); the weak backend here encodes the
// slice whole, so the resume must not encode it a second time either way.
static void test_latch_spec(queue_t *q) {
    _Atomic uint32_t word = 0;
    struct {
        op_hdr wait; uintptr_t event; uint32_t mode, value;
        op_hdr bind; p_bind_program bp;
        struct { op_hdr hdr; int32_t bits, pad; } barrier[64];
        op_hdr end;
    } rec = {{OP_WAIT_EVENT, 24}, (uintptr_t)&word, 0, 1,
             {OP_BIND_PROGRAM, 8 + sizeof(p_bind_program)}, {.prog = &program},
             {{0}}, {OP_END, 8}};
    for (int i = 0; i < 64; i++) rec.barrier[i] = (typeof(rec.barrier[0])){{OP_BARRIER, 16}, 1, 0};
    uint64_t handle = (uintptr_t)&rec;
    sync_t done = {0};
    const char *e = getenv("DM_NVN_LATCH_SPEC");
    int spec_on = e && *e && *e != '0' && !getenv("DM_VK_SAFE");
    pthread_mutex_lock(&g_nvn_capture_mu);
    program.serial = releases + 1;   // mtl_prog_unpin's sequence
    pthread_mutex_unlock(&g_nvn_capture_mu);
    uint64_t before = submitted;
    nvn_queue_submit(q, 1, &handle);
    nvn_queue_fence(q, &done);
    if (spec_on) {
        while (!spec_execs) nanosleep(&(struct timespec){0, 100000}, NULL);
        // Encoded ahead, but nothing committed or published while the latch is shut
        assert(submitted == before && !nvn_sync_wait(&done, 0));
    } else {
        nanosleep(&(struct timespec){0, 100000000}, NULL);   // parked on the latch: nothing encoded yet
        assert(!spec_execs && submitted == before && !nvn_sync_wait(&done, 0));
    }
    nvn_event_publish((volatile uint32_t *)&word, 0, 1);
    assert(nvn_sync_wait(&done, UINT64_MAX));
    assert(spec_execs == 1 && submitted == before + 1);
    nvn_sync_release(&done);
    puts("PASS: mapped-latch speculative slice encodes ahead, commits behind the latch");
}

// 1.9.18 candidate choice: every mapped head is judged and the largest worth continuation is sliced,
// not the first head's trivial segment. The tiny head is submitted first; with the experiment on the
// big continuation behind the second latch encodes during the park and the tiny one does not, and
// neither commits until its latch releases.
static void test_latch_spec_heads(queue_t *q) {
    queue_t other = {.serial = 79};
    _Atomic uint32_t word_tiny = 0, word_big = 0;
    struct {
        op_hdr wait; uintptr_t event; uint32_t mode, value;
        struct { op_hdr hdr; int32_t bits, pad; } barrier;
        op_hdr end;
    } tiny = {{OP_WAIT_EVENT, 24}, (uintptr_t)&word_tiny, 0, 1,
              {{OP_BARRIER, 16}, 1, 0}, {OP_END, 8}};
    struct {
        op_hdr wait; uintptr_t event; uint32_t mode, value;
        op_hdr bind; p_bind_program bp;
        struct { op_hdr hdr; int32_t bits, pad; } barrier[64];
        op_hdr end;
    } big = {{OP_WAIT_EVENT, 24}, (uintptr_t)&word_big, 0, 1,
             {OP_BIND_PROGRAM, 8 + sizeof(p_bind_program)}, {.prog = &program},
             {{0}}, {OP_END, 8}};
    for (int i = 0; i < 64; i++) big.barrier[i] = (typeof(big.barrier[0])){{OP_BARRIER, 16}, 1, 0};
    uint64_t tiny_handle = (uintptr_t)&tiny, big_handle = (uintptr_t)&big;
    sync_t done_tiny = {0}, done_big = {0};
    const char *e = getenv("DM_NVN_LATCH_SPEC");
    int spec_on = e && *e && *e != '0' && !getenv("DM_VK_SAFE");
    pthread_mutex_lock(&g_nvn_capture_mu);
    program.serial = releases + 1;
    pthread_mutex_unlock(&g_nvn_capture_mu);
    nq_spec_frame_done = 0;   // the frame counter is fixed at 1 here; a fresh slice allowance
    unsigned execs_before = spec_execs, tiny_before = tiny_execs;
    uint64_t before = submitted;
    nvn_queue_submit(q, 1, &tiny_handle);
    nvn_queue_fence(q, &done_tiny);
    nvn_queue_submit(&other, 1, &big_handle);
    nvn_queue_fence(&other, &done_big);
    if (spec_on) {
        while (spec_execs == execs_before) nanosleep(&(struct timespec){0, 100000}, NULL);
        // The big continuation encoded ahead; the tiny head's segment was judged and skipped, and
        // nothing committed or published while either latch is shut
        assert(tiny_execs == tiny_before && submitted == before);
        assert(!nvn_sync_wait(&done_tiny, 0) && !nvn_sync_wait(&done_big, 0));
    } else {
        nanosleep(&(struct timespec){0, 100000000}, NULL);
        assert(spec_execs == execs_before && tiny_execs == tiny_before && submitted == before);
    }
    nvn_event_publish((volatile uint32_t *)&word_tiny, 0, 1);
    nvn_event_publish((volatile uint32_t *)&word_big, 0, 1);
    assert(nvn_sync_wait(&done_tiny, UINT64_MAX) && nvn_sync_wait(&done_big, UINT64_MAX));
    assert(spec_execs == execs_before + 1 && tiny_execs == tiny_before + 1);
    assert(submitted == before + 2);
    nvn_sync_release(&done_tiny);
    nvn_sync_release(&done_big);
    nvn_queue_forget(&other);
    puts("PASS: mapped-latch slice judges every head and takes the largest worth continuation");
}

// 1.9.18 prefix slice: a worth clean prefix before a signal is encoded during the park, the signal
// itself never is, and the resume encodes it only once the latch has released in order.
static void test_latch_spec_prefix(queue_t *q) {
    _Atomic uint32_t word = 0, signalled = 0;
    struct {
        op_hdr wait; uintptr_t event; uint32_t mode, value;
        op_hdr bind; p_bind_program bp;
        struct { op_hdr hdr; int32_t bits, pad; } barrier[64];
        op_hdr signal; uintptr_t sevent; uint32_t smode, svalue;
        op_hdr end;
    } rec = {{OP_WAIT_EVENT, 24}, (uintptr_t)&word, 0, 1,
             {OP_BIND_PROGRAM, 8 + sizeof(p_bind_program)}, {.prog = &program},
             {{0}}, {OP_SIGNAL_EVENT, 24}, (uintptr_t)&signalled, 0, 1, {OP_END, 8}};
    for (int i = 0; i < 64; i++) rec.barrier[i] = (typeof(rec.barrier[0])){{OP_BARRIER, 16}, 1, 0};
    uint64_t handle = (uintptr_t)&rec;
    sync_t done = {0};
    const char *e = getenv("DM_NVN_LATCH_SPEC");
    int spec_on = e && *e && *e != '0' && !getenv("DM_VK_SAFE");
    pthread_mutex_lock(&g_nvn_capture_mu);
    program.serial = releases + 1;
    pthread_mutex_unlock(&g_nvn_capture_mu);
    nq_spec_frame_done = 0;
    unsigned execs_before = spec_execs, signals_before = spec_signal_execs;
    uint64_t before = submitted, prefix_before = nq_spec_prefix;
    nvn_queue_submit(q, 1, &handle);
    nvn_queue_fence(q, &done);
    if (spec_on) {
        while (spec_execs == execs_before) nanosleep(&(struct timespec){0, 100000}, NULL);
        // The prefix encoded ahead; the signal was not, and nothing committed behind the latch
        assert(spec_signal_execs == signals_before && submitted == before);
        assert(nq_spec_prefix == prefix_before + 1 && !nvn_sync_wait(&done, 0));
    } else {
        nanosleep(&(struct timespec){0, 100000000}, NULL);
        assert(spec_execs == execs_before && spec_signal_execs == signals_before && submitted == before);
    }
    nvn_event_publish((volatile uint32_t *)&word, 0, 1);
    assert(nvn_sync_wait(&done, UINT64_MAX));
    assert(spec_execs == execs_before + 1);
    // On, the resume encodes the signal in order; off, the whole continuation encodes at once and the
    // synthetic backend returns at the bind, so the signal op is never separately seen
    assert(spec_signal_execs == signals_before + (unsigned)spec_on);
    assert(submitted == before + 1);
    nvn_sync_release(&done);
    puts("PASS: mapped-latch prefix slice stops before the signal and resumes there in order");
}

// 1.9.19 chain slice: the segment behind the head is tiny (one barrier, the 1.9.18 log's shape) and
// the worth work is the next segment of the same job, behind a second wait. With the experiment on,
// both segments encode during the park, in order, and nothing commits while either latch is shut --
// releasing only the first latch still commits nothing, because the held chunk contains work behind
// the second wait. Releasing it commits the chain once, with no segment encoded twice.
static void test_latch_spec_chain(queue_t *q) {
    _Atomic uint32_t word1 = 0, word2 = 0;
    struct {
        op_hdr wait1; uintptr_t event1; uint32_t mode1, value1;
        struct { op_hdr hdr; int32_t bits, pad; } barrier;
        op_hdr wait2; uintptr_t event2; uint32_t mode2, value2;
        op_hdr bind; p_bind_program bp;
        struct { op_hdr hdr; int32_t bits, pad; } barriers[64];
        op_hdr end;
    } rec = {{OP_WAIT_EVENT, 24}, (uintptr_t)&word1, 0, 1,
             {{OP_BARRIER, 16}, 1, 0},
             {OP_WAIT_EVENT, 24}, (uintptr_t)&word2, 0, 1,
             {OP_BIND_PROGRAM, 8 + sizeof(p_bind_program)}, {.prog = &program},
             {{0}}, {OP_END, 8}};
    for (int i = 0; i < 64; i++) rec.barriers[i] = (typeof(rec.barriers[0])){{OP_BARRIER, 16}, 1, 0};
    uint64_t handle = (uintptr_t)&rec;
    sync_t done = {0};
    const char *e = getenv("DM_NVN_LATCH_SPEC");
    int spec_on = e && *e && *e != '0' && !getenv("DM_VK_SAFE");
    pthread_mutex_lock(&g_nvn_capture_mu);
    program.serial = releases + 1;
    pthread_mutex_unlock(&g_nvn_capture_mu);
    nq_spec_frame_done = 0;
    unsigned execs_before = spec_execs, tiny_before = tiny_execs;
    uint64_t before = submitted, chains_before = nq_spec_chains;
    nvn_queue_submit(q, 1, &handle);
    nvn_queue_fence(q, &done);
    if (spec_on) {
        while (spec_execs == execs_before) nanosleep(&(struct timespec){0, 100000}, NULL);
        // The tiny first segment and the worth second segment both encoded ahead, in order, and
        // nothing committed or published while either latch is shut
        assert(tiny_execs == tiny_before + 1 && submitted == before);
        assert(nq_spec_chains == chains_before + 1 && !nvn_sync_wait(&done, 0));
        // The first latch alone releasing must not submit work behind the second wait
        nvn_event_publish((volatile uint32_t *)&word1, 0, 1);
        nanosleep(&(struct timespec){0, 100000000}, NULL);
        assert(submitted == before && !nvn_sync_wait(&done, 0));
    } else {
        nanosleep(&(struct timespec){0, 100000000}, NULL);
        assert(spec_execs == execs_before && tiny_execs == tiny_before && submitted == before);
        nvn_event_publish((volatile uint32_t *)&word1, 0, 1);
    }
    nvn_event_publish((volatile uint32_t *)&word2, 0, 1);
    assert(nvn_sync_wait(&done, UINT64_MAX));
    // Each segment encoded once; the chain commits once, at its final segment (off, each segment
    // commits at its own turn, as always)
    assert(spec_execs == execs_before + 1 && tiny_execs == tiny_before + 1);
    assert(submitted == before + (spec_on ? 1 : 2));
    nvn_sync_release(&done);
    puts("PASS: mapped-latch chain slice crosses a wait, commits behind both latches");
}


// 1.9.20 consecutive waits: EVENT -> EVENT -> tiny segment -> EVENT -> worth segment. The chain
// crosses the whole wait run; releasing the first two latches still commits nothing.
static void test_latch_spec_wait_run(queue_t *q) {
    _Atomic uint32_t word1 = 0, word2 = 0, word3 = 0;
    struct {
        op_hdr wait1; uintptr_t event1; uint32_t mode1, value1;
        op_hdr wait2; uintptr_t event2; uint32_t mode2, value2;
        struct { op_hdr hdr; int32_t bits, pad; } barrier;
        op_hdr wait3; uintptr_t event3; uint32_t mode3, value3;
        op_hdr bind; p_bind_program bp;
        struct { op_hdr hdr; int32_t bits, pad; } barriers[64];
        op_hdr end;
    } rec = {{OP_WAIT_EVENT, 24}, (uintptr_t)&word1, 0, 1,
             {OP_WAIT_EVENT, 24}, (uintptr_t)&word2, 0, 1,
             {{OP_BARRIER, 16}, 1, 0},
             {OP_WAIT_EVENT, 24}, (uintptr_t)&word3, 0, 1,
             {OP_BIND_PROGRAM, 8 + sizeof(p_bind_program)}, {.prog = &program},
             {{0}}, {OP_END, 8}};
    for (int i = 0; i < 64; i++) rec.barriers[i] = (typeof(rec.barriers[0])){{OP_BARRIER, 16}, 1, 0};
    uint64_t handle = (uintptr_t)&rec;
    sync_t done = {0};
    const char *e = getenv("DM_NVN_LATCH_SPEC");
    int spec_on = e && *e && *e != '0' && !getenv("DM_VK_SAFE");
    pthread_mutex_lock(&g_nvn_capture_mu);
    program.serial = releases + 1;
    pthread_mutex_unlock(&g_nvn_capture_mu);
    nq_spec_frame_done = 0;
    unsigned execs_before = spec_execs, tiny_before = tiny_execs;
    uint64_t before = submitted;
    nvn_queue_submit(q, 1, &handle);
    nvn_queue_fence(q, &done);
    if (spec_on) {
        while (spec_execs == execs_before) nanosleep(&(struct timespec){0, 100000}, NULL);
        assert(tiny_execs == tiny_before + 1 && submitted == before && !nvn_sync_wait(&done, 0));
        nvn_event_publish((volatile uint32_t *)&word1, 0, 1);
        nvn_event_publish((volatile uint32_t *)&word2, 0, 1);
        nanosleep(&(struct timespec){0, 100000000}, NULL);
        assert(submitted == before && !nvn_sync_wait(&done, 0));
    } else {
        nanosleep(&(struct timespec){0, 100000000}, NULL);
        assert(spec_execs == execs_before && tiny_execs == tiny_before && submitted == before);
        nvn_event_publish((volatile uint32_t *)&word1, 0, 1);
        nvn_event_publish((volatile uint32_t *)&word2, 0, 1);
    }
    nvn_event_publish((volatile uint32_t *)&word3, 0, 1);
    assert(nvn_sync_wait(&done, UINT64_MAX));
    assert(spec_execs == execs_before + 1 && tiny_execs == tiny_before + 1);
    assert(submitted == before + (spec_on ? 1 : 2));
    nvn_sync_release(&done);
    puts("PASS: mapped-latch chain crosses a run of consecutive event waits");
}

// 1.9.20 job boundary: a tiny segment ends the first job and the worth work starts the next job on
// the same queue and frame. With the experiment on the chain crosses, the first job's publish and
// retirement wait for the final commit, and the chain commits once. With a client holding the
// first job's receipt (refs > 1) it must not cross: the tiny chain alone is not worth a slice.
static void test_latch_spec_job_boundary(queue_t *q, int hold_receipt) {
    _Atomic uint32_t word = 0;
    struct {
        op_hdr wait; uintptr_t event; uint32_t mode, value;
        struct { op_hdr hdr; int32_t bits, pad; } barrier;
        op_hdr end;
    } tiny = {{OP_WAIT_EVENT, 24}, (uintptr_t)&word, 0, 1,
              {{OP_BARRIER, 16}, 1, 0}, {OP_END, 8}};
    struct {
        op_hdr bind; p_bind_program bp;
        struct { op_hdr hdr; int32_t bits, pad; } barriers[64];
        op_hdr end;
    } big = {{OP_BIND_PROGRAM, 8 + sizeof(p_bind_program)}, {.prog = &program},
             {{0}}, {OP_END, 8}};
    for (int i = 0; i < 64; i++) big.barriers[i] = (typeof(big.barriers[0])){{OP_BARRIER, 16}, 1, 0};
    uint64_t tiny_handle = (uintptr_t)&tiny, big_handle = (uintptr_t)&big;
    sync_t done = {0};
    const char *e = getenv("DM_NVN_LATCH_SPEC");
    int spec_on = e && *e && *e != '0' && !getenv("DM_VK_SAFE");
    pthread_mutex_lock(&g_nvn_capture_mu);
    program.serial = releases + 1;
    pthread_mutex_unlock(&g_nvn_capture_mu);
    nq_spec_frame_done = 0;
    unsigned execs_before = spec_execs, tiny_before = tiny_execs;
    uint64_t before = submitted, job_chains_before = nq_spec_job_chains;
    nq_receipt *held = NULL;
    if (hold_receipt) nvn_queue_test_hold(1);
    nvn_queue_submit(q, 1, &tiny_handle);
    nvn_queue_submit(q, 1, &big_handle);
    nvn_queue_fence(q, &done);
    if (hold_receipt) {
        pthread_mutex_lock(&nq_mu);
        held = nq_get(q)->first->receipt;
        held->refs++;   // a client waiting on the first job: crossing would stall it
        pthread_mutex_unlock(&nq_mu);
        nvn_queue_test_hold(0);
    }
    if (spec_on && !hold_receipt) {
        while (spec_execs == execs_before) nanosleep(&(struct timespec){0, 100000}, NULL);
        assert(tiny_execs == tiny_before + 1 && submitted == before && !nvn_sync_wait(&done, 0));
        assert(nq_spec_job_chains == job_chains_before + 1);
    } else {
        nanosleep(&(struct timespec){0, 100000000}, NULL);
        assert(spec_execs == execs_before && tiny_execs == tiny_before && submitted == before);
        assert(nq_spec_job_chains == job_chains_before);
    }
    nvn_event_publish((volatile uint32_t *)&word, 0, 1);
    assert(nvn_sync_wait(&done, UINT64_MAX));
    assert(spec_execs == execs_before + 1 && tiny_execs == tiny_before + 1);
    assert(submitted == before + (spec_on && !hold_receipt ? 1 : 2));
    if (held) { pthread_mutex_lock(&nq_mu); nq_put(held); pthread_mutex_unlock(&nq_mu); }
    nvn_sync_release(&done);
    puts(hold_receipt ? "PASS: mapped-latch chain does not cross a job whose receipt a client holds"
                      : "PASS: mapped-latch chain crosses a same-frame job boundary, commits once");
}

// Another queue must still be able to resolve a wait by issuing an exact
// write. Its explicit fence and the waiter's tail retain the same physical
// dependency even before the backend makes the write visible.
static void test_handoff(queue_t *reader) {
    queue_t writer = {.serial=79};
    _Atomic uint32_t word = 0;
    sync_t explicit_fence = {0}, tail = {0};
    struct {
        op_hdr header;
        uintptr_t event;
        uint32_t mode, value;
        op_hdr end;
    } wait = {{OP_WAIT_EVENT, 24}, (uintptr_t)&word, 0, 42, {OP_END, 8}};
    struct {
        op_hdr header;
        uintptr_t event;
        uint32_t mode, value;
        op_hdr fence;
        uintptr_t sync;
        op_hdr end;
    } signal = {{OP_SIGNAL_EVENT, 24}, (uintptr_t)&word, 0, 42,
                {OP_FENCE_SYNC, 16}, (uintptr_t)&explicit_fence, {OP_END, 8}};
    uint64_t read = (uintptr_t)&wait, write = (uintptr_t)&signal;
    uint64_t next = submitted + 1;
    hold_fence = next;
    unsigned start = short_parks;
    nvn_queue_submit(reader, 1, &read);
    nvn_queue_fence(reader, &tail);
    wait_for_park(&short_parks, start);
    nvn_queue_test_hold(1);
    nvn_queue_submit(&writer, 1, &write);
    pthread_mutex_lock(&nq_mu);
    nq_job *j = nq_get(&writer)->first;
    assert(j->first->kind == NQ_COMMANDS);
    nq_node *f = j->first->next;
    if (!nq_handoff) {
        assert(f->kind == NQ_FENCE && f->receipt->refs == 1);
        f = f->next;
    }
    assert(f == j->last && f->kind == NQ_FENCE && f->receipt->refs == 2);
    pthread_mutex_unlock(&nq_mu);
    nvn_queue_test_hold(0);
    uint64_t a = 0, b = 0;
    pthread_mutex_lock(&nq_mu);
    while (!nq_sync_encoded(&explicit_fence, &a) || !nq_sync_encoded(&tail, &b))
        nq_wait_client(UINT64_MAX);
    pthread_mutex_unlock(&nq_mu);
    assert(a == next && b == next && submitted == next && word == 0);
    uint64_t clocks=clock_reads;
    assert(!nvn_sync_wait(&explicit_fence, 0) && !nvn_sync_wait(&tail, 0));
    assert(clock_reads==clocks);
    nvn_event_publish_gpu((volatile uint32_t *)&word, 0, 42, next);
    hold_fence = 0;
    nvn_queue_gpu_progress();
    clocks=clock_reads;
    assert(word == 42 && nvn_sync_wait(&tail, 0) && nvn_sync_wait(&explicit_fence, 0));
    assert(clock_reads==clocks);
    nvn_sync_release(&tail);
    nvn_sync_release(&explicit_fence);
    nvn_queue_forget(&writer);
    puts("PASS: NVN cross-queue signal turn retains explicit and dependent physical fences");
}

static void test_wake_policy(void) {
    nq_wake_state trained = {.trained=1}, base = {0};
    assert(!nq_wake_note(&trained, NQ_WAKE_OTHER));
    assert(!trained.first && trained.filtered == 1);
    assert(nq_wake_note(&trained, NQ_WAKE_PROGRESS));
    assert(!nq_wake_note(&trained, NQ_WAKE_READY));
    assert(!nq_wake_note(&trained, NQ_WAKE_PROGRESS));
    assert(trained.first == NQ_WAKE_PROGRESS && trained.merged == 2);
    assert(nq_wake_note(&base, NQ_WAKE_OTHER));
    assert(nq_wake_note(&base, NQ_WAKE_PROGRESS));
    assert(nq_wake_note(&base, NQ_WAKE_READY));
    assert(!base.filtered && !base.merged && base.first == NQ_WAKE_OTHER);
    nq_replay_stats stats = {.end=100};
    nq_replay_window out;
    for (unsigned i=0; i<300; ++i) {
        nq_wake_stats(&stats.frame, &trained);
        nq_wake_stats(&stats.frame, &base);
        stats.frame.lookup_skips = 4;
        uint64_t last = stats.end;
        assert(nq_replay_finish(&stats,0,last+100,last+1,last+2,&out)==(i==299));
    }
    assert(out.sum.filtered_signals==300 && out.sum.merged_signals==600);
    assert(out.sum.progress_wakes==300 && out.sum.extra_wakes==300 && out.sum.lookup_skips==1200);
    assert(!stats.frame.merged_signals && !stats.window.sum.progress_wakes);

    // A miss is reusable while the set of issued writes can only shrink.
    // Adding a writer for that very word must invalidate it immediately.
    volatile uint32_t target=0, other=0;
    nq_queue q={0};
    nq_node n={.kind=NQ_EVENT, .waiting=1, .event=&target, .mapped_word=(uintptr_t)&target};
    nq_replay_frame frame={0};
    pthread_mutex_lock(&nq_mu);
    nq_event_issued(&other, submitted, 0, 7);
    assert(!nq_event_write_of(&target));
    q.checked_issue=nq_issue;
    assert(!nq_wait_writer(&q,&n,1,&frame) && frame.lookup_skips==1);
    assert(!nq_wait_writer(&q,&n,0,&frame) && frame.lookup_skips==1);
    n.waiting=0;
    assert(!nq_wait_writer(&q,&n,1,&frame) && frame.lookup_skips==1);
    n.waiting=1;
    nq_event_issued(&target, submitted, 1, 7);
    nq_event_write *w=nq_wait_writer(&q,&n,1,&frame);
    assert(w && !w->exact && w->value==7 && frame.lookup_skips==1);
    nq_event_issued(&target, submitted, 0, 42);
    w=nq_wait_writer(&q,&n,1,&frame);
    assert(w && w->exact && w->value==42 && frame.lookup_skips==1);
    pthread_mutex_unlock(&nq_mu);
    nvn_queue_gpu_progress();
    puts("PASS: mapped wake filtering, progress coalescing and pending writer invalidation");
}

static void test_progress_probe(void) {
    _Atomic uint32_t words[2]={0,UINT32_MAX};
    nq_queue q[9]={0};
    nq_node n[2]={0};
    nq_job j[2]={0};
    pthread_mutex_lock(&nq_mu);
    for (unsigned k=0; k<2; ++k) {
        n[k]=(nq_node){.kind=NQ_EVENT,.event=(volatile uint32_t *)&words[k],.value=1,
            .mode=k,.waiting=1,.mapped_word=(uintptr_t)&words[k]};
        j[k].first=&n[k];
        q[k].first=&j[k];
        q[k].checked_issue=nq_issue;
    }
    nq_queue *watch[2]={&q[0],&q[1]};
    assert(nq_watch_ready(watch,2)==2);
    assert(!nq_still_mapped(q));    // no suppression for one head
    q[0].next=q+1;
    assert(nq_still_mapped(q));
    atomic_store_explicit(&words[1],2,memory_order_release);
    assert(!nq_still_mapped(q));    // >= with wraparound
    atomic_store_explicit(&words[1],0,memory_order_release);
    atomic_store_explicit(&words[0],1,memory_order_release);
    assert(!nq_still_mapped(q));    // equal
    atomic_store_explicit(&words[0],2,memory_order_release);
    assert(nq_still_mapped(q));
    q[0].checked_issue=UINT64_MAX;
    assert(!nq_still_mapped(q));    // possible GPU writer
    q[0].checked_issue=nq_issue;
    for (unsigned i=1; i<8; ++i) q[i].next=&q[i+1];
    assert(!nq_still_mapped(q));    // fixed callback work limit
    q[1].next=NULL;
    n[1].event=NULL;
    assert(!nq_still_mapped(q));    // latched callback
    assert(nq_watch_ready(watch,2)==1);
    atomic_store_explicit(&words[0],1,memory_order_release);
    assert(nq_watch_ready(watch,2)==0);   // earlier raw store wins
    n[0].event=NULL;
    assert(nq_watch_ready(watch,2)==0);   // multiple latches retain order

    // Both notifications fit under one lock. Keep the first timestamp,
    // but invalidate direct dispatch when the second adds a new head.
    assert(!nq_multi_parked && !nq_multi_added && !nq_multi_published);
    nq_multi_parked=1;
    nq_multi_notify(0);
    uint64_t first=nq_multi_published;
    assert(first && !nq_multi_submit && !nq_multi_added);
    nq_multi_notify(1);
    assert(nq_multi_published==first && !nq_multi_submit && nq_multi_added);
    nq_multi_parked=nq_multi_added=0;
    nq_multi_published=0;
    pthread_mutex_unlock(&nq_mu);
    puts("PASS: guarded progress probes preserve stores, latches and writer changes");
}

static void test_multi_waits(void) {
    queue_t readers[2] = {{.serial=80}, {.serial=81}};
    sync_t done[2] = {0};
    _Atomic uint32_t words[2] = {0};
    struct {
        op_hdr wait;
        uintptr_t event;
        uint32_t mode, value;
        op_hdr end;
    } rec = {{OP_WAIT_EVENT, 24}, 0, 0, 1, {OP_END, 8}};
    uint64_t handle = (uintptr_t)&rec;
    const char *multi = getenv("DM_NVN_MULTI_WAIT"), *poll = getenv("DM_NVN_MAPPED_POLL");
    int enabled = !(multi && *multi=='0') && !(poll && *poll=='0') && !getenv("DM_VK_SAFE");

    const char *wake = getenv("DM_NVN_EVENT_WAKE");
    int signal_test = enabled && nq_handoff && !(wake && *wake=='0') &&
                      nq_signal_lab(getenv("DM_SCENE_LAB"));
    unsigned release = signal_test ? NQ_NOTIFY_CONFIRM : NQ_MULTI_CONFIRM;
    for (unsigned round = 0; round < release + 2; ++round) {
        // Install both blocked heads before allowing a scan. Inspect the
        // requested first timeout, independent of scheduling jitter.
        nvn_queue_test_hold(1);
        unsigned before=atomic_load(&signal_parks);
        for (unsigned i = 0; i < 2; ++i) {
            atomic_store(&words[i], 0);
            rec.event = (uintptr_t)&words[i];
            nvn_queue_submit(&readers[i], 1, &handle);
            nvn_queue_fence(&readers[i], &done[i]);
        }
        atomic_store(&first_tick, 1);
        nvn_queue_test_hold(0);
        wait_for_park(&first_tick, 1);
        int trained = round >= NQ_MULTI_CONFIRM && round <= release;
        if (signal_test && round==release) {
            // Two unchanged timeouts come before the bounded fallback.
            // A raw store still has to release this wait without a wake.
            assert(first_tick==1000000u);
            wait_for_park(&signal_parks, before);
        } else if (signal_test && trained) {
            assert(first_tick==500000u || first_tick==1000000u);
        } else assert(first_tick == (enabled && trained ? 500000u : 250000u));
        int filter = enabled && trained && nq_handoff && !(wake && *wake=='0');
        pthread_mutex_lock(&nq_mu);
        assert(nq_multi_parked && !nq_multi_published && nq_wake.trained==(unsigned)filter);
        assert(nq_quiet_progress()==(filter && nq_check_progress));
        if (filter) {
            // An append behind this blocked head must not wake replay.
            // Still release it by a raw store below without a callback.
            assert(!nq_wake.first);
            nq_ready_signal(0);
            assert(!nq_wake.first && nq_wake.filtered==1);
        }
        pthread_mutex_unlock(&nq_mu);
        assert(!nvn_sync_wait(&done[0], 0) && !nvn_sync_wait(&done[1], 0));

        // A raw store must make progress without a signal even after both
        // queues train. This one writer forces the next pair to fall back.
        if (round==release) atomic_store_explicit(&words[0], 1, memory_order_release);
        else nvn_event_publish((volatile uint32_t *)&words[0], 0, 1);
        assert(nvn_sync_wait(&done[0], UINT64_MAX));
        assert(!nvn_sync_wait(&done[1], 0));
        nvn_event_publish((volatile uint32_t *)&words[1], 0, 1);
        assert(nvn_sync_wait(&done[1], UINT64_MAX));
    }
    assert(!!signal_parks==signal_test);
    for (unsigned i = 0; i < 2; ++i) {
        nvn_sync_release(&done[i]);
        nvn_queue_forget(&readers[i]);
    }
    puts(enabled ? "PASS: multi-queue callback training and raw-store fallback"
                 : "PASS: original multi-queue polling and raw-store fallback");
}

// More words than hash buckets and spare slots. Insert out of order,
// then overwrite an early signal before its physical fence has landed.
static void test_event_retirement(void) {
    enum { MANY=NQ_EVENT_SLOTS+10 };
    volatile uint32_t words[MANY]={0};
    const char *opt=getenv("DM_NVN_EVENT_RETIRE");
    uint64_t base=submitted;
    pthread_mutex_lock(&nq_mu);
    assert(nq_retire==(!(opt && *opt=='0') && !getenv("DM_VK_SAFE")));
    assert(!nq_event_writes && !nq_event_tail);
    nq_event_counts before=nq_events;
    for (unsigned i=0; i<MANY; ++i) {
        unsigned k=MANY-1-i;
        nq_event_issued(&words[k],base+1+k/2,0,100+k);
    }
    uint64_t final=base+MANY;
    nq_event_issued(&words[0],final,1,2);
    for (unsigned i=0; i<MANY; ++i) {
        nq_event_write *w=nq_event_write_of(&words[i]);
        assert(w && w->word==&words[i] && w->exact==(i!=0));
        assert(w->value==(i ? 100+i : 2));
        assert(nq_event_pending(&words[i])==(i ? base+1+i/2 : final));
    }
    pthread_mutex_unlock(&nq_mu);
    nvn_queue_gpu_progress();
    submitted=base+MANY/4;
    nvn_queue_gpu_progress();
    pthread_mutex_lock(&nq_mu);
    assert(nq_event_pending(&words[0])==final);
    for (unsigned i=1; i<MANY; ++i)
        assert(nq_event_pending(&words[i])==(i/2<MANY/4 ? 0 : base+1+i/2));
    if (nq_retire) assert(nq_events.stopped-before.stopped==2);
    pthread_mutex_unlock(&nq_mu);
    submitted=final;
    nvn_queue_gpu_progress();
    pthread_mutex_lock(&nq_mu);
    assert(!nq_event_writes && !nq_event_tail);
    for (unsigned i=0; i<MANY; ++i) assert(!nq_event_write_of(&words[i]));
    if (nq_retire) {
        assert(nq_events.retired-before.retired==MANY && nq_event_spares==NQ_EVENT_SLOTS);
        before=nq_events;
        for (unsigned i=0; i<NQ_EVENT_SLOTS; ++i) nq_event_issued(&words[i],final,0,0);
        assert(!nq_event_spares && nq_events.fresh==before.fresh);
        assert(nq_events.reused-before.reused==NQ_EVENT_SLOTS);
    }
    pthread_mutex_unlock(&nq_mu);
    nvn_queue_gpu_progress();
    puts("PASS: ordered GPU event retirement, collisions, replacement, bounded reuse and zero-time probes");
}

// Exceed the entire index to force overflow for any ASLR layout. Read
// snapshots in reverse order, then reuse every address in the next job.
static void test_local_snapshots(void) {
    enum { SLOTS = NQ_CAPTURE_SETS * NQ_CAPTURE_WAYS, MANY = SLOTS + 17 };
    static tex_t objects[MANY];
    uint64_t refs[MANY];
    const char *opt = getenv("DM_NVN_CAPTURE_FAST");
    int enabled = !(opt && *opt == '0') && !getenv("DM_VK_SAFE");
    assert(enabled == nq_capture_fast);
    const char *pages = getenv("DM_NVN_SNAPSHOT_PAGES");
    assert(nq_snapshot_pages == (!(pages && *pages == '0') && !getenv("DM_VK_SAFE")));
    pthread_mutex_lock(&g_nvn_capture_mu);
    unsigned baseline = pins;
    for (unsigned pass=0; pass<3; ++pass) {
        nq_job *job = nq_job_new();
        assert(job);
        job->objects.klen=16;
        nq_capture capture = {.job=job};
        uint64_t hits=nq_cmd_current.local_hits, added=nq_cmd_current.local_new;
        uint64_t spills=nq_cmd_current.overflow, slow_hits=nq_cmd_current.map_hits;
        uint64_t blocks=nq_cmd_current.page_blocks, reused=nq_cmd_current.page_reused;
        uint64_t fast=nq_cmd_current.page_objs, fallback=nq_cmd_current.page_fallback;
        unsigned expected=0, counts[NQ_CAPTURE_SETS]={0};
        for (int i=0; i<MANY; ++i) {
            objects[i].serial=42;
            objects[i].off=pass*MANY+i;
            refs[i]=(uintptr_t)&objects[i];
            unsigned set=nq_capture_index(refs[i], CAP_K_TEX);
            if (enabled && ++counts[set]<=NQ_CAPTURE_WAYS) ++expected;
            assert(nq_snapshot_object(&capture, CAP_K_TEX, refs+i, NULL, 0));
            assert(refs[i] != (uintptr_t)&objects[i]);
            assert(!(refs[i] & 15u));
            if (!i && enabled) assert(!job->objects.n && !job->objects.cap);
        }
        assert(pins == baseline + MANY);
        for (int i=MANY-1; i>=0; --i) {
            objects[i].off=-1;
            uint64_t t=(uintptr_t)&objects[i];
            assert(nq_snapshot_object(&capture, CAP_K_TEX, &t, NULL, 0));
            assert(t == refs[i] && ((tex_t *)(uintptr_t)t)->off == pass*MANY+i);
        }
        unsigned local = (unsigned)(nq_cmd_current.local_new - added);
        assert(local==expected && local<=SLOTS);
        assert(!enabled || local > NQ_CAPTURE_SETS);
        assert(nq_cmd_current.overflow-spills == (enabled ? 2u*(MANY-local) : 0));
        assert(nq_cmd_current.map_hits-slow_hits == MANY-local);
        assert(job->objects.n == MANY-local && nq_cmd_current.local_hits-hits == local);
        if (nq_snapshot_pages) {
            assert(job->pages && nq_cmd_current.page_objs-fast==MANY);
            assert(nq_cmd_current.page_fallback==fallback);
            assert(nq_cmd_current.page_blocks-blocks>1 && nq_cmd_current.page_blocks-blocks<MANY);
            if (pass) assert(nq_cmd_current.page_reused>reused);
        } else {
            assert(!job->pages && nq_cmd_current.page_objs==fast && nq_cmd_current.page_blocks==blocks);
            assert(nq_cmd_current.page_fallback-fallback==MANY);
        }
        // An individual allocation still works while other snapshots
        // belong to pages. This synthetic oversized object owns no pin.
        nq_owned *big=nq_owned_alloc(job,NQ_PAGE_BYTES);
        assert(big && !big->in_page);
        free(big);
        assert(pins == baseline + MANY);
        nq_job_free(job);
        assert(pins == baseline);
    }
    pthread_mutex_unlock(&g_nvn_capture_mu);
    puts("PASS: descriptor collisions, per-submit isolation and one pin per object");
}

// A nested list waits on a sync that is then fenced again. At publication
// each wait must hold that point's receipt, including through an event.
static void test_sync_index(queue_t *q) {
    sync_t s={0};
    _Atomic uint32_t word=1;
    struct {
        op_hdr wait; uintptr_t source;
        op_hdr event; uintptr_t address; uint32_t mode, value;
        op_hdr fence; uintptr_t dest;
        op_hdr end;
    } nested={{OP_WAIT_SYNC,16},(uintptr_t)&s,
              {OP_WAIT_EVENT,24},(uintptr_t)&word,0,1,
              {OP_FENCE_SYNC,16},(uintptr_t)&s,{OP_END,8}};
    struct {
        op_hdr fence; uintptr_t dest;
        op_hdr call; uintptr_t list;
        op_hdr wait; uintptr_t source;
        op_hdr end;
    } list={{OP_FENCE_SYNC,16},(uintptr_t)&s,
            {OP_CALL,16},(uintptr_t)&nested,
            {OP_WAIT_SYNC,16},(uintptr_t)&s,{OP_END,8}};
    uint64_t handle=(uintptr_t)&list;
    nvn_queue_test_hold(1);
    nvn_queue_submit(q,1,&handle);
    pthread_mutex_lock(&nq_mu);
    nq_node *a=nq_get(q)->last->first;
    assert(a->kind==NQ_FENCE && a->next->kind==NQ_SYNC && a->receipt==a->next->receipt);
    assert(a->next->next->kind==NQ_EVENT);
    nq_node *b=a->next->next->next;
    assert(b->kind==NQ_FENCE && b->next->kind==NQ_SYNC && b->receipt==b->next->receipt);
    assert(a->receipt!=b->receipt && s.fence==(uintptr_t)b->receipt);
    assert(nq_cmd_current.sync_visits==(nq_snapshot_pages ? 4u : 5u));
    pthread_mutex_unlock(&nq_mu);
    nvn_queue_test_hold(0);
    nvn_queue_finish(q);
    assert(nvn_sync_wait(&s,UINT64_MAX));
    nvn_sync_release(&s);
    puts("PASS: job-owned snapshot pages and nested fence publication order");
}

int main(void) {
    alarm(20);   // a lock regression must fail rather than hang the runner
    queue_t q = {.serial = 77};
    records r = {
        .bind = {OP_BIND_PROGRAM, 8 + sizeof(p_bind_program)}, .bp = {.prog = &program},
        .clear = {OP_CLEAR_TEX, 8 + sizeof(p_clear_tex)}, .ct = {.tex = &texture},
        .end = {OP_END, 8}
    };
    uint64_t handle = (uintptr_t)&r;
    texture.serial = 42;
    for (unsigned i = 1; i <= JOBS; ++i) {
        pthread_mutex_lock(&g_nvn_capture_mu);
        program.serial = i;
        pthread_mutex_unlock(&g_nvn_capture_mu);
        texture.off = 100 + i;
        r.ct.mask = (int)i;
        nvn_queue_submit(&q, 1, &handle);
        if (i == 1) {
            pthread_mutex_lock(&gate);
            while (!stalled) pthread_cond_wait(&changed, &gate);
            pthread_mutex_unlock(&gate);
            assert(pthread_mutex_trylock(&g_sub_mu) == EBUSY);
        }
    }
    test_short_copies();
    test_command_storage();
    test_capture_plan();
    test_local_snapshots();
    test_client_notifications();
    assert(submit_calls == JOBS && pins == JOBS && !releases && !submitted);
    sync_t fence = {0};
    nvn_queue_fence(&q, &fence);
    assert(!nvn_sync_wait(&fence, 0));
    // The caller is free to reuse every source object after submit returns.
    program.serial = texture.serial = 0;
    memset(&r, 0, sizeof r);
    // A trailing empty job cannot retire until all prior snapshots are freed.
    nvn_queue_submit(&q, 0, NULL);
    pthread_mutex_lock(&gate);
    proceed = 1;
    pthread_cond_signal(&changed);
    pthread_mutex_unlock(&gate);
    nvn_queue_finish(&q);
    assert(nvn_sync_wait(&fence, 0));
    nvn_sync_release(&fence);
    assert(seen == JOBS && submitted == JOBS && !pins && releases == JOBS);
    test_sync_index(&q);
    test_prompt_receipts();
    test_queue_waits(&q);
    test_latch_spec(&q);
    test_latch_spec_heads(&q);
    test_latch_spec_prefix(&q);
    test_latch_spec_chain(&q);
    test_latch_spec_wait_run(&q);
    test_latch_spec_job_boundary(&q, 0);
    test_latch_spec_job_boundary(&q, 1);
    test_handoff(&q);
    test_progress_probe();
    test_multi_waits();
    test_wake_policy();
    test_event_retirement();
    nvn_queue_forget(&q);
    puts("PASS: Android NVN capture during stalled replay, ordered snapshots, pins and fences");
}
