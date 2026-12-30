// Device-local predictions for packaged 2D images. Include after the
// platform Vulkan dispatch declarations. No guest pointer, VkQueue,
// descriptor set, image view or command buffer reaches the worker.
#pragma once
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include "../gfx/nvn/nvn_tex.h"

enum { IA_HISTORY = 128, IA_SLOTS = 16, IA_LIFE = 48 };
enum { IA_EMPTY, IA_ASKED, IA_BUILDING, IA_DONE, IA_DISCARD };
typedef struct {
    nvn_texdesc desc;
    VkFormat format, formats[2];
    uint32_t flags, usage, nf, type;
    uint64_t bytes;
} ia_spec;
typedef struct { VkImage img; VkDeviceMemory mem; } ia_handles;
typedef struct {
    ia_spec spec;
    ia_handles h;
    uint64_t serial, frame, reserve;
    int state, cancel;
} ia_slot;
typedef struct { unsigned offers, made, hits, memory, late, dropped, failed, mismatch; } ia_stats;
typedef struct {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    pthread_t thread;
    _Atomic int active;
    VkDevice dev;
    int stop, pressure, alloc;
    unsigned cursor, fill;
    uint64_t frame, reserved;
    ia_spec history[IA_HISTORY];
    ia_slot slots[IA_SLOTS];
    ia_stats stats;
} ia_pool;
#define IA_INIT { .mu=PTHREAD_MUTEX_INITIALIZER, .cv=PTHREAD_COND_INITIALIZER }

static inline int ia_describe(ia_spec *s,const nvn_texdesc *d,const VkImageCreateInfo *ic) {
    if ((d->target!=1 && d->target!=4) || ic->imageType!=VK_IMAGE_TYPE_2D ||
        ic->samples!=VK_SAMPLE_COUNT_1_BIT || ic->tiling!=VK_IMAGE_TILING_OPTIMAL ||
        ic->sharingMode!=VK_SHARING_MODE_EXCLUSIVE || ic->queueFamilyIndexCount ||
        ic->initialLayout!=VK_IMAGE_LAYOUT_UNDEFINED || ic->extent.depth!=1 ||
        ic->extent.width!=d->width || ic->extent.height!=d->height ||
        ic->mipLevels!=d->levels || ic->arrayLayers!=(d->target==4?d->depth:1u) ||
        (ic->flags & ~VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT)) return 0;
    *s=(ia_spec){.desc=*d,.format=ic->format,.usage=ic->usage,.flags=ic->flags,.type=UINT32_MAX};
    if (ic->pNext) {
        const VkImageFormatListCreateInfoKHR *l=ic->pNext;
        if (l->sType!=VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO_KHR || l->pNext ||
            !l->viewFormatCount || l->viewFormatCount>2 || !l->pViewFormats) return 0;
        s->nf=l->viewFormatCount;
        memcpy(s->formats,l->pViewFormats,s->nf*sizeof(VkFormat));
    }
    return 1;
}
static inline int ia_match(const ia_spec *a,const ia_spec *b) {
    return !memcmp(&a->desc,&b->desc,sizeof a->desc) && a->format==b->format &&
        a->flags==b->flags && a->usage==b->usage && a->nf==b->nf &&
        !memcmp(a->formats,b->formats,sizeof a->formats);
}
static inline void ia_free(VkDevice dev, ia_handles h) {
    if (h.img) vkDestroyImage(dev,h.img,NULL);
    if (h.mem) vkFreeMemory(dev,h.mem,NULL);
}
// Rebuild the only supported extension chain on this thread's stack.
// The new image remains unbound. Replay rechecks the requirements,
// chooses the normal heap on any mismatch, and performs every GPU op.
static inline ia_handles ia_make(VkDevice dev,const ia_spec *s,uint64_t reserve) {
    VkImageFormatListCreateInfoKHR list={.sType=VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO_KHR,
        .viewFormatCount=s->nf,.pViewFormats=s->formats};
    VkImageCreateInfo ic={.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,.imageType=VK_IMAGE_TYPE_2D,
        .format=s->format,.extent={s->desc.width,s->desc.height,1},.mipLevels=s->desc.levels,
        .arrayLayers=s->desc.target==4?s->desc.depth:1,.samples=VK_SAMPLE_COUNT_1_BIT,
        .tiling=VK_IMAGE_TILING_OPTIMAL,.usage=s->usage,.sharingMode=VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout=VK_IMAGE_LAYOUT_UNDEFINED,.flags=s->flags,.pNext=s->nf?&list:NULL};
    ia_handles h={0};
    if (vkCreateImage(dev,&ic,NULL,&h.img)!=VK_SUCCESS) return (ia_handles){0};
    if (reserve && s->type<32) {
        VkMemoryAllocateInfo ma={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .allocationSize=reserve,.memoryTypeIndex=s->type};
        if (vkAllocateMemory(dev,&ma,NULL,&h.mem)!=VK_SUCCESS) h.mem=VK_NULL_HANDLE;
    }
    return h;
}
static inline void ia_drop_locked(ia_pool *p,ia_slot *j) {
    if (j->state==IA_ASKED) { p->reserved-=j->reserve; j->state=IA_EMPTY; }
    else if (j->state==IA_BUILDING) j->cancel=1;
    else if (j->state==IA_DONE) { j->state=IA_DISCARD; pthread_cond_signal(&p->cv); }
    else return;
    ++p->stats.dropped;
}
static void *ia_worker(void *arg) {
#ifdef IA_HOST_WORKER
    IA_HOST_WORKER();
#endif
    ia_pool *p=arg;
    pthread_mutex_lock(&p->mu);
    while (!p->stop) {
        ia_slot *j=NULL;
        for (unsigned i=0;i<IA_SLOTS;++i) {
            ia_slot *s=&p->slots[i];
            if (s->state==IA_DISCARD) { j=s; break; }
            if (s->state==IA_ASKED && (!j || s->frame<j->frame)) j=s;
        }
        if (!j) { pthread_cond_wait(&p->cv,&p->mu); continue; }
        if (j->state==IA_DISCARD) {
            ia_handles h=j->h;
            j->state=IA_EMPTY; p->reserved-=j->reserve;
            pthread_mutex_unlock(&p->mu); ia_free(p->dev,h); pthread_mutex_lock(&p->mu);
            continue;
        }
        j->state=IA_BUILDING;
        pthread_mutex_unlock(&p->mu);
        ia_handles h=ia_make(p->dev,&j->spec,j->reserve);
        pthread_mutex_lock(&p->mu);
        j->h=h;
        if (!h.img) { ++p->stats.failed; p->reserved-=j->reserve; j->state=IA_EMPTY; }
        else { ++p->stats.made; j->state=j->cancel?IA_DISCARD:IA_DONE; }
    }
    pthread_mutex_unlock(&p->mu);
    return NULL;
}
static inline int ia_open(ia_pool *p,VkDevice dev) {
    if (!dev || atomic_load(&p->active)) return 0;
    p->dev=dev; p->stop=0; p->pressure=1;
    if (pthread_create(&p->thread,NULL,ia_worker,p)) return 0;
    atomic_store(&p->active,1);
    return 1;
}
static inline void ia_close(ia_pool *p) {
    if (!atomic_exchange(&p->active,0)) return;
    pthread_mutex_lock(&p->mu); p->stop=1; pthread_cond_signal(&p->cv); pthread_mutex_unlock(&p->mu);
    pthread_join(p->thread,NULL);
    for (unsigned i=0;i<IA_SLOTS;++i) {
        ia_slot *j=&p->slots[i];
        if (j->state==IA_DONE || j->state==IA_DISCARD) ia_free(p->dev,j->h);
        *j=(ia_slot){0};
    }
    p->cursor=p->fill=0; p->reserved=0; p->dev=VK_NULL_HANDLE;
}
static inline void ia_tick(ia_pool *p,uint64_t frame,unsigned avail,int pressure) {
    if (!atomic_load(&p->active) || pthread_mutex_trylock(&p->mu)) return;
    p->pressure=pressure || avail<2304; p->alloc=avail>=3584; p->frame=frame;
    for (unsigned i=0;i<IA_SLOTS;++i) {
        ia_slot *s=&p->slots[i];
        if (p->pressure || (!p->alloc && s->reserve) || frame<s->frame || frame-s->frame>IA_LIFE)
            ia_drop_locked(p,s);
    }
    pthread_mutex_unlock(&p->mu);
}
static inline void ia_learn(ia_pool *p,const ia_spec *spec) {
    if (!atomic_load(&p->active) || pthread_mutex_trylock(&p->mu)) return;
    unsigned i=0;
    for (;i<p->fill;i++) if (!memcmp(&spec->desc,&p->history[i].desc,sizeof spec->desc)) break;
    if (i==p->fill) {
        if (i<IA_HISTORY) ++p->fill;
        else i=p->cursor++%IA_HISTORY;
    }
    p->history[i]=*spec;
    pthread_mutex_unlock(&p->mu);
}
static inline int ia_offer(ia_pool *p,const nvn_texdesc *d,uint64_t serial) {
    if (!serial || !atomic_load(&p->active) || pthread_mutex_trylock(&p->mu)) return 0;
    int sent=0;
    if (!p->pressure && !p->stop) {
        ia_slot *j=NULL;
        for (unsigned i=0;i<IA_SLOTS;++i) {
            ia_slot *s=&p->slots[i];
            if (s->state==IA_EMPTY) j=s;
            else if (s->serial==serial) { j=NULL; break; }
        }
        if (j) for (unsigned i=0;i<p->fill;++i) {
            const ia_spec *spec=&p->history[i];
            if (memcmp(&spec->desc,d,sizeof *d)) continue;
            uint64_t bytes=p->alloc && spec->bytes<=(64u<<20)-p->reserved ? spec->bytes : 0;
            *j=(ia_slot){.spec=*spec,.serial=serial,.frame=p->frame,.state=IA_ASKED,.reserve=bytes};
            p->reserved+=bytes; ++p->stats.offers; sent=1;
            pthread_cond_signal(&p->cv); break;
        }
    }
    pthread_mutex_unlock(&p->mu);
    return sent;
}
static inline ia_handles ia_take(ia_pool *p,const ia_spec *want,uint64_t serial,ia_spec *old) {
    ia_handles h={0};
    if (!atomic_load(&p->active) || pthread_mutex_trylock(&p->mu)) return h;
    for (unsigned i=0;i<IA_SLOTS;++i) {
        ia_slot *s=&p->slots[i];
        if (s->state==IA_EMPTY || s->serial!=serial) continue;
        if (!ia_match(want,&s->spec)) ++p->stats.mismatch;
        else if (s->state==IA_DONE && !p->pressure) {
            h=s->h; *old=s->spec; s->state=IA_EMPTY;
            p->reserved-=s->reserve; ++p->stats.hits; p->stats.memory+=!!h.mem;
            break;
        } else ++p->stats.late;
        ia_drop_locked(p,s); break;
    }
    pthread_mutex_unlock(&p->mu);
    return h;
}
