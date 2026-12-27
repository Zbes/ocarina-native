// Byte comparison for the old and current motion/warp shaders. Both use
// this checkout's host code, descriptors, sampler and dispatch dimensions.
#include <math.h>
#include <vulkan/vulkan.h>
#include <assert.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdatomic.h>

static VkPhysicalDevice g_pd;
static VkDevice g_dev;
static uint32_t g_qf;
static VkCommandBuffer g_cb;
static VkQueue queue;
static VkCommandPool pool;
static uint32_t vkb_mem_type(uint32_t bits, VkMemoryPropertyFlags flags) {
    VkPhysicalDeviceMemoryProperties p; vkGetPhysicalDeviceMemoryProperties(g_pd,&p);
    for (uint32_t i=0;i<p.memoryTypeCount;i++)
        if ((bits&(1u<<i)) && (p.memoryTypes[i].propertyFlags & flags)==flags) return i;
    return UINT32_MAX;
}
#include "gfx_vk_fg.inc"
#define OK(call) do { VkResult result=(call); if (result!=VK_SUCCESS) { fprintf(stderr,"%s failed (%d)\n",#call,result); abort(); } } while(0)

static uint32_t pattern(int x,int y) {
    uint32_t u=(uint32_t)y*0x528d59f3u+(uint32_t)x*0x179a6321u;
    u=(u^(u>>16))*0x7feb352du;
    u=(u^(u>>15))*0x846ca68bu;
    return 0xff000000u | ((u^(u>>16)) & 0xffffffu);
}

enum { STATIC, PAN, DIAGONAL, CUT, PATCH, DIM, PAIRS };

static uint32_t pixel(int scenario,int i,int x,int y) {
    switch (scenario) {
    case STATIC: return pattern(x,y);
    case PAN: return pattern(x-4*i,y);
    case DIAGONAL: return pattern(x+8*i,y-12*i);
    case CUT: return i ? 0xff0000ffu : 0xffff0000u;
    case PATCH:
        if (x<29 || y<17 || ((x/31+y/29)&1)) return pattern(x,y);
        return pattern(x-8*i,y-2*i);
    default:
        // Neighbours of the zero-motion threshold, including its two sides.
        return 0xff303030u + 0x010101u*(unsigned)(i*(1+(x/16)%4));
    }
}

static void compare_inputs(FILE *out,VkFormat format,unsigned w,unsigned h) {
    assert(fg_supported(format,w,h));
    assert(fg_setup(format,w,h));
    const char *tile=getenv("DM_VK_FG_TILE");
    assert(fg.tiled==(!tile || strcmp(tile,"0")!=0));
    assert(fg.compact==(format==VK_FORMAT_R8G8B8A8_UNORM));
    fg_image src={0};
    assert(fg_make_image(&src,format,0));

    // Coherent readback of the exact vector payload avoids rounding through
    // a rendered image. All regions are disjoint. Motion begins at offset 0.
    size_t blocks=((w+15)/16)*((h+15)/16);
    size_t vectors=blocks*16, frame=(size_t)w*h*4;
    size_t middle=frame*(fg.compact?1:2);
    VkBufferCreateInfo b={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size=vectors+2*frame+middle,
        .usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
    VkBuffer io;
    OK(vkCreateBuffer(g_dev,&b,NULL,&io));
    VkMemoryRequirements req; vkGetBufferMemoryRequirements(g_dev,io,&req);
    uint32_t mt=vkb_mem_type(req.memoryTypeBits,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    assert(mt!=UINT32_MAX);
    VkMemoryAllocateInfo m={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,.allocationSize=req.size,.memoryTypeIndex=mt};
    VkDeviceMemory mem;
    OK(vkAllocateMemory(g_dev,&m,NULL,&mem));
    OK(vkBindBufferMemory(g_dev,io,mem,0));
    void *mapped;
    OK(vkMapMemory(g_dev,mem,0,VK_WHOLE_SIZE,0,&mapped));
    unsigned char *data=mapped;
    VkDescriptorBufferInfo vector_info={io,0,vectors};
    for (int i=0;i<2;i++) {
        VkWriteDescriptorSet write={.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet=fg.sets[i],.dstBinding=2,.descriptorCount=1,
            .descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,.pBufferInfo=&vector_info};
        vkUpdateDescriptorSets(g_dev,1,&write,0,NULL);
    }

    for (int s=0;s<PAIRS;s++) {
        // Poison all vectors, including cells partially outside the picture.
        memset(data,0xff,vectors);
        fg.valid=0;
        OK(vkResetCommandBuffer(g_cb,0));
        VkCommandBufferBeginInfo start={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        OK(vkBeginCommandBuffer(g_cb,&start));
        VkBufferImageCopy copy={.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},.imageExtent={w,h,1}};
        for (int i=0;i<2;i++) {
            copy.bufferOffset=vectors+i*frame;
            uint32_t *dst=(uint32_t *)(data+copy.bufferOffset);
            for (unsigned y=0;y<h;y++) for (unsigned x=0;x<w;x++) dst[y*w+x]=pixel(s,i,x,y);
            fg_barrier(&src,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);
            vkCmdCopyBufferToImage(g_cb,io,src.img,VK_IMAGE_LAYOUT_GENERAL,1,&copy);
            fg_barrier(&src,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_READ_BIT);
            int crop[4]={0,0,(int)w,(int)h};
            int generated=fg_record(src.img,w,h,crop,0);
            assert(generated==i);
        }
        copy.bufferOffset=vectors+2*frame;
        vkCmdCopyImageToBuffer(g_cb,fg.mid.img,VK_IMAGE_LAYOUT_GENERAL,io,1,&copy);
        VkMemoryBarrier read={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT|VK_ACCESS_SHADER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(g_cb,VK_PIPELINE_STAGE_TRANSFER_BIT|VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_PIPELINE_STAGE_HOST_BIT,0,1,&read,0,NULL,0,NULL);
        OK(vkEndCommandBuffer(g_cb));
        VkSubmitInfo si={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&g_cb};
        OK(vkQueueSubmit(queue,1,&si,VK_NULL_HANDLE));
        OK(vkQueueWaitIdle(queue));

        size_t active=0;
        for (size_t i=0;i<blocks;i++) {
            float mv[4];
            memcpy(mv,data+16*i,sizeof mv);
            for (int j=0;j<4;j++) assert(isfinite(mv[j]));
            assert(mv[2]>=0 && mv[2]<=1 && mv[3]==0);
            active+=mv[2]>0;
        }
        if (s==STATIC || s==CUT) assert(active==0);
        if (s==PAN || s==DIAGONAL) assert(active>blocks/3);
        if (fg.compact && (s==STATIC || s==CUT))
            assert(!memcmp(data+vectors+frame,data+copy.bufferOffset,frame));
        assert(fwrite(data,1,vectors,out)==vectors);
        assert(fwrite(data+copy.bufferOffset,1,middle,out)==middle);
    }
    printf("FG %ux%u fmt=%d, %zu vectors and %zu midpoint pixels\n",
        w,h,(int)format,blocks*PAIRS,(size_t)w*h*PAIRS);
    fg_image_free(&src);
    fg_gpu_down();
    vkUnmapMemory(g_dev,mem);
    vkDestroyBuffer(g_dev,io,NULL);
    vkFreeMemory(g_dev,mem,NULL);
}

int main(int argc,char **argv) {
    assert(argc==2);
    FILE *out=fopen(argv[1],"wb");
    assert(out);
    VkApplicationInfo app={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,.apiVersion=VK_API_VERSION_1_1};
    VkInstanceCreateInfo ci={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,.pApplicationInfo=&app};
    VkInstance inst;
    OK(vkCreateInstance(&ci,NULL,&inst));
    uint32_t count=1;
    VkResult r=vkEnumeratePhysicalDevices(inst,&count,&g_pd);
    assert((r==VK_SUCCESS || r==VK_INCOMPLETE) && count && g_pd);
    VkQueueFamilyProperties props[32]; count=32;
    vkGetPhysicalDeviceQueueFamilyProperties(g_pd,&count,props);
    for (g_qf=0;g_qf<count;g_qf++) if (props[g_qf].queueFlags&VK_QUEUE_COMPUTE_BIT) break;
    assert(g_qf<count);
    float priority=1;
    VkDeviceQueueCreateInfo q={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,.queueFamilyIndex=g_qf,.queueCount=1,.pQueuePriorities=&priority};
    VkDeviceCreateInfo d={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,.queueCreateInfoCount=1,.pQueueCreateInfos=&q};
    OK(vkCreateDevice(g_pd,&d,NULL,&g_dev)); vkGetDeviceQueue(g_dev,g_qf,0,&queue);
    VkCommandPoolCreateInfo p={.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=g_qf,.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
    OK(vkCreateCommandPool(g_dev,&p,NULL,&pool));
    VkCommandBufferAllocateInfo cb={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,.commandPool=pool,.commandBufferCount=1,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY};
    OK(vkAllocateCommandBuffers(g_dev,&cb,&g_cb));
    for (int i=0;i<2;i++) {
        VkFormat f=i ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
        compare_inputs(out,f,149,99);
        compare_inputs(out,f,320,192);
    }
    compare_inputs(out,VK_FORMAT_R8G8B8A8_UNORM,1280,720);
    vkDestroyCommandPool(g_dev,pool,NULL);
    vkDestroyDevice(g_dev,NULL);
    vkDestroyInstance(inst,NULL);
    assert(!fclose(out));
    return 0;
}
