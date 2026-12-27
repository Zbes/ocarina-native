// Optional opaque picture + letterbox clear + premultiplied overlay.
// Only private FG views are eligible. Reuse the HUD's compatible subpass,
// framebuffer and dynamic viewport. The window thread waits for its last
// submit before updating the one descriptor or replacing a framebuffer.
static const uint32_t compose_fs[] =
#include "shaders/compose.frag.inc"
;
static struct {
    VkRenderPass rp;
    VkDescriptorSetLayout dsl;
    VkPipelineLayout pl;
    VkDescriptorPool pool;
    VkDescriptorSet set;
    VkPipeline pipe;
} g_mix;

static void compose_down(void) {
    if (g_mix.pipe) vkDestroyPipeline(g_dev,g_mix.pipe,NULL);
    if (g_mix.rp) vkDestroyRenderPass(g_dev,g_mix.rp,NULL);
    if (g_mix.pool) vkDestroyDescriptorPool(g_dev,g_mix.pool,NULL);
    if (g_mix.pl) vkDestroyPipelineLayout(g_dev,g_mix.pl,NULL);
    if (g_mix.dsl) vkDestroyDescriptorSetLayout(g_dev,g_mix.dsl,NULL);
    memset(&g_mix,0,sizeof g_mix);
}

static int compose_create(VkRenderPassCreateInfo rp, VkGraphicsPipelineCreateInfo gp) {
    const char *opt=getenv("DM_VK_COMPOSE");
    if (opt && !strcmp(opt,"0")) return 0;
    VkAttachmentDescription at=rp.pAttachments[0];
    at.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;
    rp.pAttachments=&at;
    VkDescriptorSetLayoutBinding sb={0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,NULL};
    VkDescriptorSetLayoutCreateInfo dl={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,.bindingCount=1,.pBindings=&sb};
    VkPushConstantRange pr={VK_SHADER_STAGE_FRAGMENT_BIT,0,16};
    VkPipelineLayoutCreateInfo pl={.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount=1,.pSetLayouts=&g_mix.dsl,.pushConstantRangeCount=1,.pPushConstantRanges=&pr};
    VkDescriptorPoolSize sz={VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1};
    VkDescriptorPoolCreateInfo dp={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,.maxSets=1,.poolSizeCount=1,.pPoolSizes=&sz};
    VkShaderModuleCreateInfo sm={.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,.codeSize=sizeof compose_fs,.pCode=compose_fs};
    VkShaderModule fs=VK_NULL_HANDLE;
    if (vkCreateRenderPass(g_dev,&rp,NULL,&g_mix.rp)!=VK_SUCCESS ||
        vkCreateDescriptorSetLayout(g_dev,&dl,NULL,&g_mix.dsl)!=VK_SUCCESS ||
        vkCreatePipelineLayout(g_dev,&pl,NULL,&g_mix.pl)!=VK_SUCCESS ||
        vkCreateDescriptorPool(g_dev,&dp,NULL,&g_mix.pool)!=VK_SUCCESS) goto fail;
    VkDescriptorSetAllocateInfo alloc={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool=g_mix.pool,.descriptorSetCount=1,.pSetLayouts=&g_mix.dsl};
    if (vkAllocateDescriptorSets(g_dev,&alloc,&g_mix.set)!=VK_SUCCESS ||
        vkCreateShaderModule(g_dev,&sm,NULL,&fs)!=VK_SUCCESS) goto fail;
    VkPipelineShaderStageCreateInfo st[]={gp.pStages[0],gp.pStages[1]};
    st[1].module=fs;
    VkPipelineColorBlendAttachmentState ba={.colorWriteMask=VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT};
    VkPipelineColorBlendStateCreateInfo cb={.sType=VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,.attachmentCount=1,.pAttachments=&ba};
    gp.pStages=st; gp.layout=g_mix.pl; gp.renderPass=g_mix.rp; gp.pColorBlendState=&cb;
    VkResult r=vkCreateGraphicsPipelines(g_dev,VK_NULL_HANDLE,1,&gp,NULL,&g_mix.pipe);
    vkDestroyShaderModule(g_dev,fs,NULL);
    if (r==VK_SUCCESS) return 1;
fail:
    compose_down();
    LOG("[front] compose unavailable, using filtered blit");
    return 0;
}

static void compose_source(VkImageView view,VkSampler sampler) {
    VkDescriptorImageInfo src={sampler,view,VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet wr={.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,.dstSet=g_mix.set,
        .descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,.pImageInfo=&src};
    vkUpdateDescriptorSets(g_dev,1,&wr,0,NULL);
    VkMemoryBarrier mb={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,.dstAccessMask=VK_ACCESS_SHADER_READ_BIT};
    vkCmdPipelineBarrier(g_cb,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,0,1,&mb,0,NULL,0,NULL);
}

static void compose_draw(VkRect2D area,int flip) {
    float w=(float)area.extent.width, h=(float)area.extent.height;
    VkViewport vp={(float)area.offset.x,(float)area.offset.y,w,h,0,1};
    float pc[]={vp.x,vp.y+(flip ? h : 0),1.0f/w,(flip ? -1.0f : 1.0f)/h};
    vkCmdBindPipeline(g_cb,VK_PIPELINE_BIND_POINT_GRAPHICS,g_mix.pipe);
    vkCmdBindDescriptorSets(g_cb,VK_PIPELINE_BIND_POINT_GRAPHICS,g_mix.pl,0,1,&g_mix.set,0,NULL);
    vkCmdSetViewport(g_cb,0,1,&vp);
    vkCmdSetScissor(g_cb,0,1,&area);
    vkCmdPushConstants(g_cb,g_mix.pl,VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof pc,pc);
    vkCmdDraw(g_cb,3,1,0,0);
}
