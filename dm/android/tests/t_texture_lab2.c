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
    unsigned idx=flat ? UA_PAIR : UA_CHAIN;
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
    if (!flat) {
        assert(up_async_take_prefix(&a,d,bytes,42,465,source,out,packed,s->layers)==s->layers);
        assert(s->state==UA_DONE && !memcmp(out,expected,packed));
        up_async_window(&a,2359,4016,1,0);
    }
    memset(out,0x3f,length);
    if (mutate) source[length-1]^=1;
    unsigned want=mutate ? 0 : s->layers;
    assert(up_async_take_prefix(&a,d,bytes,42,a.last_frame,source,out,packed,s->layers)==want);
    if (!mutate) assert(!memcmp(out,expected,packed));
    else for (size_t j=0;j<packed;j++) assert(out[j]==0x3f);
    if (!flat) {
        assert(a.repeat==(mutate ? 0u : 1u));
        if (!mutate) assert(up_async_cancel(&a,42));
        assert(s->state==UA_FREE);
    }
    for (unsigned j=0;j<UA_N;j++) free(a.slots[j].data);
    free(out); free(expected); free(source); close(fd);
    pthread_cond_destroy(&a.cv);
    pthread_mutex_destroy(&a.mu);
}

// Two file-only registrations share a layout and arrive before the first
// memory poll. Resolve their distinct offsets again on the bounded retry.
static void boot_chains(void) {
    up_async a=UP_ASYNC_INIT;
    a.ready=a.lab_v2=a.stats.stream_on=1;
    nvn_texlayout layout;
    nvn_tex_layout(&chain,&layout);
    size_t n=layout.size, layer=layout.layer_size;
    size_t span=ua_file_span(&a,&chain,n,layer,0);
    char path[]="/tmp/ocarina-lab-chains-XXXXXX";
    int fd=mkstemp(path);
    assert(fd>=0 && !unlink(path) && !ftruncate(fd,2*n));
    uint8_t *source=calloc(1,UA_EXTRA), *out=malloc(UA_EXTRA);
    assert(source && out);
    ua_pair_trace tr;
    for (unsigned k=0;k<2;++k) {
        assert(!ua_offer_traced(&a,&chain,n,layer,11+k,0,fd,0,1,span,NULL,0,n,&tr));
        assert(tr.retry && !strcmp(tr.reason,"chain_wait") && !a.stats.queued);
    }
    up_async_window(&a,1,4016,1,0);
    pthread_mutex_lock(&a.mu);
    assert(!ua_offer_traced(&a,&chain,n,layer,11,1,fd,0,1,span,NULL,0,n,&tr) && tr.retry);
    pthread_mutex_unlock(&a.mu);
    for (unsigned k=0;k<2;++k) {
        size_t mapped=k ? span+layer-1 : n;
        assert(ua_offer_traced(&a,&chain,n,layer,11+k,1,fd,k*n,1,span,NULL,0,mapped,&tr));
        assert(tr.selected==(k ? span : UA_EXTRA)/layer && !tr.retry);
        assert(!ua_offer_traced(&a,&chain,n,layer,11+k,1,fd,k*n,1,span,NULL,0,mapped,&tr));
        assert(!strcmp(tr.reason,"chain_existing") && !tr.retry);
        up_async_slot *s=&a.slots[UA_CHAIN+k];
        assert(s->serial==11+k && s->offset==k*n && !s->packaged && s->span<=mapped);
        memset(source,k,UA_EXTRA);
        assert(pwrite(fd,source,s->span,k*n)==(ssize_t)s->span);
        ua_begin_decode(s);
        assert(ua_prepare(&a,s,UA_CHAIN+k)==1);
        s->state=UA_DONE;
    }
    assert(a.stats.queued==2 && a.stats.duplicates==2);
    assert(!a.slots[UA_PAIR].state && !a.slots[UA_PAIR+1].state);
    up_async_window(&a,2359,4016,1,0);
    for (unsigned k=0;k<2;++k) {
        up_async_slot *s=&a.slots[UA_CHAIN+k];
        memset(source,k,UA_EXTRA);
        if (!k) {
            // A split preview and TOP upload outside a loading window
            // must leave this result available for later full replay.
            size_t top=s->stride[0]*s->layers;
            assert(up_async_take_mips(&a,&chain,n,11,2359,source,out,s->total-top,
                                     0,s->layers,1,chain.levels)==s->layers);
            assert(up_async_take_mips(&a,&chain,n,11,2359,source,out,top,
                                     0,s->layers,0,1)==s->layers);
            assert(s->state==UA_DONE);
        }
        memset(out,7,UA_EXTRA);
        assert(up_async_take_prefix(&a,&chain,n,11+k,2359,source,out,s->total,s->layers)==s->layers);
        assert(s->state==UA_DONE && !memcmp(out,source,s->total));
    }
    // A full pair of 40 MiB reservations requires both prefixes back.
    // Reader never frees a borrowed result, even in that worst case.
    up_async_slot *first=&a.slots[UA_CHAIN], *second=first+1;
    a.slots[UA_PAIR].capacity=UA_DEEP_MAX;
    a.slots[UA_PAIR].state=UA_DONE;
    first->state=UA_BORROWED;
    assert(!ua_protected_room(&a,UA_PAIR+1,UA_DEEP_MAX));
    assert(first->data && second->data && second->state==UA_DONE);
    assert(ua_protected_room(&a,UA_PAIR+1,UA_DEEP_MAX-first->capacity));
    assert(first->data && !second->data && second->state==UA_FREE);
    first->state=UA_DONE;
    assert(ua_protected_room(&a,UA_PAIR+1,UA_DEEP_MAX));
    assert(!first->data && first->state==UA_FREE && a.stats.displaced==2);
    free(source); free(out); close(fd);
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
    boot_chains();
    skip_cheap_disk();
    puts("PASS: Lab cold arrays, boot retry, concurrent mip prefixes, pressure, mutation and reuse");
    return 0;
}
