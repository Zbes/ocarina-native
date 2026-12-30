#pragma once
#include <stdint.h>
#include <string.h>

// Validity belongs to the bind shadow. The caller clears it on every
// incompatible path, pipeline switch, pass and command buffer transition.
// stage_set has already resolved uploads and performed all side effects.
typedef struct {
    VkPipelineLayout layout;
    VkDescriptorSet vs, ps;
} draw_set_pair;

// Bits 0/1 indicate which VS/PS bindings remain valid. The same layout is
// required even for set 0, so rebinding one set cannot disturb the other.
static inline unsigned draw_static_kept(draw_set_pair *last, uint32_t *valid,
                                         uint32_t bit, int eligible, VkPipelineLayout layout,
                                         vshader *const sh[4], const VkDescriptorSet sets[4]) {
    if (!eligible || !layout || !sh[0] || !sh[1] || sh[2] || sh[3] ||
        sh[0]->stage != SH_VS || sh[1]->stage != SH_PS || sh[0]->set != 0 ||
        sh[1]->set != 1 || sh[0]->ndyn || sh[1]->ndyn || !sets[0] || !sets[1]) {
        *valid &= ~bit;
        return 0;
    }
    unsigned kept = 0;
    if ((*valid & bit) && last->layout == layout) {
        if (last->vs == sets[0]) kept |= 1u;
        if (last->ps == sets[1]) kept |= 2u;
        if (kept == 3u) return kept;
    }
    *last = (draw_set_pair){layout, sets[0], sets[1]};
    *valid |= bit;
    return kept;
}

static inline void draw_bind_changed_stage(VkCommandBuffer c, VkPipelineLayout pl,
                                            const VkDescriptorSet sets[4], unsigned kept) {
    uint32_t first = kept == 1u ? 1u : 0u;
    vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, first, 1, sets + first, 0, NULL);
}

// The recorder copies both the sets and the offsets before returning.
// Preserve the original binding order inside each stage and concatenate
// only the active prefix of each row, never its uninitialized tail.
static inline int draw_bind_dynamic_pair(VkCommandBuffer c, VkPipelineLayout pl,
                                        vshader *const sh[4], const VkDescriptorSet sets[4],
                                        uint32_t dyn[4][18]) {
    if (!sh[0] || !sh[1] || !(sh[0]->ndyn | sh[1]->ndyn) ||
        sh[2] || sh[3] || sh[0]->stage != SH_VS || sh[1]->stage != SH_PS ||
        sh[0]->set != 0 || sh[1]->set != 1 || !sets[0] || !sets[1]) return 0;
    uint32_t a = sh[0]->ndyn, b = sh[1]->ndyn;
    if (a > 18 || b > 18) return 0;
    uint32_t all[36];
    const uint32_t *offsets = a ? dyn[0] : dyn[1];
    if (a && b) {
        memcpy(all, dyn[0], a * sizeof *all);
        memcpy(all + a, dyn[1], b * sizeof *all);
        offsets = all;
    }
    vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 2, sets, a + b, offsets);
    return 1;
}

// Keep the two validity checks independent. A one-sided change must
// touch that face alone. Record one command only if both writes agree.
#define DRAW_STENCIL_PAIR(cmd, c, values, front, back, merge, saved) do { \
    const int changed_front_ = (front); \
    const int changed_back_ = (back); \
    if (changed_front_ && changed_back_ && (merge) && (values)[0] == (values)[1]) { \
        cmd((c), VK_STENCIL_FACE_FRONT_AND_BACK, (values)[0]); \
        ++(saved); \
    } else { \
        if (changed_front_) cmd((c), VK_STENCIL_FACE_FRONT_BIT, (values)[0]); \
        if (changed_back_) cmd((c), VK_STENCIL_FACE_BACK_BIT, (values)[1]); \
    } \
} while (0)
