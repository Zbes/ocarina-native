// In-memory CPU benchmark of a second encounter with a synthetic array.
// No game storage or queue submissions. The optional mixed workload
// overlaps Vulkan image prediction with the sequential CPU operations.
// setup_us pays the source copy and prefix conversion. wait_us includes
// validation, prefix staging and all remaining layers. Both phases are
// sequential here, so total_us does not assume any background overlap.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../texture_async.h"

static void bench_texture(bench_result *r, int trial, int sequence, bench_mix *mix) {
    const nvn_texdesc d={.target=4,.format=0x80,.width=1365,.height=1365,
                         .depth=90,.levels=11,.pkg_block_h=1};
    nvn_texlayout lay;
    nvn_row_layout rows[16];
    size_t stride[16], offset[16], packed=0;
    uint8_t *src=NULL, *dst=NULL, *scratch=NULL, *work=NULL;
    up_async local=UP_ASYNC_INIT;
    const uint64_t serial=1u+(uint64_t)(unsigned)sequence;
    const uint64_t frame=31;
    local.stats.stream_on=trial!=0;
    local.ready=1;
    r->reason="layout";
    nvn_tex_layout(&d,&lay);
    if (lay.layers!=d.depth || !lay.layer_size || lay.layer_size>(1u<<20) ||
        lay.size!=lay.layer_size*d.depth || lay.size<=(8u<<20)) goto done;
    size_t bytes=(size_t)lay.size, layer=(size_t)lay.layer_size;
    for (unsigned l=0;l<d.levels;++l) {
        nvn_row_layout *m=&rows[l];
        if (nvn_prepare_rows(&d,l,0,m) || m->slices!=1 || !m->row_bytes || !m->rows ||
            m->base>=layer || m->rows>(layer-m->base)/m->row_bytes) goto done;
        stride[l]=(size_t)m->row_bytes*m->rows;
        if (stride[l]>(bytes-packed)/d.depth) goto done;
        offset[l]=packed;
        packed+=stride[l]*d.depth;
    }

    // Use a prior real upload signal. No persistent cache and no environment
    // override can alter the two cases. Slot sizes come from production.
    // Replay the low-headroom policy with no memory ballast.
    up_async_window(&local,frame-1,2560,1,0);
    up_async_demand(&local,&d,bytes,layer,frame-1);
    size_t lookup=ua_span(&local,&d,bytes,layer);
    size_t limit=ua_slot_limit(&local,UA_BASE-1);
    size_t span=scene_stream_span(bytes,layer,d.depth,trial ? 2u<<20 : limit/2,12u<<20);
    if (!span || lookup<span || span%layer || span>=bytes) goto done;
    r->bytes=bytes;
    r->reason="memory";
    src=malloc(bytes);
    dst=malloc(packed);
    scratch=malloc(layer);
    work=malloc(2*span);
    if (!src || !dst || !scratch || !work) goto done;
    // Same source for every sequence, including alignment padding.
    uint32_t seed=UINT32_C(0xa03f52c7);
    for (size_t i=0;i<bytes;++i) {
        seed=seed*UINT32_C(1664525)+UINT32_C(1013904223);
        src[i]=(uint8_t)(seed>>24);
    }
    memset(dst,0xa5,packed);
    memset(work,0x5a,2*span);

    r->reason="admission";
    uint64_t begin=bench_us();
    if (mix && trial) ia_offer(mix->pool,&mix->spec->desc,1);
    // Only run the scheduler. A nonnegative fd token never reaches I/O:
    // this isolated queue has no worker, and uses a private memory copy.
    if (!up_async_offer_span(&local,&d,bytes,layer,serial,frame,0,0,1,lookup)) goto done;
    unsigned i=0;
    while (i<UA_BASE && local.slots[i].state!=UA_PENDING) ++i;
    if (i==UA_BASE || span>ua_slot_limit(&local,i) || local.spent!=span) goto done;
    up_async_slot *s=&local.slots[i];
    if (s->span!=span || s->layers!=span/layer || !!s->streaming!=!!trial) goto done;
    s->state=UA_WORKING;
    s->fd=-1;
    s->data=work;
    s->capacity=span;
    memcpy(work,src,span);
    r->reason="prepare";
    if (ua_prepare(&local,s,i)!=1) goto done;
    s->state=UA_DONE;
    uint64_t prepared=bench_us();
    if (mix) {
        bench_mix_vertex(mix,r);
        r->vertex_us=bench_us()-prepared;
    }
    r->reason="prefix";
    unsigned n=up_async_take_prefix(&local,&d,bytes,serial,frame+1,src,dst,packed,d.depth);
    if (!n || n!=span/layer) goto done;
    r->reason="suffix";
    for (unsigned l=0;l<d.levels;++l) {
        const nvn_row_layout *m=&rows[l];
        for (unsigned y=n;y<d.depth;++y) {
            if (nvn_deswizzle_rows(m,src+y*layer,dst+offset[l]+y*stride[l],
                                    m->row_bytes,0,m->rows)) goto done;
        }
    }
    uint64_t end=bench_us();
    r->array_us=end-begin-r->vertex_us;
    if (mix) {
        uint64_t request=end;
        if (!bench_bind(mix,r)) goto done;
        end=bench_us();
        r->image_us=end-request;
        r->lead_us=(unsigned)(request-begin);
    }
    r->reason="clock";
    if (prepared<begin || end<prepared || end==begin) goto done;
    r->setup_us=prepared-begin;
    r->wait_us=end-prepared;
    r->total_us=end-begin;
    r->prepared=span;

    // Untimed independent layout traversal checks every mip and every
    // layer against the full-storage entry point before hashing the result.
    r->reason="mismatch";
    for (unsigned l=0;l<d.levels;++l) {
        for (unsigned y=0;y<d.depth;++y) {
            if (nvn_deswizzle(&d,l,y,src,scratch,rows[l].row_bytes) ||
                memcmp(scratch,dst+offset[l]+y*stride[l],stride[l])) goto done;
        }
    }
    r->digest=bench_hash(dst,packed);
    r->status="ok";
    r->reason="none";
done:
    free(work);
    free(scratch);
    free(dst);
    free(src);
    pthread_cond_destroy(&local.cv);
    pthread_mutex_destroy(&local.mu);
}
