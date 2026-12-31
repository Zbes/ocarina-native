// The extra present is drawn from private history images. Never retain a
// game's VkImage after vkb_frame_unlock. Called by the window thread after
// its submit fence, or after the window has drained during destruction.
static const uint32_t fg_flow_code[] =
#include "shaders/fg_flow.comp.inc"
;
static const uint32_t fg_legacy_code[] =
#include "shaders/fg_legacy.comp.inc"
;
static const uint32_t fg_warp_code[] =
#include "shaders/fg_warp.comp.inc"
;
static const uint32_t fg_warp8_code[] =
#include "shaders/fg_warp8.comp.inc"
;
static const uint32_t fg_warp_plain_code[] =
#include "shaders/fg_warp_plain.comp.inc"
;
static const uint32_t fg_warp8_plain_code[] =
#include "shaders/fg_warp8_plain.comp.inc"
;

typedef struct {
    VkImage img;
    VkImageView view;
    VkDeviceMemory mem;
    int ready;
} fg_image;
typedef struct {
    uint32_t w, h;
    VkFormat fmt;
    int compact;
    fg_image history[2], mid;
    VkBuffer vectors;
    VkDeviceMemory memory;
    VkDescriptorPool pool;
    VkDescriptorSetLayout layout;
    VkDescriptorSet sets[2];
    VkPipelineLayout pl;
    VkPipeline flow, warp;
    VkSampler sampler;
    PFN_vkDestroySampler destroy_sampler;
    VkQueryPool times;
    PFN_vkDestroyQueryPool destroy_times;
    uint64_t time_mask;
    double tick_ms, flow_ms, warp_ms;
    unsigned pairs, time_pending, time_count;
    unsigned index;
    int valid, left, top, flip, tiled;
    uint32_t source_w, source_h;
} fg_gpu;
static fg_gpu fg;

static int fg_supported(VkFormat fmt, uint32_t w, uint32_t h) {
    // Bound both history images and the 8-byte linear midpoint,
    // including when a display is much bigger than the game's output.
    if (w < 32 || h < 32 || (uint64_t)w*h > 4096000 || w > 4096 || h > 4096) return 0;
    if (fmt == VK_FORMAT_R16G16B16A16_SFLOAT) return (uint64_t)w*h <= 2560000;
    return fmt == VK_FORMAT_A2B10G10R10_UNORM_PACK32 || fmt == VK_FORMAT_A2R10G10B10_UNORM_PACK32 ||
           fmt == VK_FORMAT_R8G8B8A8_UNORM || fmt == VK_FORMAT_B8G8R8A8_UNORM ||
           fmt == VK_FORMAT_R8G8B8A8_SRGB || fmt == VK_FORMAT_B8G8R8A8_SRGB ||
           fmt == VK_FORMAT_A8B8G8R8_UNORM_PACK32 || fmt == VK_FORMAT_A8B8G8R8_SRGB_PACK32;
}
static void fg_image_free(fg_image *a) {
    if (a->view) vkDestroyImageView(g_dev, a->view, NULL);
    if (a->img) vkDestroyImage(g_dev, a->img, NULL);
    if (a->mem) vkFreeMemory(g_dev, a->mem, NULL);
}
static void fg_gpu_down(void) {
    if (fg.times) fg.destroy_times(g_dev,fg.times,NULL);
    if (fg.pool) vkDestroyDescriptorPool(g_dev, fg.pool, NULL);
    if (fg.flow) vkDestroyPipeline(g_dev, fg.flow, NULL);
    if (fg.warp) vkDestroyPipeline(g_dev, fg.warp, NULL);
    if (fg.pl) vkDestroyPipelineLayout(g_dev, fg.pl, NULL);
    if (fg.layout) vkDestroyDescriptorSetLayout(g_dev, fg.layout, NULL);
    if (fg.sampler) fg.destroy_sampler(g_dev, fg.sampler, NULL);
    if (fg.vectors) vkDestroyBuffer(g_dev, fg.vectors, NULL);
    if (fg.memory) vkFreeMemory(g_dev, fg.memory, NULL);
    fg_image_free(&fg.history[0]);
    fg_image_free(&fg.history[1]);
    fg_image_free(&fg.mid);
    fg = (fg_gpu){0};
}
static int fg_memory(VkMemoryRequirements req, VkDeviceMemory *mem) {
    uint32_t i = vkb_mem_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (i == UINT32_MAX) return 0;
    VkMemoryAllocateInfo a = {.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize=req.size, .memoryTypeIndex=i};
    return vkAllocateMemory(g_dev, &a, NULL, mem) == VK_SUCCESS;
}
static const VkImageSubresourceRange fg_all = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
static int fg_make_image(fg_image *out, VkFormat fmt, int mid) {
    VkFormatProperties props;
    vkGetPhysicalDeviceFormatProperties(g_pd, fmt, &props);
    VkFormatFeatureFlags need = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
        (mid ? VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT : VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT);
    if ((props.optimalTilingFeatures & need) != need) return 0;
    VkImageCreateInfo ci = {.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType=VK_IMAGE_TYPE_2D, .format=fmt,
        .extent={fg.w, fg.h, 1}, .mipLevels=1, .arrayLayers=1, .samples=VK_SAMPLE_COUNT_1_BIT, .tiling=VK_IMAGE_TILING_OPTIMAL,
        .usage=VK_IMAGE_USAGE_TRANSFER_SRC_BIT | (mid ? VK_IMAGE_USAGE_STORAGE_BIT | (fg.compact ? VK_IMAGE_USAGE_SAMPLED_BIT : 0) :
            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT)};
    if (vkCreateImage(g_dev, &ci, NULL, &out->img) != VK_SUCCESS) return 0;
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(g_dev, out->img, &req);
    if (!fg_memory(req, &out->mem) || vkBindImageMemory(g_dev, out->img, out->mem, 0) != VK_SUCCESS) return 0;
    VkImageViewCreateInfo vi = {.sType=VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image=out->img, .viewType=VK_IMAGE_VIEW_TYPE_2D,
        .format=fmt, .subresourceRange=fg_all};
    return vkCreateImageView(g_dev, &vi, NULL, &out->view) == VK_SUCCESS;
}
static int fg_pipeline(const uint32_t *words, size_t bytes, VkPipeline *p) {
    VkShaderModuleCreateInfo ci = {.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize=bytes, .pCode=words};
    VkShaderModule mod;
    if (vkCreateShaderModule(g_dev, &ci, NULL, &mod) != VK_SUCCESS) return 0;
    VkComputePipelineCreateInfo c = {.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .layout=fg.pl,
        .stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage=VK_SHADER_STAGE_COMPUTE_BIT, .module=mod, .pName="main"}};
    VkResult r = vkCreateComputePipelines(g_dev, VK_NULL_HANDLE, 1, &c, NULL, p);
    vkDestroyShaderModule(g_dev, mod, NULL);
    return r == VK_SUCCESS;
}
static int fg_setup_format(VkFormat fmt, uint32_t w, uint32_t h, int compact) {
    if (!fg_supported(fmt,w,h)) return 0;
    uint32_t n = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(g_pd, &n, NULL);
    VkQueueFamilyProperties queues[32];
    if (g_qf >= n || g_qf >= 32) return 0;
    if (n > 32) n=32;
    vkGetPhysicalDeviceQueueFamilyProperties(g_pd, &n, queues);
    if (!(queues[g_qf].queueFlags & VK_QUEUE_COMPUTE_BIT)) return 0;
    fg.w=w; fg.h=h; fg.fmt=fmt; fg.compact=compact;
    fg.destroy_sampler = (PFN_vkDestroySampler)vkGetDeviceProcAddr(g_dev, "vkDestroySampler");
    if (!fg.destroy_sampler) return 0;
    VkSamplerCreateInfo sc = {.sType=VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter=VK_FILTER_LINEAR, .minFilter=VK_FILTER_LINEAR,
        .addressModeU=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    if (vkCreateSampler(g_dev,&sc,NULL,&fg.sampler) != VK_SUCCESS) return 0;
    if (!fg_make_image(&fg.history[0],fmt,0) || !fg_make_image(&fg.history[1],fmt,0) ||
        !fg_make_image(&fg.mid,compact ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_R16G16B16A16_SFLOAT,1)) return 0;
    VkBufferCreateInfo bc = {.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
        .size=((w+15)/16)*((h+15)/16)*16};
    if (vkCreateBuffer(g_dev,&bc,NULL,&fg.vectors) != VK_SUCCESS) return 0;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(g_dev,fg.vectors,&req);
    if (!fg_memory(req,&fg.memory) || vkBindBufferMemory(g_dev,fg.vectors,fg.memory,0) != VK_SUCCESS) return 0;

    const VkDescriptorType texture=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    VkDescriptorSetLayoutBinding b[4] = {
        {0,texture,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL}, {1,texture,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL},
        {2,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL},
        {3,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL}
    };
    VkDescriptorSetLayoutCreateInfo lc = {.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount=4, .pBindings=b};
    if (vkCreateDescriptorSetLayout(g_dev,&lc,NULL,&fg.layout) != VK_SUCCESS) return 0;
    VkPipelineLayoutCreateInfo pl = {.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount=1, .pSetLayouts=&fg.layout};
    if (vkCreatePipelineLayout(g_dev,&pl,NULL,&fg.pl) != VK_SUCCESS) return 0;
    const char *shared = getenv("DM_VK_FG_SHARED");
    int cached = (!shared || strcmp(shared,"0")) && fg_pipeline(fg_flow_code,sizeof fg_flow_code,&fg.flow);
    if (!cached && !fg_pipeline(fg_legacy_code,sizeof fg_legacy_code,&fg.flow)) return 0;
    const char *tile = getenv("DM_VK_FG_TILE");
    int tiled = (!tile || strcmp(tile,"0")) && fg_pipeline(
        compact ? fg_warp8_code : fg_warp_code, compact ? sizeof fg_warp8_code : sizeof fg_warp_code, &fg.warp);
    if (!tiled && !fg_pipeline(compact ? fg_warp8_plain_code : fg_warp_plain_code,
        compact ? sizeof fg_warp8_plain_code : sizeof fg_warp_plain_code, &fg.warp)) return 0;
#ifdef __ANDROID__
    LOG("[fg] shared_grid=%d warp_tile=%d",cached,tiled);
#endif
    fg.tiled = tiled;
    VkDescriptorPoolSize sizes[] = {{texture,4},{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2},{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,2}};
    VkDescriptorPoolCreateInfo dp = {.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .poolSizeCount=3, .pPoolSizes=sizes, .maxSets=2};
    if (vkCreateDescriptorPool(g_dev,&dp,NULL,&fg.pool) != VK_SUCCESS) return 0;
    VkDescriptorSetLayout ls[] = {fg.layout,fg.layout};
    VkDescriptorSetAllocateInfo ds = {.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool=fg.pool, .descriptorSetCount=2, .pSetLayouts=ls};
    if (vkAllocateDescriptorSets(g_dev,&ds,fg.sets) != VK_SUCCESS) return 0;
    for (unsigned i=0;i<2;i++) {
        VkDescriptorBufferInfo buffer = {fg.vectors,0,bc.size};
        VkDescriptorImageInfo img[] = {
            {fg.sampler,fg.history[1-i].view,VK_IMAGE_LAYOUT_GENERAL}, {fg.sampler,fg.history[i].view,VK_IMAGE_LAYOUT_GENERAL},
            {0}, {VK_NULL_HANDLE,fg.mid.view,VK_IMAGE_LAYOUT_GENERAL}
        };
        VkWriteDescriptorSet wr[4];
        for (unsigned j=0;j<4;j++) {
            wr[j] = (VkWriteDescriptorSet){.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet=fg.sets[i], .dstBinding=j,
                .descriptorCount=1, .descriptorType=b[j].descriptorType, .pImageInfo=&img[j], .pBufferInfo=&buffer};
        }
        vkUpdateDescriptorSets(g_dev,4,wr,0,NULL);
    }
    // Optional sparse diagnostics only. Lack of timestamps, entry points
    // or query memory must not interfere with the generation path.
    unsigned bits=queues[g_qf].timestampValidBits;
    const char *timing=getenv("DM_VK_FG_TIMING");
    if (bits && bits<=64 && (!timing || strcmp(timing,"0"))) {
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(g_pd,&props);
        fg.destroy_times=(PFN_vkDestroyQueryPool)vkGetDeviceProcAddr(g_dev,"vkDestroyQueryPool");
        VkQueryPoolCreateInfo info={.sType=VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
            .queryType=VK_QUERY_TYPE_TIMESTAMP,.queryCount=3};
        if (fg.destroy_times && props.limits.timestampComputeAndGraphics && props.limits.timestampPeriod>0 &&
            vkCreateQueryPool(g_dev,&info,NULL,&fg.times)==VK_SUCCESS) {
            fg.time_mask=UINT64_MAX>>(64-bits);
            fg.tick_ms=props.limits.timestampPeriod*1e-6;
        } else fg.times=VK_NULL_HANDLE;
    }
    return 1;
}

// The window thread calls this after the existing g_cb fence (not just
// the prefix copy), before reuse. No new host wait or queue submission.
static inline void fg_collect_times(void) {
    if (!fg.time_pending) return;
    fg.time_pending=0;
    uint64_t t[3];
    if (vkGetQueryPoolResults(g_dev,fg.times,0,3,sizeof t,t,sizeof t[0],
                              VK_QUERY_RESULT_64_BIT)!=VK_SUCCESS) return;
    fg.flow_ms+=((t[1]-t[0])&fg.time_mask)*fg.tick_ms;
    fg.warp_ms+=((t[2]-t[1])&fg.time_mask)*fg.tick_ms;
    ++fg.time_count;
}

// Match the generated frame to linear RGBA8 inputs. Keep sRGB, HDR
// and other formats on the float path, also used if setup fails.
static int fg_setup(VkFormat fmt, uint32_t w, uint32_t h) {
    if (fmt == VK_FORMAT_R8G8B8A8_UNORM) {
        if (fg_setup_format(fmt,w,h,1)) return 1;
        fg_gpu_down();
    }
    return fg_setup_format(fmt,w,h,0);
}
static void fg_barrier_on(VkCommandBuffer cb, fg_image *a, VkPipelineStageFlags dst, VkAccessFlags access) {
    VkImageMemoryBarrier b = {.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask=a->ready ? VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT : 0, .dstAccessMask=access,
        .oldLayout=a->ready ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED, .newLayout=VK_IMAGE_LAYOUT_GENERAL,
        .srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,
        .image=a->img, .subresourceRange=fg_all};
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,dst,0,0,NULL,0,NULL,1,&b);
    a->ready=1;
}
static void fg_barrier(fg_image *a,VkPipelineStageFlags dst,VkAccessFlags access) {
    fg_barrier_on(g_cb,a,dst,access);
}

// Optional prefix submit on the same queue. The game's image is only
// referenced here. The second submission reads private images exclusively.
static VkCommandBuffer fg_prefix;
static int fg_split;
static void fg_capture(VkCommandBuffer cb, VkImage src, fg_image *current) {
    VkMemoryBarrier mb={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask=VK_ACCESS_MEMORY_WRITE_BIT,.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT};
    vkCmdPipelineBarrier(cb,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,1,&mb,0,NULL,0,NULL);
    fg_barrier_on(cb,current,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);
    VkImageSubresourceLayers layer={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
    VkImageCopy copy={.srcSubresource=layer, .srcOffset={fg.left,fg.top,0},
        .dstSubresource=layer, .extent={fg.w,fg.h,1}};
    vkCmdCopyImage(cb,src,VK_IMAGE_LAYOUT_GENERAL,current->img,VK_IMAGE_LAYOUT_GENERAL,1,&copy);
}
static int fg_capture_prefix(VkImage src,fg_image *current) {
    if (!fg_prefix || !fg.valid) return 0;
    VkCommandBufferBeginInfo bi={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    if (vkResetCommandBuffer(fg_prefix,0)!=VK_SUCCESS || vkBeginCommandBuffer(fg_prefix,&bi)!=VK_SUCCESS) return 0;
    int ready=current->ready;
    fg_capture(fg_prefix,src,current);
    if (vkEndCommandBuffer(fg_prefix)==VK_SUCCESS) return 1;
    current->ready=ready;
    return 0;
}
// The source rectangle passed to vkCmdBlitImage is in image coordinates,
// even for bottom-up pictures. Never turn an invalid crop into a GPU copy.
static int fg_visible(uint32_t w, uint32_t h, const int crop[4]) {
    return crop[0]>=0 && crop[1]>=0 && crop[2]>0 && crop[3]>0 &&
           (int64_t)crop[0]+crop[2]<=w && (int64_t)crop[1]+crop[3]<=h;
}
// Keep only visible pixels in history. A seed frame still comes from the
// original image with its original offset. Once a pair is ready both the
// midpoint and the queued real frame are local to the copied rectangle.
static int fg_record(VkImage src, uint32_t w, uint32_t h, int crop[4], int flip) {
    if (!fg_visible(w,h,crop) || (uint32_t)crop[2]!=fg.w || (uint32_t)crop[3]!=fg.h) {
        fg.valid=0;
        return 0;
    }
    if (fg.left!=crop[0] || fg.top!=crop[1] || fg.flip!=flip || fg.source_w!=w || fg.source_h!=h) {
        fg.valid=0;
        fg.left=crop[0]; fg.top=crop[1]; fg.flip=flip;
        fg.source_w=w; fg.source_h=h;
    }
    unsigned i = fg.index ^= 1u;
    fg_image *current=&fg.history[i];
    fg_split=fg_capture_prefix(src,current);
    if (!fg_split) fg_capture(g_cb,src,current);
    fg_barrier(current,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT|VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_TRANSFER_READ_BIT);
    if (!fg.valid) { fg.valid=1; return 0; }
    crop[0]=crop[1]=0;   // flip is applied once at presentation, as for a seed
    fg_barrier(&fg.mid,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_ACCESS_SHADER_WRITE_BIT);
    // One sample per 16 generated pictures, in the same command buffer as
    // both dispatches. Warp includes the flow-to-warp memory dependency.
    int timing=fg.times && !fg.time_pending && !(fg.pairs++ & 15u);
    if (timing) {
        vkCmdResetQueryPool(g_cb,fg.times,0,3);
        vkCmdWriteTimestamp(g_cb,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,fg.times,0);
    }
    vkCmdBindPipeline(g_cb,VK_PIPELINE_BIND_POINT_COMPUTE,fg.flow);
    vkCmdBindDescriptorSets(g_cb,VK_PIPELINE_BIND_POINT_COMPUTE,fg.pl,0,1,&fg.sets[i],0,NULL);
    vkCmdDispatch(g_cb,(fg.w+15)/16,(fg.h+15)/16,1);
    if (timing) vkCmdWriteTimestamp(g_cb,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,fg.times,1);
    VkMemoryBarrier flow={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT,.dstAccessMask=VK_ACCESS_SHADER_READ_BIT};
    vkCmdPipelineBarrier(g_cb,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&flow,0,NULL,0,NULL);
    vkCmdBindPipeline(g_cb,VK_PIPELINE_BIND_POINT_COMPUTE,fg.warp);
    vkCmdDispatch(g_cb,(fg.w+7)/8,(fg.h+7)/8,1);
    if (timing) {
        vkCmdWriteTimestamp(g_cb,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,fg.times,2);
        fg.time_pending=1;
    }
    fg_barrier(&fg.mid,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_READ_BIT);
    return 1;
}
