// Private GSR intermediate in GENERAL, used by a single following FXAA
// dispatch. The outer barriers still order all scene and game accesses.
// No transfers, layout changes or render passes occur between these dispatches.
#pragma once
static inline void up_compute_dependency(VkCommandBuffer cmd) {
    const VkMemoryBarrier m = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         0, 1, &m, 0, NULL, 0, NULL);
}
