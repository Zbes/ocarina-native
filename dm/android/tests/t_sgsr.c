// Compare both Android output routes on synthetic RGB9E5 (SGSR) and FP16 (RCAS and FXAA).
// The comparison is in the actual destination's unsigned floating-point codes.
#include <vulkan/vulkan.h>
#include "../up_dependency.h"
#include <stdio.h>
#include <stdint.h>
#include "../sgsr_patch.h"
#include "../sgsr_route.h"
#include <stdlib.h>
#include <assert.h>
#include <string.h>
#include <math.h>

#define CHECK(fn) do { VkResult rc=(fn); if (rc!=VK_SUCCESS) { \
    fprintf(stderr,"%s failed: %d\n",#fn,rc); exit(1); } } while(0)

static const uint32_t classic[] =
#include "classic.inc"
;
static const uint32_t direct[] =
#include "direct.inc"
;
static const uint32_t post[] =
#include "post.inc"
;
enum { SGSR, RCAS, FXAA };
static int chain,light;
static float unpack(unsigned code,int bits) {
    unsigned e=code>>bits, m=code&((1u<<bits)-1);
    return ldexpf((float)(m+(e ? (1u<<bits) : 0)),(int)(e ? e : 1)-15-bits);
}
#ifndef TEST_MODE
#define TEST_MODE SGSR
#endif
static const char *const names[]={"SGSR","RCAS","FXAA"};
static int can_blit, can_game_blit;
static VkPhysicalDevice phys;
static VkDevice dev;
static VkQueue queue;
static VkCommandBuffer cmd;
static VkPipelineLayout layout;
static VkPipeline pipes[4];
static VkSampler sampler;
static VkDescriptorSet sets[4];

typedef struct { VkImage img; VkImageView view; VkDeviceMemory mem; } image;
static VkDeviceMemory allocation(VkMemoryRequirements req,VkMemoryPropertyFlags flags) {
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(phys,&props);
    for (uint32_t i=0;i<props.memoryTypeCount;i++)
        if ((req.memoryTypeBits&(1u<<i)) && (props.memoryTypes[i].propertyFlags&flags)==flags) {
            VkMemoryAllocateInfo a={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                .allocationSize=req.size,.memoryTypeIndex=i};
            VkDeviceMemory mem;
            CHECK(vkAllocateMemory(dev,&a,NULL,&mem));
            return mem;
        }
    fprintf(stderr,"No compatible memory type\n"); exit(1);
}

static const VkImageSubresourceRange all={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
static image make_image(uint32_t w,uint32_t h,VkFormat fmt,VkImageUsageFlags usage) {
    image im={0};
    VkImageCreateInfo ci={.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,.imageType=VK_IMAGE_TYPE_2D,
        .format=fmt,.extent={w,h,1},.mipLevels=1,.arrayLayers=1,.samples=VK_SAMPLE_COUNT_1_BIT,
        .tiling=VK_IMAGE_TILING_OPTIMAL,.usage=usage|VK_IMAGE_USAGE_TRANSFER_DST_BIT};
    CHECK(vkCreateImage(dev,&ci,NULL,&im.img));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev,im.img,&req);
    im.mem=allocation(req,0);
    CHECK(vkBindImageMemory(dev,im.img,im.mem,0));
    if (usage&(VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_SAMPLED_BIT)) {
        VkImageViewCreateInfo vi={.sType=VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image=im.img,.viewType=VK_IMAGE_VIEW_TYPE_2D,.format=fmt,.subresourceRange=all};
        CHECK(vkCreateImageView(dev,&vi,NULL,&im.view));
    }
    VkImageMemoryBarrier b={.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout=VK_IMAGE_LAYOUT_GENERAL,.srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.image=im.img,.subresourceRange=all};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
        0,0,NULL,0,NULL,1,&b);
    return im;
}
static void release_image(image im) {
    if (im.view) vkDestroyImageView(dev,im.view,NULL);
    vkDestroyImage(dev,im.img,NULL);
    vkFreeMemory(dev,im.mem,NULL);
}
static void barrier(void) {
    VkMemoryBarrier b={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,.srcAccessMask=VK_ACCESS_MEMORY_WRITE_BIT,
        .dstAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
        0,1,&b,0,NULL,0,NULL);
}
static void dispatch(unsigned mode,image src,image dst,uint32_t w,uint32_t h,float sharp,uint32_t flags) {
    VkDescriptorImageInfo info[2]={{sampler,src.view,VK_IMAGE_LAYOUT_GENERAL},
        {VK_NULL_HANDLE,dst.view,VK_IMAGE_LAYOUT_GENERAL}};
    VkWriteDescriptorSet writes[2];
    for(unsigned i=0;i<2;i++) writes[i]=(VkWriteDescriptorSet){
        .sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=sets[mode],.dstBinding=i,
        .descriptorCount=1,.descriptorType=i?VK_DESCRIPTOR_TYPE_STORAGE_IMAGE:VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .pImageInfo=&info[i]};
    vkUpdateDescriptorSets(dev,2,writes,0,NULL);
    struct { uint32_t con[16],w,h; float sharp; uint32_t flags; } pc={.w=w,.h=h,.sharp=sharp,.flags=flags};
    _Static_assert(sizeof pc==80,"upscaler push constant layout");
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipes[mode]);
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&sets[mode],0,NULL);
    vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof pc,&pc);
    vkCmdDispatch(cmd,(w+7)/8,(h+7)/8,1);
}

// Exact FP16 encoding of the synthetic channel values (integer in 0..511) / 256.
static uint16_t half_channel(unsigned x) {
    if (!x) return 0;
    unsigned e=15;
    while (x<256) { x*=2; e--; }
    return (uint16_t)((e<<10)|((x-256)<<2));
}

static void scenario(int iw,int ih,int w,int h,int pattern,float sharp) {
    if (TEST_MODE!=SGSR) { iw=w; ih=h; }
    // Cover the bilinear upscaler's linear input as well as perceptual values.
    int game=TEST_MODE==FXAA && pattern==3;
    uint32_t flags=chain ? 0 : ((TEST_MODE==FXAA && pattern>=2)?3u:1u) | (light ? 4u : 0u);
    if (TEST_MODE==SGSR) flags |= sgsr_patch_flag(iw,ih,w,h);
    if (TEST_MODE==RCAS) sharp=pattern==2?0.0f:0.25f;
    // Single coherent buffer, non-overlapping upload and readback ranges.
    int n=w*h;
    VkBufferCreateInfo bi={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=(VkDeviceSize)n*20,
        .usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VkBuffer io;
    CHECK(vkCreateBuffer(dev,&bi,NULL,&io));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(dev,io,&req);
    VkDeviceMemory mem=allocation(req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    CHECK(vkBindBufferMemory(dev,io,mem,0));
    void *ptr=NULL;
    CHECK(vkMapMemory(dev,mem,0,VK_WHOLE_SIZE,0,&ptr));
    uint32_t *data=ptr;
    memset(data,0xff,(size_t)n*20);
    for (int y=0;y<ih;y++) for(int x=0;x<iw;x++) {
        // Exponent 16 means each mantissa unit is 1/256. Include >1 values.
        uint32_t r=64,g=128,b=384;
        if(pattern==1 || game) {
            r=(x*29+y*13)&511; g=((x/3+y/5)&1)?408:35; b=(y*43+x*7)&511;
        } else if(pattern==2) {
            r=x*511/(iw-1); g=y*511/(ih-1); b=(x^y)&31;
        }
        if (TEST_MODE==SGSR) data[y*iw+x]=r|(g<<9)|(b<<18)|(16u<<27);
        else if (game && can_game_blit) {
            // Linear B10G11R11 network output. Keep its exponent and the high
            // mantissa bits so the conversion to FP16 is exact.
            uint32_t rc=half_channel(r)>>4,gc=half_channel(g)>>4,bc=half_channel(b)>>5;
            data[y*iw+x]=rc|(gc<<11)|(bc<<22);
        } else {
            uint16_t rgba[4]={half_channel(r),half_channel(g),half_channel(b),0x3c00};
            memcpy(data+2*(y*iw+x),rgba,sizeof rgba);
        }
    }
    CHECK(vkResetCommandBuffer(cmd,0));
    VkCommandBufferBeginInfo start={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    CHECK(vkBeginCommandBuffer(cmd,&start));
    const VkFormat out=VK_FORMAT_B10G11R11_UFLOAT_PACK32;
    VkFormat input=TEST_MODE==SGSR?VK_FORMAT_E5B9G9R9_UFLOAT_PACK32:VK_FORMAT_R16G16B16A16_SFLOAT;
    image src=make_image(iw,ih,input,VK_IMAGE_USAGE_SAMPLED_BIT);
    image blitted={0};
    if (can_blit) blitted=make_image(w,h,out,VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    image temp=make_image(w,h,VK_FORMAT_R16G16B16A16_SFLOAT,VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_SAMPLED_BIT);
    image alt=make_image(w,h,out,VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_SAMPLED_BIT);
    image ref={0},compact={0};
    VkBufferImageCopy copy={.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},.imageExtent={iw,ih,1}};
    if (game && can_game_blit) {
        // Reuse the packed image as the original network output and the
        // destination of the final FXAA store, separated by the FP16 copy.
        vkCmdCopyBufferToImage(cmd,io,alt.img,VK_IMAGE_LAYOUT_GENERAL,1,&copy);
        barrier();
        VkImageBlit region={{VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},{{0,0,0},{w,h,1}},
                            {VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},{{0,0,0},{w,h,1}}};
        vkCmdBlitImage(cmd,alt.img,VK_IMAGE_LAYOUT_GENERAL,src.img,VK_IMAGE_LAYOUT_GENERAL,1,&region,VK_FILTER_NEAREST);
        barrier();
    } else vkCmdCopyBufferToImage(cmd,io,src.img,VK_IMAGE_LAYOUT_GENERAL,1,&copy);
    // Any invocation that fails to write leaves an impossible bright sentinel.
    VkClearColorValue sentinel={.float32={512,512,512,1}};
    vkCmdClearColorImage(cmd,temp.img,VK_IMAGE_LAYOUT_GENERAL,&sentinel,1,&all);
    vkCmdClearColorImage(cmd,alt.img,VK_IMAGE_LAYOUT_GENERAL,&sentinel,1,&all);
    if (chain) {
        // Same light FXAA after both intermediates, without a blit or extra square.
        ref=make_image(w,h,out,VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        compact=make_image(w,h,out,VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        vkCmdClearColorImage(cmd,ref.img,VK_IMAGE_LAYOUT_GENERAL,&sentinel,1,&all);
        vkCmdClearColorImage(cmd,compact.img,VK_IMAGE_LAYOUT_GENERAL,&sentinel,1,&all);
    }
    barrier();
    dispatch(0,src,temp,w,h,sharp,flags);
    dispatch(1,src,alt,w,h,sharp,flags);
    if (chain && getenv("UP_TEST_NARROW")) up_compute_dependency(cmd);
    else barrier();
    if (chain) {
        dispatch(2,temp,ref,w,h,0,5);
        dispatch(3,alt,compact,w,h,0,5);
        barrier();
    } else if (can_blit) {
        VkImageBlit region={{VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},{{0,0,0},{w,h,1}},
                            {VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},{{0,0,0},{w,h,1}}};
        vkCmdBlitImage(cmd,temp.img,VK_IMAGE_LAYOUT_GENERAL,blitted.img,VK_IMAGE_LAYOUT_GENERAL,1,&region,VK_FILTER_NEAREST);
        barrier();
    }
    copy.imageExtent=(VkExtent3D){w,h,1};
    // Leave room for eight bytes per reference pixel before the packed
    // result. Both offsets stay FP16 texel-aligned for odd pixel counts.
    copy.bufferOffset=(VkDeviceSize)n*16;
    vkCmdCopyImageToBuffer(cmd,chain?compact.img:alt.img,VK_IMAGE_LAYOUT_GENERAL,io,1,&copy);
    copy.bufferOffset=(VkDeviceSize)n*8;
    vkCmdCopyImageToBuffer(cmd,chain?ref.img:can_blit?blitted.img:temp.img,VK_IMAGE_LAYOUT_GENERAL,io,1,&copy);
    VkMemoryBarrier done={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&done,0,NULL,0,NULL);
    CHECK(vkEndCommandBuffer(cmd));
    VkSubmitInfo si={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd};
    CHECK(vkQueueSubmit(queue,1,&si,VK_NULL_HANDLE));
    CHECK(vkQueueWaitIdle(queue));
    const char *path=getenv("UP_TEST_DUMP");
    if (path) {
        FILE *dump=fopen(path,"ab");
        assert(dump);
        assert(fwrite(data+2*n,(chain||can_blit)?4:8,n,dump)==(size_t)n);
        assert(fwrite(data+4*n,4,n,dump)==(size_t)n);
        assert(!fclose(dump));
    }
    int changed=0,worst=0,errors=0,distinct=0;
    double err=0,signal=0;
    for(int i=0;i<n;i++) {
        uint32_t a=data[4*n+i], b=0;
        if (chain || can_blit) b=data[2*n+i];
        else {
            // Mesa can support typed stores without BLIT_DST. Truncate FP16
            // mantissas to the packed channel widths (same exponent bias).
            uint16_t half[4]; memcpy(half,data+2*n+2*i,sizeof half);
            for(int k=0;k<3;k++) if(!(half[k]&0x8000u)) b|=(uint32_t)(half[k]>>(k==2?5:4))<<(11*k);
        }
        changed+=a!=b;
        distinct+=a!=data[4*n];
        // On the flat input, (0.25,0.5,1.5)^2 has exact packed representations.
        const int flat[3]={11*64,13*64,16*32+4};
        for(int k=0;k<3;k++) {
            int bits=k==2?5:6, mask=(1<<(bits+5))-1;
            int u=(a>>(11*k))&mask,v=(b>>(11*k))&mask,delta=abs(u-v);
            if(delta>worst) worst=delta;
            if (chain) {
                double x=unpack(u,bits),y=unpack(v,bits);
                err+=fabs(x-y);
                signal+=y;
            }
            if((!chain && delta>1) || (u>>bits)>=18 || (v>>bits)>=18 ||
               (!pattern && (abs(u-flat[k])>1 || abs(v-flat[k])>1))) {
                if(errors++<4) fprintf(stderr,"Mismatch at (%d,%d), channel %d: %d vs %d\n",i%w,i/w,k,u,v);
            }
        }
    }
    printf("%s %dx%d to %dx%d ref=%s pattern=%d flags=%u sharp=%.2f changed=%d/%d max_ulp=%d bad=%d\n",
        names[TEST_MODE],iw,ih,w,h,can_blit?"blit":"fp16",pattern,flags,sharp,changed,n,worst,errors);
    if (chain) {
        // FXAA uses thresholds. Quantising the *input* can select another
        // edge direction, so compare aggregate error as well as flat areas.
        printf("GSR+light FXAA %dx%d mean abs error %.6f normalized %.4f\n",w,h,err/(3*n),err/(signal+1e-9));
        assert(err/(signal+1e-9)<0.05);
        release_image(ref); release_image(compact);
    }
    if (can_blit) release_image(blitted);
    assert(!errors && (!pattern || distinct>n/2));
    release_image(alt); release_image(temp); release_image(src);
    vkUnmapMemory(dev,mem); vkDestroyBuffer(dev,io,NULL); vkFreeMemory(dev,mem,NULL);
}
int main(void) {
    uint32_t g_qf; VkCommandPool pool;
    VkApplicationInfo app={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,.apiVersion=VK_API_VERSION_1_1};
    VkInstanceCreateInfo ci={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,.pApplicationInfo=&app};
    VkInstance inst;
    CHECK(vkCreateInstance(&ci,NULL,&inst));
    uint32_t count=1;
    VkResult r=vkEnumeratePhysicalDevices(inst,&count,&phys);
    assert((r==VK_SUCCESS || r==VK_INCOMPLETE) && count && phys);
    VkQueueFamilyProperties props[32]; count=32;
    vkGetPhysicalDeviceQueueFamilyProperties(phys,&count,props);
    for (g_qf=0;g_qf<count;g_qf++) if (props[g_qf].queueFlags&VK_QUEUE_COMPUTE_BIT) break;
    assert(g_qf<count);
    float priority=1;
    VkDeviceQueueCreateInfo q={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,.queueFamilyIndex=g_qf,.queueCount=1,.pQueuePriorities=&priority};
    VkDeviceCreateInfo d={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,.queueCreateInfoCount=1,.pQueueCreateInfos=&q};
    VkPhysicalDeviceFeatures f; vkGetPhysicalDeviceFeatures(phys,&f);
    // Exercise the typed store without requesting the aggregate guarantee.
    VkPhysicalDeviceFeatures enabled={.shaderStorageImageExtendedFormats=VK_FALSE,
        .shaderImageGatherExtended=f.shaderImageGatherExtended};
    d.pEnabledFeatures=&enabled;
    VkFormatProperties fmt;
    vkGetPhysicalDeviceFormatProperties(phys,VK_FORMAT_B10G11R11_UFLOAT_PACK32,&fmt);
    assert(fmt.optimalTilingFeatures&VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT);
    assert(sgsr_route_check(1,0,0,0,1,1,0,1,fmt.optimalTilingFeatures&VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT)==SGSR_STORE);
    assert(sgsr_route_check(1,0,1,1,1,1,0,1,1)==SGSR_STORE);
    assert(sgsr_route_check(1,0,1,0,1,1,0,1,1)==SGSR_SAFE);
    assert(sgsr_route_check(0,0,0,1,1,1,0,1,1)==SGSR_OFF);
    assert(sgsr_route_check(1,1,0,1,1,1,0,1,1)==SGSR_POST);
    assert(sgsr_route_check(1,0,0,1,2,1,0,1,1)==SGSR_ARRAY);
    assert(sgsr_route_check(1,0,0,1,1,0,0,1,1)==SGSR_USAGE);
    assert(sgsr_route_check(1,0,0,1,1,1,1,1,1)==SGSR_ALIAS);
    assert(sgsr_route_check(1,0,0,1,1,1,0,0,1)==SGSR_FILTER);
    assert(sgsr_route_check(1,0,0,1,1,1,0,1,0)==SGSR_FORMAT);
    assert(!strcmp(sgsr_route_name(SGSR_FORMAT), "packed_format"));
    VkFormatProperties tmpfmt;
    vkGetPhysicalDeviceFormatProperties(phys,VK_FORMAT_R16G16B16A16_SFLOAT,&tmpfmt);
    can_blit=(props[g_qf].queueFlags&VK_QUEUE_GRAPHICS_BIT) &&
             (fmt.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_DST_BIT) &&
             (tmpfmt.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_SRC_BIT);
    can_game_blit=(props[g_qf].queueFlags&VK_QUEUE_GRAPHICS_BIT) &&
                  (fmt.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_SRC_BIT) &&
                  (tmpfmt.optimalTilingFeatures&VK_FORMAT_FEATURE_BLIT_DST_BIT);
    CHECK(vkCreateDevice(phys,&d,NULL,&dev)); vkGetDeviceQueue(dev,g_qf,0,&queue);
    VkCommandPoolCreateInfo p={.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=g_qf,.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
    CHECK(vkCreateCommandPool(dev,&p,NULL,&pool));
    VkCommandBufferAllocateInfo cb={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,.commandPool=pool,.commandBufferCount=1,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY};
    CHECK(vkAllocateCommandBuffers(dev,&cb,&cmd));
    VkSamplerCreateInfo sc = {.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR, .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
                              .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    VkDescriptorSetLayoutBinding b[2] = {{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL}, {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL}};
    VkDescriptorSetLayoutCreateInfo dl = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2, .pBindings = b};
    VkPushConstantRange pr = {VK_SHADER_STAGE_COMPUTE_BIT, 0, 80};   // the upscalers' 80 bytes; the bilinear and movie resamplers read the first 8 (their size)
    VkDescriptorSetLayout dsl;
    CHECK(vkCreateSampler(dev,&sc,NULL,&sampler));
    CHECK(vkCreateDescriptorSetLayout(dev,&dl,NULL,&dsl));
    VkPipelineLayoutCreateInfo pl={.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount=1,.pSetLayouts=&dsl,.pushConstantRangeCount=1,.pPushConstantRanges=&pr};
    CHECK(vkCreatePipelineLayout(dev,&pl,NULL,&layout));
    VkDescriptorPoolSize limits[2]={{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,4},{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,4}};
    VkDescriptorPoolCreateInfo dpi={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets=4,.poolSizeCount=2,.pPoolSizes=limits};
    VkDescriptorPool dp;
    CHECK(vkCreateDescriptorPool(dev,&dpi,NULL,&dp));
    VkDescriptorSetLayout ls[]={dsl,dsl,dsl,dsl};
    VkDescriptorSetAllocateInfo ai={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool=dp,.descriptorSetCount=4,.pSetLayouts=ls};
    CHECK(vkAllocateDescriptorSets(dev,&ai,sets));
    for(int i=0;i<4;i++) {
        VkShaderModuleCreateInfo module={.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
            .codeSize=i>=2 ? sizeof post : i ? sizeof direct : sizeof classic,.pCode=i>=2 ? post : i ? direct : classic};
        VkShaderModule m;
        CHECK(vkCreateShaderModule(dev,&module,NULL,&m));
        VkComputePipelineCreateInfo pi={.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,.layout=layout,
            .stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                .stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=m,.pName="main"}};
        CHECK(vkCreateComputePipelines(dev,VK_NULL_HANDLE,1,&pi,NULL,&pipes[i]));
        vkDestroyShaderModule(dev,m,NULL);
    }
    if (TEST_MODE==SGSR) {
        if (sgsr_patch_flag(1280,720,1920,1080)!=8u || sgsr_patch_flag(1120,630,1920,1080)!=8u ||
            sgsr_patch_flag(96,60,128,80)!=8u || sgsr_patch_flag(97,60,128,80) ||
            sgsr_patch_flag(96,61,128,80) || sgsr_patch_flag(0,60,128,80)) return 1;
        scenario(1120,630,1920,1080,2,2.0f);
        scenario(96,60,128,80,1,2.0f);
        scenario(97,60,128,80,2,2.0f);
    }
    scenario(128,72,192,108,0,2.0f);
    scenario(128,80,192,120,1,2.0f);
    scenario(93,57,139,85,2,2.0f);
    scenario(93,57,139,85,1,2.2f);
    scenario(1280,720,1920,1080,1,2.4f);
    if (TEST_MODE==FXAA) {
        scenario(139,85,139,85,3,0);
        scenario(1920,1080,1920,1080,3,0);
    }
    if (TEST_MODE==FXAA || TEST_MODE==SGSR) {
        light=TEST_MODE==FXAA;
        chain=TEST_MODE==SGSR;
        scenario(128,72,192,108,0,1.6f);
        scenario(93,57,139,85,2,1.6f);
        scenario(127,73,128,81,1,1.6f);
        scenario(16,9,37,21,2,1.6f);
        scenario(1280,720,1920,1080,1,1.6f);
        if (light) {
            scenario(139,85,139,85,3,0);
            scenario(1920,1080,1920,1080,3,0);
            printf("PASS: game FXAA and light FXAA, packed source blit=%d, flags 3 and 7\n",can_game_blit);
        }
        if (chain) puts("PASS: 64 vs 32 bit GSR intermediate with light FXAA");
        if (light) puts("PASS: light FXAA via FP16 and direct outputs");
    }
    vkDestroyCommandPool(dev,pool,NULL);
    vkDestroyDescriptorPool(dev,dp,NULL);
    for(int i=0;i<4;i++) vkDestroyPipeline(dev,pipes[i],NULL);
    vkDestroyPipelineLayout(dev,layout,NULL);
    vkDestroyDescriptorSetLayout(dev,dsl,NULL);
    vkDestroySampler(dev,sampler,NULL);
    vkDestroyDevice(dev,NULL); vkDestroyInstance(inst,NULL);
    printf("PASS: direct %s packed output within 1 ULP, HDR, direction changes, odd sizes\n",names[TEST_MODE]);
    return 0;
}

