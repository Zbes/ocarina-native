// A synthetic 90-layer ASTC chain, including its smallest mip levels.
// Use the actual reader, disk writer, NVN layout and replay copy.
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../texture_async.h"

static up_async a=UP_ASYNC_INIT;
static const nvn_texdesc d={.target=4,.format=0x80,.width=1365,.height=1365,
                             .depth=90,.levels=11,.pkg_block_h=1};
static nvn_texlayout layout;
static unsigned step, layers;
static size_t packed;
static uint8_t *source,*reference,*result;
static const unsigned index_large=UA_BASE-1;
static char dir[]="/tmp/ocarina-tseg-XXXXXX";

static int file_only;
static up_async_slot *read_piece(int fd,unsigned count,unsigned mask) {
    up_async_slot *s=a.slots+index_large;
    assert(s->state==UA_FREE);
    s->credit=s->mip_borrow=s->demanded=0;
    s->state=UA_WORKING;
    s->serial=77;
    s->frame=12;
    s->fd=fd;
    s->d=d;
    s->streaming=1;
    s->packaged=!file_only;
    s->bytes=layout.size;
    s->span=count*layout.layer_size;
    s->layers=count;
    s->ready_layers=0;
    s->cancelled=0;
    s->disk_hit=0;
    s->file_segment=file_only && ua_file_verified(&a,s);
    assert(ua_prepare(&a,s,index_large)==1);
    assert(s->disk_step==((s->packaged || s->file_segment) ? step : 0) && s->disk_mask==mask);
    assert(s->total==packed*count);
    // With no disk access the last layer is published by UA_DONE below.
    // Only the earlier complete chunks are borrowable during decoding.
    if (file_only && !s->file_segment) {
        unsigned chunk=(512u<<10)/layout.layer_size;
        if (!chunk) chunk=1;
        assert(s->ready_layers==(count-1)/chunk*chunk);
    } else assert(s->ready_layers==count);
    s->state=UA_DONE;
    return s;
}
static void take_piece(unsigned group,unsigned expected) {
    memset(result,0x99,packed*(layers+1)+16);
    unsigned got=up_async_take_prefix(&a,&d,layout.size,77,13,source,result,packed*group,group);
    assert(got==expected);
    size_t offset=0;
    for (unsigned l=0;l<d.levels;++l) {
        size_t stride=a.slots[index_large].stride[l];
        assert(!memcmp(result+offset*group,reference+offset*layers,stride*got));
        for (size_t i=stride*got;i<stride*group;++i) assert(result[offset*group+i]==0x99);
        offset+=stride;
    }
    assert(offset==packed);
    for (size_t i=packed*group;i<packed*(layers+1)+16;++i) assert(result[i]==0x99);
}
// Verify all bytes, including the holes left for the ordinary decoder.
static void take_mips(unsigned first,unsigned count,int tail,unsigned expected) {
    up_async_slot *s=a.slots+index_large;
    size_t bytes=count*(tail ? packed-s->stride[0] : s->stride[0]);
    memset(result,0x99,packed*(layers+1)+16);
    unsigned got=up_async_take_mips(&a,&d,layout.size,77,13,source,result,bytes,
                                      first,count,tail ? 1 : 0,tail ? d.levels : 1);
    assert(got==expected);
    size_t in=0,out=0;
    for (unsigned l=0;l<d.levels;++l) {
        size_t stride=s->stride[l];
        if ((l!=0)==tail) {
            assert(!memcmp(result+out,reference+in+first*stride,stride*got));
            for (size_t i=stride*got;i<stride*count;++i) assert(result[out+i]==0x99);
            out+=stride*count;
        }
        in+=stride*layers;
    }
    assert(out==bytes);
    for (size_t i=bytes;i<packed*(layers+1)+16;++i) assert(result[i]==0x99);
}
static void progressive(int fd) {
    up_async_slot *s=read_piece(fd,layers,7);
    size_t top=s->stride[0];
    uint64_t before=tdc.stats.segment_delivered_bytes;
    unsigned reuse=a.stream_reused;
    // Nothing may touch the staging region on invalid bounds, lock
    // contention, different layout or a recycled/future identity.
    memset(result,0x99,top);
    nvn_texdesc other=d;
    other.flags^=1;
    assert(!up_async_take_mips(&a,&other,layout.size,77,13,source,result,top,0,1,0,1));
    assert(!up_async_take_mips(&a,&d,layout.size,77,11,source,result,top,0,1,0,1));
    assert(!up_async_take_mips(&a,&d,layout.size,78,13,source,result,top,0,1,0,1));
    assert(!up_async_take_mips(&a,&d,layout.size,77,13,source,result,top-1,0,1,0,1));
    assert(!up_async_take_mips(&a,&d,layout.size,77,13,source,result,top,1,~0u,0,1));
    assert(!up_async_take_mips(&a,&d,layout.size,77,13,source,result,top,0,1,0,d.levels));
    assert(!pthread_mutex_lock(&a.mu));
    assert(!up_async_take_mips(&a,&d,layout.size,77,13,source,result,top,0,1,0,1));
    assert(!pthread_mutex_unlock(&a.mu));
    for (size_t i=0;i<top;++i) assert(result[i]==0x99);
    // Top-level changes are irrelevant to preview. A later TOP request
    // revalidates its own source. The second slice crosses a disk segment.
    source[0]^=1;
    take_mips(0,layers+1,1,layers);
    assert(s->state==UA_DONE);
    source[0]^=1;
    take_mips(0,step-1,0,step-1);
    assert(s->state==UA_DONE);
    take_mips(step-1,layers-step+2,0,layers-step+1);
    assert(s->state==UA_FREE && a.stream_reused==reuse+1);
    assert(tdc.stats.segment_delivered_bytes==before+packed*layers);
    up_async_stats st=up_async_read(&a);
    assert(st.mip_tail_hits==1 && st.mip_top_hits==2 && st.mip_disk_kib==st.mip_kib && st.mip_kib);

    // Dirty data in the last layer rejects even earlier layers before
    // the first write. A successful preview cannot authorize a later TOP.
    read_piece(fd,layers,7);
    size_t last=(layers-1)*layout.layer_size;
    source[last+layout.layer_size-1]^=1;
    take_mips(step,layers-step,1,0);
    source[last+layout.layer_size-1]^=1;
    assert(s->state==UA_FREE && s->credit==2);
    read_piece(fd,layers,7);
    take_mips(0,layers,1,layers);
    source[last]^=1;
    take_mips(step,layers-step,0,0);
    source[last]^=1;
    assert(s->state==UA_FREE && s->credit==1 && a.mip_changed==2);

    // Replay sees only the published prefix. Simulate a worker still
    // decoding when preview returns and its later publication under mu.
    read_piece(fd,layers,7);
    s->state=UA_WORKING;
    s->ready_layers=0;
    take_mips(0,layers,1,0);
    assert(!s->cancelled && s->state==UA_WORKING && a.stats.mip_late==1);
    s->ready_layers=step;
    take_mips(0,layers,1,step);
    assert(s->state==UA_WORKING && !s->cancelled);
    s->ready_layers=layers;
    s->state=UA_DONE;
    take_mips(0,layers,0,layers);
    assert(s->state==UA_FREE);

    // Release and late demand are not evidence of an unused shape.
    unsigned unused=a.stats.unused;
    read_piece(fd,layers,7);
    assert(up_async_cancel(&a,77) && s->state==UA_FREE && a.stats.stream_released==1);
    s->state=UA_PENDING;
    s->yield_key=ua_stream_key(&d,layout.size,layout.layer_size);
    take_piece(layers,0);
    assert(s->state==UA_FREE && a.stats.stream_late==2 && a.stats.unused==unused);
    assert(!up_yield_score(&a.yield_table,s->yield_key));
    s->state=UA_BORROWED;
    s->mip_borrow=1;
    assert(up_async_cancel(&a,77) && s->cancelled && s->state==UA_BORROWED);
    ua_return_mips(&a,s,0,1);
    assert(s->state==UA_FREE);
    s->state=UA_BORROWED;
    s->cancelled=0;
    a.pressure=1;
    ua_return_mips(&a,s,0,1);
    assert(s->state==UA_FREE);
    a.pressure=0;
    // If the worker finishes during a borrow only a fully published
    // prefix may be restored. A failed last segment is discarded.
    for (unsigned complete=0;complete<=1;++complete) {
        s->state=UA_BORROWED;
        s->owners=2;
        s->mip_borrow=1;
        s->cancelled=0;
        s->ready_layers=complete ? layers : step;
        ua_release_owner(s);
        ua_return_mips(&a,s,1,1);
        assert(!s->owners && s->state==(complete ? UA_DONE : UA_FREE));
        s->state=UA_FREE;
    }
}
static void ordinary(int fd) {
    nvn_texdesc one=d;
    one.target=1;
    one.depth=1;
    nvn_texlayout lay;
    nvn_tex_layout(&one,&lay);
    assert(ua_shape(&one,lay.size) && lay.size<=layers*layout.layer_size);
    size_t end=0,top=0;
    for (unsigned l=0;l<one.levels;++l) {
        nvn_row_layout row;
        assert(!nvn_prepare_rows(&one,l,0,&row));
        size_t size=(size_t)row.row_bytes*row.rows;
        assert(end+size<=lay.size);
        assert(!nvn_deswizzle(&one,l,0,source,reference+end,row.row_bytes));
        end+=size;
        if (!l) top=size;
    }
    assert(end>top && end<=packed*(layers+1));
    up_async_slot *s=&a.slots[index_large];
    for (unsigned hit=0;hit<2;++hit) {
        assert(s->state==UA_FREE);
        s->state=UA_WORKING;
        s->d=one;
        s->serial=91;
        s->frame=30;
        s->fd=fd;
        s->bytes=s->span=lay.size;
        s->layers=s->packaged=1;
        s->streaming=s->file_segment=s->disk_hit=s->cancelled=0;
        s->credit=s->mip_borrow=s->demanded=s->ready_layers=0;
        assert(ua_prepare(&a,s,index_large)==1 && s->disk_hit==hit && !s->disk_step);
        s->state=UA_DONE;
        memset(result,0x99,end);
        uint64_t before=tdc.stats.delivered_bytes;
        assert(up_async_take_mips(&a,&one,lay.size,91,30,source,result+top,end-top,0,1,1,one.levels)==1);
        assert(s->state==UA_DONE);
        assert(up_async_take_mips(&a,&one,lay.size,91,31,source,result,top,0,1,0,1)==1);
        assert(s->state==UA_FREE && !memcmp(result,reference,end));
        assert(tdc.stats.delivered_bytes==before+hit*end);
        if (!hit) { tdc_close(); tdc_open(dir); }
    }
}
// A normal 2D preview can be missed at registration. Exercise the real
// demand path, file coordinates and byte comparison on the later TOP.
// Step the reader explicitly so the assertions do not depend on timings.
static int offer_top(up_async *q, const nvn_texdesc *tex, size_t bytes,
                     int fd, uint64_t serial, uint64_t frame) {
    return ua_offer_checked(q,tex,bytes,bytes,serial,frame,fd,64,
                            UA_PREVIEW_OFFER,bytes,NULL,1,bytes);
}
static void preview_demand(int fd) {
    const nvn_texdesc tex={.target=1,.format=0x7b,.width=512,.height=512,
                           .depth=1,.levels=10,.pkg_block_h=1};
    nvn_texlayout lay;
    nvn_tex_layout(&tex,&lay);
    size_t bytes=lay.size;
    assert(bytes>=(128u<<10) && bytes<=(1u<<20) && lay.layer_size==bytes);
    assert(bytes+64<layers*layout.layer_size);
    uint8_t *live=source+64;
    size_t top=0,total=0;
    for (unsigned l=0;l<tex.levels;++l) {
        nvn_row_layout r;
        assert(!nvn_prepare_rows(&tex,l,0,&r));
        size_t size=(size_t)r.row_bytes*r.rows;
        assert(total+size<=bytes);
        assert(!nvn_deswizzle(&tex,l,0,live,reference+total,r.row_bytes));
        total+=size;
        if (!l) top=size;
    }
    assert(top && top<total);
    up_async q=UP_ASYNC_INIT;
    q.ready=q.stats.stream_on=q.page_mips=1;
    up_async_window(&q,60,4096,1,0);
    up_async_demand(&q,&tex,bytes,bytes,60);
    memset(result,0x99,total+16);
    assert(!up_async_take_mips(&q,&tex,bytes,91,60,live,result+top,
                               total-top,0,1,1,tex.levels));
    for (size_t i=0;i<total+16;++i) assert(result[i]==0x99);
    q.pressure=1;
    assert(!offer_top(&q,&tex,bytes,fd,91,60));
    q.pressure=0;
    q.saver=1;
    assert(!offer_top(&q,&tex,bytes,fd,91,60));
    q.saver=0;
    q.page_mips=0;
    assert(!offer_top(&q,&tex,bytes,fd,91,60));
    q.page_mips=1;
    up_async_window(&q,60,2047,1,0);
    assert(!offer_top(&q,&tex,bytes,fd,91,60));
    up_async_window(&q,60,2048,1,0);
    assert(!ua_offer_checked(&q,&tex,bytes,bytes,91,60,fd,64,
                             UA_PREVIEW_OFFER,bytes,NULL,1,bytes-1));
    assert(offer_top(&q,&tex,bytes,fd,91,60));
    // mip_candidate queues the decode before preview reaches replay.
    // A still-pending ticket must survive the miss until TOP arrives.
    assert(!up_async_take_mips(&q,&tex,bytes,91,60,live,result+top,
                               total-top,0,1,1,tex.levels));
    assert(q.stats.mip_late==1);
    for (size_t i=0;i<total+16;++i) assert(result[i]==0x99);
    assert(!offer_top(&q,&tex,bytes,fd,91,60));
    assert(offer_top(&q,&tex,bytes,fd,92,60));
    assert(!offer_top(&q,&tex,bytes,fd,93,60));
    assert(q.stats.preview_queued==2 && q.offers==2 && q.spent==2*bytes);
    for (unsigned i=0;i<UA_N;++i) {
        up_async_slot *s=q.slots+i;
        if (s->state!=UA_PENDING) continue;
        assert(i<UA_BASE-2 && s->offset==64 && s->preview && s->demanded);
        assert(!s->packaged && !s->file_segment && s->rank>=40);
        s->state=UA_WORKING;
        assert(ua_prepare(&q,s,i)==1);
        s->state=UA_DONE;
    }
    // The earlier preview occupied the suffix. A valid TOP must fill
    // just its own interval, with the exact scalar output.
    memcpy(result+top,reference+top,total-top);
    assert(up_async_take_mips(&q,&tex,bytes,91,61,live,result,top,0,1,0,1)==1);
    assert(!memcmp(result,reference,total));
    for (size_t i=total;i<total+16;++i) assert(result[i]==0x99);
    memset(result,0x99,total+16);
    live[0]^=1;
    assert(!up_async_take_mips(&q,&tex,bytes,92,61,live,result,top,0,1,0,1));
    live[0]^=1;
    for (size_t i=0;i<total+16;++i) assert(result[i]==0x99);
    up_async_stats st=up_async_read(&q);
    assert(st.mip_top_hits==1 && !st.mip_tail_hits && st.mip_changed==1);
    assert(offer_top(&q,&tex,bytes,fd,93,62));
    assert(offer_top(&q,&tex,bytes,fd,94,62));
    assert(up_async_cancel(&q,93) && up_async_cancel(&q,94));
    assert(!offer_top(&q,&tex,bytes,fd,95,63));
    assert(offer_top(&q,&tex,bytes,fd,95,91));
    assert(up_async_cancel(&q,95));
    // Do not evict a pending TOP, its credit or a younger unused job.
    // A cold, expired 2D result can yield the slot without touching
    // the reserved array lanes.
    for (unsigned i=0;i<UA_BASE-2;++i) {
        up_async_slot *s=&q.slots[i];
        s->state=UA_DONE;
        s->frame=91;
        s->serial=200+i;
        s->d=tex;
        s->credit=s->demanded=s->boosted=s->preview=0;
    }
    q.slots[0].demanded=q.slots[0].preview=1;
    q.slots[1].credit=1;
    q.slots[2].boosted=1;
    assert(!offer_top(&q,&tex,bytes,fd,96,91+UA_REFILL_AGE));
    assert(offer_top(&q,&tex,bytes,fd,96,92+UA_REFILL_AGE));
    assert(q.stats.reclaimed==1 && q.slots[3].serial==96);
    assert(q.slots[UA_BASE-1].state==UA_FREE && q.slots[UA_BASE-2].state==UA_FREE);
    assert(up_async_cancel(&q,96));
    for (unsigned i=0;i<UA_N;++i) free(q.slots[i].data);
    assert(!pthread_cond_destroy(&q.cv) && !pthread_mutex_destroy(&q.mu));
    puts("PASS: cold preview, bounded TOP read, scalar equality and dirty fallback");
}
int main(void) {
    nvn_gob_switch2=1;
    nvn_tex_layout(&d,&layout);
    step=tdc_segment_layers(layout.layer_size);
    layers=3*step;
    size_t span=layers*layout.layer_size;
    assert(step>1 && span>TDC_MAX && span<=SCENE_WIDE_SLOT && layers+1<d.depth);
    source=malloc(span);
    assert(source);
    uint32_t seed=314159;
    for (size_t i=0;i<span;++i) {
        seed=seed*1664525u+1013904223u;
        source[i]=seed>>24;
    }
    reference=malloc(span);
    assert(reference);
    for (unsigned l=0;l<d.levels;++l) {
        nvn_row_layout row;
        assert(!nvn_prepare_rows(&d,l,0,&row));
        size_t stride=(size_t)row.row_bytes*row.rows;
        assert((packed+stride)*layers<=span);
        for (unsigned y=0;y<layers;++y)
            assert(!nvn_deswizzle(&d,l,y,source,reference+packed*layers+y*stride,row.row_bytes));
        packed+=stride;
    }
    result=malloc(packed*(layers+1)+16);
    assert(result && mkdtemp(dir));
    char tmp[]="/tmp/ocarina-tseg-raw-XXXXXX";
    int fd=mkstemp(tmp);
    assert(fd>=0 && !unlink(tmp) && tdc_io(fd,source,span,1));
    a.ready=1;
    a.stats.stream_on=1;
    assert(!setenv("DM_VK_TEXTURE_CACHE_GB","8",1));
    tdc_open(dir);
    assert(tdc_enabled());
    read_piece(fd,layers,0);
    take_piece(layers+1,layers);
    tdc_close();
    assert(tdc.stats.stored==3 && !tdc.stats.errors && !tdc.stats.skipped);
    tdc_open(dir);
    up_async_slot *s=read_piece(fd,layers,7);
    assert(tdc.stats.segment_requests==6 && tdc.stats.segment_hits==3);
    take_piece(layers,layers);
    assert(tdc.stats.segment_delivered_bytes==packed*layers);
    // A different admission budget and a smaller first upload group.
    read_piece(fd,2*step,3);
    take_piece(step+1,step+1);
    assert(tdc.stats.segment_delivered_bytes==packed*(layers+step+1));
    progressive(fd);
    // A changed live source must reject all layers before any write.
    read_piece(fd,layers,7);
    source[span-1]^=1;
    take_piece(layers,0);
    source[span-1]^=1;
    size_t piece=step*layout.layer_size;
    // Break one file. Recompute only the damaged portion. Neighbours
    // must still hit and the entire mip-major transfer must be correct.
    uint64_t shape=ua_disk_piece(s,layout.layer_size,step,step,piece);
    tdc_key key=tdc_make_key(shape,source+piece,piece,packed*step);
    char name[48];
    tdc_name(name,&key);
    int bad=openat(tdc.dirfd,name,O_WRONLY|O_TRUNC);
    assert(bad>=0 && !close(bad));
    read_piece(fd,layers,5);
    take_piece(layers,layers);
    assert(tdc.stats.corrupt==1);
    file_only=1;
    read_piece(fd,step,0);
    assert(!s->file_segment);
    take_piece(step,step);
    read_piece(fd,step,1);
    assert(s->file_segment);
    ++s->offset;
    assert(!ua_file_verified(&a,s) && ua_file_layout_known(&a,s));
    ++s->d.format;
    assert(!ua_file_layout_known(&a,s));
    --s->d.format;
    --s->offset;
    source[0]^=1;
    take_piece(step,0);
    source[0]^=1;
    assert(!ua_file_verified(&a,s) && !ua_file_layout_known(&a,s));
    file_only=0;
    tdc_close();
    tdc_open(dir);
    // Change the actual backing file in the last group. Only the first
    // two pieces can hit. The mismatch against the live guest rejects it.
    uint8_t changed=source[span-1]^1;
    assert(pwrite(fd,&changed,1,span-1)==1);
    read_piece(fd,layers,3);
    take_piece(layers,0);
    assert(a.changed==5);
    ordinary(fd);
    preview_demand(fd);
    tdc_close();
    assert(!close(fd));
    char path[128];
    snprintf(path,sizeof path,"%s/cache/textures-v1",dir);
    tdc.dirfd=open(path,O_RDONLY|O_DIRECTORY);
    assert(tdc.dirfd>=0 && tdc_trim(0));
    close(tdc.dirfd);
    assert(!rmdir(path));
    snprintf(path,sizeof path,"%s/cache/textures-v1.lock",dir);
    assert(!unlink(path));
    snprintf(path,sizeof path,"%s/cache",dir);
    assert(!rmdir(path) && !rmdir(dir));
    free(s->data); free(result); free(reference); free(source);
    puts("PASS: segmented array restart, progressive slicing, late demand, dirty source and cancellation");
    return 0;
}
