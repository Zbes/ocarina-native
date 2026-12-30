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
    while (hold) tick();
    if (fail_image) return VK_ERROR_OUT_OF_HOST_MEMORY;
    *img=(VkImage)(uintptr_t)(atomic_fetch_add(&made,1)+1);
    return VK_SUCCESS;
}
static VkResult mock_alloc(VkDevice dev,const VkMemoryAllocateInfo *ma,const VkAllocationCallbacks *a,VkDeviceMemory *mem) {
    assert(dev && !a && ma->memoryTypeIndex==2 && ma->allocationSize==(48u<<20));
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
    assert(made==freed && allocated==released);
    puts("PASS: image prediction, cancellation, pressure, fallback and single ownership");
    return 0;
}
