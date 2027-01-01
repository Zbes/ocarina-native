// Linux/lavapipe. Keep the first mip out of a sampled array view until
// all of its layers have arrived, even when multiple slices are required.
#include <stdio.h>
#include <string.h>
#include <vulkan/vulkan.h>
#include "../mip_stream.h"
#include "../lab_gpu_vk.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s failed\n",__LINE__,#x); exit(1); } } while (0)
#define VK(x) CHECK((x)==VK_SUCCESS)
enum { SIDE=1024, LEVELS=4, LAYERS=5, OUTPUT=4096 };

static VkDeviceMemory allocate(VkDevice dev, VkPhysicalDevice gpu, VkMemoryRequirements req,
                               VkMemoryPropertyFlags flags) {
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(gpu,&props);
    uint32_t i=0;
    for (;i<props.memoryTypeCount;++i)
        if ((req.memoryTypeBits&(1u<<i)) && (props.memoryTypes[i].propertyFlags&flags)==flags) break;
    CHECK(i<props.memoryTypeCount);
    VkMemoryAllocateInfo ai={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize=req.size,.memoryTypeIndex=i};
    VkDeviceMemory m;
    VK(vkAllocateMemory(dev,&ai,NULL,&m));
    return m;
}

// Run the production row-copy commands on an odd-width R16 array. Every
// slice gets its own aligned staging offset. Read back the entire image.
static void lab_roundtrip(VkDevice dev,VkPhysicalDevice gpu,VkQueue queue,VkCommandBuffer cmd) {
    enum { W=1775, H=1175, N=8 };
    const size_t pitch=W*2, stride=pitch*H, bytes=N*stride;
    const size_t read_offset=(bytes+65535)&~(size_t)65535;
    VkImageCreateInfo ii={.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType=VK_IMAGE_TYPE_2D,.format=VK_FORMAT_R16_UNORM,.extent={W,H,1},
        .mipLevels=1,.arrayLayers=N,.samples=VK_SAMPLE_COUNT_1_BIT,
        .usage=VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT};
    VkImage img;
    VK(vkCreateImage(dev,&ii,NULL,&img));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev,img,&req);
    VkDeviceMemory im=allocate(dev,gpu,req,0);
    VK(vkBindImageMemory(dev,img,im,0));
    VkBufferCreateInfo bi={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size=read_offset+bytes,.usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VkBuffer buf;
    VK(vkCreateBuffer(dev,&bi,NULL,&buf));
    vkGetBufferMemoryRequirements(dev,buf,&req);
    VkDeviceMemory bm=allocate(dev,gpu,req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VK(vkBindBufferMemory(dev,buf,bm,0));
    void *ptr;
    VK(vkMapMemory(dev,bm,0,VK_WHOLE_SIZE,0,&ptr));
    uint8_t *data=ptr;
    VK(vkResetCommandBuffer(cmd,0));
    VkCommandBufferBeginInfo begin={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(cmd,&begin));
    VkImageMemoryBarrier b={.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,
        .image=img,.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,N},
        .oldLayout=VK_IMAGE_LAYOUT_UNDEFINED,.newLayout=VK_IMAGE_LAYOUT_GENERAL,
        .dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0,0,NULL,0,NULL,1,&b);
    size_t cursor=0,off=0;
    lab_gpu_rows r;
    while (lab_gpu_next(cursor,bytes,stride,pitch,&r)) {
        off=(off+63)&~(size_t)63;
        CHECK(off+r.bytes<=read_offset);
        for (size_t j=0;j<r.bytes;++j)
            data[off+j]=(uint8_t)((cursor+j)^((cursor+j)>>15)^((cursor+j)>>22));
        lab_gpu_record(cmd,buf,off,img,W,r);
        cursor+=r.bytes;
        off+=r.bytes;
    }
    CHECK(cursor==bytes);
    b.oldLayout=VK_IMAGE_LAYOUT_GENERAL;
    b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    b.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0,0,NULL,0,NULL,1,&b);
    VkBufferImageCopy read={.bufferOffset=read_offset,.imageExtent={W,H,1},
        .imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,N}};
    vkCmdCopyImageToBuffer(cmd,img,VK_IMAGE_LAYOUT_GENERAL,buf,1,&read);
    VkMemoryBarrier host={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                         0,1,&host,0,NULL,0,NULL);
    VK(vkEndCommandBuffer(cmd));
    VkSubmitInfo submit={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cmd};
    VK(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));
    VK(vkQueueWaitIdle(queue));
    for (size_t i=0;i<bytes;++i) CHECK(data[read_offset+i]==(uint8_t)(i^(i>>15)^(i>>22)));
    vkUnmapMemory(dev,bm);
    vkDestroyBuffer(dev,buf,NULL);
    vkFreeMemory(dev,bm,NULL);
    vkDestroyImage(dev,img,NULL);
    vkFreeMemory(dev,im,NULL);
    puts("PASS: preupload Vulkan R16, all 8 layers and every byte");
}

static unsigned value(unsigned layer,unsigned mip,unsigned right) {
    return 1+layer+8*mip+64*right;
}

static void upload(VkCommandBuffer cmd,VkBuffer buf,VkImage image,uint8_t *mapped,
                   enum mip_mode mode,unsigned first,unsigned count) {
    mip_range range=mip_levels(mode,LEVELS);
    CHECK(range.first==(mode==MIP_PREVIEW ? 1u : 0u));
    CHECK(range.end==(mode==MIP_PREVIEW ? LEVELS : 1));
    VkImageMemoryBarrier b={.sType=VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED,
        .image=image,.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,range.first,
            range.end-range.first,first,count},.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT};
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0,0,NULL,0,NULL,1,&b);
    size_t offset=OUTPUT;
    for (unsigned mip=range.first;mip<range.end;++mip) {
        unsigned side=SIDE>>mip;
        VkBufferImageCopy copy={.bufferOffset=offset,.imageExtent={side,side,1},
            .imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,mip,first,count}};
        for (unsigned layer=first;layer<first+count;++layer)
            for (unsigned row=0;row<side;++row) {
                memset(mapped+offset,value(layer,mip,0),side/2);
                memset(mapped+offset+side/2,value(layer,mip,1),side/2);
                offset+=side;
            }
        vkCmdCopyBufferToImage(cmd,buf,image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&copy);
    }
    b.oldLayout=b.newLayout;
    b.newLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    b.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         0,0,NULL,0,NULL,1,&b);
}

int main(int argc,char **argv) {
    CHECK(argc==2 || argc==3);
    const unsigned subset=argc==3;
    const unsigned first=subset ? 1 : 0, layers=subset ? 3 : LAYERS;
    const unsigned visible=subset ? 3 : LEVELS;
    mip_pool_id id={.serial=1};
    CHECK(!mip_pool_merge(&id,2,32));
    id.pending=1024;
    CHECK(mip_pool_allowed(mip_pool_merge(&id,2,0),4,LAYERS,LEVELS,0,visible,first,layers));
    FILE *fp=fopen(argv[1],"rb");
    CHECK(fp && !fseek(fp,0,SEEK_END));
    long len=ftell(fp);
    CHECK(len>0 && len%4==0 && !fseek(fp,0,SEEK_SET));
    uint32_t *code=malloc((size_t)len);
    CHECK(code && fread(code,1,(size_t)len,fp)==(size_t)len);
    fclose(fp);
    VkInstance instance;
    VkInstanceCreateInfo ici={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    VK(vkCreateInstance(&ici,NULL,&instance));
    VkPhysicalDevice gpu;
    uint32_t n=1;
    VK(vkEnumeratePhysicalDevices(instance,&n,&gpu));
    CHECK(n==1);
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(gpu,&props);
    printf("Array sampling on %s\n",props.deviceName);
    CHECK(props.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU);
    VkQueueFamilyProperties family;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu,&n,&family);
    CHECK(n && (family.queueFlags&VK_QUEUE_COMPUTE_BIT));
    float priority=1;
    VkDeviceQueueCreateInfo qi={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueCount=1,.pQueuePriorities=&priority};
    VkDeviceCreateInfo di={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount=1,.pQueueCreateInfos=&qi};
    VkDevice dev;
    VK(vkCreateDevice(gpu,&di,NULL,&dev));
    VkQueue queue;
    vkGetDeviceQueue(dev,0,0,&queue);
    VkCommandPool pool;
    VkCommandPoolCreateInfo pci={.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
    VK(vkCreateCommandPool(dev,&pci,NULL,&pool));
    VkCommandBuffer cmd;
    VkCommandBufferAllocateInfo cai={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool=pool,.commandBufferCount=1,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY};
    VK(vkAllocateCommandBuffers(dev,&cai,&cmd));
    if (!subset) lab_roundtrip(dev,gpu,queue,cmd);

    // R8_UINT has the same base payload as 4x4 16-byte blocks. It avoids
    // requiring a compressed texture extension on the software device.
    size_t bytes=mip_base_bytes(SIDE,SIDE,LEVELS,4,4,16);
    CHECK(bytes==SIDE*SIDE && mip_pool_allowed(1024,4,LAYERS,LEVELS,0,LEVELS,0,LAYERS));
    VkImageCreateInfo ii={.sType=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType=VK_IMAGE_TYPE_2D,.format=VK_FORMAT_R8_UINT,.extent={SIDE,SIDE,1},
        .mipLevels=LEVELS,.arrayLayers=LAYERS,.samples=VK_SAMPLE_COUNT_1_BIT,
        .usage=VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT};
    VkImage image;
    VK(vkCreateImage(dev,&ii,NULL,&image));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev,image,&req);
    VkDeviceMemory im=allocate(dev,gpu,req,0);
    VK(vkBindImageMemory(dev,image,im,0));
    VkBufferCreateInfo bi={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size=OUTPUT+bytes*LAYERS,.usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
    VkBuffer buf;
    VK(vkCreateBuffer(dev,&bi,NULL,&buf));
    vkGetBufferMemoryRequirements(dev,buf,&req);
    VkDeviceMemory bm=allocate(dev,gpu,req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VK(vkBindBufferMemory(dev,buf,bm,0));
    void *mapped;
    VK(vkMapMemory(dev,bm,0,bi.size,0,&mapped));
    VkSamplerCreateInfo si={.sType=VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter=VK_FILTER_NEAREST,.minFilter=VK_FILTER_NEAREST,
        .mipmapMode=VK_SAMPLER_MIPMAP_MODE_NEAREST,.maxLod=LEVELS};
    VkSampler sampler;
    VK(vkCreateSampler(dev,&si,NULL,&sampler));
    VkImageView view[2];
    for (unsigned preview=0;preview<2;++preview) {
        unsigned base=mip_view_base(preview);
        CHECK(base==preview);
        VkImageViewCreateInfo vi={.sType=VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image=image,.viewType=VK_IMAGE_VIEW_TYPE_2D_ARRAY,.format=ii.format,
            .subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,base,
                preview ? mip_tail_count(LEVELS,visible) : visible,first,layers}};
        VK(vkCreateImageView(dev,&vi,NULL,&view[preview]));
    }

    VkDescriptorSetLayoutBinding bindings[]={
        {0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL},
        {1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL}};
    VkDescriptorSetLayoutCreateInfo li={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount=2,.pBindings=bindings};
    VkDescriptorSetLayout layout;
    VK(vkCreateDescriptorSetLayout(dev,&li,NULL,&layout));
    VkDescriptorPoolSize sizes[]={{bindings[0].descriptorType,1},{bindings[1].descriptorType,1}};
    VkDescriptorPoolCreateInfo dpi={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets=1,.poolSizeCount=2,.pPoolSizes=sizes};
    VkDescriptorPool descriptors;
    VK(vkCreateDescriptorPool(dev,&dpi,NULL,&descriptors));
    VkDescriptorSetAllocateInfo dai={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool=descriptors,.descriptorSetCount=1,.pSetLayouts=&layout};
    VkDescriptorSet set;
    VK(vkAllocateDescriptorSets(dev,&dai,&set));
    VkPipelineLayoutCreateInfo pli={.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount=1,.pSetLayouts=&layout};
    VkPipelineLayout pl;
    VK(vkCreatePipelineLayout(dev,&pli,NULL,&pl));
    VkShaderModuleCreateInfo shader={.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize=(size_t)len,.pCode=code};
    VkShaderModule module;
    VK(vkCreateShaderModule(dev,&shader,NULL,&module));
    free(code);
    VkComputePipelineCreateInfo cpi={.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .layout=pl,.stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=module,.pName="main"}};
    VkPipeline pipeline;
    VK(vkCreateComputePipelines(dev,VK_NULL_HANDLE,1,&cpi,NULL,&pipeline));

    mip_ledger ledger={0};
    unsigned copied=0,frame=0;
    mip_traffic traffic={0};
    do {
        ++frame;
        CHECK(frame<=5+subset);
        VK(vkResetCommandBuffer(cmd,0));
        VkCommandBufferBeginInfo begin={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        VK(vkBeginCommandBuffer(cmd,&begin));
        memset(mapped,0xff,OUTPUT);
        if (frame==1) {
            upload(cmd,buf,image,mapped,MIP_PREVIEW,0,LAYERS);
            if (subset) {
                mip_charge(&traffic,frame,431u<<20,315510000);
                CHECK(mip_narrow_base(&traffic,frame,256,512,9,4,4,16)==131072);
            }
            CHECK(!mip_plan_restore(&traffic,&ledger,frame,2,77,bytes,LAYERS));
        } else {
            unsigned count=mip_plan_restore(&traffic,&ledger,frame,2,77,bytes,LAYERS-copied);
            if (frame==2) {
                CHECK(!count && !copied);
            } else {
                unsigned expected=(subset && frame<=4) || frame==5+subset ? 1u : 2u;
                CHECK(count==expected);
                upload(cmd,buf,image,mapped,MIP_TOP,copied,count);
                mip_charge(&traffic,frame,count*bytes,200000);
                copied+=count;
            }
        }
        unsigned preview=copied<LAYERS,levels=visible-preview;
        VkDescriptorImageInfo src={sampler,view[preview],VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorBufferInfo dst={buf,0,OUTPUT};
        VkWriteDescriptorSet updates[]={
            {.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=set,.descriptorCount=1,
             .descriptorType=bindings[0].descriptorType,.pImageInfo=&src},
            {.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=set,.dstBinding=1,.descriptorCount=1,
             .descriptorType=bindings[1].descriptorType,.pBufferInfo=&dst}};
        vkUpdateDescriptorSets(dev,2,updates,0,NULL);
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
        vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,pl,0,1,&set,0,NULL);
        vkCmdDispatch(cmd,layers,levels,2);
        VkMemoryBarrier read={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                             0,1,&read,0,NULL,0,NULL);
        VK(vkEndCommandBuffer(cmd));
        VkSubmitInfo submit={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .commandBufferCount=1,.pCommandBuffers=&cmd};
        VK(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));
        VK(vkQueueWaitIdle(queue));
        const uint32_t *out=mapped;
        for (unsigned right=0;right<2;++right)
            for (unsigned mip=0;mip<levels;++mip)
                for (unsigned layer=0;layer<layers;++layer)
                    CHECK(*out++==value(first+layer,mip+preview,right));
        printf("Frame %u: %u top layers uploaded, sampled all %u visible levels\n",frame,copied,levels);
    } while (copied<LAYERS);
    CHECK(frame==5+subset && traffic.held==subset);
    CHECK(traffic.bursts==subset && traffic.throttled==2*subset);
    CHECK(traffic.surges==subset && !traffic.surge_holds);
    if (subset) puts("PASS: reused ID, burst hold and restricted layer/mip range on Vulkan");
    vkDestroyCommandPool(dev,pool,NULL);
    vkDestroyPipeline(dev,pipeline,NULL);
    vkDestroyShaderModule(dev,module,NULL);
    vkDestroyPipelineLayout(dev,pl,NULL);
    vkDestroyDescriptorPool(dev,descriptors,NULL);
    vkDestroyDescriptorSetLayout(dev,layout,NULL);
    for (unsigned i=0;i<2;++i) vkDestroyImageView(dev,view[i],NULL);
    vkDestroySampler(dev,sampler,NULL);
    vkUnmapMemory(dev,bm);
    vkDestroyBuffer(dev,buf,NULL);
    vkFreeMemory(dev,bm,NULL);
    vkDestroyImage(dev,image,NULL);
    vkFreeMemory(dev,im,NULL);
    vkDestroyDevice(dev,NULL);
    vkDestroyInstance(instance,NULL);
    puts("PASS: sampled Vulkan array remains on mip tail until full promotion");
    return 0;
}
