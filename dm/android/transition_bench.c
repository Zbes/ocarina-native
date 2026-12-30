// Standalone launcher benchmark. No game process, ROM, user storage,
// pipeline cache or loaded custom driver. Times are monotonic wall time.
// The digest covers validated bytes for CPU cases and metadata only for
// allocation cases. A demand wait reduction need not reduce total work.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <jni.h>
#include <android/hardware_buffer.h>
#endif
#include <vulkan/vulkan.h>
#include "merge_prep.h"
#include "image_ahead.h"

typedef struct {
    const char *status,*reason;
    uint64_t setup_us,wait_us,total_us,digest,bytes,prepared;
    unsigned hit,lead_us;
} bench_result;

static uint64_t bench_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint64_t)t.tv_sec*1000000u + t.tv_nsec/1000;
}
static uint64_t bench_hash(const void *src,size_t n) {
    const uint8_t *p=src;
    uint64_t h=UINT64_C(14695981039346656037);
    for (size_t i=0;i<n;i++) h=(h^p[i])*UINT64_C(1099511628211);
    return h;
}
#include "bench_vertex.h"
#include "bench_texture.h"

static uint64_t bench_until(uint64_t deadline) {
    uint64_t now;
    while ((now=bench_us())<deadline) {
        struct timespec ts={.tv_nsec=(long)(deadline-now)*1000};
        nanosleep(&ts,NULL);
    }
    return now;
}

#ifdef __ANDROID__
typedef struct {
    AHardwareBuffer_Desc desc;
    AHardwareBuffer *out;
    int error;
} bench_tail;
static void *bench_allocate_tail(void *arg) {
    bench_tail *t=arg;
    t->error=AHardwareBuffer_allocate(&t->desc,&t->out);
    if (t->error) t->out=NULL;
    return NULL;
}
#endif

static void bench_ahb(bench_result *r,int trial) {
    const uint32_t part=256u<<20, tail=49u<<20;
    gm_prep_key k={1,4096,part+tail,0,part};
    size_t early=gm_pair_tail(k,part,0,part+2*tail,0,trial);
    if (early!=(trial?tail:0)) { r->reason="unexpected_partition"; return; }
#ifdef __ANDROID__
    // Allocation only. Both paths get the same 34 ms until demand after
    // the first buffer. A starts its tail 16 ms later, retaining the
    // 18 ms overlap of the first piece's simulated copy. B starts at once.
    // Count a late worker's actual residual wait. Do not force B to zero
    // or allocate a duplicate buffer when the deadline is missed.
    AHardwareBuffer *first=NULL;
    AHardwareBuffer_Desc desc={.width=part,.height=1,.layers=1,.format=AHARDWAREBUFFER_FORMAT_BLOB,
        .usage=AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN | AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN |
               AHARDWAREBUFFER_USAGE_GPU_DATA_BUFFER};
    uint32_t sizes[2]={part,tail};
    bench_tail work={.desc=desc};
    work.desc.width=tail;
    pthread_t thread;
    uint64_t t0=bench_us();
    r->status="skip"; r->reason="ahb_unavailable";
    if (AHardwareBuffer_allocate(&desc,&first) || !first) { first=NULL; goto done; }
    uint64_t start=bench_us();
    r->lead_us=early ? 34000 : 18000;
    if (!early) bench_until(start+16000);
    if (pthread_create(&thread,NULL,bench_allocate_tail,&work)) goto done;
    bench_until(start+34000);
    uint64_t split=bench_us();
    pthread_join(thread,NULL);
    uint64_t end=bench_us();
    if (work.error || !work.out) goto done;
    r->setup_us=split-t0; r->wait_us=end-split; r->total_us=end-t0;
    r->bytes=part+tail; r->prepared=part+early;
    for (int i=0;i<2;i++) {
        AHardwareBuffer_Desc actual={0};
        AHardwareBuffer_describe(i?work.out:first,&actual);
        if (actual.width!=sizes[i] || actual.height!=1 || actual.layers!=1 ||
            actual.format!=desc.format || (actual.usage & desc.usage)!=desc.usage) {
            r->status="fail"; r->reason="ahb_descriptor"; goto done;
        }
    }
    r->digest=bench_hash(sizes,sizeof sizes);
    r->status="ok"; r->reason="allocation_only";
done:
    if (work.out) AHardwareBuffer_release(work.out);
    if (first) AHardwareBuffer_release(first);
#else
    r->status="skip"; r->reason="android_only";
#endif
}

// Vulkan 1.1 lets us reject dedicated-only allocations just as in the
// renderer. No submission. Building a dummy image teaches the exact recipe
// outside the measured interval for both cases.
static int bench_req(VkDevice dev,VkImage img,VkMemoryRequirements *mr) {
    VkImageMemoryRequirementsInfo2 in={.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2,.image=img};
    VkMemoryDedicatedRequirements ded={.sType=VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
    VkMemoryRequirements2 out={.sType=VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2,.pNext=&ded};
    vkGetImageMemoryRequirements2(dev,&in,&out);
    *mr=out.memoryRequirements;
    return !ded.requiresDedicatedAllocation && mr->size && mr->size<=(64u<<20);
}
static void bench_image(bench_result *r,int trial) {
    VkInstance instance=VK_NULL_HANDLE;
    VkDevice dev=VK_NULL_HANDLE;
    ia_pool p=IA_INIT;
    ia_handles h={0};
    VkImage sample=VK_NULL_HANDLE;
    VkApplicationInfo info={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,.apiVersion=VK_API_VERSION_1_1};
    VkInstanceCreateInfo ci={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,.pApplicationInfo=&info};
    r->status="skip"; r->reason="vulkan_1_1";
    if (vkCreateInstance(&ci,NULL,&instance)!=VK_SUCCESS) { instance=VK_NULL_HANDLE; goto done; }
    VkPhysicalDevice pd;
    uint32_t count=1;
    VkResult rc=vkEnumeratePhysicalDevices(instance,&count,&pd);
    if ((rc!=VK_SUCCESS && rc!=VK_INCOMPLETE) || !count) goto done;
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(pd,&props);
    if (props.apiVersion<VK_API_VERSION_1_1) goto done;
    VkQueueFamilyProperties fam[32];
    count=32; vkGetPhysicalDeviceQueueFamilyProperties(pd,&count,fam);
    uint32_t index=0;
    while (index<count && !(fam[index].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++index;
    if (index==count) goto done;
    float priority=1.f;
    VkDeviceQueueCreateInfo q={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex=index,.queueCount=1,.pQueuePriorities=&priority};
    VkDeviceCreateInfo dc={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,.queueCreateInfoCount=1,.pQueueCreateInfos=&q};
    if (vkCreateDevice(pd,&dc,NULL,&dev)!=VK_SUCCESS) { dev=VK_NULL_HANDLE; goto done; }
    VkImageCreateInfo ic={.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,.imageType=VK_IMAGE_TYPE_2D,
        .format=VK_FORMAT_R8G8B8A8_UNORM,.extent={1024,1024,1},.mipLevels=1,.arrayLayers=12,
        .samples=VK_SAMPLE_COUNT_1_BIT,.tiling=VK_IMAGE_TILING_OPTIMAL,
        .usage=VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .sharingMode=VK_SHARING_MODE_EXCLUSIVE,.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED};
    nvn_texdesc d={.target=4,.width=1024,.height=1024,.levels=1,.depth=12};
    ia_spec spec={0},old={0};
    VkMemoryRequirements req;
    r->reason="image_requirements";
    if (!ia_describe(&spec,&d,&ic)) goto done;
    if (vkCreateImage(dev,&ic,NULL,&sample)!=VK_SUCCESS) { sample=VK_NULL_HANDLE; goto done; }
    if (!bench_req(dev,sample,&req)) goto done;
    vkDestroyImage(dev,sample,NULL); sample=VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties mem;
    vkGetPhysicalDeviceMemoryProperties(pd,&mem);
    for (uint32_t i=0;i<mem.memoryTypeCount;i++) {
        VkMemoryPropertyFlags f=mem.memoryTypes[i].propertyFlags;
        if ((req.memoryTypeBits & (1u<<i)) && (f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) &&
            !(f & (VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT|VK_MEMORY_PROPERTY_PROTECTED_BIT))) {
            spec.type=i; break;
        }
    }
    if (spec.type>=32) goto done;
    spec.bytes=req.size;
    if (trial) {
        r->reason="worker_unavailable";
        if (!ia_open(&p,dev)) goto done;
        // A one-off startup race should not invalidate the recipe. The
        // measured transfer below is one try, exactly like gameplay.
        for (int i=0;i<10;i++) {
            ia_tick(&p,1,4096,0); ia_learn(&p,&spec);
            pthread_mutex_lock(&p.mu);
            int ready=!p.pressure && p.fill;
            pthread_mutex_unlock(&p.mu);
            if (ready) break;
        }
    }
    r->status="fail"; r->reason="image_create";
    r->lead_us=16000;
    uint64_t begin=bench_us();
    if (trial) ia_offer(&p,&d,1);
    uint64_t now=bench_until(begin+r->lead_us);
    if (trial) h=ia_take(&p,&spec,1,&old);
    r->hit=h.img!=VK_NULL_HANDLE;
    if (!h.img && vkCreateImage(dev,&ic,NULL,&h.img)!=VK_SUCCESS) { h.img=VK_NULL_HANDLE; goto done; }
    r->reason="image_requirements";
    if (!bench_req(dev,h.img,&req) || spec.bytes!=req.size ||
        !(req.memoryTypeBits & (1u<<spec.type))) goto done;
    if (h.mem) {
        if (!ia_match(&old,&spec) || old.bytes!=spec.bytes || old.type!=spec.type) goto done;
        r->prepared=req.size;
    } else {
        VkMemoryAllocateInfo ma={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .allocationSize=req.size,.memoryTypeIndex=spec.type};
        r->reason="image_alloc";
        if (vkAllocateMemory(dev,&ma,NULL,&h.mem)!=VK_SUCCESS) { h.mem=VK_NULL_HANDLE; goto done; }
    }
    r->reason="image_bind";
    if (vkBindImageMemory(dev,h.img,h.mem,0)!=VK_SUCCESS) goto done;
    uint64_t bound=bench_us();
    r->setup_us=now-begin; r->wait_us=bound-now;
    r->total_us=bound-begin; r->bytes=req.size;
    uint64_t data[]={ic.format,ic.extent.width,ic.extent.height,ic.arrayLayers,req.size,spec.type};
    r->digest=bench_hash(data,sizeof data);
    r->reason="bind_only"; r->status="ok";
done:
    ia_close(&p);
    pthread_cond_destroy(&p.cv); pthread_mutex_destroy(&p.mu);
    if (dev) {
        if (sample) vkDestroyImage(dev,sample,NULL);
        ia_free(dev,h);
        vkDestroyDevice(dev,NULL);
    }
    if (instance) vkDestroyInstance(instance,NULL);
}

static bench_result bench_run(int which,int trial,int sequence,char *out,size_t cap) {
    bench_result r={.status="fail",.reason="parameters"};
    // This DSO's tiling variable is hidden, independent of libdmhost.
    nvn_gob_switch2=1;
    if (sequence>=0 && sequence<4 && (trial==0 || trial==1)) {
        switch (which) {
        case 0: bench_vertex(&r,trial,sequence); break;
        case 1: bench_texture(&r,trial,sequence); break;
        case 2: bench_ahb(&r,trial); break;
        case 3: bench_image(&r,trial); break;
        }
    }
    snprintf(out,cap,"status=%s reason=%s setup_us=%" PRIu64 " wait_us=%" PRIu64
        " total_us=%" PRIu64 " digest=%016" PRIx64 " bytes=%" PRIu64 " prepared=%" PRIu64
        " hit=%u lead_us=%u",r.status,r.reason,r.setup_us,r.wait_us,r.total_us,
        r.digest,r.bytes,r.prepared,r.hit,r.lead_us);
    return r;
}

#ifdef __ANDROID__
JNIEXPORT jstring JNICALL Java_org_nxnative_android_TransitionBench_runCase(
        JNIEnv *env,jclass cls,jint which,jint trial,jint sequence) {
    (void)cls;
    char line[512];
    bench_run(which,trial,sequence,line,sizeof line);
    return (*env)->NewStringUTF(env,line);
}
#else
int main(int argc,char **argv) {
    if (argc==2 && !strcmp(argv[1],"--no-icd")) {
        char line[512];
        bench_result r=bench_run(3,1,0,line,sizeof line);
        if (strcmp(r.status,"skip") || strcmp(r.reason,"vulkan_1_1")) return 4;
        puts("PASS: unavailable Vulkan device skips the image trial cleanly");
        return 0;
    }
    // Desktop CI requires an actual Vulkan ICD (lavapipe is sufficient).
    // Never pass off host allocations as an Android AHB measurement.
    for (int i=0;i<4;i++) for (int seq=0;seq<2;seq++) {
        bench_result pair[2];
        for (int order=0;order<=1;order++) {
            int trial=seq^order;
            char line[512];
            bench_result r=bench_run(i,trial,seq,line,sizeof line);
            printf("case=%d sequence=%d trial=%d %s\n",i,seq,trial,line);
            if (strcmp(r.status,i==2?"skip":"ok") || r.setup_us+r.wait_us!=r.total_us) return 1;
            pair[trial]=r;
        }
        if (pair[0].digest!=pair[1].digest) return 2;
        if (i==1 && pair[0].prepared>=pair[1].prepared) return 3;
    }
    puts("PASS: transition pairs, validated bytes and Vulkan binding");
    return 0;
}
#endif
