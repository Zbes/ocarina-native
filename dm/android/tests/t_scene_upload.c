// Host-only correctness checks for mixed scene preparation, with no game data or GPU submission.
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
#include <vulkan/vulkan.h>
#include "../image_ahead.h"
#include "../image_large.h"

typedef struct {
    const char *status,*reason;
    uint64_t setup_us,wait_us,total_us,digest,bytes,prepared;
    unsigned hit,lead_us,model_mib,reuse,budget_kib;
    uint64_t array_us,vertex_us,image_us;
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

// The mixed case models the budgeting decision, not true system pressure.
// Only the Vulkan prediction runs concurrently. Its head start comes
// exclusively from real CPU work on the same replay thread.
enum { MIX_SOURCE=4u<<20, MIX_WIDTH=64u<<10, MIX_COUNT=6, MIX_AVAIL=2560 };
typedef struct {
    ia_pool *pool;
    const ia_spec *spec;
    const VkImageCreateInfo *ic;
    VkDevice dev;
    ia_handles h;
    VkDeviceMemory spare;
    int trial,have_spare;
    uint8_t *src,*dst;
} bench_mix;

static int bench_retired(void *context,uint64_t bytes,uint32_t type) {
    const bench_mix *m=context;
    // No worker access to the mutable handles.
    return m->have_spare && bytes==m->spec->bytes && type==m->spec->type;
}
static void bench_mix_vertex(bench_mix *m,bench_result *r) {
    if (!m->trial) {
        memcpy(m->dst,m->src,MIX_SOURCE);
        r->bytes+=MIX_SOURCE;
        return;
    }
    for (unsigned i=0;i<MIX_COUNT;i++) {
        size_t at=i*(512u<<10);
        vertex_slice s=vertex_slice_plan(MIX_SOURCE,at+64,at+MIX_WIDTH-128,1);
        memcpy(m->dst+s.first,m->src+s.first,s.count);
        r->bytes+=s.count;
    }
}
static int bench_bind(bench_mix *m,bench_result *r);
#include "bench_texture.h"

static uint64_t bench_until(uint64_t deadline) {
    uint64_t now;
    while ((now=bench_us())<deadline) {
        struct timespec ts={.tv_nsec=(long)(deadline-now)*1000};
        nanosleep(&ts,NULL);
    }
    return now;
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

static int bench_bind(bench_mix *m,bench_result *r) {
    ia_spec old={0};
    ia_handles *h=&m->h;
    const ia_spec *s=m->spec;
    VkMemoryRequirements req;
    r->reason="image_create";
    if (m->trial) *h=ia_take(m->pool,s,1,&old);
    r->hit=h->img!=VK_NULL_HANDLE;
    if (!h->img && vkCreateImage(m->dev,m->ic,NULL,&h->img)!=VK_SUCCESS) {
        h->img=VK_NULL_HANDLE;
        return 0;
    }
    r->reason="image_requirements";
    if (!bench_req(m->dev,h->img,&req) || s->bytes!=req.size ||
        !(req.memoryTypeBits & (1u<<s->type))) return 0;
    if (h->mem) {
        if (!ia_match(&old,s) || old.bytes!=s->bytes || old.type!=s->type) return 0;
        if (m->have_spare) { r->reason="duplicate_allocation"; return 0; }
        if (!r->model_mib) r->prepared=req.size;
    } else if (m->spare) {
        h->mem=m->spare;
        m->spare=VK_NULL_HANDLE;
        r->reuse=1;
    } else {
        VkMemoryAllocateInfo ma={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .allocationSize=req.size,.memoryTypeIndex=s->type};
        r->reason="image_alloc";
        if (vkAllocateMemory(m->dev,&ma,NULL,&h->mem)!=VK_SUCCESS) {
            h->mem=VK_NULL_HANDLE;
            return 0;
        }
    }
    r->reason="image_bind";
    return vkBindImageMemory(m->dev,h->img,h->mem,0)==VK_SUCCESS;
}
// One allocation, two successive image owners. No command buffer uses the
// images, so destroying the first image is sufficient for retirement.
// The payload is 297216 KiB before any driver padding. Do not map or touch
// its pages, and do not include this fixture in the timed comparison.
static int bench_large_rebind(VkDevice dev,const VkPhysicalDeviceMemoryProperties *mp) {
    VkImageCreateInfo ic={.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,.imageType=VK_IMAGE_TYPE_2D,
        .format=VK_FORMAT_R8G8B8A8_UNORM,.extent={1024,2752,1},.mipLevels=1,.arrayLayers=27,
        .samples=VK_SAMPLE_COUNT_1_BIT,.tiling=VK_IMAGE_TILING_OPTIMAL,
        .usage=VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,
        .sharingMode=VK_SHARING_MODE_EXCLUSIVE,.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED};
    il_slot s={0};
    uint64_t total=0;
    VkDeviceMemory mem=VK_NULL_HANDLE;
    VkImage img=VK_NULL_HANDLE;
    int ok=0;
    il_tick(&s,&total,il_budget(1,1,0,0,2300,0),1);
    for (int pass=0;pass<2;pass++) {
        if (vkCreateImage(dev,&ic,NULL,&img)!=VK_SUCCESS) { img=VK_NULL_HANDLE; goto done; }
        VkImageMemoryRequirementsInfo2 in={.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2,.image=img};
        VkMemoryDedicatedRequirements ded={.sType=VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
        VkMemoryRequirements2 out={.sType=VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2,.pNext=&ded};
        vkGetImageMemoryRequirements2(dev,&in,&out);
        VkMemoryRequirements req=out.memoryRequirements;
        if (ded.requiresDedicatedAllocation || ded.prefersDedicatedAllocation ||
            req.size<=IL_MIN || req.size>s.limit || !req.alignment) goto done;
        uint32_t type=UINT32_MAX;
        if (!pass) {
            for (uint32_t i=0;i<mp->memoryTypeCount;i++) {
                VkMemoryPropertyFlags f=mp->memoryTypes[i].propertyFlags;
                if ((req.memoryTypeBits&(1u<<i)) && (f&VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) &&
                    !(f&(VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT|VK_MEMORY_PROPERTY_PROTECTED_BIT))) {
                    type=i; break;
                }
            }
            if (type>=32) goto done;
            VkMemoryAllocateInfo ma={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                .allocationSize=req.size,.memoryTypeIndex=type};
            if (vkAllocateMemory(dev,&ma,NULL,&mem)!=VK_SUCCESS) { mem=VK_NULL_HANDLE; goto done; }
        } else {
            mem=il_tick(&s,&total,s.limit,2989);
            if (mem) goto done;
            mem=il_take(&s,&total,req.size,req.memoryTypeBits,1,&type);
            if (!mem || total || s.hits!=1 || type>=32) goto done;
        }
        if (vkBindImageMemory(dev,img,mem,0)!=VK_SUCCESS) goto done;
        vkDestroyImage(dev,img,NULL); img=VK_NULL_HANDLE;
        if (!pass) {
            if (!il_offer(&s,&total,mem,req.size,type,1)) goto done;
            mem=VK_NULL_HANDLE;
        }
    }
    ok=1;
    printf("PASS: large retired Vulkan image rebind, %" PRIu64 " KiB, one allocation\n",s.hit_bytes>>10);
done:
    if (img) vkDestroyImage(dev,img,NULL);
    if (mem) vkFreeMemory(dev,mem,NULL);
    if (s.mem) vkFreeMemory(dev,s.mem,NULL);
    return ok;
}

static void bench_image(bench_result *r,int trial,int mixed,int sequence) {
    VkInstance instance=VK_NULL_HANDLE;
    VkDevice dev=VK_NULL_HANDLE;
    ia_pool p=IA_INIT;
    bench_mix m={.pool=&p,.trial=trial,.have_spare=mixed && sequence>=2};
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
    ia_spec spec={0};
    VkMemoryRequirements req;
    r->reason="image_requirements";
    if (!ia_describe(&spec,&d,&ic)) goto done;
    if (vkCreateImage(dev,&ic,NULL,&sample)!=VK_SUCCESS) { sample=VK_NULL_HANDLE; goto done; }
    if (!bench_req(dev,sample,&req)) goto done;
    VkPhysicalDeviceMemoryProperties mem;
    vkGetPhysicalDeviceMemoryProperties(pd,&mem);
    if (!mixed && !trial && !sequence && !bench_large_rebind(dev,&mem)) {
        r->status="fail"; r->reason="large_rebind"; goto done;
    }
    for (uint32_t i=0;i<mem.memoryTypeCount;i++) {
        VkMemoryPropertyFlags f=mem.memoryTypes[i].propertyFlags;
        if ((req.memoryTypeBits & (1u<<i)) && (f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) &&
            !(f & (VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT|VK_MEMORY_PROPERTY_PROTECTED_BIT))) {
            spec.type=i; break;
        }
    }
    if (spec.type>=32) goto done;
    spec.bytes=req.size;
    m.dev=dev; m.ic=&ic; m.spec=&spec;
    if (m.have_spare) {
        // Bind a real image, destroy it and keep its allocation. Both
        // halves pay this identical fixture cost outside the timer.
        VkMemoryAllocateInfo ma={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .allocationSize=req.size,.memoryTypeIndex=spec.type};
        r->reason="spare_fixture";
        if (vkAllocateMemory(dev,&ma,NULL,&m.spare)!=VK_SUCCESS) { m.spare=VK_NULL_HANDLE; goto done; }
        if (vkBindImageMemory(dev,sample,m.spare,0)!=VK_SUCCESS) goto done;
    }
    vkDestroyImage(dev,sample,NULL); sample=VK_NULL_HANDLE;
    if (trial) {
        p.spare=bench_retired;
        p.context=&m;
        r->reason="worker_unavailable";
        if (!ia_open(&p,dev)) goto done;
        // A one-off startup race should not invalidate the recipe. The
        // measured transfer below is one try, exactly like gameplay.
        for (int i=0;i<10;i++) {
            ia_tick(&p,1,mixed?MIX_AVAIL:4096,0); ia_learn(&p,&spec);
            pthread_mutex_lock(&p.mu);
            int ready=!p.pressure && p.fill;
            pthread_mutex_unlock(&p.mu);
            if (ready) break;
        }
    }
    r->status="fail";
    if (mixed) {
        r->model_mib=MIX_AVAIL;
        r->budget_kib=trial ? (unsigned)(ia_budget(MIX_AVAIL,0)>>10) : 0;
        r->reason="vertex_alloc";
        m.src=malloc(MIX_SOURCE);
        m.dst=malloc(MIX_SOURCE);
        if (!m.src || !m.dst) goto done;
        uint32_t seed=UINT32_C(0x916b5ed7);
        for (size_t i=0;i<MIX_SOURCE;i+=sizeof seed) {
            seed=seed*UINT32_C(1664525)+UINT32_C(1013904223);
            memcpy(m.src+i,&seed,sizeof seed);
        }
        for (size_t i=0;i<MIX_SOURCE;i+=4096) ((volatile uint8_t *)m.dst)[i]=0;
        bench_texture(r,trial,sequence,&m);
        if (strcmp(r->status,"ok")) goto done;
        r->status="fail"; r->reason="vertex_mismatch";
        for (unsigned i=0;i<MIX_COUNT;i++) {
            size_t at=i*(512u<<10)+64, n=MIX_WIDTH-192;
            if (memcmp(m.src+at,m.dst+at,n)) goto done;
            uint64_t pair[]={r->digest,bench_hash(m.dst+at,n)};
            r->digest=bench_hash(pair,sizeof pair);
        }
        uint64_t data[]={r->digest,req.size,spec.type,ic.format,ic.arrayLayers};
        r->digest=bench_hash(data,sizeof data);
        r->bytes+=req.size;
        r->status="ok"; r->reason="mixed_bind";
        goto done;
    }
    r->lead_us=16000;
    uint64_t begin=bench_us();
    if (trial) ia_offer(&p,&d,1);
    uint64_t now=bench_until(begin+r->lead_us);
    if (!bench_bind(&m,r)) goto done;
    uint64_t bound=bench_us();
    r->setup_us=now-begin; r->wait_us=bound-now;
    r->total_us=bound-begin; r->bytes=req.size;
    uint64_t data[]={ic.format,ic.extent.width,ic.extent.height,ic.arrayLayers,req.size,spec.type};
    r->digest=bench_hash(data,sizeof data);
    r->reason="bind_only"; r->status="ok";
done:
    ia_close(&p);
    free(m.src); free(m.dst);
    pthread_cond_destroy(&p.cv); pthread_mutex_destroy(&p.mu);
    if (dev) {
        if (sample) vkDestroyImage(dev,sample,NULL);
        ia_free(dev,m.h);
        if (m.spare) vkFreeMemory(dev,m.spare,NULL);
        vkDestroyDevice(dev,NULL);
    }
    if (instance) vkDestroyInstance(instance,NULL);
}

static bench_result bench_run(int which,int trial,int sequence,char *out,size_t cap) {
    bench_result r={.status="fail",.reason="parameters"};
    nvn_gob_switch2=1;
    if (sequence>=0 && sequence<4 && (trial==0 || trial==1)) {
        switch (which) {
        case 0: bench_vertex(&r,trial,sequence); break;
        case 1: bench_texture(&r,trial,sequence,NULL); break;
        case 2: case 3: bench_image(&r,trial,which==3,sequence); break;
        }
    }
    snprintf(out,cap,"status=%s reason=%s setup_us=%" PRIu64 " wait_us=%" PRIu64
        " total_us=%" PRIu64 " digest=%016" PRIx64 " bytes=%" PRIu64 " prepared=%" PRIu64
        " hit=%u lead_us=%u model_mib=%u reuse=%u budget_kib=%u array_us=%" PRIu64
        " vertex_us=%" PRIu64 " image_us=%" PRIu64,r.status,r.reason,r.setup_us,r.wait_us,r.total_us,
        r.digest,r.bytes,r.prepared,r.hit,r.lead_us,r.model_mib,r.reuse,r.budget_kib,
        r.array_us,r.vertex_us,r.image_us);
    return r;
}

int main(int argc,char **argv) {
    if (argc==2 && !strcmp(argv[1],"--no-icd")) {
        char line[512];
        bench_result r=bench_run(2,1,0,line,sizeof line);
        if (strcmp(r.status,"skip") || strcmp(r.reason,"vulkan_1_1")) return 4;
        puts("PASS: unavailable Vulkan device skips the image trial cleanly");
        return 0;
    }
    // Desktop CI requires an actual Vulkan ICD (lavapipe is sufficient).
    for (int i=0;i<4;i++) for (int seq=0;seq<(i==3?4:2);seq++) {
        bench_result pair[2];
        for (int order=0;order<=1;order++) {
            int trial=(seq&1)^order;
            char line[512];
            bench_result r=bench_run(i,trial,seq,line,sizeof line);
            printf("case=%d sequence=%d trial=%d %s\n",i,seq,trial,line);
            if (strcmp(r.status,"ok") || r.setup_us+r.wait_us!=r.total_us) return 1;
            if (i==3 && (r.model_mib!=MIX_AVAIL || r.reuse!=(unsigned)(seq>=2) ||
                r.budget_kib!=(trial?56u<<10:0u) || r.array_us+r.vertex_us+r.image_us!=r.total_us))
                return 5;
            pair[trial]=r;
        }
        if (pair[0].digest!=pair[1].digest) return 2;
        if ((i==1 || i==3) && (!pair[1].prepared || pair[1].prepared>=pair[0].prepared)) return 3;
        if (i==3 && pair[0].bytes-pair[1].bytes!=MIX_SOURCE-MIX_COUNT*MIX_WIDTH) return 6;
    }
    puts("PASS: mixed 2560 MiB policy, cold and retired Vulkan memory, sparse and full equivalence");
    puts("PASS: transition pairs, validated bytes and Vulkan binding");
    return 0;
}
