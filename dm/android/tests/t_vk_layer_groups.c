// Linux, lavapipe. Upload compressed mips in groups and read every layer
// separately with independently constructed regions. No window or game data.
#include <stdio.h>
#include <stdlib.h>
#include <vulkan/vulkan.h>
#include "../upload_regions.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s failed\n", __LINE__, #x); exit(1); } } while (0)
#define VK(x) CHECK((x) == VK_SUCCESS)
enum { W=37, H=19, MIPS=6, LAYERS=9, READBACK=65536 };

static VkDeviceMemory allocate(VkDevice dev, VkPhysicalDevice gpu, VkMemoryRequirements req,
                               VkMemoryPropertyFlags flags) {
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(gpu, &props);
    uint32_t i=0;
    for (; i<props.memoryTypeCount; i++)
        if ((req.memoryTypeBits & (1u<<i)) && (props.memoryTypes[i].propertyFlags & flags)==flags) break;
    CHECK(i<props.memoryTypeCount);
    VkMemoryAllocateInfo ai={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize=req.size,.memoryTypeIndex=i};
    VkDeviceMemory mem;
    VK(vkAllocateMemory(dev,&ai,NULL,&mem));
    return mem;
}

static uint8_t pattern(uint32_t mip, uint32_t layer, uint32_t pos) {
    return (uint8_t)(mip*71+layer*29+pos*17+(pos>>8));
}

int main(void) {
    VkInstance instance;
    VkInstanceCreateInfo ic={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    VK(vkCreateInstance(&ic,NULL,&instance));
    VkPhysicalDevice gpu;
    uint32_t n=1;
    VkResult status=vkEnumeratePhysicalDevices(instance,&n,&gpu);
    CHECK((status==VK_SUCCESS || status==VK_INCOMPLETE) && n==1);
    VkPhysicalDeviceFeatures features;
    vkGetPhysicalDeviceFeatures(gpu,&features);
    CHECK(features.textureCompressionBC);
    VkQueueFamilyProperties families[32];
    n=32;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&n,families);
    uint32_t family=0;
    while (family<n && !(families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) family++;
    CHECK(family<n);
    float priority=1.0f;
    VkDeviceQueueCreateInfo qi={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex=family,.queueCount=1,.pQueuePriorities=&priority};
    VkPhysicalDeviceFeatures enable={.textureCompressionBC=VK_TRUE};
    VkDeviceCreateInfo dc={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,.pEnabledFeatures=&enable,
        .queueCreateInfoCount=1,.pQueueCreateInfos=&qi};
    VkDevice dev;
    VK(vkCreateDevice(gpu,&dc,NULL,&dev));
    VkQueue queue;
    vkGetDeviceQueue(dev,family,0,&queue);
    VkImageCreateInfo ii={.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,.imageType=VK_IMAGE_TYPE_2D,
        .format=VK_FORMAT_BC3_UNORM_BLOCK,.extent={W,H,1},.mipLevels=MIPS,.arrayLayers=LAYERS,
        .samples=VK_SAMPLE_COUNT_1_BIT,.tiling=VK_IMAGE_TILING_OPTIMAL,
        .usage=VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT};
    VkImage image;
    VK(vkCreateImage(dev,&ii,NULL,&image));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev,image,&req);
    VkDeviceMemory im=allocate(dev,gpu,req,0);
    VK(vkBindImageMemory(dev,image,im,0));
    VkBufferCreateInfo bi={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=2*READBACK,
        .usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VkBuffer buf;
    VK(vkCreateBuffer(dev,&bi,NULL,&buf));
    vkGetBufferMemoryRequirements(dev,buf,&req);
    VkDeviceMemory bm=allocate(dev,gpu,req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VK(vkBindBufferMemory(dev,buf,bm,0));
    void *mapped;
    VK(vkMapMemory(dev,bm,0,VK_WHOLE_SIZE,0,&mapped));
    uint8_t *data=mapped;
    memset(data,0xa5,2*READBACK);
    VkCommandPoolCreateInfo pi={.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=family};
    VkCommandPool pool;
    VK(vkCreateCommandPool(dev,&pi,NULL,&pool));
    VkCommandBufferAllocateInfo ai={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool=pool,.commandBufferCount=1,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY};
    VkCommandBuffer cb;
    VK(vkAllocateCommandBuffers(dev,&ai,&cb));
    VkCommandBufferBeginInfo ci={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(cb,&ci));
    VkImageMemoryBarrier b={.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,.newLayout=VK_IMAGE_LAYOUT_GENERAL,
        .srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,
        .dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.image=image,.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,MIPS,0,LAYERS}};
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,NULL,0,NULL,1,&b);
    VkBufferImageCopy reads[MIPS*LAYERS];
    up_regions groups;
    up_regions_begin(&groups,1);
    uint32_t off=256;
    for (uint32_t m=0;m<MIPS;m++) {
        uint32_t w=W>>m,h=H>>m;
        if (!h) h=1;
        uint32_t bytes=((w+3)/4)*((h+3)/4)*16;
        CHECK(off+bytes*LAYERS<READBACK);
        for (uint32_t l=0;l<LAYERS;l++) {
            for (uint32_t i=0;i<bytes;i++) data[off+l*bytes+i]=pattern(m,l,i);
            reads[m*LAYERS+l]=(VkBufferImageCopy){.bufferOffset=READBACK+off+l*bytes,
                .imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,m,l,1},.imageExtent={w,h,1}};
        }
        VkBufferImageCopy a=up_layer_region(off,m,0,3,w,h);
        VkBufferImageCopy z=up_layer_region(off+3*bytes,m,3,LAYERS-3,w,h);
        up_regions_add(&groups,cb,buf,image,&a);
        up_regions_add(&groups,cb,buf,image,&z);
        off+=bytes*LAYERS+64;
    }
    up_regions_flush(&groups,cb,buf,image);
    b.oldLayout=VK_IMAGE_LAYOUT_GENERAL;
    b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    b.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,NULL,0,NULL,1,&b);
    vkCmdCopyImageToBuffer(cb,image,VK_IMAGE_LAYOUT_GENERAL,buf,MIPS*LAYERS,reads);
    VkMemoryBarrier host={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,NULL,0,NULL);
    VK(vkEndCommandBuffer(cb));
    VkSubmitInfo si={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cb};
    VK(vkQueueSubmit(queue,1,&si,VK_NULL_HANDLE));
    VK(vkQueueWaitIdle(queue));
    for (unsigned i=0;i<READBACK;i++) if (data[i]!=data[READBACK+i]) {
        fprintf(stderr,"BC3 mismatch offset %u, expected %u got %u\n",i,data[i],data[READBACK+i]);
        return 1;
    }
    vkUnmapMemory(dev,bm);
    vkDestroyCommandPool(dev,pool,NULL);
    vkDestroyBuffer(dev,buf,NULL);
    vkDestroyImage(dev,image,NULL);
    vkFreeMemory(dev,bm,NULL);
    vkFreeMemory(dev,im,NULL);
    vkDestroyDevice(dev,NULL);
    vkDestroyInstance(instance,NULL);
    puts("PASS: Vulkan grouped BC3 uploads, odd extents and 54 independent layer reads");
    return 0;
}
