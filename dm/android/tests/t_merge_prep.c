#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../merge_prep.h"

static void pieces(void) {
    const size_t mib = 1u << 20, piece = 256*mib, n = 305*mib;
    const uint64_t placed = 2000ull*mib, cap = placed + 354*mib;
    // The same partition as gm_swap. The second offer must fit even
    // if the worker is cancelled just as a synchronous import starts.
    assert(gm_prep_bytes(n, 0, piece, placed, cap, 0) == piece);
    assert(gm_prep_bytes(n, piece, piece, placed, cap, 0) == 49*mib);
    assert(!gm_prep_bytes(n, piece, piece, placed, cap-1, 0));
    assert(!gm_prep_bytes(n, 0, piece, placed, placed+piece-1, 0));
    assert(!gm_prep_bytes(n, 0, piece, placed, cap, 1));
    assert(!gm_prep_bytes(n, piece, piece, placed, cap, 1));
    assert(gm_prep_bytes(88*mib, 0, piece, placed, cap, 0) == 88*mib);
    assert(gm_prep_bytes(n, 0, piece/2, placed, cap, 0) == piece/2);
    assert(!gm_prep_bytes(n, piece/2, piece/2, placed, cap, 0));
    assert(!gm_prep_bytes(n, piece-1, piece, 0, 0, 0));
    assert(!gm_prep_bytes(n, n, piece, 0, 0, 0));
    assert(!gm_prep_bytes(n, 0, 0, 0, 0, 0));
    assert(!gm_prep_bytes(n, 0, piece+1, 0, 0, 0));
    assert(!gm_prep_bytes(n, 0, piece, UINT64_MAX-1, UINT64_MAX, 0));
    assert(!gm_prep_bytes(piece+GM_TAIL_LIMIT+1, piece, piece, 0, 0, 0));
    assert(!gm_prep_bytes(piece+GM_PREP_MIN-1, piece, piece, 0, 0, 0));
    assert(gm_prep_bytes(piece+GM_PREP_MIN, piece, piece, 0, 0, 0) == GM_PREP_MIN);
    assert(gm_prep_bytes(SIZE_MAX, 0, piece, 0, 0, 0) == piece);
    gm_prep_key first = {1, 4096, n, 0, piece}, last = {1, 4096, n, piece, n-piece};
    assert(gm_same_piece(first, first) && gm_same_piece(last, last));
    assert(!gm_same_piece(first, last) && !gm_same_piece(last, first));
    gm_prep_key stale = first; stale.owner = 2;
    assert(!gm_same_piece(stale, first));
    stale = first; stale.total = piece;
    assert(!gm_same_piece(first, stale));
    stale = first; stale.lo += 4096;
    assert(!gm_same_piece(first, stale));
    stale = first; stale.n--;
    assert(!gm_same_piece(first, stale));
}

static void two_piece(void) {
    const size_t mib = 1u << 20, piece = 256*mib, size = 305*mib;
    const uint64_t used = 1750ull*mib, cap = used + 354*mib;
    gm_prep_key a = {17,4096,size,0,piece}, b = {17,4096,size,piece,size-piece};
    size_t tail = gm_pair_tail(a,piece,used,cap,0,1);
    assert(tail == 49*mib && gm_pair_ready(a,b,tail,GM_READY,1));
    assert(gm_pair_tail(a,piece,used,0,0,1)==tail);
    assert(!gm_pair_tail(a,piece,used,cap,0,0));
    assert(!gm_pair_tail(a,piece,used,cap-1,0,1));
    assert(!gm_pair_tail(a,piece,used,cap,1,1));
    assert(!gm_pair_tail(a,piece,used,cap,2,1));
    assert(!gm_pair_tail(a,piece/2,used,cap,0,1));
    assert(!gm_pair_tail(b,piece,used,cap,0,1));
    gm_prep_key stale = a;
    stale.lo = UINTPTR_MAX-size+1;
    assert(!gm_pair_tail(stale,piece,used,cap,0,1));
    stale = a; stale.owner=0;
    assert(!gm_pair_tail(stale,piece,used,cap,0,1));
    for (unsigned n=0; n<=350; ++n) {
        gm_prep_key k = {17,4096,piece+n*mib,0,piece};
        size_t expect=n>=8 && n<=64 ? n*mib : 0;
        assert(gm_pair_tail(k,piece,0,0,0,1)==expect);
    }
    for (int st=GM_EMPTY; st<=GM_CANCEL; ++st) {
        assert(gm_pair_ready(a,b,tail,st,1)==(st==GM_READY));
        assert(!gm_pair_ready(a,b,tail,st,0)); // second mapping failed
    }
    stale=b; stale.owner++;
    assert(!gm_pair_ready(a,stale,tail,GM_READY,1));
    stale=b; stale.lo+=4096;
    assert(!gm_pair_ready(a,stale,tail,GM_READY,1));
    stale=b; --stale.offset;
    assert(!gm_pair_ready(a,stale,tail,GM_READY,1));
    stale=b; --stale.n;
    assert(!gm_pair_ready(a,stale,tail,GM_READY,1));
    assert(!gm_pair_ready(a,b,gm_pair_tail(a,piece,used,cap,1,1),GM_READY,1));
    // A cancellation wins before publishing either piece, or the
    // placement thread owns both. A promoted tail must still match the
    // original pool for rollback on the first import failure.
    _Atomic int state = GM_BUILDING;
    assert(gm_cancel_build(&state) && !gm_publish_build(&state,1));
    assert(!gm_pair_ready(a,b,tail,atomic_load(&state),1));
    atomic_store(&state,GM_BUILDING);
    assert(gm_publish_build(&state,1) && !gm_cancel_build(&state));
    assert(gm_pair_ready(a,b,tail,atomic_load(&state),1));
    assert(gm_same_pool(b,a.owner,a.lo,a.total) && !gm_same_piece(a,b));
    assert(!gm_direct_ok(a,a.owner,a.lo,size,piece,1,1));
    assert(!gm_direct_ok(b,a.owner,a.lo,size,piece,1,1));
    puts("PASS: opt-in 256+49 MiB prep, reserve, pressure, cancellation and rollback ownership");
}

static void direct_merge(void) {
    const size_t n = 88u << 20;
    gm_prep_key k = {23, 4096, n, 0, n};
    assert(gm_direct_ok(k, 23, 4096, n, n, 1, 1));
    assert(!gm_direct_ok(k, 23, 4096, n, n-1, 1, 1));
    assert(!gm_direct_ok(k, 23, 4096, n, n, 0, 1));
    assert(!gm_direct_ok(k, 23, 4096, n, n, 1, 0));
    assert(!gm_direct_ok(k, 24, 4096, n, n, 1, 1));
    assert(!gm_direct_ok(k, 23, 8192, n, n, 1, 1));
    assert(!gm_direct_ok(k, 23, 4096, n-4096, n, 1, 1));
    k.n = n/2;
    assert(!gm_direct_ok(k, 23, 4096, n, n, 1, 1));
    k.offset = n/2;
    assert(!gm_direct_ok(k, 23, 4096, n, n, 1, 1));
    k.total = k.n = n;
    assert(!gm_direct_ok(k, 23, 4096, n, n, 1, 1));
    assert(gm_direct_result(1, 0) == GM_USE_NEW);
    assert(gm_direct_result(0, 0) == GM_KEEP_OLD);
    assert(gm_direct_result(0, 1) == GM_USE_ANON);
    assert(gm_retry_merge(0, 1) && gm_retry_merge(50, 49));
    assert(!gm_retry_merge(50, 50) && !gm_retry_merge(50, 2000000049));
    assert(gm_retry_merge(50, 2000000050));
    for (int state = GM_EMPTY; state <= GM_CANCEL; ++state) {
        for (unsigned count = 0; count <= GM_WARM_RETRIES + 1; ++count)
            assert(gm_warm_retry(state, count) ==
                   (state == GM_BUILDING && count < GM_WARM_RETRIES));
    }
    puts("PASS: single AHB replacement, frozen ownership, import rollback and bounded warm retries");
}

static void publication(void) {
    // Exercise both interleavings of a worker finishing as the pool
    // goes away, with or without a valid mapping. Retry on the same slot.
    _Atomic int state = GM_EMPTY;
    for (unsigned i = 0; i < 4096; i++) {
        int ok = i & 1;
        assert(atomic_load(&state) == GM_EMPTY);
        atomic_store(&state, GM_BUILDING);
        if (i & 2) {
            assert(gm_cancel_build(&state));
            assert(!gm_publish_build(&state, ok));
            assert(atomic_load(&state) == GM_CANCEL);
        } else {
            assert(gm_publish_build(&state, ok));
            assert(!gm_cancel_build(&state));
            assert(atomic_load(&state) == (ok ? GM_READY : GM_FAILED));
        }
        assert(!gm_publish_build(&state, ok));
        assert(!gm_cancel_build(&state));
        atomic_store(&state, GM_EMPTY);
    }
}

static pthread_mutex_t test_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t test_cv = PTHREAD_COND_INITIALIZER;
static gm_stripes job;
static int stop;

static void *copier(void *arg) {
    (void)arg;
    pthread_mutex_lock(&test_mu);
    for (;;) {
        while (!stop && job.state != GM_STRIPE_OFFER) pthread_cond_wait(&test_cv,&test_mu);
        if (stop) break;
        gm_stripes_help_locked(&job,&test_mu,&test_cv);
    }
    pthread_mutex_unlock(&test_mu);
    return NULL;
}

static void stripes(void) {
    size_t n = (88u << 20) + 13;
    gm_prep_key k = {1,4096,n,0,n};
    assert(gm_stripes_ok(k,1,1,0));
    assert(!gm_stripes_ok(k,1,0,0) && !gm_stripes_ok(k,0,1,0));
    assert(!gm_stripes_ok(k,1,1,1));
    k.total++;
    assert(!gm_stripes_ok(k,1,1,0));
    ++k.offset;
    assert(!gm_stripes_ok(k,1,1,0));
    k = (gm_prep_key){1,4096,GM_STRIPE_MIN-1,0,GM_STRIPE_MIN-1};
    assert(!gm_stripes_ok(k,1,1,0));
    unsigned char *src = malloc(n), *dst = malloc(n+2);
    assert(src && dst);
    for (size_t i=0; i<n; ++i) src[i] = (unsigned char)(i ^ (i >> 19) ^ (i >> 13));
    memset(dst,0,n+2);
    dst[0]=17;
    dst[n+1]=53;

    // No helper ever wakes. The replay must consume and retire the whole
    // offer without a wait. A stale wake cannot access those addresses.
    assert(gm_stripes_offer(&job,&test_mu,&test_cv,dst+1,src,n));
    assert(!gm_stripes_offer(&job,&test_mu,&test_cv,dst+1,src,n));
    assert(gm_stripes_run(&job,0)==n);
    assert(!gm_stripes_finish(&job,&test_mu,&test_cv));
    assert(!memcmp(dst+1,src,n) && dst[0]==17 && dst[n+1]==53);
    pthread_mutex_lock(&test_mu);
    gm_stripes_help_locked(&job,&test_mu,&test_cv);
    assert(job.state==GM_STRIPE_IDLE && !job.src && !job.dst);
    pthread_mutex_unlock(&test_mu);

    pthread_t t;
    assert(!pthread_create(&t,NULL,copier,NULL));
    memset(dst+1,0,n);
    // Force a helper win and the odd tail. Only the test waits for it.
    while (!gm_stripes_offer(&job,&test_mu,&test_cv,dst+1,src,n)) {}
    pthread_mutex_lock(&test_mu);
    while (job.state!=GM_STRIPE_DONE) pthread_cond_wait(&test_cv,&test_mu);
    pthread_mutex_unlock(&test_mu);
    assert(gm_stripes_run(&job,0)==GM_STRIPE_TAIL);
    assert(gm_stripes_finish(&job,&test_mu,&test_cv)==n-GM_STRIPE_TAIL);
    assert(!memcmp(dst+1,src,n) && dst[0]==17 && dst[n+1]==53);

    // Actual production ordering. The sum must cover each byte exactly
    // once, including unaligned lengths on either side of a boundary.
    for (int i=-1; i<=1; ++i) {
        size_t len = GM_STRIPE_MIN + GM_STRIPE_BYTES + i;
        memset(dst+1,0,len);
        dst[len+1]=143;
        while (!gm_stripes_offer(&job,&test_mu,&test_cv,dst+1,src,len)) {}
        size_t owned = gm_stripes_run(&job,0);
        size_t other = gm_stripes_finish(&job,&test_mu,&test_cv);
        assert(owned >= GM_STRIPE_TAIL && owned+other==len);
        assert(!memcmp(dst+1,src,len) && dst[0]==17 && dst[len+1]==143);
    }
    pthread_mutex_lock(&test_mu);
    stop=1;
    pthread_cond_signal(&test_cv);
    pthread_mutex_unlock(&test_mu);
    assert(!pthread_join(t,NULL));
    free(src);
    free(dst);
    puts("PASS: frozen 88 MiB pool split, odd tail, delayed worker, retirement and pressure fallback");
}

int main(void) {
    pieces();
    two_piece();
    direct_merge();
    publication();
    stripes();
    puts("PASS: 305 MiB merge pieces, capacity, stale owners, failure, cancellation and retry");
    unsigned char buf[4098] = {1};
    buf[4097] = 1;
    unsigned char *p = buf + 1;
    assert(!gm_page_has_data(p));
    for (int i = 0; i < 4096; ++i) {
        p[i] = 128;
        assert(gm_page_has_data(p));
        p[i] = 0;
    }
    assert(!gm_page_has_data(p));
    for (int s = 0; s <= 3; ++s) {
        assert(!gm_queue_merge(s, 0, 0, 100));
        assert(gm_queue_merge(s, 1, 99, 100) == (s == 1 || s == 2));
        assert(!gm_queue_merge(s, 1, 100, 100));
        assert(!gm_queue_merge(s, 1, UINT64_MAX, 100));
    }
    puts("PASS: sparse page restore, merge owner priority and timeout");
    return 0;
}
