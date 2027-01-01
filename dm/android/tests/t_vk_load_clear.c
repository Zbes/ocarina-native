// Linux, lavapipe. Reuse one LOAD framebuffer for both paths and for a
// subsequent partial clear. The other colour attachment must be preserved.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>
#include "../load_clear.h"
#include "../load_clear_vk.h"
#include "../descriptor_headers.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s failed\n", __LINE__, #x); exit(1); } } while (0)
#define VK(x) CHECK((x) == VK_SUCCESS)
enum { W=37, H=19, LAYERS=2, READBACK=W*H*LAYERS*4 };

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


static void test_header_and_load_ops(void) {
    VkWriteDescriptorSet w = {0};
    VkDescriptorBufferInfo first = {.offset=96, .range=16}, second = {.offset=64, .range=64};
    CHECK(!stage_buffer_header(&w, &first, 9, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1));
    w.dstSet = (VkDescriptorSet)(uintptr_t)1;
    first.offset = 128;
    CHECK(stage_buffer_header(&w, &first, 9, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1));
    CHECK(!w.dstSet && w.pBufferInfo->offset == 128 && w.descriptorCount == 1 && !w.dstArrayElement);
    CHECK(!stage_buffer_header(&w, &second, 9, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1));
    CHECK(!stage_buffer_header(&w, &second, 5, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1));
    CHECK(!stage_buffer_header(&w, &second, 5, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1));
    CHECK(!stage_buffer_header(&w, &second, 5, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 0));
    CHECK(w.pBufferInfo == &second && w.dstBinding == 5 && w.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC);
    VkDescriptorImageInfo image = {0};
    w = (VkWriteDescriptorSet){.descriptorType=VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .pImageInfo=&image};
    CHECK(!stage_buffer_header(&w, &second, 5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1));
    CHECK(!w.pImageInfo && !w.pTexelBufferView && w.pBufferInfo == &second);

    VkFormat colors[8] = {[2]=VK_FORMAT_R8G8B8A8_UNORM, [6]=VK_FORMAT_R8G8B8A8_UNORM};
    CHECK(load_clear_index(colors, 2) == 0 && load_clear_index(colors, 6) == 1 && load_clear_index(colors, 8) == 2);
    CHECK(!load_clear_ds_kind(0) && !load_clear_ds_kind(VK_IMAGE_ASPECT_COLOR_BIT));
    CHECK(!load_clear_mask(0) && !load_clear_mask(LC_BOTH+1));
    for (unsigned mask=0; mask<1024; ++mask) {
        for (unsigned slot=0; slot<8; ++slot) {
            CHECK(load_clear_mask(slot+1) == (1u<<slot));
            CHECK(load_clear_can_add(mask,slot+1) == !(mask & (1u<<slot)));
        }
        CHECK(load_clear_can_add(mask,LC_DEPTH) == !(mask & LC_DS_BITS));
        CHECK(load_clear_can_add(mask,LC_STENCIL) == !(mask & LC_DS_BITS));
        CHECK(load_clear_can_add(mask,LC_BOTH) == !(mask & LC_DS_BITS));
    }
    for (unsigned i=0; i<4; i++) {
        VkAttachmentDescription at = {.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD, .stencilLoadOp=VK_ATTACHMENT_LOAD_OP_LOAD};
        VkImageAspectFlags a = (i & 1 ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (i & 2 ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
        load_clear_ds_ops(&at, load_clear_ds_kind(a));
        VkAttachmentDescription group = {.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD, .stencilLoadOp=VK_ATTACHMENT_LOAD_OP_LOAD};
        load_clear_apply_mask(&group, load_clear_mask(load_clear_ds_kind(a)) | 0xffu, 8);
        CHECK(at.loadOp == group.loadOp && at.stencilLoadOp == group.stencilLoadOp);
        CHECK(at.loadOp == (i & 1 ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD));
        CHECK(at.stencilLoadOp == (i & 2 ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD));
    }
}

static VkRenderPass make_pass(VkDevice dev, unsigned mask) {
    VkAttachmentDescription at[2];
    VkAttachmentReference refs[2];
    for (unsigned i=0; i<2; ++i) {
        at[i]=(VkAttachmentDescription){.format=VK_FORMAT_R8G8B8A8_UNORM,.samples=VK_SAMPLE_COUNT_1_BIT,
            .loadOp=VK_ATTACHMENT_LOAD_OP_LOAD,.storeOp=VK_ATTACHMENT_STORE_OP_STORE,
            .stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE,.stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .initialLayout=VK_IMAGE_LAYOUT_GENERAL,.finalLayout=VK_IMAGE_LAYOUT_GENERAL};
        load_clear_apply_mask(&at[i],mask,i);
        refs[i]=(VkAttachmentReference){i,VK_IMAGE_LAYOUT_GENERAL};
    }
    VkSubpassDescription sub={.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount=2,.pColorAttachments=refs};
    VkRenderPassCreateInfo info={.sType=VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount=2,.pAttachments=at,.subpassCount=1,.pSubpasses=&sub};
    VkRenderPass rp;
    VK(vkCreateRenderPass(dev,&info,NULL,&rp));
    return rp;
}

static void sync_memory(VkCommandBuffer cb) {
    VkMemoryBarrier b={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask=VK_ACCESS_MEMORY_WRITE_BIT,.dstAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT};
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,1,&b,0,NULL,0,NULL);
}

// Exercise depth-only, stencil-only and combined CLEAR against the same
// LOAD framebuffer. An unintended discard of the other aspect is visible
// in the readback. The caller's colour test has already finished.
static void test_ds(VkDevice dev, VkPhysicalDevice gpu, VkQueue queue, VkCommandPool pool,
                    VkBuffer buf, const uint8_t *data) {
    const VkFormat fmt=VK_FORMAT_D32_SFLOAT_S8_UINT;
    const VkImageAspectFlags both=VK_IMAGE_ASPECT_DEPTH_BIT|VK_IMAGE_ASPECT_STENCIL_BIT;
    const VkImageSubresourceRange range={both,0,1,0,1};
    VkImageCreateInfo ii={.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,.imageType=VK_IMAGE_TYPE_2D,
        .format=fmt,.extent={W,H,1},.mipLevels=1,.arrayLayers=1,.samples=VK_SAMPLE_COUNT_1_BIT,
        .tiling=VK_IMAGE_TILING_OPTIMAL,.usage=VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|
            VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT};
    VkImage image;
    VK(vkCreateImage(dev,&ii,NULL,&image));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev,image,&req);
    VkDeviceMemory im=allocate(dev,gpu,req,0);
    VK(vkBindImageMemory(dev,image,im,0));
    VkImageViewCreateInfo vi={.sType=VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,.image=image,
        .viewType=VK_IMAGE_VIEW_TYPE_2D,.format=fmt,.subresourceRange=range};
    VkImageView view;
    VK(vkCreateImageView(dev,&vi,NULL,&view));
    VkAttachmentReference ref={0,VK_IMAGE_LAYOUT_GENERAL};
    VkSubpassDescription sub={.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS,.pDepthStencilAttachment=&ref};
    VkRenderPass passes[4];
    for (unsigned i=0; i<4; ++i) {
        VkAttachmentDescription at={.format=fmt,.samples=VK_SAMPLE_COUNT_1_BIT,
            .loadOp=VK_ATTACHMENT_LOAD_OP_LOAD,.storeOp=VK_ATTACHMENT_STORE_OP_STORE,
            .stencilLoadOp=VK_ATTACHMENT_LOAD_OP_LOAD,.stencilStoreOp=VK_ATTACHMENT_STORE_OP_STORE,
            .initialLayout=VK_IMAGE_LAYOUT_GENERAL,.finalLayout=VK_IMAGE_LAYOUT_GENERAL};
        VkImageAspectFlags aspects=(i & 1 ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (i & 2 ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
        load_clear_ds_ops(&at,load_clear_ds_kind(aspects));
        VkRenderPassCreateInfo pi={.sType=VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,.attachmentCount=1,
            .pAttachments=&at,.subpassCount=1,.pSubpasses=&sub};
        VK(vkCreateRenderPass(dev,&pi,NULL,&passes[i]));
    }
    VkFramebufferCreateInfo fi={.sType=VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,.renderPass=passes[0],
        .attachmentCount=1,.pAttachments=&view,.width=W,.height=H,.layers=1};
    VkFramebuffer fb;
    VK(vkCreateFramebuffer(dev,&fi,NULL,&fb));
    VkCommandBufferAllocateInfo ai={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool=pool,.commandBufferCount=1,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY};
    VkCommandBuffer cb;
    VK(vkAllocateCommandBuffers(dev,&ai,&cb));
    VkCommandBufferBeginInfo ci={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(cb,&ci));
    VkImageMemoryBarrier b={.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,.newLayout=VK_IMAGE_LAYOUT_GENERAL,
        .srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,
        .dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.image=image,.subresourceRange=range};
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,NULL,0,NULL,1,&b);
    const VkClearDepthStencilValue old={1.0f,3};
    const VkClearValue next={.depthStencil={0.5f,9}};
    for (unsigned i=0; i<4; ++i) {
        vkCmdClearDepthStencilImage(cb,image,VK_IMAGE_LAYOUT_GENERAL,&old,1,&range);
        sync_memory(cb);
        VkRenderPassBeginInfo start={.sType=VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
            .renderPass=passes[i],.framebuffer=fb,.renderArea={{0,0},{W,H}},.clearValueCount=1,.pClearValues=&next};
        vkCmdBeginRenderPass(cb,&start,VK_SUBPASS_CONTENTS_INLINE);
        vkCmdEndRenderPass(cb);
        sync_memory(cb);
        VkBufferImageCopy reads[2]={
            {.bufferOffset=i*READBACK,.imageSubresource={VK_IMAGE_ASPECT_DEPTH_BIT,0,0,1},.imageExtent={W,H,1}},
            {.bufferOffset=i*READBACK+W*H*4,.imageSubresource={VK_IMAGE_ASPECT_STENCIL_BIT,0,0,1},.imageExtent={W,H,1}}};
        vkCmdCopyImageToBuffer(cb,image,VK_IMAGE_LAYOUT_GENERAL,buf,2,reads);
        sync_memory(cb);
    }
    VkMemoryBarrier host={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,NULL,0,NULL);
    VK(vkEndCommandBuffer(cb));
    VkSubmitInfo si={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cb};
    VK(vkQueueSubmit(queue,1,&si,VK_NULL_HANDLE));
    VK(vkQueueWaitIdle(queue));
    for (unsigned i=0; i<4; ++i) for (unsigned p=0; p<W*H; ++p) {
        float depth;
        memcpy(&depth,data+i*READBACK+p*4,sizeof(depth));
        CHECK(depth==(i & 1 ? next.depthStencil.depth : old.depth));
        CHECK(data[i*READBACK+W*H*4+p]==(i & 2 ? next.depthStencil.stencil : old.stencil));
    }
    vkDestroyFramebuffer(dev,fb,NULL);
    for (unsigned i=0; i<4; ++i) vkDestroyRenderPass(dev,passes[i],NULL);
    vkDestroyImageView(dev,view,NULL);
    vkDestroyImage(dev,image,NULL);
    vkFreeMemory(dev,im,NULL);
}

#include "t_lab_clear.inc"

int main(void) {
    test_lab_clear_packets();
    test_header_and_load_ops();
    VkInstance instance;
    VkInstanceCreateInfo ic={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    VK(vkCreateInstance(&ic,NULL,&instance));
    VkPhysicalDevice gpu;
    uint32_t n=1;
    VkResult status=vkEnumeratePhysicalDevices(instance,&n,&gpu);
    CHECK((status==VK_SUCCESS || status==VK_INCOMPLETE) && n==1);
    VkQueueFamilyProperties families[32];
    n=32;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&n,families);
    uint32_t family=0;
    while (family<n && !(families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) family++;
    CHECK(family<n);
    float priority=1.0f;
    VkDeviceQueueCreateInfo qi={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex=family,.queueCount=1,.pQueuePriorities=&priority};
    VkDeviceCreateInfo dc={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount=1,.pQueueCreateInfos=&qi};
    VkDevice dev;
    VK(vkCreateDevice(gpu,&dc,NULL,&dev));
    VkQueue queue;
    vkGetDeviceQueue(dev,family,0,&queue);
    VkImageCreateInfo ii={.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,.imageType=VK_IMAGE_TYPE_2D,
        .format=VK_FORMAT_R8G8B8A8_UNORM,.extent={W,H,1},.mipLevels=1,.arrayLayers=LAYERS,
        .samples=VK_SAMPLE_COUNT_1_BIT,.tiling=VK_IMAGE_TILING_OPTIMAL,
        .usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT};
    VkImage image;
    VK(vkCreateImage(dev,&ii,NULL,&image));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev,image,&req);
    VkDeviceMemory im=allocate(dev,gpu,req,0);
    VK(vkBindImageMemory(dev,image,im,0));
    VkBufferCreateInfo bi={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=6*READBACK,
        .usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VkBuffer buf;
    VK(vkCreateBuffer(dev,&bi,NULL,&buf));
    vkGetBufferMemoryRequirements(dev,buf,&req);
    VkDeviceMemory bm=allocate(dev,gpu,req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VK(vkBindBufferMemory(dev,buf,bm,0));
    void *mapped;
    VK(vkMapMemory(dev,bm,0,VK_WHOLE_SIZE,0,&mapped));
    uint8_t *data=mapped;
    memset(data,0xa5,6*READBACK);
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
        .dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.image=image,.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,LAYERS}};
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,NULL,0,NULL,1,&b);

    VkRenderPass load=make_pass(dev,0);
    VkRenderPass clear[3]={make_pass(dev,1),make_pass(dev,2),make_pass(dev,3)};
    VkImageView views[2];
    for (unsigned i=0; i<2; ++i) {
        VkImageViewCreateInfo vi={.sType=VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,.image=image,
            .viewType=VK_IMAGE_VIEW_TYPE_2D,.format=ii.format,.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,i,1}};
        VK(vkCreateImageView(dev,&vi,NULL,&views[i]));
    }
    VkFramebufferCreateInfo fi={.sType=VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,.renderPass=load,
        .attachmentCount=2,.pAttachments=views,.width=W,.height=H,.layers=1};
    VkFramebuffer fb;
    VK(vkCreateFramebuffer(dev,&fi,NULL,&fb));
    VkClearValue red={.color.float32={1,0,0,1}}, green={.color.float32={0,1,0,1}};
    const VkClearColorValue blue={.float32={0,0,1,1}};
    const VkClearRect full={.rect={{0,0},{W,H}},.layerCount=1};
    const VkClearRect part={.rect={{5,3},{11,7}},.layerCount=1};
    load_clear_scope scope={.samples=1,.layers=1,.mask=15,.w=W,.h=H,.width=W,.height=H};
    CHECK(load_clear_eligible(scope));
    for (unsigned run=0; run<6; ++run) {
        unsigned group=run/2, slot=group==2 ? 0 : group, use_load_clear=run%2;
        VkClearValue values[2];
        memset(values,0,sizeof(values));
        values[slot]=red;
        if (group==2) values[1]=green;
        // Initialize both layers each time so a missing clear cannot inherit red.
        vkCmdClearColorImage(cb,image,VK_IMAGE_LAYOUT_GENERAL,&blue,1,&b.subresourceRange);
        sync_memory(cb);
        VkRenderPassBeginInfo start={.sType=VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
            .renderPass=use_load_clear ? clear[group] : load,.framebuffer=fb,.renderArea=full.rect,
            .clearValueCount=use_load_clear ? (group==2 ? 2 : slot+1) : 0,.pClearValues=use_load_clear ? values : NULL};
        VkClearAttachment color={.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT,.colorAttachment=slot,.clearValue=red};
        vkCmdBeginRenderPass(cb,&start,VK_SUBPASS_CONTENTS_INLINE);
        if (!use_load_clear) {
            vkCmdClearAttachments(cb,1,&color,1,&full);
            if (group==2) {
                VkClearAttachment other={.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT,.colorAttachment=1,.clearValue=green};
                vkCmdClearAttachments(cb,1,&other,1,&full);
            }
        }
        vkCmdEndRenderPass(cb);
        sync_memory(cb);
        start.renderPass=load;
        start.clearValueCount=0;
        start.pClearValues=NULL;
        color.clearValue=green;
        vkCmdBeginRenderPass(cb,&start,VK_SUBPASS_CONTENTS_INLINE);
        vkCmdClearAttachments(cb,1,&color,1,&part);
        vkCmdEndRenderPass(cb);
        sync_memory(cb);
        VkBufferImageCopy read={.bufferOffset=run*READBACK,
            .imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,LAYERS},.imageExtent={W,H,1}};
        vkCmdCopyImageToBuffer(cb,image,VK_IMAGE_LAYOUT_GENERAL,buf,1,&read);
        sync_memory(cb);
    }
    VkMemoryBarrier host={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,NULL,0,NULL);
    VK(vkEndCommandBuffer(cb));
    VkSubmitInfo si={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cb};
    VK(vkQueueSubmit(queue,1,&si,VK_NULL_HANDLE));
    VK(vkQueueWaitIdle(queue));
    for (unsigned group=0; group<3; ++group) {
        const unsigned slot=group==2 ? 0 : group;
        const uint8_t *pair=data+2*group*READBACK;
        CHECK(!memcmp(pair,pair+READBACK,READBACK));
        for (unsigned layer=0; layer<2; ++layer) for (unsigned y=0; y<H; ++y) for (unsigned x=0; x<W; ++x) {
            const uint8_t *p=pair+4*((layer*H+y)*W+x);
            unsigned channel=layer!=slot ? (group==2 ? 1u : 2u) : (unsigned)(x>=5 && x<16 && y>=3 && y<10);
            for (unsigned c=0; c<4; ++c) CHECK(p[c]==((c==channel || c==3) ? 255 : 0));
        }
    }
    vkDestroyFramebuffer(dev,fb,NULL);
    for (unsigned i=0; i<2; ++i) vkDestroyImageView(dev,views[i],NULL);
    vkDestroyRenderPass(dev,load,NULL);
    for (unsigned slot=0; slot<3; ++slot) vkDestroyRenderPass(dev,clear[slot],NULL);
    test_ds(dev,gpu,queue,pool,buf,data);
    vkUnmapMemory(dev,bm);
    vkDestroyCommandPool(dev,pool,NULL);
    vkDestroyBuffer(dev,buf,NULL);
    vkDestroyImage(dev,image,NULL);
    vkFreeMemory(dev,bm,NULL);
    vkFreeMemory(dev,im,NULL);
    vkDestroyDevice(dev,NULL);
    vkDestroyInstance(instance,NULL);
    puts("PASS: Vulkan CLEAR matches explicit clear and preserves other colour/depth/stencil contents");
    return 0;
}
