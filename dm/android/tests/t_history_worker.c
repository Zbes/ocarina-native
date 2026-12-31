// Replay a costly single-level array after an application update. Use real
// file-backed reads and a scalar reference. The bytes are synthetic.
#define _GNU_SOURCE
#include <assert.h>
#include <time.h>
#include "../texture_async.h"

static up_async worker = UP_ASYNC_INIT;
static const nvn_texdesc desc = {
    .target=4, .format=6, .width=1775, .height=1175, .depth=8,
    .levels=1, .pkg_block_h=1
};
enum { OFFSET=16384, GUARD=32, FILL=0xd5 };

// The production caller never waits. Poll only in the test so a busy mutex
// or a slow ARM emulator does not test scheduler speed instead of correctness.
#define WAIT_FOR(condition) do { \
    unsigned tries = 0; \
    while (!(condition)) { \
        if (++tries == 5000) { \
            fprintf(stderr, "timeout at line %d waiting for %s\n", __LINE__, #condition); \
            abort(); \
        } \
        nanosleep(&(struct timespec){.tv_nsec=1000000}, NULL); \
    } \
} while (0)

static int high_end_window(uint64_t frame) {
    up_async_window(&worker, frame, 2160, 1, 1);
    pthread_mutex_lock(&worker.mu);
    int applied = worker.high_end && worker.stream_mib == 2160 && worker.last_frame == frame;
    pthread_mutex_unlock(&worker.mu);
    return applied;
}

// Deterministically hold jobs at each asynchronous boundary. The worker
// test below separately exercises the real condition variable and reads.
static void check_pair(size_t bytes, size_t layer, int fd, uint8_t *source,
                       const uint8_t *expected, uint8_t *out, size_t total) {
    for (unsigned pass=0;pass<7;++pass) {
        up_async a=UP_ASYNC_INIT;
        a.ready=1; a.stats.stream_on=1;
        up_async_window(&a,60,2160,1,0);
        uint64_t key=ua_key(&desc,bytes,layer);
        assert(up_history_observe(&a.history,key,146000000,0));
        ua_pair_trace tr;
        // The first mapping lacks just one byte. A partial layer cannot
        // qualify for the two-layer path, even with a learned high cost.
        unsigned i=UA_PAIR;
        if (pass==0) {
            a.spent=12u<<20; a.offers=12; a.used_reserve=1;
            a.demand_spent=SCENE_WIDE_SLOT; a.demand_offers=2;
            a.slots[UA_BASE-1].state=UA_WORKING;
            assert(ua_offer_traced(&a,&desc,bytes,layer,42,60,fd,OFFSET,0,layer,NULL,0,bytes,&tr));
            assert(tr.selected==2 && !strcmp(tr.reason,"compare_only") && a.stats.pair_reserved==1);
            assert(!a.slots[i].packaged && !a.slots[i].file_segment);
            assert(a.spent==(12u<<20) && a.offers==12 && !ua_slot_limit(&a,UA_PAIR));
        } else {
            assert(ua_offer_traced(&a,&desc,bytes,layer,42,60,fd,OFFSET,0,layer,NULL,0,2*layer-1,&tr));
            assert(tr.retry && tr.selected==1 && !strcmp(tr.reason,"short_map"));
            for (i=0;i<UA_N && a.slots[i].state!=UA_PENDING;++i) {}
            assert(i<UA_BASE && a.slots[i].layers==1);
            up_async_slot *old=&a.slots[i];
            assert(!ua_offer_traced(&a,&desc,bytes,layer,42,60,fd,OFFSET+1,1,layer,NULL,0,bytes,&tr));
            assert(!tr.retry && !old->priority && old->layers==1);
            if (pass>=2) {
                ua_begin_decode(old);
                assert(!ua_offer_traced(&a,&desc,bytes,layer,42,60,fd,OFFSET,1,layer,NULL,0,bytes,&tr));
                assert(tr.retry && !strcmp(tr.reason,"reader_busy") && old->layers==1);
                assert(ua_prepare(&a,old,i)==1);
                old->state=UA_DONE;
            }
            assert(ua_offer_traced(&a,&desc,bytes,layer,42,61,fd,OFFSET,1,layer,NULL,0,bytes,&tr));
            assert(tr.selected==2 && !tr.retry && a.stats.pair_promoted==1);
            assert((pass>=2)==!!old->extend);
        }
        up_async_slot *s=&a.slots[i];
        assert(s->priority && s->streaming && a.stats.priority_queued==1);
        assert(!ua_offer_traced(&a,&desc,bytes,layer,42,61,fd,OFFSET,1,layer,NULL,0,bytes,&tr));
        assert(!strcmp(tr.reason,"already_reserved") && !tr.retry && a.stats.priority_queued==1);
        memset(out,FILL,total+2*GUARD);
        if (pass!=3) {
            ua_begin_decode(s);
            if (pass!=4) assert(ua_prepare(&a,s,i)==1);
            if (pass!=4) s->state=UA_DONE;
        }
        if (pass==5) source[2*layer-1]^=1;
        if (pass==6) assert(up_async_cancel(&a,42));
        unsigned got=up_async_take_prefix(&a,&desc,bytes,42,62,source,out+GUARD,total,desc.depth);
        if (pass==5) source[2*layer-1]^=1;
        unsigned want=pass>=5 ? 0 : (pass==3 || pass==4) ? 1 : 2;
        assert(got==want && a.pair_full==(want==2) && a.pair_partial==(want==1));
        size_t end=GUARD+want*(total/desc.depth);
        assert(!memcmp(out,expected,end));
        for (size_t k=end;k<total+2*GUARD;++k) assert(out[k]==FILL);
        if (pass==4) {
            assert(s->state==UA_BORROWED && s->cancelled && s->owners==1);
            ua_release_owner(s);
        }
        assert(s->state==UA_FREE);
        for (unsigned j=0;j<UA_N;++j) free(a.slots[j].data);
        pthread_cond_destroy(&a.cv);
        pthread_mutex_destroy(&a.mu);
    }
    puts("PASS: saturated pair slot, short mapping, pending and ready promotion, early take, mutation and cancellation");
}

int main(void) {
    nvn_gob_switch2 = 1;
    nvn_texlayout layout;
    nvn_tex_layout(&desc, &layout);
    const size_t layer = layout.layer_size, bytes = layout.size;
    assert(layout.layers == 8 && bytes == 8 * layer);
    assert(2 * layer > UA_MAX && 2 * layer <= SCENE_WIDE_SLOT);
    nvn_row_layout rows;
    assert(!nvn_prepare_rows(&desc, 0, 0, &rows) && rows.slices == 1);
    const size_t stride = (size_t)rows.row_bytes * rows.rows;
    const size_t total = layout.layers * stride;
    assert(stride && stride <= layer);
    uint8_t *source = malloc(bytes), *expected = malloc(total + 2 * GUARD),
            *out = malloc(total + 2 * GUARD);
    assert(source && expected && out);
    uint32_t seed = 15;
    for (size_t i = 0; i < bytes; ++i) {
        seed = seed * 1664525u + 1013904223u;
        source[i] = (uint8_t)(seed >> 24);
    }
    memset(expected, FILL, total + 2 * GUARD);
    for (unsigned i = 0; i < 2; ++i)
        assert(!nvn_deswizzle(&desc, 0, i, source, expected + GUARD + i * stride, rows.row_bytes));
    char file[] = "/tmp/ocarina-surface-XXXXXX";
    int fd = mkstemp(file);
    assert(fd >= 0 && !unlink(file));
    for (size_t pos = 0; pos < bytes;) {
        ssize_t n = pwrite(fd, source + pos, bytes - pos, (off_t)(OFFSET + pos));
        if (n < 0 && errno == EINTR) continue;
        assert(n > 0);
        pos += (size_t)n;
    }
    char dir[] = "/tmp/ocarina-worker-XXXXXX", cache[UP_HISTORY_PATH], path[UP_HISTORY_PATH];
    assert(mkdtemp(dir));
    int length = snprintf(cache, sizeof cache, "%s/cache", dir);
    assert(length > 0 && (size_t)length < sizeof cache && !mkdir(cache, 0700));
    assert(up_history_path(path, dir, ""));
    up_shape_history old = {0};
    uint64_t key = ua_key(&desc, bytes, layer);
    assert(up_history_observe(&old, key, 145000000, 0));
    assert(up_history_save(&old, dir, up_history_id("ocarina-native", "5765ca2d75ab (v1.80.4)")));
    assert(!setenv("DM_VK_SCENE_PREP", "1", 1));
    assert(!unsetenv("DM_VK_TEXTURE_CACHE_GB"));
    check_pair(bytes,layer,fd,source,expected,out,total);
    assert(up_async_start(&worker, dir, up_history_profile()));
    up_async_stats st;
    WAIT_FOR((st = up_async_read(&worker)).ready);
    assert(st.stream_on && st.loaded == 1 && st.history_imported && st.history_upgraded);
    assert(!st.store_errors);
    for (unsigned pass = 0; pass < 2; ++pass) {
        uint64_t frame = 60 + pass * 60, serial = 100 + pass;
        WAIT_FOR(high_end_window(frame));
        // One layer requested, two justified by the history and live mapping.
        WAIT_FOR(ua_offer_checked(&worker, &desc, bytes, layer, serial, frame, fd, OFFSET,
                                  1, layer, NULL, pass==0, bytes));
        WAIT_FOR((st = up_async_read(&worker)).large_prepared == pass + 1);
        assert(st.priority_queued == pass + 1 && st.pair_reserved==pass+1 && !st.failed);
        memset(out, FILL, total + 2 * GUARD);
        if (!pass) {
            unsigned copied;
            WAIT_FOR((copied = up_async_take_prefix(&worker, &desc, bytes, serial, frame + 1,
                                                   source, out + GUARD, total, layout.layers)) != 0);
            assert(copied == 2 && !memcmp(out, expected, total + 2 * GUARD));
            WAIT_FOR((st = up_async_read(&worker)).priority_hits == 1);
            assert(st.reused == 1);
        } else {
            // A mismatch in the last byte invalidates the entire prefix
            // before replay writes even the first layer into staging.
            source[2 * layer - 1] ^= 1;
            WAIT_FOR((assert(!up_async_take_prefix(&worker, &desc, bytes, serial, frame + 1,
                                                   source, out + GUARD, total, layout.layers)),
                      (st = up_async_read(&worker)).changed == 1));
            assert(st.priority_hits == 1 && st.reused == 1);
            for (size_t i = 0; i < total + 2 * GUARD; ++i) assert(out[i] == FILL);
        }
    }
    up_async_pressure(&worker, 1);
    assert(!ua_offer_checked(&worker, &desc, bytes, layer, 102, 180, fd, OFFSET,
                             1, layer, NULL, 1, bytes));
    up_async_stop(&worker);
    assert(!close(fd) && !unlink(path) && !rmdir(cache) && !rmdir(dir));
    free(source);
    free(expected);
    free(out);
    printf("PASS: 1.8.4 worker history, %zu KiB two-layer priority prefix, scalar parity, dirty and pressure fallback\n",
           2 * layer / 1024);
    return 0;
}
