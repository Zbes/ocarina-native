#include <assert.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include "../format_cache.h"

static _Atomic int queries;
static const VkFormat color = VK_FORMAT_B10G11R11_UFLOAT_PACK32;
VKAPI_ATTR void VKAPI_CALL vkGetPhysicalDeviceFormatProperties(
    VkPhysicalDevice pd, VkFormat fmt, VkFormatProperties *out) {
    atomic_fetch_add(&queries, 1);
    *out=(VkFormatProperties){.linearTilingFeatures=(unsigned)fmt,
        .optimalTilingFeatures=(unsigned)(uintptr_t)pd, .bufferFeatures=0};
}
static void *worker(void *device) {
    for (int i=0; i<100000; ++i) {
        VkFormatProperties props;
        dm_format_props(device, color, &props);
        assert(props.linearTilingFeatures==(unsigned)color);
        assert(props.optimalTilingFeatures==(unsigned)(uintptr_t)device);
        assert(props.bufferFeatures==0);
    }
    return NULL;
}
int main(void) {
    pthread_t t[6];
    for(int i=0;i<6;i++) assert(!pthread_create(t+i,NULL,worker,(void*)1));
    for(int i=0;i<6;i++) assert(!pthread_join(t[i],NULL));
    assert(queries>=1 && queries<=6);
    printf("PASS: %d driver lookups for 600000 repeated format queries on six workers\n", (int)queries);
    dm_formats_reset();
    queries=0;
    worker((void*)2);
    assert(queries==1);
    VkFormatProperties ext;
    for(int i=0;i<2;i++) dm_format_props((void*)2, VK_FORMAT_G8_B8_R8_3PLANE_420_UNORM, &ext);
    assert(queries==3 && ext.linearTilingFeatures==VK_FORMAT_G8_B8_R8_3PLANE_420_UNORM);
    puts("PASS: device reset and extension bypass");
}
