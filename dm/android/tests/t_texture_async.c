// Run the real reader and decoder on synthetic, unlinked storage. Only
// the test polls. An application take is always a single nonblocking try.
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <stdatomic.h>

// The disk format has a separate test. Intercept only the staging API
// here, so hits, dirty data and actual transfers are deterministic.
#define UA_TEST_DISK 1
static pthread_t replay;
static _Atomic int test_disk;
static _Atomic int hold_write, writing;
static unsigned disk_gets, disk_puts, disk_reuses;
static uint64_t saved_key;
static unsigned char *saved_src, *saved_out;
static size_t saved_span, saved_total;
static void tdc_open(const char *dir) {
    (void)dir;
    assert(!pthread_equal(pthread_self(),replay));
}
static int tdc_enabled(void) { return test_disk; }
static _Thread_local int (*disk_checkpoint)(void *);
static _Thread_local void *disk_context;
static void tdc_set_yield(int (*fn)(void *),void *ctx) {
    assert(!pthread_equal(pthread_self(),replay));
    disk_checkpoint=fn;
    disk_context=ctx;
}
static int tdc_get(uint64_t shape,const void *src,size_t span,void *out,size_t bytes) {
    assert(test_disk && !pthread_equal(pthread_self(),replay));
    assert(disk_checkpoint && disk_context);
    (void)disk_checkpoint(disk_context);
    ++disk_gets;
    if (!saved_src || shape!=saved_key || span!=saved_span || bytes!=saved_total ||
        memcmp(src,saved_src,span)) return 0;
    memcpy(out,saved_out,bytes);
    return 1;
}
static void tdc_put(uint64_t shape,const void *src,size_t span,const void *out,size_t bytes) {
    assert(test_disk && !pthread_equal(pthread_self(),replay));
    assert(!saved_src && !saved_out && shape && span && bytes);
    writing=1;
    while (hold_write) nanosleep(&(struct timespec){.tv_nsec=1000000},NULL);
    saved_src=malloc(span);
    saved_out=malloc(bytes);
    assert(saved_src && saved_out);
    memcpy(saved_src,src,span);
    memcpy(saved_out,out,bytes);
    saved_key=shape; saved_span=span; saved_total=bytes;
    ++disk_puts;
}
static void tdc_reused(size_t bytes) {
    assert(test_disk && pthread_equal(pthread_self(),replay) && bytes==saved_total);
    ++disk_reuses;
}
// The real segmented reader and writer are exercised in t_texture_segments.c.
static unsigned tdc_segment_layers(size_t layer) { (void)layer; return 0; }
static int tdc_lookup(uint64_t shape,const void *src,size_t span,void *out,size_t bytes,int segment) {
    assert(!segment);
    return tdc_get(shape,src,span,out,bytes);
}
static void tdc_segments_reused(unsigned mask,unsigned step,unsigned layers,size_t stride) {
    (void)mask; (void)step; (void)layers; (void)stride;
    abort();
}
#include "../texture_async.h"

static up_async first = UP_ASYNC_INIT, second = UP_ASYNC_INIT, cold = UP_ASYNC_INIT;
static nvn_texdesc desc = {.target=1, .format=0x7b, .width=768, .height=768, .depth=1, .levels=10,
                           .pkg_block_h=2};
static nvn_texlayout layout;
static unsigned char *source, *reference, *buffer;
static size_t total, tail, prefix;
enum { GUARD = 32, FILL = 0xda };

// A failed trylock is not a transfer failure. Poll boundedly so even
// the ARM emulator need not satisfy a sub-millisecond scheduling limit.
#define WAIT_FOR(condition) do { \
    unsigned attempts = 0; \
    while (!(condition)) { \
        if (++attempts == 5000) { \
            fprintf(stderr, "timeout at line %d waiting for %s\n", __LINE__, #condition); \
            abort(); \
        } \
        nanosleep(&(struct timespec){.tv_nsec=1000000}, NULL); \
    } \
} while (0)

static int make_file(uint32_t seed, size_t offset) {
    nvn_tex_layout(&desc, &layout);
    assert(layout.size && layout.layers==(desc.target==4 ? desc.depth : 1u));
    total=0; prefix=offset;
    source = malloc(layout.size);
    assert(source);
    for (size_t i=0; i<layout.size; ++i) {
        seed=seed*1664525u+1013904223u;
        source[i]=(unsigned char)(seed>>24);
    }
    nvn_row_layout rows[16];
    for (unsigned l=0; l<desc.levels; ++l) {
        assert(!nvn_prepare_rows(&desc,l,0,&rows[l]) && rows[l].slices==1);
        total+=(size_t)rows[l].row_bytes*rows[l].rows*layout.layers;
    }
    tail=rows[desc.levels-1].base;
    assert(total && (desc.levels==1 || tail) && tail<layout.size);
    reference=malloc(total+2*GUARD);
    buffer=malloc(total+2*GUARD);
    assert(reference && buffer);
    memset(reference,FILL,total+2*GUARD);
    size_t pos=GUARD;
    for (unsigned l=0; l<desc.levels; ++l) {
        for (unsigned layer=0; layer<layout.layers; ++layer) {
            assert(!nvn_deswizzle(&desc,l,layer,source,reference+pos,rows[l].row_bytes));
            pos+=(size_t)rows[l].row_bytes*rows[l].rows;
        }
    }
    assert(pos==total+GUARD);
    char file[]="/tmp/ocarina-asynctex-XXXXXX";
    int fd=mkstemp(file);
    assert(fd>=0 && !unlink(file));
    size_t done=0;
    while (done<layout.size) {
        ssize_t n=pwrite(fd,source+done,layout.size-done,(off_t)(prefix+done));
        if (n<0 && errno==EINTR) continue;
        assert(n>0);
        done+=(size_t)n;
    }
    return fd;
}

static int offer(up_async *a, int fd, uint64_t serial, uint64_t frame) {
    return up_async_offer(a,&desc,layout.size,layout.layer_size,serial,frame,fd,prefix);
}
static int take(up_async *a, const nvn_texdesc *d, uint64_t serial, uint64_t frame, size_t span) {
    return up_async_take(a,d,layout.size,serial,frame,source,buffer+GUARD,span);
}
static void untouched(void) {
    for (size_t i=0; i<total+2*GUARD; ++i) assert(buffer[i]==FILL);
}
static void release_file(int fd) {
    assert(!close(fd));
    free(buffer); free(reference); free(source);
}

static int registered(up_async *a, int fd, uint64_t serial, uint64_t frame) {
    return up_async_offer_ex(a,&desc,layout.size,layout.layer_size,serial,frame,fd,prefix,1);
}
static void check_cold_transfer(int fd, uint64_t serial, uint64_t frame, unsigned expected) {
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(offer(&cold,fd,serial,frame));
    WAIT_FOR(up_async_read(&cold).prepared>=expected);
    WAIT_FOR(take(&cold,&desc,serial,frame,total));
    assert(!memcmp(buffer,reference,total+2*GUARD));
}

static void check_guard(int fd) {
    up_async a=UP_ASYNC_INIT;
    assert(up_async_start(&a,NULL,0));
    WAIT_FOR(up_async_read(&a).ready);
    unsigned count=0;
    for (unsigned i=0;i<UA_BASE-1;++i) if (ua_slot_limit(&a,i)>=layout.size) ++count;
    assert(count && count<=6);
    for (unsigned i=0;i<count;++i) WAIT_FOR(offer(&a,fd,900+i,50));
    WAIT_FOR(up_async_read(&a).prepared==count);
    WAIT_FOR((assert(!offer(&a,fd,906,51)),up_async_read(&a).reserved));
    WAIT_FOR((assert(!registered(&a,fd,907,51)),up_async_read(&a).guarded));
    assert(!up_async_read(&a).replaced);
    WAIT_FOR(registered(&a,fd,907,66));
    WAIT_FOR(up_async_read(&a).replaced==1);
    up_async_stop(&a);
}
static void check_precision(int fd) {
    up_async a=UP_ASYNC_INIT;
    assert(up_async_start(&a,NULL,0));
    WAIT_FOR(up_async_read(&a).ready);
    // A first observation grants no order bonus for ordinary shapes.
    uint64_t key=ua_key(&desc,layout.size,layout.layer_size);
    uint64_t prev=key==1 ? 2 : key-1;
    pthread_mutex_lock(&a.mu);
    up_order_note(&a.order,prev,7);
    up_order_note(&a.order,key,8);
    up_order_note(&a.order,prev,9);
    pthread_mutex_unlock(&a.mu);
    for (unsigned i=0;i<2;++i) {
        WAIT_FOR(registered(&a,fd,800+i,10+i));
        WAIT_FOR(up_async_read(&a).prepared==i+1);
        WAIT_FOR(up_async_cancel(&a,800+i));
    }
    up_async_stats stats;
    WAIT_FOR((stats=up_async_read(&a)).unused==2);
    assert(stats.weak_order>=2 && !stats.boosted);
    WAIT_FOR((assert(!registered(&a,fd,802,12)),up_async_read(&a).throttled));
    assert(!offer(&a,fd,803,40));
    WAIT_FOR(registered(&a,fd,804,41));
    WAIT_FOR(up_async_read(&a).prepared==3);
    assert(!registered(&a,fd,805,41)); // one probe, even in a burst
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(take(&a,&desc,804,42,total));
    assert(!memcmp(buffer,reference,total+2*GUARD));
    WAIT_FOR(registered(&a,fd,806,42));
    WAIT_FOR((stats=up_async_read(&a)).rewarded==1);
    assert(stats.queued==4 && stats.unused==2 && stats.reused==1 && stats.throttled>=3);
    up_async_stop(&a);
    puts("PASS: prefetch precision, backoff, recovery and large-slot reservation");
}
static void check_cold(const char *dir, uint64_t id) {
    assert(up_async_start(&cold,dir,id));
    WAIT_FOR(up_async_read(&cold).ready);
    assert(!up_async_read(&cold).loaded);
    desc=(nvn_texdesc){.target=4,.format=0x4d,.width=256,.height=256,.depth=7,.levels=9};
    int fd=make_file(76,16384);
    assert(layout.size<=(1u<<20));
    check_guard(fd);
    check_precision(fd);
    for (unsigned i=0; i<10; ++i) check_cold_transfer(fd,22+i,100,1+i);
    WAIT_FOR((assert(!offer(&cold,fd,32,100)), up_async_read(&cold).budget_skip>=1));
    // A full speculative queue still leaves budget for registration.
    for (unsigned i=10; i<12; ++i) {
        WAIT_FOR(registered(&cold,fd,22+i,100));
        WAIT_FOR(up_async_read(&cold).prepared>=1+i);
        memset(buffer,FILL,total+2*GUARD);
        WAIT_FOR(up_async_take_prefix(&cold,&desc,layout.size,22+i,100,source,buffer+GUARD,total,7)==7);
        assert(!memcmp(buffer,reference,total+2*GUARD));
    }
    WAIT_FOR((assert(!registered(&cold,fd,34,100)), up_async_read(&cold).refused>=2));
    release_file(fd);

    // Two GOBs per block, as in the tightly packed 7.37 MiB surface.
    // The automatic layout pads this particular height beyond 8 MiB.
    desc=(nvn_texdesc){.target=1,.format=0x4b,.width=2944,.height=2624,.depth=1,.levels=1,
                      .pkg_block_h=2};
    fd=make_file(321,65536);
    assert(layout.size==2944u*2624u && layout.size==total);
    check_cold_transfer(fd,40,200,13);
    // The first result is consumed, so rejection must not rely on the
    // duplicate-serial check or a full queue. The window then refills.
    WAIT_FOR((assert(!offer(&cold,fd,41,200)), up_async_read(&cold).refused>=3));
    check_cold_transfer(fd,41,240,14);
    assert(!up_async_read(&cold).predicted);
    up_async_stop(&cold);
    release_file(fd);
}

// Mimic the upload partition. Compare the prefix of *each* packed mip
// with the full reference and enforce that no suffix layer was modified.
static void check_group(unsigned group, unsigned layers) {
    size_t pos=GUARD, ref=GUARD;
    for (size_t j=0; j<GUARD; ++j) assert(buffer[j]==FILL);
    for (unsigned l=0; l<desc.levels; ++l) {
        nvn_row_layout row;
        assert(!nvn_prepare_rows(&desc,l,0,&row));
        size_t stride=(size_t)row.row_bytes*row.rows;
        assert(!memcmp(buffer+pos,reference+ref,stride*layers));
        for (size_t j=stride*layers;j<stride*group;++j) assert(buffer[pos+j]==FILL);
        pos+=stride*group;
        ref+=stride*layout.layers;
    }
    assert(ref==total+GUARD);
    for (;pos<total+2*GUARD;++pos) assert(buffer[pos]==FILL);
}
static void check_split(int fd, unsigned mode, unsigned group) {
    up_async a=UP_ASYNC_INIT;
    up_async_set_saver(&a,(int)mode);
    assert(up_async_start(&a,NULL,0));
    WAIT_FOR(up_async_read(&a).ready);
    up_async_window(&a,0,8192,mode!=0,1);
    assert(!up_async_read(&a).loading); // saver tiers and non-high-end devices
    size_t span=ua_span(&a,&desc,layout.size,layout.layer_size);
    unsigned layers=(unsigned)(span/layout.layer_size);
    assert(layers && layers<group && group<=layout.layers && span<layout.size);
    size_t group_bytes=total/layout.layers*group;
    WAIT_FOR(offer(&a,fd,101,0));
    WAIT_FOR(up_async_read(&a).large_prepared==1);
    // An expired candidate can still be reused after registration.
    WAIT_FOR((assert(!registered(&a,fd,101,150)),up_async_read(&a).promoted==1));
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(up_async_take_prefix(&a,&desc,layout.size,101,151,source,buffer+GUARD,group_bytes,group)==layers);
    check_group(group,layers);
    up_async_stats stats;
    WAIT_FOR((stats=up_async_read(&a)).large_reused==1);
    assert(stats.large_queued==1 && stats.queued==1 && stats.duplicates>=1);
    assert(stats.limit_kib==(mode==2?8192u:mode==1?16384u:31744u));
    assert(stats.allocated_kib==(2*span>>10) && stats.allocated_kib<=stats.limit_kib);
    assert(stats.prefix_kib==((total/layout.layers*layers)>>10));
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(offer(&a,fd,102,200));
    WAIT_FOR(up_async_read(&a).large_prepared==2);
    source[span-1]^=1;
    WAIT_FOR((assert(!up_async_take_prefix(&a,&desc,layout.size,102,201,source,buffer+GUARD,group_bytes,group)),
              up_async_read(&a).changed!=0));
    source[span-1]^=1;
    untouched();
    WAIT_FOR(offer(&a,fd,103,300));
    WAIT_FOR(up_async_read(&a).large_prepared==3);
    assert(!up_async_take_prefix(&a,&desc,layout.size,103,301,source,buffer+GUARD,group_bytes-1,group));
    untouched();
    WAIT_FOR(offer(&a,fd,104,400));
    WAIT_FOR(up_async_cancel(&a,104));
    WAIT_FOR(up_async_read(&a).cancelled>=1);
    assert(!up_async_take_prefix(&a,&desc,layout.size,104,401,source,buffer+GUARD,group_bytes,group));
    untouched();
    up_async_stop(&a);
}
static int demand_known(up_async *a, const nvn_texdesc *d, uint64_t frame) {
    up_async_demand(a,d,layout.size,layout.layer_size,frame);
    pthread_mutex_lock(&a->mu);
    int known=a->order.previous==ua_key(d,layout.size,layout.layer_size);
    pthread_mutex_unlock(&a->mu);
    return known;
}
static int package_offer(up_async *a,int fd,uint64_t serial,uint64_t frame,int packaged) {
    return up_async_offer_package(a,&desc,layout.size,layout.layer_size,serial,frame,
                                  fd,prefix,1,layout.size,packaged);
}
static void check_durable(const char *dir,int fd) {
    char sub[UP_HISTORY_PATH],path[UP_HISTORY_PATH];
    assert(snprintf(sub,sizeof sub,"%s/cache/textures-v1",dir)>0 && !mkdir(sub,0700));
    assert(ua_order_path(path,dir,""));
    up_async a=UP_ASYNC_INIT, b=UP_ASYNC_INIT;
    test_disk=1;
    assert(up_async_start(&a,dir,100));
    WAIT_FOR(up_async_read(&a).ready);
    nvn_texdesc prev=desc;
    uint64_t key=ua_key(&desc,layout.size,layout.layer_size);
    do { ++prev.format; } while (ua_key(&prev,layout.size,layout.layer_size)%UP_ORDER_CAP==key%UP_ORDER_CAP);
    WAIT_FOR(demand_known(&a,&prev,1));
    WAIT_FOR(demand_known(&a,&desc,2));
    WAIT_FOR(demand_known(&a,&prev,3));
    WAIT_FOR(demand_known(&a,&desc,4));
    WAIT_FOR(up_async_read(&a).order_saved);
    // Keep the worker inside the simulated disk enqueue. Replay can
    // already verify and consume the immutable data without waiting.
    hold_write=1;
    WAIT_FOR(package_offer(&a,fd,1,100,1));
    WAIT_FOR(writing);
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(take(&a,&desc,1,101,total));
    assert(!memcmp(buffer,reference,total+2*GUARD));
    assert(up_async_read(&a).disk_ready==1);
    hold_write=0;
    up_async_stop(&a);
    assert(disk_gets==1 && disk_puts==1 && !disk_reuses && saved_total==total);
    assert(!memcmp(saved_out,reference+GUARD,total));
    // New build ID, new serial. Only confirmed shape transitions survive.
    assert(up_async_start(&b,dir,200));
    WAIT_FOR(up_async_read(&b).ready);
    assert(b.stats.order_loaded==1 && !b.order.previous);
    WAIT_FOR(demand_known(&b,&prev,7));
    WAIT_FOR(package_offer(&b,fd,2,8,1));
    WAIT_FOR(up_async_read(&b).prepared==1);
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(take(&b,&desc,2,9,total));
    assert(!memcmp(buffer,reference,total+2*GUARD));
    WAIT_FOR(package_offer(&b,fd,3,100,1));
    WAIT_FOR(up_async_read(&b).prepared==2);
    memset(buffer,FILL,total+2*GUARD);
    source[tail]^=1;
    WAIT_FOR((assert(!take(&b,&desc,3,101,total)),up_async_read(&b).changed));
    source[tail]^=1;
    untouched();
    WAIT_FOR(package_offer(&b,fd,4,200,0));
    WAIT_FOR(up_async_read(&b).prepared==3);
    WAIT_FOR(take(&b,&desc,4,201,total));
    assert(!memcmp(buffer,reference,total+2*GUARD));
    up_async_stop(&b);
    assert(disk_gets==3 && disk_puts==1 && disk_reuses==1 && b.stats.boosted==1);
    test_disk=0;
    free(saved_src); free(saved_out);
    saved_src=saved_out=NULL;
    // Simulate registration before the previous shape enters replay.
    up_async pending=UP_ASYNC_INIT;
    pending.ready=1;
    pending.order=b.order;
    pending.order.previous=0;
    pending.stats.stream_on=1;
    assert(offer(&pending,fd,11,1) && offer(&pending,fd,12,1));
    assert(!offer(&pending,fd,13,1) && pending.stats.limited==1);
    assert(demand_known(&pending,&prev,2) && pending.stats.order_promoted==2);
    assert(!up_order_confident(&pending.order,key,15));
    pthread_cond_destroy(&pending.cv);
    pthread_mutex_destroy(&pending.mu);
    up_order empty;
    assert(!ua_order_load(&empty,dir,99) && !empty.previous);
    int corrupt=open(path,O_WRONLY);
    assert(corrupt>=0 && !ftruncate(corrupt,7) && !close(corrupt));
    assert(!ua_order_load(&empty,dir,up_history_id("ocarina-native","order-v1")));
    assert(!unlink(path) && !rmdir(sub));
    puts("PASS: worker-only disk lookup, live validation, persistent transitions and duplicate throttle");
}
static void check_window(int fd) {
    up_async a=UP_ASYNC_INIT;
    assert(up_async_start(&a,NULL,0));
    WAIT_FOR(up_async_read(&a).ready);
    up_async_window(&a,1,2048,1,1);
    assert(!up_async_read(&a).loading);
    WAIT_FOR((up_async_window(&a,2,4096,1,1),up_async_read(&a).loading));
    assert(up_async_read(&a).limit_kib==55u*1024);
    // Only two of the ordinary slots fit this prefix. The third one
    // must be prepared in the burst pool, without replacing a result.
    for (unsigned i=0; i<3; ++i) WAIT_FOR(offer(&a,fd,501+i,2));
    up_async_stats stats;
    WAIT_FOR((stats=up_async_read(&a)).prepared==3);
    assert(stats.burst_queued==3 && !stats.replaced && stats.allocated_kib<=stats.limit_kib);
    WAIT_FOR((up_async_window(&a,3,4096,1,0),
              (stats=up_async_read(&a)).trimmed && stats.allocated_kib==(4*ua_span(&a,&desc,layout.size,layout.layer_size)>>10)));
    assert(!stats.loading && stats.limit_kib==31u*1024);
    assert(up_async_cancel(&a,501));
    assert(up_async_cancel(&a,502));
    nvn_texdesc previous=desc;
    previous.format++;
    WAIT_FOR(demand_known(&a,&previous,41));
    WAIT_FOR(demand_known(&a,&desc,42));
    WAIT_FOR(demand_known(&a,&previous,43));
    // A mapped piece ending after one complete layer is still useful.
    size_t layer=layout.layer_size;
    assert(!up_async_offer_span(&a,&desc,layout.size,layer,601,43,fd,prefix,1,layer-1));
    assert(!up_async_offer_span(&a,&desc,layout.size,layer,601,43,fd,prefix,1,layout.size));
    WAIT_FOR(up_async_offer_span(&a,&desc,layout.size,layer,601,43,fd,prefix,1,layer));
    WAIT_FOR(up_async_read(&a).prepared==4);
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(up_async_take_prefix(&a,&desc,layout.size,601,44,source,buffer+GUARD,
                                   total/layout.layers*24,24)==1);
    check_group(24,1);
    WAIT_FOR((stats=up_async_read(&a)).boost_hits==1);
    assert(stats.transitions==2 && stats.boosted==1 && stats.large_reused==1);
    WAIT_FOR((up_async_window(&a,45,4096,1,1),up_async_read(&a).loading));
    WAIT_FOR((up_async_pressure(&a,1),(stats=up_async_read(&a)).ready &&
              !stats.loading && !stats.allocated_kib));
    assert(stats.limit_kib==31u*1024);
    up_async_stop(&a);
}
static void check_snapshot(void) {
    up_async a=UP_ASYNC_INIT;
    size_t layer=layout.layer_size;
    nvn_texdesc tagged=desc;
    tagged.pkg_block_h=17;
    assert(ua_shape(&tagged,layout.size));
    tagged.pkg_block_h=23;
    assert(!ua_shape(&tagged,layout.size));
    assert(up_async_start(&a,NULL,0));
    WAIT_FOR(up_async_read(&a).ready);
    assert(!ua_offer_source(&a,&desc,layout.size,layer,710,1,-1,0,0,layer,NULL));
    assert(!ua_offer_source(&a,&desc,layout.size,layer,710,1,-1,0,0,layer*2,source));
    uint8_t *scratch=malloc(layer);
    assert(scratch);
    memcpy(scratch,source,layer);
    WAIT_FOR(ua_offer_source(&a,&desc,layout.size,layer,710,1,-1,0,0,layer,scratch));
    memset(scratch,0,layer);
    free(scratch);
    WAIT_FOR(up_async_read(&a).large_prepared==1);
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(up_async_take_prefix(&a,&desc,layout.size,710,2,source,buffer+GUARD,total,layout.layers)==1);
    check_group(layout.layers,1);
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(ua_offer_source(&a,&desc,layout.size,layer,711,3,-1,0,0,layer,source));
    source[layer-1]^=1;
    WAIT_FOR(up_async_read(&a).large_prepared==2);
    WAIT_FOR((assert(!up_async_take_prefix(&a,&desc,layout.size,711,4,source,buffer+GUARD,total,layout.layers)),
              up_async_read(&a).changed==1));
    source[layer-1]^=1;
    untouched();
    up_async_stop(&a);
    up_async saver=UP_ASYNC_INIT;
    up_async_set_saver(&saver,1);
    assert(up_async_start(&saver,NULL,0));
    WAIT_FOR(up_async_read(&saver).ready);
    assert(!ua_offer_source(&saver,&desc,layout.size,layer,712,1,-1,0,0,layer,source));
    up_async_stop(&saver);
}
static int set_headroom(up_async *a, uint64_t frame, uint64_t mib) {
    up_async_window(a,frame,mib,1,0);
    pthread_mutex_lock(&a->mu);
    int ok=a->stream_mib==mib;
    pthread_mutex_unlock(&a->mu);
    return ok;
}
// Demand learns a shape, not a serial, address or copy. Cold and disabled
// runs keep their old limits. The second live serial must fit the remaining
// budget without evicting the prepared first serial or splitting a layer.
static void check_stream(int fd, unsigned group, int previously_excluded) {
    size_t bytes=layout.size, layer=layout.layer_size;
    up_async off=UP_ASYNC_INIT;
    assert(up_async_start(&off,NULL,0));
    WAIT_FOR(up_async_read(&off).ready);
    size_t cold_span=ua_span(&off,&desc,bytes,layer);
    up_async_demand(&off,&desc,bytes,layer,1);
    assert(!up_async_read(&off).stream_on && ua_span(&off,&desc,bytes,layer)==cold_span);
    assert((cold_span==0)==previously_excluded);
    up_async_stop(&off);

    assert(!setenv("DM_VK_SCENE_PREP","1",1));
    up_async a=UP_ASYNC_INIT;
    assert(up_async_start(&a,NULL,0));
    WAIT_FOR(up_async_read(&a).stream_on);
    assert(ua_span(&a,&desc,bytes,layer)==cold_span);
    if (!cold_span) assert(!registered(&a,fd,951,1));
    up_async_demand(&a,&desc,bytes,layer,2);
    size_t lookup=scene_stream_span(bytes,layer,layout.layers,8u<<20,12u<<20);
    assert(lookup && ua_span(&a,&desc,bytes,layer)==lookup);
    WAIT_FOR(set_headroom(&a,2,previously_excluded ? 1900 : 2560));
    size_t full=scene_stream_span(bytes,layer,layout.layers,2u<<20,12u<<20);
    if (previously_excluded) {
        assert(!full);
        WAIT_FOR((assert(!registered(&a,fd,951,2)),up_async_read(&a).stream_deferred));
        WAIT_FOR(set_headroom(&a,2,4096));
        full=layer;
    } else assert(full && full<cold_span && cold_span<lookup);
    nvn_texdesc other=desc;
    other.flags^=4;
    assert(ua_span(&a,&other,bytes,layer)==cold_span);
    size_t group_bytes=total/layout.layers*group;
    assert(full/layer<group);
    WAIT_FOR(registered(&a,fd,952,3));
    WAIT_FOR(up_async_read(&a).large_prepared==1);
    if (!previously_excluded) {
        WAIT_FOR(registered(&a,fd,953,3));
        WAIT_FOR(up_async_read(&a).large_prepared==2);
        assert(2*full<=(4u<<20));
    }
    WAIT_FOR((assert(!registered(&a,fd,954,3)),up_async_read(&a).stream_deferred));
    up_async_stats stats;
    WAIT_FOR((stats=up_async_read(&a)).stream_demand==1);
    assert(stats.allocated_kib<=stats.limit_kib && !stats.replaced);
    assert(stats.stream_queued==(previously_excluded ? 1u : 2u));
    assert(!stats.stream_fallback);
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(up_async_take_prefix(&a,&desc,bytes,952,4,source,buffer+GUARD,group_bytes,group)==full/layer);
    check_group(group,(unsigned)(full/layer));
    if (!previously_excluded) {
        memset(buffer,FILL,total+2*GUARD);
        WAIT_FOR(up_async_take_prefix(&a,&desc,bytes,953,4,source,buffer+GUARD,group_bytes,group)==full/layer);
        check_group(group,(unsigned)(full/layer));
    }
    WAIT_FOR((stats=up_async_read(&a)).stream_kib && stats.stream_reused==stats.stream_queued);
    assert(stats.stream_kib==stats.prefix_kib);
    // Two validated hits, a costly upload and ample RAM earn a longer lead.
    WAIT_FOR(set_headroom(&a,42,4096));
    pthread_mutex_lock(&a.mu);
    assert(up_history_observe(&a.history,ua_key(&desc,bytes,layer),9000000,0));
    pthread_mutex_unlock(&a.mu);
    size_t grown=previously_excluded ? layer :
        scene_stream_span(bytes,layer,layout.layers,6u<<20,12u<<20);
    assert(previously_excluded || (grown>cold_span && grown<lookup));
    // A dirty last byte must reject the entire prefix and reduce the next lead.
    WAIT_FOR(registered(&a,fd,955,42));
    WAIT_FOR(up_async_read(&a).large_prepared==stats.stream_queued+1);
    source[grown-1]^=1;
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR((assert(!up_async_take_prefix(&a,&desc,bytes,955,43,source,buffer+GUARD,group_bytes,group)),
              up_async_read(&a).changed==1));
    untouched();
    source[grown-1]^=1;
    WAIT_FOR(registered(&a,fd,957,80));
    WAIT_FOR(up_async_read(&a).large_prepared==stats.stream_queued+2);
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(up_async_take_prefix(&a,&desc,bytes,957,81,source,buffer+GUARD,group_bytes,group)==full/layer);
    check_group(group,(unsigned)(full/layer));
    up_async_pressure(&a,1);
    assert(!registered(&a,fd,956,82));
    up_async_stop(&a);

    up_async saver=UP_ASYNC_INIT;
    up_async_set_saver(&saver,2);
    assert(up_async_start(&saver,NULL,0));
    WAIT_FOR(up_async_read(&saver).ready);
    up_async_demand(&saver,&desc,bytes,layer,1);
    assert(ua_span(&saver,&desc,bytes,layer)==scene_stream_span(bytes,layer,layout.layers,2u<<20,4u<<20));
    up_async_stop(&saver);
    assert(!unsetenv("DM_VK_SCENE_PREP"));
}
static void check_source_reads(int fd) {
    const size_t bytes=layout.size;
    up_async a=UP_ASYNC_INIT;
    assert(!setenv("DM_VK_SCENE_PREP","1",1));
    assert(up_async_start(&a,NULL,0));
    WAIT_FOR(up_async_read(&a).stream_on);
    WAIT_FOR(set_headroom(&a,1,2047));
    assert(!up_async_lead(&a,101,1,fd,prefix,bytes,bytes));
    WAIT_FOR(set_headroom(&a,2,2304));
    assert(!up_async_lead(&a,101,2,fd,prefix,bytes,bytes-1));
    assert(!up_async_lead(&a,101,2,fd,INT64_MAX-bytes+1,bytes,bytes));
    // A scene entry can consume the ordinary ticket and byte limits
    // with small registrations before the first large surface arrives.
    pthread_mutex_lock(&a.mu);
    a.offers=12;
    a.spent=12u<<20;
    pthread_mutex_unlock(&a.mu);
    WAIT_FOR(registered(&a,fd,101,2));
    WAIT_FOR(up_async_read(&a).large_prepared==1);
    assert(!registered(&a,fd,102,2));
    WAIT_FOR(up_async_lead(&a,101,2,fd,prefix,bytes,bytes));
    assert(!up_async_lead(&a,101,2,fd,prefix,bytes,bytes));
    WAIT_FOR(up_async_lead(&a,102,2,fd,prefix,bytes,bytes));
    assert(!up_async_lead(&a,103,2,fd,prefix,bytes,bytes));
    up_async_stats st;
    WAIT_FOR((st=up_async_read(&a)).read_done==2);
    assert(st.reserved_prefix==1 && st.read_jobs==2 && st.read_kib==8192);
    assert(!st.read_errors && !st.reused && !st.read_cancel && st.allocated_kib<=st.limit_kib);
    pthread_mutex_lock(&a.mu);
    unsigned beyond_prefix=0;
    size_t layer_prefix=ua_span(&a,&desc,bytes,layout.layer_size);
    for (unsigned i=0;i<UA_LEADS;++i) if (a.lead[i].serial==101)
        beyond_prefix=a.lead[i].offset==prefix+layer_prefix+(4u<<20);
    pthread_mutex_unlock(&a.mu);
    assert(beyond_prefix);
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(up_async_take_prefix(&a,&desc,bytes,101,3,source,buffer+GUARD,
                                  total,layout.layers)==layer_prefix/layout.layer_size);
    check_group(layout.layers,(unsigned)(layer_prefix/layout.layer_size));
    // A short read fails closed. Cache warming never manufactures a
    // decoded result and cannot read from a guest address.
    WAIT_FOR(set_headroom(&a,35,2304));
    WAIT_FOR(up_async_lead(&a,103,35,fd,prefix+bytes,bytes,bytes));
    WAIT_FOR((st=up_async_read(&a)).read_errors==1);
    assert(st.reused==1 && st.prepared==1);
    assert(st.read_matched==1 && st.read_before_kib==4096);
    up_async_pressure(&a,1);
    assert(!up_async_lead(&a,104,35,fd,prefix,bytes,bytes));
    up_async_stop(&a);
    assert(!unsetenv("DM_VK_SCENE_PREP"));
    puts("PASS: large-array source reader, reserved prefix, deduplication, EOF and pressure");
}
static void check_progressive(int fd) {
    // Hold the worker reference until after replay releases its prefix.
    // Simulate the boundary after two of three completed mip chains.
    up_async a=UP_ASYNC_INIT;
    a.ready=1;
    a.stats.stream_on=1;
    const size_t layer=layout.layer_size, group_bytes=total/layout.layers*24;
    for (unsigned dirty=0;dirty<2;++dirty) {
        uint64_t serial=80+dirty, frame=100+dirty*50;
        assert(up_async_offer_package(&a,&desc,layout.size,layer,serial,frame,fd,prefix,1,3*layer,1));
        unsigned i=0;
        while (i<UA_BASE && a.slots[i].state!=UA_PENDING) ++i;
        assert(i<UA_BASE);
        up_async_slot *s=&a.slots[i];
        s->state=UA_WORKING;
        assert(ua_prepare(&a,s,i)==1 && s->ready_layers==2);
        uint64_t shape=ua_disk_shape(s,layer);
        ++s->layers;
        assert(ua_disk_shape(s,layer)!=shape);
        --s->layers;
        memset(buffer,FILL,total+2*GUARD);
        if (dirty) source[2*layer-1]^=1;
        unsigned got=up_async_take_prefix(&a,&desc,layout.size,serial,frame+1,
                                           source,buffer+GUARD,group_bytes,24);
        if (dirty) {
            source[2*layer-1]^=1;
            assert(!got);
            untouched();
        } else {
            assert(got==2);
            check_group(24,2);
        }
        assert(s->state==UA_BORROWED && s->owners==1 && s->cancelled);
        assert(!up_async_cancel(&a,serial));
        ua_release_owner(s);
        assert(s->state==UA_FREE && !s->owners);
    }
    assert(a.stats.slices==2 && a.slice_hits==1 && a.changed==1);
    for (unsigned i=0;i<UA_N;++i) free(a.slots[i].data);
    pthread_cond_destroy(&a.cv);
    pthread_mutex_destroy(&a.mu);
    puts("PASS: incremental mip-major publication, shared slot lifetime and dirty prefix");
}
static void check_demand_lane(int fd) {
    up_async a=UP_ASYNC_INIT;
    a.ready=1;
    a.stats.stream_on=1;
    size_t bytes=layout.size, layer=layout.layer_size;
    assert(layer>(4u<<20) && layer<=(6u<<20));
    assert(set_headroom(&a,1,2200));
    up_async_demand(&a,&desc,bytes,layer,1);
    assert(ua_file_span(&a,&desc,bytes,layer,0)==layer);
    a.spent=12u<<20;
    a.offers=12;
    a.used_reserve=1;
    assert(!offer(&a,fd,511,2)); // construction cannot spend demand tickets
    assert(registered(&a,fd,511,2));
    up_async_slot *s=&a.slots[UA_BASE-1];
    assert(s->span==layer && s->state==UA_PENDING && s->streaming && !s->packaged);
    assert(a.demand_spent==layer && a.demand_offers==1 && a.stats.demand_lane==1);
    assert(a.spent==(12u<<20) && a.offers==12);
    s->state=UA_WORKING;
    assert(ua_demand_retry(&a,&desc,bytes,layer,512,2));
    assert(!ua_demand_retry(&a,&desc,bytes,layer,511,2));
    assert(ua_prepare(&a,s,UA_BASE-1)==1);
    s->state=UA_DONE;
    memset(buffer,FILL,total+2*GUARD);
    assert(up_async_take_prefix(&a,&desc,bytes,511,3,source,buffer+GUARD,total,layout.layers)==1);
    check_group(layout.layers,1);
    assert(!registered(&a,fd,512,4)); // the remaining allowance cannot fit another layer
    assert(a.stats.stream_budget>=2 && a.demand_offers==1);
    assert(set_headroom(&a,31,2700));
    assert(up_history_observe(&a.history,ua_key(&desc,bytes,layer),9000000,1));
    size_t want=ua_file_span(&a,&desc,bytes,layer,1);
    // A byte-checked file-only hit now permits looking up a second layer.
    assert(want==2*layer && ua_file_span(&a,&desc,bytes,layer,0)==want);
    assert(up_async_offer_package(&a,&desc,bytes,layer,513,31,fd,prefix,1,want,1));
    assert(!a.demand_offers && !a.demand_spent && a.stats.wide_slot==1);
    assert(s->state==UA_PENDING && s->packaged && s->span==want && s->span>UA_MAX);
    s->state=UA_WORKING;
    assert(ua_prepare(&a,s,UA_BASE-1)==1);
    s->state=UA_DONE;
    memset(buffer,FILL,total+2*GUARD);
    assert(up_async_take_prefix(&a,&desc,bytes,513,32,source,buffer+GUARD,total,layout.layers)==2);
    check_group(layout.layers,2);
    assert(set_headroom(&a,61,2200));
    // A new file offset can spend layout credit from the earlier validated
    // file transfer, but it cannot claim the old offset's exact identity.
    assert(up_async_offer_package(&a,&desc,bytes,layer,516,61,fd,prefix+1,1,layer,0));
    assert(!ua_file_verified(&a,s) && s->file_segment && a.stats.relocated_segments==1);
    s->state=UA_FREE;
    assert(set_headroom(&a,91,2200));
    assert(registered(&a,fd,514,91));
    s->state=UA_WORKING;
    assert(ua_prepare(&a,s,UA_BASE-1)==1 && s->capacity==layer);
    s->state=UA_DONE;
    up_async_pressure(&a,1);
    assert(!registered(&a,fd,515,92));
    free(s->data);
    pthread_cond_destroy(&a.cv);
    pthread_mutex_destroy(&a.mu);
    puts("PASS: demand reserve, whole-layer admission, validated wide slot and shrink");
}
static void check_compact(int fd) {
    up_async a=UP_ASYNC_INIT;
    a.ready=1;
    a.stats.stream_on=1;
    // Only the normal slots are open. Reserve both large slots, so
    // registering the next array can use a compact first layer only.
    assert(set_headroom(&a,1,4096));
    a.slots[4].state=a.slots[5].state=UA_WORKING;
    assert(!offer(&a,fd,811,2));
    assert(registered(&a,fd,811,2));
    up_async_slot *s=&a.slots[2];
    assert(s->state==UA_PENDING && s->compact && s->layers==1 && !s->packaged);
    assert(a.spent==layout.layer_size && a.offers==1 && !a.used_reserve);
    s->state=UA_WORKING;
    assert(ua_prepare(&a,s,2)==1);
    s->state=UA_DONE;
    memset(buffer,FILL,total+2*GUARD);
    assert(up_async_take_prefix(&a,&desc,layout.size,811,3,source,buffer+GUARD,total,layout.layers)==1);
    check_group(layout.layers,1);
    assert(a.stats.compact_queued==1 && a.compact_reused==1);
    // Never spend the emergency ticket or a partial layer for fallback.
    a.spent=(12u<<20)-layout.layer_size+1;
    assert(!registered(&a,fd,812,4));
    assert(a.offers==1 && !a.used_reserve);
    // A narrower first GPU group can still consume an intact subrange
    // of a larger prepared mip-major prefix.
    a.slots[4].state=UA_FREE;
    assert(registered(&a,fd,813,40));
    up_async_slot *larger=&a.slots[4];
    assert(larger->state==UA_PENDING && larger->layers>2);
    larger->state=UA_WORKING;
    assert(ua_prepare(&a,larger,4)==1);
    larger->state=UA_DONE;
    memset(buffer,FILL,total+2*GUARD);
    assert(up_async_take_prefix(&a,&desc,layout.size,813,41,source,buffer+GUARD,
                                total/layout.layers*2,2)==2);
    check_group(2,2);
    free(larger->data);
    free(s->data);
    pthread_cond_destroy(&a.cv);
    pthread_mutex_destroy(&a.mu);
}
static void check_wave(int fd,unsigned count,unsigned group) {
    for (unsigned pass=0;pass<5;++pass) {
        up_async a=UP_ASYNC_INIT;
        a.ready=1;
        a.stats.stream_on=1;
        size_t bytes=layout.size, layer=layout.layer_size;
        assert(set_headroom(&a,1,2200));
        if (pass<3) {
            up_async_demand(&a,&desc,bytes,layer,1);
            assert(up_history_observe(&a.history,ua_key(&desc,bytes,layer),110000000,1));
            size_t want=ua_file_span(&a,&desc,bytes,layer,1);
            assert(up_async_offer_package(&a,&desc,bytes,layer,900,2,fd,prefix,1,want,1));
        } else {
            // A first-use file-only registration has no demand history.
            // An exact second group fits, a piece one byte shorter must
            // keep the first group without crossing the mapping.
            size_t want=ua_file_span(&a,&desc,bytes,layer,0);
            assert(want==count*layer);
            size_t extent=2*want-(pass==4);
            assert(ua_offer_checked(&a,&desc,bytes,layer,900,2,fd,prefix,1,
                                    want,NULL,0,extent));
            assert(a.spent==want && !a.wave_spent);
            if (pass==4) {
                assert(!a.stats.wave_armed && a.stats.wave_short==1);
                pthread_cond_destroy(&a.cv);
                pthread_mutex_destroy(&a.mu);
                continue;
            }
            assert(a.stats.wave_cold==1 && !a.slots[UA_BASE-1].file_segment);
        }
        up_async_slot *s=&a.slots[UA_BASE-1];
        assert(s->wave==1 && s->layers==count && a.stats.wave_armed==1);
        s->state=UA_WORKING;
        assert(ua_prepare(&a,s,UA_BASE-1)==1 && s->capacity>=2*s->span);
        s->state=UA_DONE;
        assert(set_headroom(&a,2,2200) && ua_pick_wave(&a)==UA_N);
        assert(set_headroom(&a,3,2200));
        a.pressure=1;
        assert(ua_pick_wave(&a)==UA_N);
        a.pressure=0;
        assert(ua_pick_wave(&a)==UA_BASE-1);
        assert(a.wave_spent==count*layer && a.wave_last==3);
        assert(s->ready_layers==count && s->layers==2*count && s->disk_step==count);
        s->state=UA_WORKING;
        if (pass!=2) {
            assert(ua_prepare(&a,s,UA_BASE-1)==1);
            s->state=UA_DONE;
        }
        size_t dst=total/layout.layers*group;
        memset(buffer,FILL,total+2*GUARD);
        if (pass==1) source[2*count*layer-1]^=1;
        unsigned got=up_async_take_prefix(&a,&desc,bytes,900,4,source,buffer+GUARD,dst,group);
        if (!pass || pass==3) {
            assert(got==2*count && a.wave_used==1);
            assert(a.wave_kib==((dst/group*count)>>10));
            check_group(group,2*count);
        } else if (pass==1) {
            source[2*count*layer-1]^=1;
            assert(!got && a.changed && !a.wave_used);
            untouched();
        } else {
            assert(got==count && s->state==UA_BORROWED && s->cancelled && !a.wave_used);
            check_group(group,count);
            ua_release_owner(s);
        }
        assert(s->state==UA_FREE);
        free(s->data);
        pthread_cond_destroy(&a.cv);
        pthread_mutex_destroy(&a.mu);
    }
    puts("PASS: paced array extension, cold file coverage, short mapping, dirty second group and early prefix");
}
static void check_scene_pair(int fd,unsigned count,unsigned group) {
    up_async a=UP_ASYNC_INIT;
    a.ready=1;
    a.stats.stream_on=1;
    assert(set_headroom(&a,1,2200) && !a.stats.loading);
    size_t layer=layout.layer_size, cap=0;
    for (unsigned i=0;i<UA_BASE;++i) cap+=2*ua_slot_limit(&a,i);
    assert(cap==(31u<<20));
    if (count==1) assert(layer>(4u<<20) && layer<=ua_slot_limit(&a,4));
    else assert(count*layer<=(4u<<20) && (count+1)*layer>(4u<<20));
    assert(ua_span(&a,&desc,layout.size,layer)==count*layer);
    up_async_demand(&a,&desc,layout.size,layer,1);
    assert(up_history_observe(&a.history,ua_key(&desc,layout.size,layer),110000000,1));
    assert(registered(&a,fd,821,2) && registered(&a,fd,822,2));
    assert(a.spent==2*count*layer && !a.stats.replaced);
    for (unsigned i=4;i<6;++i) {
        up_async_slot *s=a.slots+i;
        assert(s->state==UA_PENDING && s->streaming && s->layers==count);
        assert(s->span==count*layer && s->span<=ua_slot_limit(&a,i));
        s->state=UA_WORKING;
        assert(ua_prepare(&a,s,i)==1 && s->capacity==s->span);
        s->state=UA_DONE;
    }
    size_t dst=total/layout.layers*group;
    memset(buffer,FILL,total+2*GUARD);
    assert(up_async_take_prefix(&a,&desc,layout.size,821,3,source,buffer+GUARD,dst,group)==count);
    check_group(group,count);
    memset(buffer,FILL,total+2*GUARD);
    source[count*layer-1]^=1;
    assert(!up_async_take_prefix(&a,&desc,layout.size,822,3,source,buffer+GUARD,dst,group));
    source[count*layer-1]^=1;
    untouched();
    assert(a.changed==1 && !ua_file_layout_known(&a,a.slots+5));
    free(a.slots[4].data);
    free(a.slots[5].data);
    pthread_cond_destroy(&a.cv);
    pthread_mutex_destroy(&a.mu);
}
static void check_large(void) {
    // 90-layer ASTC mip chain and 8-layer, odd-sized two-byte surface.
    desc=(nvn_texdesc){.target=4,.format=0x80,.width=1365,.height=1365,.depth=90,
                       .levels=11,.pkg_block_h=1};
    int fd=make_file(11,4096);
    assert(layout.size>48u*1024*1024 && layout.layer_size<=(1u<<20));
    check_progressive(fd);
    check_compact(fd);
    check_scene_pair(fd,6,24);
    check_wave(fd,6,24);
    for (unsigned mode=0;mode<3;++mode) check_split(fd,mode,24);
    // Same layout, storage-image capability. Exercise a file hit, then
    // flip the last byte of the prefix to force the normal upload path.
    desc.flags |= 4;
    check_split(fd,0,24);
    desc.flags &= ~4u;
    puts("PASS: storage array file prefix and live byte mismatch");
    check_window(fd);
    check_snapshot();
    check_stream(fd,24,0);
    check_source_reads(fd);
    release_file(fd);
    desc=(nvn_texdesc){.target=4,.format=6,.width=1775,.height=1175,.depth=8,.levels=1,
                       .pkg_block_h=1};
    fd=make_file(37,8192);
    assert(layout.size>(16u<<20) && layout.size<=(33u<<20));
    check_scene_pair(fd,1,4);
    check_wave(fd,1,4);
    check_split(fd,0,4);
    check_source_reads(fd);
    release_file(fd);
    desc=(nvn_texdesc){.target=4,.format=6,.width=1800,.height=1380,.depth=8,.levels=1,
                       .pkg_block_h=1};
    fd=make_file(43,8192);
    assert(layout.size>(33u<<20) && layout.layer_size<=(8u<<20));
    check_stream(fd,8,1);
    check_demand_lane(fd);
    release_file(fd);
    puts("PASS: learned texture streaming, intact layers, reserved slot, retry budget and dirty fallback");
    desc=(nvn_texdesc){.target=4,.format=0x4b,.width=128,.height=128,.depth=200,.levels=8};
    fd=make_file(12,4096);
    assert(layout.size<=(8u<<20));
    up_async a=UP_ASYNC_INIT;
    assert(up_async_start(&a,NULL,0));
    WAIT_FOR(up_async_read(&a).ready);
    WAIT_FOR(offer(&a,fd,301,0));
    WAIT_FOR(up_async_read(&a).prepared==1);
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(up_async_take_prefix(&a,&desc,layout.size,301,1,source,buffer+GUARD,total,200)==200);
    assert(!memcmp(buffer,reference,total+2*GUARD));
    up_async_stop(&a);
    release_file(fd);
    puts("PASS: cold 90-layer mip prefix, 8-layer split surface, 200-layer full reuse, RAM tiers and cancellation");
}

// Hold back worker creation until all neighbours are queued. Exercise the
// actual reader under its normal mutex, with no dependency on thread timing.
static void check_pages(int fd) {
    up_async a=UP_ASYNC_INIT;
    a.ready=1;
    a.stats.stream_on=1;
    const size_t n=16384, mb=1u<<20;
    uint64_t lo=prefix, hi=prefix+layout.size;
    nvn_texdesc d=desc;
    d.width=d.height=128;
    d.levels=8;
    assert(scene_page_due(100,100,0,0,0)==0);
    assert(scene_page_due(101,100,0,0,0)==1);
    assert(scene_page_due(101,100,101,1,0)==0);
    assert(scene_page_due(99,100,0,0,0)<0 && scene_page_due(103,100,101,1,1)<0);
    assert(scene_page_due(104,100,103,SCENE_TRIES,0)<0);
    assert(scene_page_due(101+SCENE_RECENT,100,100,0,0)<0);
    assert(set_headroom(&a,1,2500));
    // One 4 KiB gap and two views with overlapping byte ranges.
    assert(up_async_tiny(&a,&d,3,1,fd,lo,hi,lo+n+4096,n));
    assert(up_async_tiny(&a,&d,2,1,fd,lo,hi,lo+2*n,n));
    assert(up_async_tiny(&a,&d,1,1,fd,lo,hi,lo,n));
    pthread_mutex_lock(&a.mu);
    assert(ua_read_tiny(&a) && !ua_read_tiny(&a));
    assert(a.stats.tiny_done==3 && a.stats.tiny_joined==2 && a.stats.tiny_kib==48);
    assert(a.stats.padded==1 && a.stats.overlap==1 && a.stats.pad_bytes==4096);
    assert(a.tiny_spent==3*n+4096);
    pthread_mutex_unlock(&a.mu);
    // A second gap would cross the cap. No gap at all when byte budget is exhausted.
    assert(up_async_tiny(&a,&d,4,2,fd,lo,hi,lo,n));
    assert(up_async_tiny(&a,&d,5,2,fd,lo,hi,lo+n+4097,n));
    pthread_mutex_lock(&a.mu);
    assert(ua_read_tiny(&a) && a.stats.tiny_done==4);
    assert(ua_read_tiny(&a) && a.stats.tiny_done==5);
    pthread_mutex_unlock(&a.mu);
    assert(up_async_tiny(&a,&d,6,2,fd,lo,hi,lo,n));
    assert(up_async_tiny(&a,&d,7,2,fd,lo,hi,lo+n+4,n));
    pthread_mutex_lock(&a.mu);
    a.tiny_spent=ua_tiny_limit(&a);
    assert(ua_read_tiny(&a) && a.stats.tiny_done==6);
    assert(ua_read_tiny(&a) && a.stats.tiny_done==7 && a.stats.pad_bytes==4096);
    pthread_mutex_unlock(&a.mu);

    d.width=d.height=1365;
    d.levels=11;
    assert(ua_page_shape(&d,2*mb) && !ua_tiny_shape(&d,2*mb));
    assert(!ua_page_shape(&d,4*mb+1) && !scene_mid_budget(2299,1,0));
    assert(!scene_mid_budget(4096,1,1) && !scene_mid_budget(4096,0,0));
    assert(scene_mid_budget(4096,1,0)==4*mb);
    assert(!up_async_tiny(&a,&d,8,2,fd,lo,hi,lo,2*mb));
    // Separate fixture; touching its pages cannot alter the decode fixture.
    char path[]="/tmp/ocarina-pages-XXXXXX";
    int tmp=mkstemp(path);
    assert(tmp>=0 && !unlink(path) && !ftruncate(tmp,2*mb));
    assert(up_async_tiny(&a,&d,8,2,tmp,0,2*mb,0,2*mb));
    assert(!up_async_tiny(&a,&d,9,2,tmp,0,2*mb,0,mb));
    pthread_mutex_lock(&a.mu);
    for (unsigned i=0;i<2*mb/UA_SMALL_READ;++i) assert(ua_read_tiny(&a));
    assert(!ua_read_tiny(&a) && a.stats.mid_queued==1 && a.stats.mid_done==1);
    assert(ua_tiny_drop(&a,8,3,1) && a.stats.mid_matched==1 && a.stats.mid_before_kib==2048);
    pthread_mutex_unlock(&a.mu);
    assert(set_headroom(&a,31,4096));
    assert(up_async_tiny(&a,&d,10,31,tmp,0,2*mb,0,2*mb));
    assert(set_headroom(&a,32,2200) && a.stats.tiny_cancel==1);
    assert(!close(tmp));
    pthread_cond_destroy(&a.cv);
    pthread_mutex_destroy(&a.mu);
    puts("PASS: delayed page probes, 1365 texture prefetch, bounded padding and overlapping views");
}

static void check_fault_pages(int fd) {
    up_async a=UP_ASYNC_INIT;
    a.ready=1;
    a.stats.stream_on=1;
    assert(set_headroom(&a,1,2200));
    nvn_texdesc d=desc;
    d.width=d.height=d.levels=1;
    uint64_t lo=prefix, hi=lo+layout.size;
    size_t n=512;
    assert(!ua_page_candidate(&a,&d,n));
    assert(!up_async_tiny(&a,&d,201,1,fd,lo,hi,lo,n));
    ua_fault_note(&a,&d,n);
    assert(ua_page_candidate(&a,&d,n) && !ua_page_candidate(&a,&d,n+1));
    a.stats.page_backoff=1;
    a.tiny_offers=64;
    a.stream_quiet_until=8;
    assert(!up_async_tiny(&a,&d,201,1,fd,lo,hi,hi-n+1,n));
    for (unsigned i=0;i<8;++i) assert(up_async_tiny(&a,&d,201+i,1,fd,lo,hi,lo+i*n,n));
    assert(!up_async_tiny(&a,&d,209,1,fd,lo,hi,lo,n));
    assert(a.stats.fault_queued==8 && !a.tiny_spent);
    pthread_mutex_lock(&a.mu);
    assert(ua_read_tiny(&a));
    pthread_mutex_unlock(&a.mu);
    assert(!up_async_take(&a,&d,n,201,2,source,buffer+GUARD,total));
    assert(a.stats.fault_matched==1 && !a.reused);
    assert(set_headroom(&a,3,1900) && a.stats.tiny_cancel==7);
    assert(!up_async_tiny(&a,&d,209,31,fd,lo,hi,lo,n));
    assert(set_headroom(&a,32,2200));
    d.width=d.height=512;
    d.target=4;
    d.depth=4;
    d.levels=10;
    n=2*UA_READ_CHUNK;
    assert(ua_tiny_shape(&d,704u<<10) && !ua_tiny_shape(&d,(1u<<20)+1));
    assert(!ua_fault_seen(&a,&d,n));
    ua_fault_note(&a,&d,n);
    assert(up_async_tiny(&a,&d,210,32,fd,lo,hi,lo,n));
    assert(a.stats.small_arrays==1 && ua_fault_seen(&a,&d,n));
    pthread_mutex_lock(&a.mu);
    assert(ua_read_tiny(&a) && !ua_read_tiny(&a));
    assert(ua_tiny_drop(&a,210,33,1) && a.stats.fault_matched==2);
    assert(a.stats.tiny_before_kib==UA_READ_CHUNK/1024);
    pthread_mutex_unlock(&a.mu);
    pthread_cond_destroy(&a.cv);
    pthread_mutex_destroy(&a.mu);
    puts("PASS: observed fault pages, separate 64 KiB probes, mapping bounds and pressure");
}
static void check_page_priority(int fd) {
    up_async a=UP_ASYNC_INIT;
    a.ready=1;
    a.stats.stream_on=1;
    assert(set_headroom(&a,1,4096));
    const size_t n=3*UA_READ_CHUNK;
    uint64_t lo=prefix, hi=lo+layout.size;
    assert(layout.size>=n);
    nvn_texdesc d=desc;
    d.levels=1;
    a.stats.page_backoff=1;
    assert(up_async_tiny(&a,&d,701,1,fd,lo,hi,lo,n));
    pthread_mutex_lock(&a.mu);
    assert(ua_read_tiny(&a) && !ua_read_tiny(&a));
    assert(a.stats.tiny_kib==64 && a.stats.page_trimmed==1 && a.tiny_spent==n);
    assert(ua_tiny_drop(&a,701,1,1) && a.stats.tiny_before_kib==64);
    pthread_mutex_unlock(&a.mu);

    // An actual fault still precedes the array. A registered prediction
    // resumes as soon as the large source has received its first MiB.
    assert(ua_offer_pages(&a,&d,702,2,fd,lo,hi,lo,n,1));
    ua_fault_note(&a,&d,n);
    assert(up_async_tiny(&a,&d,703,2,fd,lo,hi,lo,n));
    pthread_mutex_lock(&a.mu);
    a.lead[1]=(ua_file_lead){.serial=704,.frame=2,.offset=lo,.fd=fd,
        .bytes=2*UA_READ_CHUNK,.read=(1u<<20)-UA_READ_CHUNK};
    assert(ua_read_pages(&a,1) && ua_tiny_drop(&a,703,2,1));
    assert(a.stats.fault_matched==1 && !ua_read_pages(&a,1));
    assert(ua_read_chunk(&a) && a.lead[1].read==(1u<<20));
    for (int i=0;i<3;i++) assert(ua_read_pages(&a,1));
    assert(ua_tiny_drop(&a,702,2,1) && a.stats.reg_before_kib==192);
    ua_drop_lead(&a,704);
    a.stats.tiny_done=64;
    a.stats.tiny_matched=16;
    ua_page_feedback(&a);
    assert(!a.stats.page_backoff);
    pthread_mutex_unlock(&a.mu);

    d.width=256; // new shape without a fault ticket
    assert(up_async_tiny(&a,&d,705,3,fd,lo,hi,lo,n));
    pthread_mutex_lock(&a.mu);
    assert(ua_read_tiny(&a) && ua_read_tiny(&a) && !ua_read_tiny(&a));
    assert(a.stats.page_trimmed==1 && a.stats.tiny_kib==64+64+192+192);
    pthread_mutex_unlock(&a.mu);
    pthread_cond_destroy(&a.cv);
    pthread_mutex_destroy(&a.mu);
    puts("PASS: low-yield head probes, large head priority, fault bypass and recovery");
}
static void check_progressive_pages(int fd) {
    check_page_priority(fd);
    up_async a=UP_ASYNC_INIT;
    a.ready=1;
    a.stats.stream_on=1;
    a.page_mips=1;
    assert(set_headroom(&a,1,4096));
    uint64_t lo=prefix, hi=lo+layout.size;
    nvn_row_layout r;
    assert(!nvn_prepare_rows(&desc,1,0,&r));
    assert(!ua_offer_pages(&a,&desc,501,1,fd,lo,hi-1,lo,layout.size,1));
    assert(ua_offer_pages(&a,&desc,501,1,fd,lo,hi,lo,layout.size,1));
    assert(a.stats.page_mip_probes==1 && a.tiny[0].pos==lo+r.base);
    assert(a.tiny[0].left==UA_READ_CHUNK/2 && a.reg_spent==UA_READ_CHUNK);
    assert(a.tiny_spent==a.reg_spent);
    pthread_mutex_lock(&a.mu);
    assert(ua_read_pages(&a,1) && a.tiny[0].pos==lo);
    assert(a.tiny[0].read==UA_READ_CHUNK/2 && !a.stats.tiny_done);
    a.upload.live=1;
    assert(!ua_read_pages(&a,1));
    a.upload.live=0;
    assert(ua_read_pages(&a,1) && !ua_read_pages(&a,1));
    assert(a.stats.tiny_kib==64 && a.stats.tiny_done==1);
    assert(ua_tiny_drop(&a,501,1,1) && a.stats.page_mip_matched==1);
    pthread_mutex_unlock(&a.mu);

    // Low-yield init-only chains back off, but registrations still promote
    // an untouched ticket. A demand before the first read cancels both halves.
    a.stats.page_backoff=1;
    assert(up_async_tiny(&a,&desc,502,2,fd,lo,hi,lo,layout.size));
    assert(!up_async_tiny(&a,&desc,503,2,fd,lo,hi,lo,layout.size));
    assert(a.stats.page_trimmed==1);
    uint64_t ticket=a.tiny[0].ticket;
    assert(ua_offer_pages(&a,&desc,502,2,fd,lo,hi,lo,layout.size,1));
    assert(a.tiny[0].ticket!=ticket && a.tiny[0].pos==lo+r.base);
    pthread_mutex_lock(&a.mu);
    assert(ua_tiny_drop(&a,502,2,1) && a.stats.page_mip_late==1 && !ua_read_pages(&a,1));
    pthread_mutex_unlock(&a.mu);

    // Known faults bypass backoff. Demand after the preview stops the
    // head read, still counting the useful first part of the probe.
    ua_fault_note(&a,&desc,layout.size);
    assert(up_async_tiny(&a,&desc,504,3,fd,lo,hi,lo,layout.size));
    pthread_mutex_lock(&a.mu);
    assert(ua_read_pages(&a,1) && ua_tiny_drop(&a,504,3,1));
    assert(!ua_read_pages(&a,1) && a.stats.tiny_kib==96 && a.stats.page_mip_matched==2);
    pthread_mutex_unlock(&a.mu);
    pthread_cond_destroy(&a.cv);
    pthread_mutex_destroy(&a.mu);
    puts("PASS: preview-first page reads, promotion, backoff and demand interruption");
}

static void check_registered_pages(int fd) {
    check_progressive_pages(fd);
    up_async a=UP_ASYNC_INIT;
    a.ready=1;
    a.stats.stream_on=1;
    assert(set_headroom(&a,1,2200));
    nvn_texdesc small=desc;
    small.width=small.height=128;
    small.levels=1;
    uint64_t lo=prefix, hi=lo+layout.size;
    size_t n=16u<<10;
    // This is a live mapped 2D chain larger than the registration
    // budget's ordinary shape. Only its first read should be charged.
    assert(layout.size>(256u<<10));
    a.upload.live=1;
    assert(!ua_offer_pages(&a,&desc,291,1,fd,lo,hi-1,lo,layout.size,1));
    assert(ua_offer_pages(&a,&desc,291,1,fd,lo,hi,lo,layout.size,1));
    for (unsigned i=0;i<3;++i)
        assert(ua_offer_pages(&a,&small,292+i,1,fd,lo,hi,lo+(4+i)*n,n,1));
    assert(a.stats.reg_heads==1 && a.stats.reg_deferred==4);
    assert(a.reg_spent==UA_READ_CHUNK+3*n && a.tiny_spent==a.reg_spent);
    pthread_mutex_lock(&a.mu);
    assert(!ua_read_pages(&a,1));
    a.upload.live=0;
    assert(ua_read_pages(&a,1) && a.stats.tiny_kib==64);
    assert(ua_read_pages(&a,1) && !ua_read_pages(&a,1));
    assert(a.stats.tiny_reads==2 && a.stats.reg_joined==2);
    assert(ua_tiny_drop(&a,0,1,1) && a.stats.reg_matched==4);
    pthread_mutex_unlock(&a.mu);
    pthread_cond_destroy(&a.cv);
    pthread_mutex_destroy(&a.mu);
    puts("PASS: bounded heads and contiguous registered reads after active upload");
}

static void check_priority_pages(int fd) {
    up_async a=UP_ASYNC_INIT;
    a.ready=1;
    a.stats.stream_on=1;
    assert(set_headroom(&a,1,2200));
    nvn_texdesc small=desc, strip=desc, chain=desc;
    small.width=small.height=128;
    small.levels=1;
    strip.width=277; strip.height=64; strip.levels=1;
    chain.width=chain.height=512;
    uint64_t lo=prefix, hi=lo+layout.size;
    size_t n=16u<<10, bytes=176u<<10;
    assert(layout.size>=16*n && ua_tiny_shape(&strip,n));
    strip.height=63;
    assert(!ua_tiny_shape(&strip,n));
    strip.height=64;
    assert(up_async_tiny(&a,&small,301,1,fd,lo,hi,lo,n));
    assert(up_async_tiny(&a,&chain,302,1,fd,lo,hi,lo+n,bytes));
    a.stats.page_backoff=1;
    a.stream_quiet_until=5;
    assert(!up_async_tiny(&a,&strip,303,1,fd,lo,hi,lo,n));
    assert(!ua_offer_pages(&a,&chain,302,2,fd,lo,hi,lo,bytes,1)); // changed range
    assert(ua_offer_pages(&a,&chain,302,2,fd,lo,hi,lo+n,bytes,1));
    assert(a.stats.reg_promoted==1 && a.tiny_spent==n+bytes);
    assert(!ua_offer_pages(&a,&strip,303,2,fd,lo,hi,hi-n+1,n,1));
    assert(ua_offer_pages(&a,&strip,303,2,fd,lo,hi,lo,n,1));
    assert(a.stats.reg_pages==1 && a.tiny_spent==2*n+bytes);
    // A live array upload wins. Without it a registered chain goes
    // ahead of older speculation, with an interruption every 64 KiB.
    pthread_mutex_lock(&a.mu);
    a.upload.live=1;
    assert(!ua_read_pages(&a,1) && !ua_read_tiny(&a));
    a.upload.live=0;
    assert(ua_read_pages(&a,1) && a.stats.tiny_kib==64 && !a.stats.tiny_done);
    assert(ua_tiny_drop(&a,302,3,1));
    assert(a.stats.reg_matched==1 && a.stats.reg_before_kib==64);
    assert(ua_read_pages(&a,1) && a.stats.tiny_kib==80 && a.stats.tiny_done==1);
    assert(!ua_read_pages(&a,1) && ua_tiny_drop(&a,303,3,1));
    assert(a.stats.reg_matched==2 && a.stats.reg_before_kib==80);
    assert(ua_read_tiny(&a) && ua_tiny_drop(&a,301,3,1));
    assert(a.stats.tiny_matched==3 && a.stats.reg_matched==2);
    pthread_mutex_unlock(&a.mu);

    // Cancelled tickets stay charged. Neither quota grants arbitrary
    // work while ordinary probes are suppressed.
    assert(ua_offer_pages(&a,&small,304,3,fd,lo,hi,lo,n,1));
    pthread_mutex_lock(&a.mu);
    assert(ua_tiny_drop(&a,304,3,1) && a.stats.reg_late==1);
    pthread_mutex_unlock(&a.mu);
    for (unsigned i=0;i<13;i++) assert(ua_offer_pages(&a,&small,310+i,3,fd,lo,hi,lo,n,1));
    assert(!ua_offer_pages(&a,&small,330,3,fd,lo,hi,lo,n,1));
    assert(a.reg_offers==16 && a.reg_spent<=(512u<<10));
    assert(set_headroom(&a,4,1900) && !ua_offer_pages(&a,&small,330,4,fd,lo,hi,lo,n,1));
    assert(set_headroom(&a,31,2200));
    a.stream_quiet_until=33;
    assert(ua_offer_pages(&a,&chain,340,31,fd,lo,hi,lo,bytes,1));
    assert(ua_offer_pages(&a,&chain,341,31,fd,lo,hi,lo,bytes,1));
    assert(!ua_offer_pages(&a,&chain,342,31,fd,lo,hi,lo,bytes,1));
    assert(a.reg_spent==2*bytes && a.tiny_spent==a.reg_spent);
    assert(set_headroom(&a,32+SCENE_RECENT,2200));
    pthread_mutex_lock(&a.mu);
    assert(!ua_read_pages(&a,1));
    pthread_mutex_unlock(&a.mu);
    pthread_cond_destroy(&a.cv);
    pthread_mutex_destroy(&a.mu);
    puts("PASS: 128, strip and mip registration priority, bounded page reads and cancellation");
}
static void check_tiny(int fd) {
    up_async a=UP_ASYNC_INIT;
    a.ready=1;
    nvn_texdesc d=desc;
    d.width=d.height=128;
    d.levels=8;
    size_t n=16384;
    uint64_t lo=prefix, hi=prefix+layout.size;
    assert(layout.size>=16*n && ua_tiny_shape(&d,n) && !ua_shape(&d,n));
    assert(ua_tiny_shape(&desc,1u<<20));
    d.width=769;
    assert(!ua_tiny_shape(&d,n));
    d.width=128;
    assert(!scene_small_budget(5000,1,1) && !scene_small_budget(5000,0,0));
    assert(!scene_small_budget(2047,1,0) && scene_small_budget(2500,1,0)==(2u<<20));
    assert(set_headroom(&a,1,2500));
    assert(!up_async_tiny(&a,&d,1,1,fd,lo,hi,lo,n));
    a.stats.stream_on=1;
    assert(!up_async_tiny(&a,&d,1,1,-1,lo,hi,lo,n));
    assert(!up_async_tiny(&a,&d,1,1,fd,lo,hi,lo-1,n));
    assert(!up_async_tiny(&a,&d,1,1,fd,lo,hi,hi-n+1,n));
    assert(!up_async_tiny(&a,&d,1,1,fd,lo,UINT64_MAX,lo,n));
    pthread_mutex_lock(&a.mu);
    assert(!up_async_tiny(&a,&d,1,1,fd,lo,hi,lo,n));
    pthread_mutex_unlock(&a.mu);
    for (int i=3;i>=1;--i)
        assert(up_async_tiny(&a,&d,i,1,fd,lo,lo+3*n,lo+(i-1)*n,n));
    assert(!up_async_tiny(&a,&d,2,1,fd,lo,lo+3*n,lo+n,n));
    // Next offset but a distinct mapping. A further job uses a different
    // descriptor even though it names the same bytes in the test file.
    int other=dup(fd);
    assert(other>=0);
    assert(up_async_tiny(&a,&d,4,1,fd,lo+3*n,hi,lo+3*n,n));
    assert(up_async_tiny(&a,&d,5,1,other,lo+3*n,hi,lo+4*n,n));
    pthread_mutex_lock(&a.mu);
    assert(ua_read_tiny(&a));
    assert(a.stats.tiny_done==3 && a.stats.tiny_joined==2 && a.stats.tiny_kib==48);
    assert(ua_read_tiny(&a) && a.stats.tiny_done==4);
    assert(ua_read_tiny(&a) && a.stats.tiny_done==5 && !ua_read_tiny(&a));
    pthread_mutex_unlock(&a.mu);
    assert(!close(other));
    assert(!up_async_take(&a,&d,n,1,2,source,buffer,total));
    assert(a.stats.tiny_matched==1 && a.stats.tiny_before_kib==16 && !a.stats.reused);
    // Partial completion, cancellation between chunks and a short file.
    assert(up_async_tiny(&a,&d,6,2,fd,lo,hi,lo,9*n));
    pthread_mutex_lock(&a.mu);
    assert(ua_read_tiny(&a) && a.stats.tiny_done==5 && a.stats.tiny_kib==208);
    pthread_mutex_unlock(&a.mu);
    assert(up_async_cancel(&a,6) && a.stats.tiny_cancel==1);
    assert(up_async_tiny(&a,&d,7,2,fd,lo,hi+n,hi-n/2,n));
    pthread_mutex_lock(&a.mu);
    assert(ua_read_tiny(&a) && a.stats.tiny_kib==216);
    assert(ua_read_tiny(&a) && a.stats.tiny_errors==1 && !ua_read_tiny(&a));
    pthread_mutex_unlock(&a.mu);
    assert(up_async_tiny(&a,&d,8,2,fd,lo,hi,lo,n));
    assert(set_headroom(&a,3,1900) && a.stats.tiny_cancel==2);
    assert(!up_async_tiny(&a,&d,9,3,fd,lo,hi,lo,n));
    assert(set_headroom(&a,31,2048));
    assert(up_async_tiny(&a,&desc,10,31,fd,lo,lo+(1u<<20),lo,1u<<20));
    assert(!up_async_tiny(&a,&d,11,31,fd,lo,hi,lo,n));
    assert(set_headroom(&a,31+SCENE_RECENT+1,2048));
    pthread_mutex_lock(&a.mu);
    assert(!ua_read_tiny(&a) && a.stats.tiny_cancel==3);
    pthread_mutex_unlock(&a.mu);
    pthread_cond_destroy(&a.cv);
    pthread_mutex_destroy(&a.mu);

    up_async live=UP_ASYNC_INIT;
    assert(!setenv("DM_VK_SCENE_PREP","1",1));
    assert(up_async_start(&live,NULL,0));
    WAIT_FOR(up_async_read(&live).stream_on);
    WAIT_FOR(set_headroom(&live,2,2500));
    WAIT_FOR(up_async_tiny(&live,&d,12,2,fd,lo,hi,lo,n));
    WAIT_FOR(up_async_read(&live).tiny_done==1);
    up_async_pressure(&live,1);
    assert(!up_async_tiny(&live,&d,13,3,fd,lo,hi,lo,n));
    up_async_stop(&live);
    assert(!unsetenv("DM_VK_SCENE_PREP"));
    puts("PASS: small source reader, mapping boundaries, coalescing, cancellation, pressure and EOF");
}
static up_async active=UP_ASYNC_INIT;
static _Atomic unsigned advice_calls;
static int fake_advice(int fd, uint64_t off, size_t n) {
    assert(fd==88 && n==UA_UPLOAD_PIECE);
    assert(off==16384+(uint64_t)UA_UPLOAD_PIECE*atomic_fetch_add(&advice_calls,1));
    return 0;
}
static int failed_advice(int fd, uint64_t off, size_t n) {
    (void)fd; (void)off; (void)n;
    return EIO;
}
static int replaced_advice(int fd, uint64_t off, size_t n) {
    // The old call returns after the next upload has published its own
    // range. An old completion cannot advance or cancel the new job.
    (void)fd; (void)off; (void)n;
    assert(up_async_upload(&active,88,16384,UA_UPLOAD_PIECE,fake_advice));
    return 0;
}
static unsigned early_calls[2];
static int early_advice(int fd, uint64_t off, size_t n) {
    assert(fd==45 || fd==46);
    unsigned i=(unsigned)fd-45;
    assert(n==UA_UPLOAD_PIECE);
    assert(off==(uint64_t)UA_READ_CHUNK+(uint64_t)early_calls[i]*n);
    assert(off+n<=1+(4u<<20));
    ++early_calls[i];
    return 0;
}
static void check_early_advice(void) {
    up_async a=UP_ASYNC_INIT;
    a.ready=1;
    a.stats.stream_on=1;
    const size_t bytes=32u<<20;
    nvn_texdesc d={.target=4,.depth=8};
    assert(ua_large_file_only(&d,bytes,bytes/8));
    assert(!ua_large_file_only(&d,bytes,bytes/8+1));
    assert(!ua_large_file_only(&d,bytes,0));
    assert(set_headroom(&a,1,2047));
    assert(!up_async_lead_hint(&a,1,1,45,1,bytes,bytes,early_advice));
    assert(set_headroom(&a,2,2304));
    assert(!up_async_lead_hint(&a,1,2,45,1,bytes,bytes-1,early_advice));
    assert(up_async_lead_hint(&a,1,2,45,1,bytes,bytes,early_advice));
    assert(!up_async_lead_hint(&a,1,2,45,1,bytes,bytes,early_advice));
    assert(up_async_lead_hint(&a,2,2,46,1,bytes,bytes,early_advice));
    assert(!up_async_lead_hint(&a,3,2,46,1,bytes,bytes,early_advice));
    pthread_mutex_lock(&a.mu);
    assert(ua_advise_lead(&a) && ua_advise_lead(&a));
    assert(early_calls[0]==1 && early_calls[1]==1);
    ua_drop_lead(&a,1);
    while (ua_advise_lead(&a)) {}
    assert(early_calls[0]==1 && early_calls[1]==31);
    assert(a.stats.early_kib==4096 && a.stats.early_queued==2 && !a.stats.read_kib);
    ua_drop_lead(&a,0);
    pthread_mutex_unlock(&a.mu);
    assert(up_async_lead_hint(&a,3,32,45,1,bytes,bytes,failed_advice));
    pthread_mutex_lock(&a.mu);
    assert(ua_advise_lead(&a) && !ua_advise_lead(&a) && a.stats.early_errors==1);
    pthread_mutex_unlock(&a.mu);
    assert(up_async_lead_hint(&a,4,32,46,1,bytes,bytes,early_advice));
    assert(set_headroom(&a,33,2303));
    pthread_mutex_lock(&a.mu);
    assert(!ua_advise_lead(&a));
    pthread_mutex_unlock(&a.mu);
    assert(ua_array_lead(&a,5,63,45,0,bytes,bytes,early_advice,1234));
    assert(a.lead_spent==(2u<<20) && a.stats.large_extra_kib==2048);
    assert(ua_array_lead(&a,6,63,46,0,bytes,bytes,early_advice,1234));
    assert(a.lead_spent==(4u<<20) && a.stats.large_extra_kib==2048);
    assert(!ua_array_lead(&a,7,63,46,0,bytes,bytes,early_advice,1234));
    assert(set_headroom(&a,64,2047) && !ua_advise_lead(&a));
    pthread_cond_destroy(&a.cv);
    pthread_mutex_destroy(&a.mu);
    puts("PASS: early advice stays in budget, alternates arrays and stops on demand or pressure");
}
static unsigned warm_calls;
static int warm_advice(int fd,uint64_t off,size_t n) {
    assert(fd==88 && n==UA_UPLOAD_PIECE && off==(uint64_t)warm_calls*n);
    assert(off+n<=(12u<<20));
    ++warm_calls;
    return 0;
}
static void check_priority(void) {
    up_async a=UP_ASYNC_INIT;
    a.ready=1;
    a.stats.stream_on=1;
    assert(set_headroom(&a,1,2400));
    const size_t bytes=56u<<20;
    assert(up_history_observe(&a.history,999,130000000,0));
    assert(!ua_array_lead(&a,1,1,88,0,bytes,bytes-1,warm_advice,999));
    assert(ua_array_lead(&a,1,1,88,0,bytes,bytes,warm_advice,999));
    pthread_mutex_lock(&a.mu);
    while (ua_advise_lead(&a)) {}
    assert(warm_calls==(12u<<20)/UA_UPLOAD_PIECE);
    assert(a.stats.large_extra_kib==8192 && a.lead_spent==(4u<<20));
    ua_drop_lead(&a,1);
    pthread_mutex_unlock(&a.mu);
    assert(ua_array_lead(&a,2,2,88,0,bytes,bytes,warm_advice,999));
    assert(a.stats.large_extra_kib==8192);
    ua_drop_lead(&a,2);
    assert(!ua_advise_lead(&a));
    a.stats.tiny_done=64;
    a.stats.tiny_matched=5;
    ua_page_feedback(&a);
    assert(a.stats.page_backoff);
    a.stats.tiny_done+=64;
    a.stats.tiny_matched+=12;
    ua_page_feedback(&a);
    assert(a.stats.page_backoff);
    a.stats.tiny_done+=64;
    a.stats.tiny_matched+=20;
    ua_page_feedback(&a);
    assert(!a.stats.page_backoff);
    a.preparing=&a.slots[0];
    assert(!ua_disk_checkpoint(&a));
    a.preparing->cancelled=1;
    assert(ua_disk_checkpoint(&a));
    a.preparing=NULL;
    a.pressure=1;
    assert(ua_disk_checkpoint(&a));
    pthread_cond_destroy(&a.cv);
    pthread_mutex_destroy(&a.mu);
    puts("PASS: measured array lead, bounded hints, page backoff and cancellable disk work");
}
static void check_active_advice(void) {
    const size_t bytes=56u<<20;
    up_async *a=&active;
    a->ready=1;
    a->stats.stream_on=1;
    assert(set_headroom(a,1,2047));
    assert(!up_async_upload(a,88,16384,bytes,fake_advice));
    assert(set_headroom(a,1,2200));
    uint64_t reduced=up_async_upload(a,88,16384,bytes,fake_advice);
    assert(reduced && a->upload.left==(16u<<20));
    up_async_upload_end(a,reduced);
    assert(set_headroom(a,2,2304));
    assert(!up_async_upload(a,88,INT64_MAX-bytes+1,bytes,fake_advice));
    assert(!up_async_upload(a,88,0,UA_UPLOAD_PIECE-1,fake_advice));
    assert(!up_async_upload(a,-1,0,bytes,fake_advice));
    uint64_t first_job=up_async_upload(a,88,16384,bytes,fake_advice);
    assert(first_job && a->upload.left==(32u<<20));
    up_async_upload_end(a,first_job);
    assert(!a->upload.live && !advice_calls);
    assert(up_async_upload(a,88,16384,bytes,replaced_advice));
    pthread_mutex_lock(&a->mu);
    assert(ua_advise_upload(a));
    assert(a->upload.left==UA_UPLOAD_PIECE && a->upload.live);
    up_async_upload_end(a,first_job);
    assert(ua_advise_upload(a) && !a->upload.live && advice_calls==1);
    pthread_mutex_unlock(&a->mu);
    assert(up_async_upload(a,88,16384,bytes,failed_advice));
    pthread_mutex_lock(&a->mu);
    assert(ua_advise_upload(a) && !a->upload.live && a->stats.upload_errors==1);
    pthread_mutex_unlock(&a->mu);
    advice_calls=0;
    assert(up_async_upload(a,88,16384,2*UA_UPLOAD_PIECE,fake_advice));
    ua_yield_to_upload(a);
    ua_yield_to_upload(a);
    assert(!a->upload.live && a->stats.prep_yields==1 && advice_calls==2);
    assert(up_async_upload(a,88,16384,bytes,fake_advice));
    up_async_pressure(a,1);
    assert(!a->upload.live && !up_async_upload(a,88,16384,bytes,fake_advice));
    pthread_cond_destroy(&a->cv);
    pthread_mutex_destroy(&a->mu);

    // A worker transition must wake up from idle and ignore a partial tail.
    up_async reader=UP_ASYNC_INIT;
    advice_calls=0;
    assert(!setenv("DM_VK_SCENE_PREP","1",1) && up_async_start(&reader,NULL,0));
    WAIT_FOR(up_async_read(&reader).stream_on);
    WAIT_FOR(set_headroom(&reader,1,3200));
    WAIT_FOR(up_async_upload(&reader,88,16384,bytes+4096,fake_advice));
    up_async_stats st;
    WAIT_FOR((st=up_async_read(&reader)).upload_done==1);
    assert(st.upload_queued==1 && !st.upload_errors && st.upload_kib==bytes/1024);
    assert(advice_calls==bytes/UA_UPLOAD_PIECE && !st.allocated_kib && !st.reused);
    up_async_stop(&reader);
    assert(!unsetenv("DM_VK_SCENE_PREP"));
    puts("PASS: active-array hints, exact bounds, replacement, pressure, cancellation and worker wakeup");
}
// First registration, no demand history. Check the complete surface for
// both compressed blocks and plain pixels, including a tagged 2D layout.
static void check_single_surface(int format, int tag) {
    nvn_texdesc original=desc;
    desc=(nvn_texdesc){.target=1,.format=format,.width=512,.height=512,.depth=1,
                       .levels=1,.pkg_block_h=tag};
    int fd=make_file(47,16384);
    assert(layout.size>=32768 && layout.size<(1536u<<10) && ua_cold_rank(&desc,layout.size));
    nvn_texdesc bad=desc;
    bad.flags=0x20;
    assert(!ua_single_rank(&bad,layout.size));
    bad.flags=0; bad.pkg_block_h=23;
    assert(!ua_shape(&bad,layout.size));
    up_async a=UP_ASYNC_INIT;
    assert(up_async_start(&a,NULL,0));
    WAIT_FOR(up_async_read(&a).ready);
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(registered(&a,fd,701,90));
    WAIT_FOR(up_async_read(&a).prepared>=1);
    if (ua_single_rank(&desc,layout.size)==1) {
        assert(a.next_probe==96);
        assert(!registered(&a,fd,705,91));
    }
    WAIT_FOR(take(&a,&desc,701,91,total));
    assert(!memcmp(buffer,reference,total+2*GUARD));
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(registered(&a,fd,702,130));
    WAIT_FOR(up_async_read(&a).prepared>=2);
    source[layout.size-1]^=1;
    WAIT_FOR((assert(!take(&a,&desc,702,131,total)),up_async_read(&a).changed!=0));
    untouched();
    up_async_stop(&a);
    release_file(fd);
    desc=original;
}
static void check_single_array(void) {
    nvn_texdesc d={.target=4,.format=6,.width=1024,.height=1536,.depth=4,
                   .levels=1,.pkg_block_h=1};
    up_async a=UP_ASYNC_INIT;
    a.stats.stream_on=1;
    assert(!ua_span(&a,&d,12u<<20,3u<<20));
    assert(ua_file_span(&a,&d,12u<<20,3u<<20,1)==(3u<<20));
    a.saver=1;
    assert(!ua_file_span(&a,&d,12u<<20,3u<<20,1));
    // A file piece that stops after the first layer is sufficient.
    // The untouched suffix still belongs to ordinary replay.
    up_async worker=UP_ASYNC_INIT;
    nvn_texdesc original=desc;
    desc=d;
    int fd=make_file(49,16384);
    size_t layer=layout.layer_size;
    assert(layer==(3u<<20) && layout.size==4*layer);
    assert(!setenv("DM_VK_SCENE_PREP","1",1) && up_async_start(&worker,NULL,0));
    WAIT_FOR(up_async_read(&worker).stream_on);
    WAIT_FOR(set_headroom(&worker,1,2047));
    assert(!ua_offer_checked(&worker,&desc,layout.size,layer,703,1,fd,prefix,1,
                             layer,NULL,1,layer));
    WAIT_FOR(set_headroom(&worker,2,2400));
    assert(!ua_offer_checked(&worker,&desc,layout.size,layer,703,2,fd,prefix,1,
                             layer,NULL,1,layer-1));
    WAIT_FOR(ua_offer_checked(&worker,&desc,layout.size,layer,703,2,fd,prefix,1,
                              layer,NULL,1,layer));
    WAIT_FOR(up_async_read(&worker).large_prepared==1);
    assert(!ua_offer_checked(&worker,&desc,layout.size,layer,704,3,fd,prefix,1,
                             layer,NULL,1,layer));
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(up_async_take_prefix(&worker,&desc,layout.size,703,3,source,buffer+GUARD,total,4)==1);
    check_group(4,1);
    up_async_stop(&worker);
    assert(!unsetenv("DM_VK_SCENE_PREP"));
    release_file(fd);
    desc=original;
    puts("PASS: single-level first-use BC, ASTC and plain pixels, byte validation and first-layer limits");
}
static void check_hot_registration(int fd) {
    up_async a=UP_ASYNC_INIT;
    a.ready=a.stats.stream_on=1;
    up_async_window(&a,60,2200,1,0);
    nvn_texdesc d={.target=1,.format=0x7b,.width=256,.height=256,.depth=1,.levels=8,.pkg_block_h=1};
    size_t n=128u<<10;
    assert(layout.size>=n);
    up_async_observe(&a,&d,n,n,74000000,1);
    assert(a.stats.learned==1);
    a.upload.live=1;
    assert(!ua_offer_pages(&a,&d,20,60,fd,prefix,prefix+n-1,prefix,n,1));
    assert(ua_offer_pages(&a,&d,20,60,fd,prefix,prefix+n,prefix,n,1));
    assert(a.stats.hot_queued==1 && a.fault_offers==1 && a.tiny[0].left==UA_READ_CHUNK);
    pthread_mutex_lock(&a.mu);
    assert(!ua_read_pages(&a,1));
    a.upload.live=0;
    assert(ua_read_pages(&a,1));
    assert(ua_tiny_drop(&a,20,61,1));
    assert(a.stats.hot_matched==1 && a.stats.hot_kib==64);
    pthread_mutex_unlock(&a.mu);
    assert(ua_offer_pages(&a,&d,21,62,fd,prefix,prefix+n,prefix,n,1));
    assert(ua_tiny_drop(&a,21,62,1) && a.stats.hot_late==1);
    up_async_window(&a,63,2047,1,0);
    assert(!ua_offer_pages(&a,&d,22,63,fd,prefix,prefix+n,prefix,n,1));
    up_async_window(&a,100,4096,1,0);
    // Both serials 20 and 21 queued an actual request. Only 20
    // completed its read before demand.
    assert(a.stats.hot_queued==2 && a.stats.hot_matched==1 && a.stats.hot_late==1);
    a.lab_v2=1;
    a.learned_budget=(page_yield){.issued=32,.start=5,.matched=1,.late=1};
    assert(!ua_offer_pages(&a,&d,23,100,fd,prefix,prefix+n,prefix,n,1));
    assert(a.stats.hot_skipped==1 && a.stats.hot_queued==2);
    // A real stall on the same shape must bypass prediction backoff.
    ua_fault_note(&a,&d,n);
    assert(ua_offer_pages(&a,&d,24,100,fd,prefix,prefix+n,prefix,n,1));
    assert(a.stats.hot_skipped==1 && a.stats.hot_queued==2 && a.fault_offers==1);
    assert(ua_tiny_drop(&a,24,100,1));
    puts("PASS: learned small reads, bounded I/O, demand interruption and low RAM");
}
// Force an exhausted queue without relying on host timings. The pending
// entries must contain file coordinates only. Decode them with the real
// reader, then compare the upload with the scalar reference and guards.
static void check_burst_refill(void) {
    nvn_texdesc original=desc;
    desc=(nvn_texdesc){.target=1,.format=6,.width=512,.height=512,.depth=1,
                       .levels=1,.pkg_block_h=1};
    int fd=make_file(971,4096);
    check_hot_registration(fd);
    up_async a=UP_ASYNC_INIT;
    a.ready=1; a.stats.stream_on=1;
    up_async_window(&a,90,4096,1,1);
    assert(a.stats.loading && layout.layer_size==layout.size && layout.size<=(1u<<20));
    for (unsigned i=0;i<UA_N;i++) a.slots[i].state=UA_WORKING;
    for (unsigned serial=1;serial<=5;++serial)
        assert(!ua_offer_checked(&a,&desc,layout.size,layout.layer_size,serial,90,
                                 fd,prefix,1,layout.size,NULL,1,layout.size));
    assert(a.stats.refill_saved==5 && !a.spent);
    memset(buffer,FILL,total+2*GUARD);
    assert(!take(&a,&desc,5,90,total) && a.stats.refill_demand==1);
    untouched();
    assert(up_async_cancel(&a,4));
    ua_burst_pump(&a,90);
    assert(!a.offers);
    for (unsigned i=0;i<UA_N;i++) a.slots[i].state=UA_FREE;
    a.upload.live=1;
    ua_burst_pump(&a,91);
    assert(!a.offers);
    a.upload.live=0;
    ua_burst_pump(&a,91);
    ua_burst_pump(&a,91);
    assert(a.offers==2 && a.stats.refill_queued==2 && a.spent==2*layout.size);
    assert(a.slots[UA_BASE-1].state==UA_FREE);
    for (unsigned i=0;i<UA_N;i++) {
        up_async_slot *s=&a.slots[i];
        if (s->state!=UA_PENDING) continue;
        assert(s->refill && (s->serial==1 || s->serial==2));
        s->state=UA_WORKING;
        assert(ua_prepare(&a,s,i)==1);
        s->state=UA_DONE;
    }
    assert(take(&a,&desc,1,92,total) && !memcmp(reference,buffer,total+2*GUARD));
    source[0]^=1;
    memset(buffer,FILL,total+2*GUARD);
    assert(!take(&a,&desc,2,92,total));
    untouched();
    assert(a.refill_hits==1 && a.changed==1);
    ua_burst_pump(&a,97);
    assert(a.stats.refill_expired==1 && !a.pending_mask);
    // A temporary budget refusal must not consume an otherwise valid hint.
    ua_burst_save(&a,&desc,layout.size,12,118,fd,prefix,8);
    a.offers=20;
    ua_burst_pump(&a,119);
    assert(a.pending_mask && a.stats.refill_wait);
    up_async_window(&a,120,2200,1,0);
    // No extra slots. Make the normal slots busy except for a stale result.
    a.trim=0;
    for (unsigned i=0;i<UA_BASE;++i) {
        a.slots[i].state=UA_DONE;
        a.slots[i].d=desc;
        a.slots[i].frame=100;
        a.slots[i].serial=50+i;
        a.slots[i].demanded=i!=2;
        a.slots[i].credit=a.slots[i].boosted=0;
    }
    ua_burst_pump(&a,120);
    assert(!a.pending_mask && a.stats.reclaimed==1 && a.slots[2].serial==12);
    assert(a.slots[2].state==UA_PENDING && a.slots[UA_BASE-1].serial==50+UA_BASE-1);
    assert(up_async_cancel(&a,12));
    ua_burst_save(&a,&desc,layout.size,11,98,fd,prefix,8);
    up_async_pressure(&a,1);
    assert(!a.pending_mask);
    for (unsigned i=0;i<UA_N;i++) free(a.slots[i].data);
    release_file(fd);
    desc=original;
    puts("PASS: paced registration refill, foreground priority, dirty fallback, expiry and pressure");
}
int main(void) {
    replay=pthread_self();
    assert(!unsetenv("DM_VK_SCENE_PREP"));
    char dir[]="/tmp/ocarina-history-XXXXXX", cache[128], path[UP_HISTORY_PATH];
    assert(mkdtemp(dir));
    assert(snprintf(cache,sizeof cache,"%s/cache",dir)>0 && !mkdir(cache,0700));
    uint64_t id=up_history_id("synthetic","test");
    nvn_gob_switch2=1;
    check_burst_refill();
    check_single_surface(0x4b,2);
    check_single_surface(0x7b,18);
    check_single_surface(6,18);
    check_single_array();
    int fd=make_file(9,16384);
    check_durable(dir,fd);
    check_priority();
    check_pages(fd);
    check_fault_pages(fd);
    check_registered_pages(fd);
    check_priority_pages(fd);
    check_tiny(fd);
    check_early_advice();
    check_active_advice();
    up_async *a=&first;
    assert(up_async_start(a,dir,id));
    WAIT_FOR(up_async_read(a).ready);
    memset(buffer,FILL,total+2*GUARD);
    assert(!take(a,&desc,7,1,total));
    up_async_pressure(a,1);
    assert(!offer(a,fd,7,40));
    up_async_pressure(a,0);
    untouched();

    // A nonzero offset and a separate live buffer catch sequential reads,
    // accidental guest-pointer use and writes beyond the mip-major span.
    WAIT_FOR(offer(a,fd,8,100));
    WAIT_FOR(up_async_read(a).prepared>=1);
    assert(!offer(a,fd,8,140));
    assert(!take(a,&desc,9,141,total));
    untouched();
    WAIT_FOR(take(a,&desc,8,142,total));
    assert(!memcmp(buffer,reference,total+2*GUARD));
    WAIT_FOR(up_async_read(a).reused==1);
    assert(lseek(fd,0,SEEK_CUR)==0);

    // Same identity but changed bytes at a tiny mip must invalidate the
    // whole cached result without publishing even the untouched prefix.
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(offer(a,fd,9,300));
    WAIT_FOR(up_async_read(a).prepared>=2);
    source[tail]^=1;
    WAIT_FOR((assert(!take(a,&desc,9,301,total)), up_async_read(a).changed!=0));
    source[tail]^=1;
    untouched();

    WAIT_FOR(offer(a,fd,10,500));
    WAIT_FOR(up_async_read(a).prepared>=3);
    nvn_texdesc wrong=desc;
    wrong.levels--;
    assert(!take(a,&wrong,10,501,total));
    WAIT_FOR(offer(a,fd,11,700));
    WAIT_FOR(up_async_read(a).prepared>=4);
    assert(!take(a,&desc,11,701,total-1));
    WAIT_FOR(offer(a,fd,12,900));
    WAIT_FOR(up_async_read(a).prepared>=5);
    WAIT_FOR(take(a,&desc,12,1021,total));
    assert(!memcmp(buffer,reference,total+2*GUARD));
    WAIT_FOR(up_async_read(a).stale_hits==1);
    memset(buffer,FILL,total+2*GUARD);

    // A real EOF must count as a failed read. No partial buffer may
    // satisfy replay, even when the final page contains mostly padding.
    assert(!ftruncate(fd,(off_t)(prefix+layout.size-1)));
    WAIT_FOR(offer(a,fd,13,1100));
    WAIT_FOR(up_async_read(a).failed!=0);
    assert(!take(a,&desc,13,1101,total));
    untouched();
    assert(!close(fd));

    WAIT_FOR((up_async_observe(a,&desc,layout.size,layout.layer_size,9000000,1),
              up_async_read(a).learned!=0));
    WAIT_FOR(up_async_read(a).saved!=0);
    up_async_stop(a);
    free(buffer); free(reference); free(source);

    // A new worker must recognize the descriptor, yet prepare bytes
    // from a new backing file. The cache supplies no source address.
    a=&second;
    fd=make_file(742,65536);
    assert(up_async_start(a,dir,id));
    WAIT_FOR(up_async_read(a).loaded!=0);
    WAIT_FOR(offer(a,fd,12,100));
    WAIT_FOR(up_async_read(a).predicted!=0);
    WAIT_FOR(up_async_read(a).prepared!=0);
    memset(buffer,FILL,total+2*GUARD);
    WAIT_FOR(take(a,&desc,12,101,total));
    assert(!memcmp(buffer,reference,total+2*GUARD));
    up_async_stop(a);
    release_file(fd);
    assert(up_history_path(path,dir,"") && !unlink(path));
    check_cold(dir,id);
    check_large();
    if (unlink(path)) assert(errno==ENOENT);
    assert(!rmdir(cache) && !rmdir(dir));
    puts("PASS: async mip bytes, dirty fallback, expiry, short reads, pressure and learned priorities");
    return 0;
}
