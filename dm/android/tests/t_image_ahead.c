// Driver-free worker lifecycle and ownership test. Real Vulkan binding
// is tested separately by transition_bench on a software Vulkan ICD.
#define _POSIX_C_SOURCE 200809L
#include <vulkan/vulkan.h>
#include <time.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <stdint.h>

static _Atomic unsigned made,freed,allocated,released,entered,hold,fail_image,fail_mem;
static _Atomic unsigned probes,alloc_calls;
static _Atomic int spare_result;
static void tick(void) { nanosleep(&(struct timespec){.tv_nsec=1000000},NULL); }
#define WAIT_FOR(expr) do { \
    unsigned tries=0; \
    while (!(expr)) { if (++tries==5000) { fprintf(stderr,"timeout: %s\n",#expr); abort(); } tick(); } \
} while (0)

static VkResult mock_create(VkDevice dev,const VkImageCreateInfo *ic,const VkAllocationCallbacks *a,VkImage *img) {
    assert(dev && !a && ic->extent.width==256 && ic->arrayLayers==4);
    const VkImageFormatListCreateInfoKHR *l=ic->pNext;
    assert(l && l->viewFormatCount==2 && l->pViewFormats[1]==VK_FORMAT_R8G8B8A8_SRGB);
    ++entered;
    WAIT_FOR(!hold);
    if (fail_image) return VK_ERROR_OUT_OF_HOST_MEMORY;
    *img=(VkImage)(uintptr_t)(atomic_fetch_add(&made,1)+1);
    return VK_SUCCESS;
}
static VkResult mock_alloc(VkDevice dev,const VkMemoryAllocateInfo *ma,const VkAllocationCallbacks *a,VkDeviceMemory *mem) {
    assert(dev && !a && ma->memoryTypeIndex==2 && ma->allocationSize==(48u<<20));
    ++alloc_calls;
    if (fail_mem) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    *mem=(VkDeviceMemory)(uintptr_t)(atomic_fetch_add(&allocated,1)+1);
    return VK_SUCCESS;
}
static void mock_destroy(VkDevice dev,VkImage img,const VkAllocationCallbacks *a) {
    assert(dev && img && !a);
    ++freed;
}
static void mock_free(VkDevice dev,VkDeviceMemory mem,const VkAllocationCallbacks *a) {
    assert(dev && mem && !a);
    ++released;
}
#define vkCreateImage mock_create
#define vkAllocateMemory mock_alloc
#define vkDestroyImage mock_destroy
#define vkFreeMemory mock_free
#include "../image_ahead.h"

static ia_pool pool=IA_INIT;
static int mock_probe(void *ctx,uint64_t bytes,uint32_t type) {
    assert(ctx==&pool && bytes==(48u<<20) && type==2);
    ++probes;
    return spare_result;
}
static int state(uint64_t serial) {
    int result=IA_EMPTY;
    pthread_mutex_lock(&pool.mu);
    for (unsigned i=0;i<IA_SLOTS;i++) if (pool.slots[i].serial==serial) result=pool.slots[i].state;
    pthread_mutex_unlock(&pool.mu);
    return result;
}
static int learn(ia_spec *spec) {
    ia_tick(&pool,1,4096,0);
    ia_learn(&pool,spec);
    pthread_mutex_lock(&pool.mu);
    int ready=pool.fill && !pool.pressure;
    pthread_mutex_unlock(&pool.mu);
    return ready;
}
static int pressured(void) {
    ia_tick(&pool,2,4096,1);
    pthread_mutex_lock(&pool.mu);
    int answer=pool.pressure;
    pthread_mutex_unlock(&pool.mu);
    return answer;
}
static int window(uint64_t frame,unsigned avail,int pressure) {
    ia_tick(&pool,frame,avail,pressure);
    pthread_mutex_lock(&pool.mu);
    int ok=pool.frame==frame && pool.pressure==(pressure || avail<2048) &&
        pool.suspend==(unsigned)pool.pressure && pool.limit==ia_budget(avail,pressure);
    pthread_mutex_unlock(&pool.mu);
    return ok;
}
static ia_stats snapshot(uint64_t reserve) {
    pthread_mutex_lock(&pool.mu);
    assert(pool.reserved==reserve);
    ia_stats stats=pool.stats;
    pthread_mutex_unlock(&pool.mu);
    return stats;
}
static void consume(VkDevice dev,const ia_spec *spec,uint64_t serial,unsigned hint,int memory) {
    ia_handles h;
    ia_spec old={0};
    WAIT_FOR(state(serial)==IA_DONE);
    WAIT_FOR((h=ia_take(&pool,spec,serial,&old)).img);
    assert(h.spare_hint==hint && !!h.mem==memory && old.bytes==spec->bytes && old.type==spec->type);
    ia_free(dev,h);
    assert(state(serial)==IA_EMPTY);
}
static void check_windows(VkDevice dev,ia_spec *spec) {
    assert(!ia_budget(0,0) && !ia_budget(2048,0) && !ia_budget(2303,0));
    assert(ia_budget(2304,0)==(32u<<20) && ia_budget(2399,0)==(32u<<20));
    assert(ia_budget(2400,0)==(56u<<20) && ia_budget(3071,0)==(56u<<20));
    assert(ia_budget(3072,0)==(64u<<20) && ia_budget(UINT32_MAX,0)==(64u<<20));
    assert(!ia_budget(2304,1) && !ia_budget(2560,1) && !ia_budget(UINT32_MAX,1));

    // Reopen the closed pool. Count only this run, including allocator attempts.
    assert(!pool.active && !pool.reserved && made==freed && allocated==released);
    unsigned images=made,memories=allocated,calls=alloc_calls;
    pool.stats=(ia_stats){0};
    pool.spare=mock_probe;
    pool.context=&pool;
    assert(ia_open(&pool,dev));
    WAIT_FOR(learn(spec));
    const nvn_texdesc *d=&spec->desc;
    WAIT_FOR(window(10,2560,0));
    WAIT_FOR(ia_offer(&pool,d,9));
    WAIT_FOR(state(9)==IA_DONE);
    assert(snapshot(spec->bytes).made==1 && allocated==memories+1);
    // A 48 MiB completion no longer fits in the new 32 MiB window.
    WAIT_FOR(window(11,2340,0));
    WAIT_FOR(state(9)==IA_EMPTY && freed==images+1 && released==memories+1);
    assert(snapshot(0).trims==1);
    WAIT_FOR(ia_offer(&pool,d,10));
    consume(dev,spec,10,0,0);
    assert(snapshot(0).capped==1 && probes==1 && alloc_calls==calls+1);

    // Both a completed spare and a busy list bypass allocation. The
    // reservation is released as soon as the image becomes available.
    WAIT_FOR(window(12,2560,0));
    spare_result=1;
    WAIT_FOR(ia_offer(&pool,d,11));
    WAIT_FOR(state(11)==IA_DONE);
    assert(snapshot(0).hinted==1);
    spare_result=-1;
    WAIT_FOR(ia_offer(&pool,d,12));
    WAIT_FOR(state(12)==IA_DONE);
    assert(snapshot(0).busy==1 && probes==3 && alloc_calls==calls+1);
    consume(dev,spec,11,1,0);
    consume(dev,spec,12,2,0);

    // Force a tick to miss the mutex while creation is blocked. The
    // atomic pressure latch must become visible before a worker allocates.
    spare_result=0;
    unsigned start=entered;
    hold=1;
    WAIT_FOR(ia_offer(&pool,d,13));
    WAIT_FOR(entered==start+1);
    pthread_mutex_lock(&pool.mu);
    ia_tick(&pool,13,4096,1);
    assert(pool.suspend && !pool.limit && !pool.pressure && pool.reserved==spec->bytes);
    pthread_mutex_unlock(&pool.mu);
    WAIT_FOR(window(13,4096,1));
    assert(snapshot(spec->bytes).dropped==2);
    hold=0;
    WAIT_FOR(state(13)==IA_EMPTY && freed==images+5);
    assert(snapshot(0).made==5 && probes==3 && alloc_calls==calls+1);

    WAIT_FOR(window(14,2047,0));
    WAIT_FOR((assert(!ia_offer(&pool,d,14)),snapshot(0).blocked==1));
    WAIT_FOR(window(15,2048,0));
    WAIT_FOR(ia_offer(&pool,d,14));
    consume(dev,spec,14,0,0);
    assert(snapshot(0).capped==2 && probes==3 && alloc_calls==calls+1);
    WAIT_FOR(window(16,2560,0));
    WAIT_FOR(ia_offer(&pool,d,15));
    consume(dev,spec,15,0,1);
    ia_close(&pool);
    assert(!pool.active && !pool.fill && !pool.reserved);
    ia_stats r=pool.stats;
    assert(r.offers==7 && r.made==7 && r.hits==5 && r.memory==1);
    assert(r.dropped==2 && r.trims==1 && r.blocked==1 && r.capped==2);
    assert(r.hinted==1 && r.busy==1 && !r.failed && !r.alloc_failed && !r.late && !r.mismatch);
    assert(made==images+7 && allocated==memories+2 && probes==4 && alloc_calls==calls+2);
    assert(made==freed && allocated==released);
    puts("PASS: prediction budgets, trim, spare probes, pressure latch and recovery");
}
static int cold_plan(ia_spec *s) {
    if (s->desc.format) return 0;
    s->format=VK_FORMAT_R8G8B8A8_UNORM;
    s->usage=VK_IMAGE_USAGE_SAMPLED_BIT;
    s->flags=VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
    s->nf=2; s->formats[0]=s->format; s->formats[1]=VK_FORMAT_R8G8B8A8_SRGB;
    return 1;
}
static int cold_size(VkImage image,ia_spec *s) {
    assert(image);
    s->type=2; s->bytes=48u<<20;
    return 1;
}
static void first_scene(VkDevice dev,ia_spec s) {
    ia_spec old={0};
    pool.plan=cold_plan; pool.size_image=cold_size; pool.spare=NULL;
    assert(ia_open(&pool,dev));
    assert(!pool.fill);
    ia_tick(&pool,1,2600,0);
    WAIT_FOR((ia_tick(&pool,1,2600,0),ia_schedule(&pool,&s.desc,801,1)));
    WAIT_FOR(state(801)==IA_DONE);
    WAIT_FOR(ia_schedule(&pool,&s.desc,802,1));
    WAIT_FOR(state(802)==IA_DONE);
    ia_handles h=ia_take(&pool,&s,802,&old);
    assert(h.img && !h.mem);
    ia_free(dev,h);
    h=ia_take(&pool,&s,801,&old);
    assert(h.img && h.mem && old.bytes==s.bytes && old.type==2);
    ia_free(dev,h);
    // If replay beats the worker, no speculative allocation is needed.
    unsigned before=alloc_calls;
    hold=1;
    WAIT_FOR(ia_schedule(&pool,&s.desc,803,1));
    WAIT_FOR(state(803)==IA_BUILDING);
    assert(!ia_take(&pool,&s,803,&old).img);
    hold=0;
    WAIT_FOR(state(803)==IA_EMPTY);
    assert(before==alloc_calls);
    nvn_texdesc unsupported=s.desc; unsupported.format=1;
    WAIT_FOR(ia_schedule(&pool,&unsupported,804,1));
    WAIT_FOR(state(804)==IA_EMPTY);
    ia_close(&pool);
    assert(pool.stats.cold==4 && pool.stats.cold_hits==2 && pool.stats.cold_bytes==1 && pool.stats.cold_skip==1);
    assert(made==freed && allocated==released && !pool.reserved);
    puts("PASS: first-scene prediction with empty history, cap, cancellation and unsupported format");
}
static _Atomic int idle_calls;
static void idle_callback(void) {
    pthread_mutex_lock(&pool.mu); // callbacks may not run under the pool lock
    ++idle_calls;
    pthread_mutex_unlock(&pool.mu);
}
static void idle_window(VkDevice dev) {
    pool.idle_once=idle_callback;
    assert(!ia_queue_idle(&pool));
    assert(ia_open(&pool,dev));
    assert(!ia_queue_idle(&pool));
    WAIT_FOR(window(300,5120,0));
    WAIT_FOR(ia_queue_stage(&pool,300,3));
    WAIT_FOR(idle_calls==1);
    assert(!ia_queue_stage(&pool,329,3));
    WAIT_FOR(window(301,5120,1));
    assert(!ia_queue_stage(&pool,330,3));
    WAIT_FOR(window(335,5120,0));
    WAIT_FOR(ia_queue_stage(&pool,335,3));
    WAIT_FOR(idle_calls==2);
    assert(!ia_queue_stage(&pool,364,3));
    WAIT_FOR(ia_queue_stage(&pool,365,3));
    WAIT_FOR(idle_calls==3);
    assert(!ia_queue_stage(&pool,400,3));
    ia_close(&pool);
    assert(idle_calls==3);
}
int main(void) {
    VkDevice dev=(VkDevice)(uintptr_t)1;
    nvn_texdesc d={.target=4,.width=256,.height=256,.levels=1,.depth=4};
    VkFormat fmt[2]={VK_FORMAT_R8G8B8A8_UNORM,VK_FORMAT_R8G8B8A8_SRGB};
    VkImageFormatListCreateInfoKHR formats={.sType=VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO_KHR,
        .viewFormatCount=2,.pViewFormats=fmt};
    VkImageCreateInfo ic={.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,.imageType=VK_IMAGE_TYPE_2D,
        .pNext=&formats,.format=fmt[0],.extent={256,256,1},.mipLevels=1,.arrayLayers=4,
        .samples=VK_SAMPLE_COUNT_1_BIT,.flags=VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT,.usage=VK_IMAGE_USAGE_SAMPLED_BIT};
    ia_spec s,old={0};
    formats.viewFormatCount=3;
    assert(!ia_describe(&s,&d,&ic));
    formats.viewFormatCount=2;
    assert(ia_describe(&s,&d,&ic));
    s.bytes=48u<<20; s.type=2;
    fmt[1]=VK_FORMAT_UNDEFINED; // no extension memory borrowed
    assert(!ia_offer(&pool,&d,1));
    assert(ia_open(&pool,dev));
    WAIT_FOR(learn(&s));
    pthread_mutex_lock(&pool.mu);
    assert(!ia_offer(&pool,&d,1));
    assert(!ia_take(&pool,&s,1,&old).img);
    pthread_mutex_unlock(&pool.mu);
    // A second prediction exceeds the byte budget. Its image is still usable.
    WAIT_FOR(ia_offer(&pool,&d,1));
    WAIT_FOR(state(1)==IA_DONE);
    assert(!ia_offer(&pool,&d,1));
    WAIT_FOR(ia_offer(&pool,&d,2));
    WAIT_FOR(state(2)==IA_DONE);
    assert(!ia_take(&pool,&s,99,&old).img);
    ia_handles h=ia_take(&pool,&s,2,&old);
    assert(h.img && !h.mem);
    ia_free(dev,h);
    h=ia_take(&pool,&s,1,&old);
    assert(h.img && h.mem && old.type==2 && old.bytes==s.bytes);
    ia_free(dev,h);
    assert(!ia_take(&pool,&s,1,&old).img);
    // Same serial, different usage must not transfer ownership.
    WAIT_FOR(ia_offer(&pool,&d,3));
    WAIT_FOR(state(3)==IA_DONE);
    ia_spec wrong=s; wrong.usage|=VK_IMAGE_USAGE_STORAGE_BIT;
    assert(!ia_take(&pool,&wrong,3,&old).img);
    WAIT_FOR(freed==3 && released==2);
    // A slow call cannot make the consumer wait for the worker.
    hold=1;
    WAIT_FOR(ia_offer(&pool,&d,4));
    WAIT_FOR(entered==4);
    assert(!ia_take(&pool,&s,4,&old).img);
    hold=0;
    WAIT_FOR(freed==4 && released==3);
    fail_mem=1;
    WAIT_FOR(ia_offer(&pool,&d,5));
    WAIT_FOR(state(5)==IA_DONE);
    h=ia_take(&pool,&s,5,&old);
    assert(h.img && !h.mem);
    ia_free(dev,h); fail_mem=0;
    fail_image=1;
    WAIT_FOR(ia_offer(&pool,&d,6));
    WAIT_FOR(state(6)==IA_EMPTY);
    fail_image=0;
    WAIT_FOR(ia_offer(&pool,&d,7));
    WAIT_FOR(state(7)==IA_DONE);
    WAIT_FOR(pressured());
    WAIT_FOR(freed==made && released==allocated);
    assert(!ia_offer(&pool,&d,8));
    WAIT_FOR(learn(&s));
    WAIT_FOR(ia_offer(&pool,&d,8));
    WAIT_FOR(state(8)==IA_DONE);
    ia_close(&pool);
    ia_close(&pool);
    assert(!pool.fill && !pool.reserved && !pool.active);
    assert(pool.stats.mismatch==1 && pool.stats.failed==1 && pool.stats.late==1);
    assert(pool.stats.alloc_failed==1);
    assert(made==freed && allocated==released);
    puts("PASS: image prediction, cancellation, pressure, fallback and single ownership");
    check_windows(dev,&s);
    first_scene(dev,s);
    idle_window(dev);
    return 0;
}
