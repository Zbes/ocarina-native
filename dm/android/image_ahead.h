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
// Total speculative device memory per pool, including queued requests.
// Leave more than 2 GiB available even at the lowest allocating tier.
// Below that tier we can still create an unbound image and use the
// renderer's existing allocations. Pressure always wins over a prediction.
static inline uint64_t ia_budget(unsigned avail,int pressure) {
    if (pressure || avail<2304) return 0;
    return (uint64_t)(avail<2400 ? 32 : avail<3072 ? 56 : 64)<<20;
}
enum { IA_EMPTY, IA_ASKED, IA_BUILDING, IA_DONE, IA_DISCARD };
typedef struct {
    nvn_texdesc desc;
    VkFormat format, formats[2];
    uint32_t flags, usage, nf, type;
    uint64_t bytes;
} ia_spec;
typedef struct { VkImage img; VkDeviceMemory mem; unsigned spare_hint; } ia_handles;
// 1 means a matching completed allocation exists, -1 means the list is
// busy. A worker never takes a spare from an earlier real draw.
typedef int (*ia_spare_probe)(void *,uint64_t,uint32_t);
typedef struct {
    ia_spec spec;
    ia_handles h;
    uint64_t serial, frame, reserve;
    int state, cancel, cold;
} ia_slot;
typedef struct {
    unsigned offers, made, hits, memory, late, dropped, failed, mismatch;
    unsigned hinted, busy, capped, trims, blocked, alloc_failed;
    unsigned cold, cold_hits, cold_bytes, cold_skip, full;
} ia_stats;
typedef struct {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    pthread_t thread;
    _Atomic int active;
    VkDevice dev;
    int stop, pressure;
    _Atomic unsigned suspend;
    _Atomic uint64_t limit;
    ia_spare_probe spare;
    // Cold plans run on the worker, even when replay has not learned a
    // single descriptor yet. Neither callback may dereference guest data.
    int (*plan)(ia_spec *);
    int (*size_image)(VkImage,ia_spec *);
    void (*idle_once)(void);
    unsigned idle_queued;
    unsigned idle_turns;
    uint64_t idle_next;
    void *context;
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
static inline ia_handles ia_create_unbound(ia_pool *p,const ia_spec *s) {
    VkDevice dev=p->dev;
    VkImageFormatListCreateInfoKHR list={.sType=VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO_KHR,
        .viewFormatCount=s->nf,.pViewFormats=s->formats};
    VkImageCreateInfo ic={.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,.imageType=VK_IMAGE_TYPE_2D,
        .format=s->format,.extent={s->desc.width,s->desc.height,1},.mipLevels=s->desc.levels,
        .arrayLayers=s->desc.target==4?s->desc.depth:1,.samples=VK_SAMPLE_COUNT_1_BIT,
        .tiling=VK_IMAGE_TILING_OPTIMAL,.usage=s->usage,.sharingMode=VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout=VK_IMAGE_LAYOUT_UNDEFINED,.flags=s->flags,.pNext=s->nf?&list:NULL};
    ia_handles h={0};
    if (vkCreateImage(dev,&ic,NULL,&h.img)!=VK_SUCCESS) return (ia_handles){0};
    return h;
}
static inline ia_handles ia_allocate(ia_pool *p,ia_handles h,const ia_spec *s,uint64_t reserve) {
    VkDevice dev=p->dev;
    if (h.img && reserve && s->type<32 && reserve<=atomic_load(&p->limit) && !atomic_load(&p->suspend)) {
        int hint=p->spare ? p->spare(p->context,reserve,s->type) : 0;
        if (hint) { h.spare_hint=hint>0 ? 1 : 2; return h; }
        VkMemoryAllocateInfo ma={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .allocationSize=reserve,.memoryTypeIndex=s->type};
        if (vkAllocateMemory(dev,&ma,NULL,&h.mem)!=VK_SUCCESS) h.mem=VK_NULL_HANDLE;
    }
    return h;
}
static inline void ia_drop_locked(ia_pool *p,ia_slot *j) {
    if (j->state==IA_ASKED) { p->reserved-=j->reserve; j->state=IA_EMPTY; }
    else if (j->state==IA_BUILDING && !j->cancel) j->cancel=1;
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
        if (!j) {
            // Speculation gets only an idle worker, after real requests
            // and outstanding releases. Never call a driver under mu.
            if (p->idle_queued) {
                p->idle_queued=0;
                pthread_mutex_unlock(&p->mu);
                if (!atomic_load(&p->suspend)) p->idle_once();
                pthread_mutex_lock(&p->mu);
            } else pthread_cond_wait(&p->cv,&p->mu);
            continue;
        }
        if (j->state==IA_DISCARD) {
            ia_handles h=j->h;
            j->state=IA_EMPTY; p->reserved-=j->reserve;
            pthread_mutex_unlock(&p->mu); ia_free(p->dev,h); pthread_mutex_lock(&p->mu);
            continue;
        }
        j->state=IA_BUILDING;
        ia_spec plan=j->spec;
        int cold=j->cold;
        uint64_t reserve=j->reserve;
        pthread_mutex_unlock(&p->mu);
        int ok=!cold || p->plan(&plan);
        ia_handles h=ok ? ia_create_unbound(p,&plan) : (ia_handles){0};
        if (cold && h.img && p->size_image && p->size_image(h.img,&plan)) {
            // Never guess the actual GPU size from the source byte count.
            // The consumer may have cancelled this serial during creation.
            pthread_mutex_lock(&p->mu);
            uint64_t cap=atomic_load(&p->limit);
            if (!j->cancel && !p->stop && !atomic_load(&p->suspend)) {
                if (p->reserved<=cap && plan.bytes<=cap-p->reserved) {
                    reserve=j->reserve=plan.bytes;
                    p->reserved+=reserve;
                } else ++p->stats.capped;
            }
            pthread_mutex_unlock(&p->mu);
        }
        h=ia_allocate(p,h,&plan,reserve);
        pthread_mutex_lock(&p->mu);
        j->spec=plan;
        j->h=h;
        if (!h.img) {
            if (!ok) ++p->stats.cold_skip; else ++p->stats.failed;
            p->reserved-=j->reserve; j->state=IA_EMPTY;
        }
        else {
            if (j->reserve && !h.mem) {
                if (h.spare_hint==1) ++p->stats.hinted;
                else if (h.spare_hint==2) ++p->stats.busy;
                else if (!j->cancel && !atomic_load(&p->suspend) && j->reserve<=atomic_load(&p->limit))
                    ++p->stats.alloc_failed;
                p->reserved-=j->reserve;
                j->reserve=0;
            }
            ++p->stats.made;
            j->state=(j->cancel || atomic_load(&p->suspend) || j->reserve>atomic_load(&p->limit))
                ? IA_DISCARD : IA_DONE;
        }
    }
    pthread_mutex_unlock(&p->mu);
    return NULL;
}
static inline int ia_open(ia_pool *p,VkDevice dev) {
    if (!dev || atomic_load(&p->active)) return 0;
    p->dev=dev; p->stop=0; p->pressure=1; p->idle_queued=0;
    p->idle_turns=0; p->idle_next=0;
    atomic_store(&p->suspend,1); atomic_store(&p->limit,0);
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
static inline int ia_queue_idle(ia_pool *p) {
    if (!atomic_load(&p->active) || !p->idle_once || pthread_mutex_trylock(&p->mu)) return 0;
    int ok=!p->stop && !p->idle_queued && !atomic_load(&p->suspend);
    if (ok) { p->idle_queued=1; pthread_cond_signal(&p->cv); }
    pthread_mutex_unlock(&p->mu);
    return ok;
}
// Called only on the replay thread. Leave the idle worker available for
// real image requests between expensive driver calls, even on a fast menu.
static inline int ia_queue_stage(ia_pool *p,uint64_t frame,unsigned turns) {
    if (p->idle_turns>=turns || frame<p->idle_next || !ia_queue_idle(p)) return 0;
    ++p->idle_turns;
    p->idle_next=frame+30;
    return 1;
}
static inline void ia_tick(ia_pool *p,uint64_t frame,unsigned avail,int pressure) {
    if (!atomic_load(&p->active)) return;
    // The pressure latch must reach the worker even if a trylock misses.
    uint64_t cap=ia_budget(avail,pressure);
    unsigned stop=pressure || avail<2048;
    atomic_store(&p->suspend,stop);
    atomic_store(&p->limit,cap);
    if (pthread_mutex_trylock(&p->mu)) return;
    p->pressure=stop; p->frame=frame;
    uint64_t kept=0;
    for (unsigned i=0;i<IA_SLOTS;++i) {
        ia_slot *s=&p->slots[i];
        if (s->state==IA_EMPTY || s->state==IA_DISCARD || s->cancel) continue;
        if (p->pressure || frame<s->frame || frame-s->frame>(avail<3072 ? 12u : IA_LIFE))
            ia_drop_locked(p,s);
        else if (s->reserve>cap-kept) {
            ++p->stats.trims;
            ia_drop_locked(p,s);
        } else kept+=s->reserve;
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
static inline int ia_schedule(ia_pool *p,const nvn_texdesc *d,uint64_t serial,int cold) {
    if (!serial || !atomic_load(&p->active) || pthread_mutex_trylock(&p->mu)) return 0;
    int sent=0;
    if (!p->pressure && !p->stop && !atomic_load(&p->suspend)) {
        ia_slot *j=NULL;
        for (unsigned i=0;i<IA_SLOTS;++i) {
            ia_slot *s=&p->slots[i];
            if (s->state==IA_EMPTY) j=s;
            else if (s->serial==serial) { j=NULL; break; }
        }
        if (!j) ++p->stats.full;
        if (j) for (unsigned i=0;i<p->fill;++i) {
            const ia_spec *spec=&p->history[i];
            if (memcmp(&spec->desc,d,sizeof *d)) continue;
            uint64_t limit=atomic_load(&p->limit);
            uint64_t bytes=p->reserved<=limit && spec->bytes<=limit-p->reserved ? spec->bytes : 0;
            if (spec->bytes && !bytes) ++p->stats.capped;
            *j=(ia_slot){.spec=*spec,.serial=serial,.frame=p->frame,.state=IA_ASKED,.reserve=bytes};
            p->reserved+=bytes; ++p->stats.offers; sent=1;
            pthread_cond_signal(&p->cv); break;
        }
        if (j && !sent && cold && p->plan) {
            *j=(ia_slot){.spec={.desc=*d,.type=UINT32_MAX},.serial=serial,.frame=p->frame,.state=IA_ASKED,.cold=1};
            ++p->stats.cold; ++p->stats.offers; sent=1;
            pthread_cond_signal(&p->cv);
        }
    } else ++p->stats.blocked;
    pthread_mutex_unlock(&p->mu);
    return sent;
}
static inline int ia_offer(ia_pool *p,const nvn_texdesc *d,uint64_t serial) {
    return ia_schedule(p,d,serial,0);
}
static inline ia_handles ia_take(ia_pool *p,const ia_spec *want,uint64_t serial,ia_spec *old) {
    ia_handles h={0};
    if (!atomic_load(&p->active) || pthread_mutex_trylock(&p->mu)) return h;
    for (unsigned i=0;i<IA_SLOTS;++i) {
        ia_slot *s=&p->slots[i];
        if (s->state==IA_EMPTY || s->serial!=serial) continue;
        if (s->cold && s->state!=IA_DONE) ++p->stats.late;
        else if (!ia_match(want,&s->spec)) ++p->stats.mismatch;
        else if (s->state==IA_DONE && !p->pressure && !atomic_load(&p->suspend) &&
                 s->reserve<=atomic_load(&p->limit)) {
            h=s->h; *old=s->spec; s->state=IA_EMPTY;
            p->reserved-=s->reserve; ++p->stats.hits; p->stats.memory+=!!h.mem;
            if (s->cold) { ++p->stats.cold_hits; p->stats.cold_bytes+=!!h.mem; }
            break;
        } else ++p->stats.late;
        ia_drop_locked(p,s); break;
    }
    pthread_mutex_unlock(&p->mu);
    return h;
}
