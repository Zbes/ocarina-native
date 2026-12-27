#pragma once

// Included after vshader and the recorder wrappers. Only combine the two
// ordinary graphics stages. The recorder copies both handles immediately.
// 1 means one fewer vkCmdBindDescriptorSets call; no draw is skipped.
static inline int gfx_bind_stages(VkCommandBuffer c, VkPipelineLayout pl, vshader *const sh[4],
                                  const VkDescriptorSet sets[4], uint32_t dyn[4][18], int combine) {
    if (combine && sh[0] && sh[1] && !sh[2] && !sh[3] &&
        sh[0]->stage == SH_VS && sh[1]->stage == SH_PS &&
        sh[0]->set == 0 && sh[1]->set == 1 && !sh[0]->ndyn && !sh[1]->ndyn &&
        sets[0] && sets[1]) {
        vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 2, sets, 0, NULL);
        return 1;
    }
    for (int i = 0; i < 4; i++) if (sh[i])
        vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, (uint32_t)(sh[i]->set & 3),
                                1, &sets[i], sh[i]->ndyn, dyn[i]);
    return 0;
}
