// Compare the window's filtered blit with the fused graphics path offscreen.
// Real fullscreen vertex and compose shaders, no Android surface or game.
#include <vulkan/vulkan.h>
#include <assert.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>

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
#define LOG(...) printf(__VA_ARGS__)
#define OK(call) do { VkResult result=(call); if (result!=VK_SUCCESS) { fprintf(stderr,"%s failed (%d)\n",#call,result); abort(); } } while(0)
enum { SW=53, SH=37, W=107, H=75, SRC=SW*SH*4, DST=W*H*4 };
static VkFormat g_fmt=VK_FORMAT_R8G8B8A8_UNORM;
static VkExtent2D g_ext2={W,H};
static const uint32_t k_hud_vs[] =
#include "shaders/hud.vert.inc"
;
#include "gfx_vk_compose.inc"

static const VkImageSubresourceRange color={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
typedef struct { VkImage img; VkImageView view; VkDeviceMemory mem; } surface;

static VkDeviceMemory allocate(VkMemoryRequirements r,VkMemoryPropertyFlags flags) {
    VkMemoryAllocateInfo a={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize=r.size,.memoryTypeIndex=vkb_mem_type(r.memoryTypeBits,flags)};
    assert(a.memoryTypeIndex!=UINT32_MAX);
    VkDeviceMemory mem;
    OK(vkAllocateMemory(g_dev,&a,NULL,&mem));
    return mem;
}

static surface make_surface(unsigned w,unsigned h,VkImageUsageFlags usage) {
    surface s;
    VkImageCreateInfo info={.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,.imageType=VK_IMAGE_TYPE_2D,.format=g_fmt,
        .extent={w,h,1},.mipLevels=1,.arrayLayers=1,.samples=VK_SAMPLE_COUNT_1_BIT,
        .usage=usage|VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
    OK(vkCreateImage(g_dev,&info,NULL,&s.img));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(g_dev,s.img,&req);
    s.mem=allocate(req,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    OK(vkBindImageMemory(g_dev,s.img,s.mem,0));
    VkImageViewCreateInfo view={.sType=VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,.image=s.img,
        .viewType=VK_IMAGE_VIEW_TYPE_2D,.format=g_fmt,.subresourceRange=color};
    OK(vkCreateImageView(g_dev,&view,NULL,&s.view));
    return s;
}

static void release_surface(surface s) {
    vkDestroyImageView(g_dev,s.view,NULL);
    vkDestroyImage(g_dev,s.img,NULL);
    vkFreeMemory(g_dev,s.mem,NULL);
}

static void transition(surface s,VkImageLayout before,VkImageLayout after) {
    VkAccessFlags rw=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT;
    VkImageMemoryBarrier b={.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,.srcAccessMask=before?rw:0,
        .dstAccessMask=rw,.oldLayout=before,.newLayout=after,.image=s.img,.subresourceRange=color,
        .srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED};
    vkCmdPipelineBarrier(g_cb,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,0,NULL,0,NULL,1,&b);
}

// Give compose_create the same starting state as hud_blend_ready. The
// attachment stays in color layout so it can be copied back offscreen.
static void setup_compose(void) {
    VkAttachmentDescription at={.format=g_fmt,.samples=VK_SAMPLE_COUNT_1_BIT,.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD,
        .storeOp=VK_ATTACHMENT_STORE_OP_STORE,.initialLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .finalLayout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference ar={0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sp={.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS,.colorAttachmentCount=1,.pColorAttachments=&ar};
    VkRenderPassCreateInfo rp={.sType=VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,.attachmentCount=1,.pAttachments=&at,
        .subpassCount=1,.pSubpasses=&sp};
    VkShaderModule vs;
    VkShaderModuleCreateInfo mv={.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,.codeSize=sizeof k_hud_vs,.pCode=k_hud_vs};
    OK(vkCreateShaderModule(g_dev,&mv,NULL,&vs));
    VkPipelineShaderStageCreateInfo st[2]={
        {.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_VERTEX_BIT,.module=vs,.pName="main"},
        {.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,.stage=VK_SHADER_STAGE_FRAGMENT_BIT,.pName="main"}};
    VkPipelineVertexInputStateCreateInfo vi={.sType=VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia={.sType=VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkPipelineViewportStateCreateInfo vp={.sType=VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,.viewportCount=1,.scissorCount=1};
    VkPipelineRasterizationStateCreateInfo rs={.sType=VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,.lineWidth=1};
    VkPipelineMultisampleStateCreateInfo ms={.sType=VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT};
    VkPipelineColorBlendAttachmentState ba={.blendEnable=VK_TRUE,.srcColorBlendFactor=VK_BLEND_FACTOR_ONE,
        .dstColorBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE,
        .colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT|VK_COLOR_COMPONENT_B_BIT};
    VkPipelineColorBlendStateCreateInfo cb={.sType=VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,.attachmentCount=1,.pAttachments=&ba};
    VkDynamicState dy[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo ds={.sType=VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,.dynamicStateCount=2,.pDynamicStates=dy};
    VkGraphicsPipelineCreateInfo gp={.sType=VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,.stageCount=2,.pStages=st,
        .pVertexInputState=&vi,.pInputAssemblyState=&ia,.pViewportState=&vp,.pRasterizationState=&rs,
        .pMultisampleState=&ms,.pColorBlendState=&cb,.pDynamicState=&ds};
    assert(compose_create(rp,gp) && g_mix.pipe && g_mix.rp);
    vkDestroyShaderModule(g_dev,vs,NULL);
}

static void check(VkRect2D area,int flip,const uint8_t *ref,const uint8_t *draw) {
    int dx=area.offset.x,dy=area.offset.y,dw=(int)area.extent.width,dh=(int)area.extent.height;
    int maxdiff=0;
    for (int y=0;y<H;y++) for (int x=0;x<W;x++) for (int k=0;k<4;k++) {
        int i=4*(y*W+x)+k,delta=abs(ref[i]-draw[i]);
        int bar=x<dx || x>=dx+dw || y<dy || y>=dy+dh;
        if (bar ? draw[i]!=(k==3?255:0) : delta>1) {
            fprintf(stderr,"area %d,%d %dx%d flip=%d at %d,%d channel %d: blit=%d draw=%d\n",
                    dx,dy,dw,dh,flip,x,y,k,ref[i],draw[i]);
            abort();
        }
        if (delta>maxdiff) maxdiff=delta;
    }
    printf("compose %dx%d at %d,%d flip=%d max difference %d\n",dw,dh,dx,dy,flip,maxdiff);
}

int main(void) {
    VkApplicationInfo app={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,.apiVersion=VK_API_VERSION_1_1};
    VkInstanceCreateInfo ci={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,.pApplicationInfo=&app};
    VkInstance inst;
    OK(vkCreateInstance(&ci,NULL,&inst));
    uint32_t count=1;
    VkResult r=vkEnumeratePhysicalDevices(inst,&count,&g_pd);
    assert((r==VK_SUCCESS || r==VK_INCOMPLETE) && count && g_pd);
    VkQueueFamilyProperties props[32]; count=32;
    vkGetPhysicalDeviceQueueFamilyProperties(g_pd,&count,props);
    for (g_qf=0;g_qf<count;g_qf++) if ((props[g_qf].queueFlags&(VK_QUEUE_GRAPHICS_BIT|VK_QUEUE_COMPUTE_BIT))==(VK_QUEUE_GRAPHICS_BIT|VK_QUEUE_COMPUTE_BIT)) break;
    assert(g_qf<count);
    float priority=1;
    VkDeviceQueueCreateInfo q={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,.queueFamilyIndex=g_qf,.queueCount=1,.pQueuePriorities=&priority};
    VkDeviceCreateInfo d={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,.queueCreateInfoCount=1,.pQueueCreateInfos=&q};
    OK(vkCreateDevice(g_pd,&d,NULL,&g_dev)); vkGetDeviceQueue(g_dev,g_qf,0,&queue);
    VkCommandPoolCreateInfo p={.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=g_qf,.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
    OK(vkCreateCommandPool(g_dev,&p,NULL,&pool));
    VkCommandBufferAllocateInfo cb={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,.commandPool=pool,.commandBufferCount=1,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY};
    OK(vkAllocateCommandBuffers(g_dev,&cb,&g_cb));

    setup_compose();
    surface src=make_surface(SW,SH,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_STORAGE_BIT);
    surface dst=make_surface(W,H,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
    VkSampler sampler;
    VkSamplerCreateInfo sc={.sType=VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,.magFilter=VK_FILTER_LINEAR,.minFilter=VK_FILTER_LINEAR,
        .addressModeU=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,.addressModeV=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    OK(vkCreateSampler(g_dev,&sc,NULL,&sampler));
    VkFramebuffer fb;
    VkFramebufferCreateInfo fi={.sType=VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,.renderPass=g_mix.rp,
        .attachmentCount=1,.pAttachments=&dst.view,.width=W,.height=H,.layers=1};
    OK(vkCreateFramebuffer(g_dev,&fi,NULL,&fb));

    VkBuffer io;
    VkBufferCreateInfo bi={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=SRC+2*DST,
        .usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    OK(vkCreateBuffer(g_dev,&bi,NULL,&io));
    VkMemoryRequirements req; vkGetBufferMemoryRequirements(g_dev,io,&req);
    VkDeviceMemory mem=allocate(req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    OK(vkBindBufferMemory(g_dev,io,mem,0));
    void *mapped;
    OK(vkMapMemory(g_dev,mem,0,VK_WHOLE_SIZE,0,&mapped));
    uint8_t *data=mapped;
    // Asymmetric gradients, sharp edges and varying alpha catch flips,
    // filtering errors and an accidental inheritance of the HUD blend.
    for (int y=0;y<SH;y++) for (int x=0;x<SW;x++) {
        uint8_t *v=data+4*(SW*y+x);
        v[0]=10+4*x; v[1]=12+6*y; v[2]=((x/6+y/5)&1)?170:48; v[3]=45+x+2*y;
    }
    const VkRect2D cases[]={{{0,0},{W,H}},{{0,9},{W,56}},{{13,0},{80,H}},
                           {{27,19},{SW,SH}},{{35,26},{37,23}}};
    VkImageSubresourceLayers layer={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
    for (size_t i=0;i<sizeof cases/sizeof cases[0];i++) for (int flip=0;flip<2;flip++) {
        VkRect2D area=cases[i];
        int x=area.offset.x,y=area.offset.y;
        OK(vkResetCommandBuffer(g_cb,0));
        VkCommandBufferBeginInfo start={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        OK(vkBeginCommandBuffer(g_cb,&start));
        VkBufferImageCopy upload={.imageSubresource=layer,.imageExtent={SW,SH,1}};
        transition(src,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdCopyBufferToImage(g_cb,io,src.img,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&upload);
        transition(src,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_GENERAL);

        // First render the old presentation path into the destination.
        VkClearValue black={.color={{0,0,0,1}}};
        transition(dst,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdClearColorImage(g_cb,dst.img,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,&black.color,1,&color);
        transition(dst,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageBlit bl={.srcSubresource=layer,.srcOffsets={{0,flip?SH:0,0},{SW,flip?0:SH,1}},
            .dstSubresource=layer,.dstOffsets={{x,y,0},{x+(int)area.extent.width,y+(int)area.extent.height,1}}};
        vkCmdBlitImage(g_cb,src.img,VK_IMAGE_LAYOUT_GENERAL,dst.img,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&bl,VK_FILTER_LINEAR);
        transition(dst,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy read={.bufferOffset=SRC,.imageSubresource=layer,.imageExtent={W,H,1}};
        vkCmdCopyImageToBuffer(g_cb,dst.img,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,io,1,&read);

        // Poison the attachment so a missing draw cannot pass by reusing the blit.
        VkClearColorValue poison={{1,0,1,0}};
        transition(dst,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdClearColorImage(g_cb,dst.img,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,&poison,1,&color);
        transition(dst,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        compose_source(src.view,sampler);
        VkRenderPassBeginInfo begin={.sType=VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,.renderPass=g_mix.rp,
            .framebuffer=fb,.renderArea={{0,0},g_ext2},.clearValueCount=1,.pClearValues=&black};
        vkCmdBeginRenderPass(g_cb,&begin,VK_SUBPASS_CONTENTS_INLINE);
        compose_draw(area,flip);
        vkCmdEndRenderPass(g_cb);
        transition(dst,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        read.bufferOffset+=DST;
        vkCmdCopyImageToBuffer(g_cb,dst.img,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,io,1,&read);
        VkMemoryBarrier host={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(g_cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&host,0,NULL,0,NULL);
        OK(vkEndCommandBuffer(g_cb));
        VkSubmitInfo si={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&g_cb};
        OK(vkQueueSubmit(queue,1,&si,VK_NULL_HANDLE));
        OK(vkQueueWaitIdle(queue));
        check(area,flip,data+SRC,data+SRC+DST);
    }
    vkUnmapMemory(g_dev,mem);
    vkDestroyBuffer(g_dev,io,NULL);
    vkFreeMemory(g_dev,mem,NULL);
    vkDestroyFramebuffer(g_dev,fb,NULL);
    compose_down();
    vkDestroySampler(g_dev,sampler,NULL);
    release_surface(src); release_surface(dst);
    vkDestroyCommandPool(g_dev,pool,NULL);
    vkDestroyDevice(g_dev,NULL);
    vkDestroyInstance(inst,NULL);
    return 0;
}
