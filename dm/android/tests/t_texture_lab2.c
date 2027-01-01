// Cold registrations from real synthetic backing files. The renderer
// must still compare the live bytes, including changes to the last mip.
#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "../texture_async.h"
#include "../lab_gpu.h"

static const nvn_texdesc array={.target=4,.format=6,.width=1775,.height=1175,
    .depth=8,.levels=1,.pkg_block_h=1,.flags=4};
static const nvn_texdesc chain={.target=4,.format=0x80,.width=1365,.height=1365,
    .depth=90,.levels=11,.pkg_block_h=1};

static void trial(const nvn_texdesc *d,int mutate) {
    up_async a=UP_ASYNC_INIT;
    a.ready=1;
    a.stats.stream_on=1;
    nvn_texlayout layout;
    nvn_tex_layout(d,&layout);
    size_t layer=layout.layer_size, bytes=layout.size;
    assert(layer && bytes==layer*d->depth);
    up_async_window(&a,200,4016,1,0);
    int flat=d->levels==1;
    if (flat) {
        assert(!ua_lab_full_trial(&a,d,bytes,bytes,0));
        a.lab_v2=1;
        assert(ua_lab_full_trial(&a,d,bytes,bytes,0));
        assert(!ua_lab_full_trial(&a,d,bytes,bytes-1,0));
        assert(!ua_lab_full_trial(&a,d,bytes,bytes,-1));
        a.saver=1;
        assert(!ua_lab_full_trial(&a,d,bytes,bytes,0));
        a.saver=0;
        a.pressure=1;
        assert(!ua_lab_full_trial(&a,d,bytes,bytes,0));
        a.pressure=0;
        a.stream_mib=2048;
        assert(!ua_lab_full_trial(&a,d,bytes,bytes,0));
        a.stream_mib=4016;
    } else a.lab_v2=1;
    char name[]="/tmp/ocarina-lab-XXXXXX";
    int fd=mkstemp(name);
    assert(fd>=0 && !unlink(name));
    size_t span=ua_file_span(&a,d,bytes,layer,0);
    assert(span && span<bytes);
    ua_pair_trace tr;
    assert(ua_offer_traced(&a,d,bytes,layer,42,200,fd,0,0,span,NULL,0,bytes,&tr));
    unsigned idx=flat ? UA_PAIR : UA_TEMP-1;
    up_async_slot *s=&a.slots[idx];
    assert(s->state==UA_PENDING && s->serial==42 && tr.goal==s->goal && !tr.score);
    if (flat) assert(tr.full_trial && s->goal==8 && s->layers==2);
    else assert(!tr.full_trial && s->goal==UA_EXTRA/layer && s->span<=UA_EXTRA);
    assert(!ua_offer_traced(&a,d,bytes,layer,42,200,fd,0,1,span,NULL,0,bytes,&tr));
    size_t length=s->goal*layer;
    uint8_t *source=malloc(length), *expected=malloc(length), *out=malloc(length);
    assert(source && expected && out);
    for (size_t i=0;i<length;i++) source[i]=(uint8_t)(i^(i>>15)^(i>>22));
    assert(pwrite(fd,source,length,0)==(ssize_t)length);
    for (unsigned step=0;;step++) {
        ua_begin_decode(s);
        assert(ua_prepare(&a,s,idx)==1);
        s->state=UA_DONE;
        if (s->layers==s->goal) break;
        assert(step<2);
        up_async_window(&a,201+step*30,4016,1,0);
        assert(ua_pick_deep(&a)==idx);
    }
    assert(s->span==length);
    size_t packed=0;
    for (unsigned l=0;l<d->levels;l++) {
        nvn_row_layout r;
        assert(!nvn_prepare_rows(d,l,0,&r));
        size_t stride=(size_t)r.row_bytes*r.rows;
        assert(packed+stride*s->layers<=length);
        for (unsigned y=0;y<s->layers;y++)
            assert(!nvn_deswizzle(d,l,y,source,expected+packed+y*stride,r.row_bytes));
        packed+=stride*s->layers;
    }
    assert(packed==s->total && !memcmp(expected,s->data+s->capacity,packed));
    if (flat) assert(lab_gpu_layout(d->width,d->height,d->depth,2,s->stride[0],packed,length,bytes));
    up_async_window(&a,465,4016,1,0);
    assert(!ua_pair_trim(&a,s));
    memset(out,0x3f,length);
    if (mutate) source[length-1]^=1;
    unsigned want=mutate ? 0 : s->layers;
    assert(up_async_take_prefix(&a,d,bytes,42,465,source,out,packed,s->layers)==want);
    if (!mutate) assert(!memcmp(out,expected,packed));
    else for (size_t j=0;j<packed;j++) assert(out[j]==0x3f);
    for (unsigned j=0;j<UA_N;j++) free(a.slots[j].data);
    free(out); free(expected); free(source); close(fd);
    pthread_cond_destroy(&a.cv);
    pthread_mutex_destroy(&a.mu);
}

// A read-only speculative job must still produce the same staging data
// when it has no reason to open a cache file.
static void skip_cheap_disk(void) {
    up_async a=UP_ASYNC_INIT;
    a.ready=1; a.lab_v2=1; a.stats.stream_on=1;
    const nvn_texdesc d={.target=1,.format=6,.width=512,.height=512,
                         .depth=1,.levels=1,.pkg_block_h=1};
    nvn_texlayout layout;
    nvn_tex_layout(&d,&layout);
    size_t n=layout.size;
    assert(n==(512u<<10));
    char path[]="/tmp/ocarina-lab-small-XXXXXX";
    int fd=mkstemp(path);
    assert(fd>=0 && !unlink(path) && !ftruncate(fd,n));
    up_async_slot *s=&a.slots[UA_BASE-1];
    s->state=UA_WORKING; s->packaged=1; s->skip_store=1;
    s->d=d; s->bytes=s->span=n; s->layers=1; s->fd=fd;
    atomic_store(&tdc.enabled,1);
    assert(ua_prepare(&a,s,UA_BASE-1)==1);
    atomic_store(&tdc.enabled,0);
    assert(a.lab_disk_skipped==1 && s->total==n && !s->disk_hit);
    assert(!memcmp(s->data,s->data+s->capacity,n));
    free(s->data); close(fd);
    pthread_cond_destroy(&a.cv);
    pthread_mutex_destroy(&a.mu);
}

int main(void) {
    nvn_gob_switch2=1;
    trial(&array,0);
    trial(&array,1);
    trial(&chain,0);
    trial(&chain,1);
    skip_cheap_disk();
    puts("PASS: Lab 2 cold array GPU plan and protected CPU mip prefix, pressure, mutation and reuse");
    return 0;
}
