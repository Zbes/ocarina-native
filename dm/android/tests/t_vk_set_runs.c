// Real consecutive binding updates on lavapipe. Two sets, one written
// per binding and the other through the stage plan and recorder. Reverse
// all input offsets after completion and check both answers again.
#include <stdio.h>
#include <stdlib.h>
#include "../set_runs.h"
#include "../rec_desc.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s failed\n", __LINE__, #x); exit(1); } } while (0)
#define VK(x) CHECK((x) == VK_SUCCESS)
enum { STRIDE = 256, WORDS = STRIDE / 4 };

int main(int argc, char **argv) {
    CHECK(argc == 2);
    FILE *f = fopen(argv[1], "rb");
    CHECK(f);
    uint32_t code[4096];
    size_t bytes = fread(code, 1, sizeof code, f);
    CHECK(bytes && !(bytes % 4) && feof(f));
    fclose(f);
    VkInstanceCreateInfo ic = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    VkInstance instance;
    VK(vkCreateInstance(&ic, NULL, &instance));
    VkPhysicalDevice gpu;
    uint32_t n = 1;
    VkResult status = vkEnumeratePhysicalDevices(instance, &n, &gpu);
    CHECK((status == VK_SUCCESS || status == VK_INCOMPLETE) && n == 1);
    VkQueueFamilyProperties families[32];
    n = 32;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &n, families);
    uint32_t family = 0;
    while (family < n && !(families[family].queueFlags & VK_QUEUE_COMPUTE_BIT)) ++family;
    CHECK(family < n);
    const float priority = 1;
    VkDeviceQueueCreateInfo qi = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = family, .queueCount = 1, .pQueuePriorities = &priority};
    VkDeviceCreateInfo dc = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi};
    VkDevice dev;
    VK(vkCreateDevice(gpu, &dc, NULL, &dev));
    VkQueue queue;
    vkGetDeviceQueue(dev, family, 0, &queue);

    VkBufferCreateInfo bc = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 6 * STRIDE,
        .usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
    VkBuffer buffer;
    VK(vkCreateBuffer(dev, &bc, NULL, &buffer));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(dev, buffer, &req);
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(gpu, &props);
    const VkMemoryPropertyFlags flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    uint32_t m = 0;
    while (m < props.memoryTypeCount && (!(req.memoryTypeBits & (1u << m)) ||
           (props.memoryTypes[m].propertyFlags & flags) != flags)) ++m;
    CHECK(m < props.memoryTypeCount);
    VkMemoryAllocateInfo ma = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = req.size, .memoryTypeIndex = m};
    VkDeviceMemory mem;
    VK(vkAllocateMemory(dev, &ma, NULL, &mem));
    VK(vkBindBufferMemory(dev, buffer, mem, 0));
    void *mapped;
    VK(vkMapMemory(dev, mem, 0, VK_WHOLE_SIZE, 0, &mapped));
    uint32_t *data = mapped;
    for (unsigned i = 0; i < 4; ++i) data[i * WORDS] = 21 + 10 * i;

    VkDescriptorSetLayoutBinding b[5];
    for (unsigned i = 0; i < 5; ++i) b[i] = (VkDescriptorSetLayoutBinding){
        i < 3 ? i : i + 1, i < 3 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        1, VK_SHADER_STAGE_COMPUTE_BIT, NULL};
    set_run_plan runs = set_runs_make(b + 1, 4);
    CHECK(runs.n == 2);
    VkDescriptorSetLayoutCreateInfo lc = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 5, .pBindings = b};
    VkDescriptorSetLayout layouts[2];
    VK(vkCreateDescriptorSetLayout(dev, &lc, NULL, layouts));
    layouts[1] = layouts[0];
    VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 6}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4}};
    VkDescriptorPoolCreateInfo pc = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 2, .poolSizeCount = 2, .pPoolSizes = sizes};
    VkDescriptorPool pool;
    VK(vkCreateDescriptorPool(dev, &pc, NULL, &pool));
    VkDescriptorSetAllocateInfo sa = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = pool, .descriptorSetCount = 2, .pSetLayouts = layouts};
    VkDescriptorSet sets[2];
    VK(vkAllocateDescriptorSets(dev, &sa, sets));
    VkPipelineLayoutCreateInfo plc = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = layouts};
    VkPipelineLayout pl;
    VK(vkCreatePipelineLayout(dev, &plc, NULL, &pl));
    VkShaderModuleCreateInfo smc = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = bytes, .pCode = code};
    VkShaderModule module;
    VK(vkCreateShaderModule(dev, &smc, NULL, &module));
    VkComputePipelineCreateInfo cc = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .layout = pl,
        .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                  .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = module, .pName = "main"}};
    VkPipeline pipeline;
    VK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cc, NULL, &pipeline));
    VkCommandPoolCreateInfo cp = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .queueFamilyIndex = family, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
    VkCommandPool commands;
    VK(vkCreateCommandPool(dev, &cp, NULL, &commands));
    VkCommandBufferAllocateInfo ca = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = commands, .commandBufferCount = 1, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY};
    VkCommandBuffer cmd;
    VK(vkAllocateCommandBuffers(dev, &ca, &cmd));
    for (unsigned pass = 0; pass < 2; ++pass) {
        VK(vkResetCommandBuffer(cmd, 0));
        VkDescriptorBufferInfo info[5];
        for (unsigned i = 0; i < 4; ++i)
            info[i] = (VkDescriptorBufferInfo){buffer, (pass ? 3 - i : i) * STRIDE, 16};
        info[4] = (VkDescriptorBufferInfo){buffer, 4 * STRIDE, 16};
        data[4 * WORDS] = data[5 * WORDS] = 0;
        VkWriteDescriptorSet w[5], unpacked[3];
        for (unsigned i = 0; i < 5; ++i) w[i] = (VkWriteDescriptorSet){VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            NULL, sets[0], b[i].binding, 0, 1, b[i].descriptorType, NULL, info + i, NULL};
        vkUpdateDescriptorSets(dev, 5, w, 0, NULL);
        info[4].offset = 5 * STRIDE;
        set_runs_write(&runs, w + 1, info + 1, NULL);
        for (unsigned i = 0; i < 3; ++i) w[i].dstSet = sets[1];
        _Alignas(16) uint8_t record[512];
        CHECK(rd_size(3, w) && rd_size(3, w) <= sizeof record);
        rd_pack(record, 3, w);
        rd_unpack(record, 3, unpacked);
        vkUpdateDescriptorSets(dev, 3, unpacked, 0, NULL);
        VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        VK(vkBeginCommandBuffer(cmd, &begin));
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
        for (unsigned i = 0; i < 2; ++i) {
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, sets + i, 0, NULL);
            vkCmdDispatch(cmd, 1, 1, 1);
        }
        VkMemoryBarrier barrier = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                             0, 1, &barrier, 0, NULL, 0, NULL);
        VK(vkEndCommandBuffer(cmd));
        VkSubmitInfo submit = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd};
        VK(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
        VK(vkQueueWaitIdle(queue));
        uint32_t expected = pass ? 51 + 3*41 + 7*31 + 17*21 : 21 + 3*31 + 7*41 + 17*51;
        CHECK(data[4 * WORDS] == expected && data[5 * WORDS] == expected);
    }
    vkDestroyCommandPool(dev, commands, NULL);
    vkDestroyPipeline(dev, pipeline, NULL);
    vkDestroyShaderModule(dev, module, NULL);
    vkDestroyPipelineLayout(dev, pl, NULL);
    vkDestroyDescriptorPool(dev, pool, NULL);
    vkDestroyDescriptorSetLayout(dev, layouts[0], NULL);
    vkUnmapMemory(dev, mem);
    vkDestroyBuffer(dev, buffer, NULL);
    vkFreeMemory(dev, mem, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(instance, NULL);
    puts("PASS: Vulkan grouped and per-binding writes match before and after offset changes");
    return 0;
}
