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
    assert(a.changed==3);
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
    puts("PASS: segmented >8 MiB array restart, mip ordering, short groups, corrupt piece and live mismatch");
    return 0;
}
