// Compare the effective set bindings, offsets and call counts to the original
// sequence. No device or Vulkan loader is needed.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef unsigned VkCommandBuffer;
typedef unsigned VkPipelineLayout;
typedef uint64_t VkDescriptorSet;
enum { VK_PIPELINE_BIND_POINT_GRAPHICS, SH_VS, SH_PS, SH_GS, SH_TS };
typedef struct { int stage, set; uint8_t ndyn; } vshader;
typedef struct { uint32_t slot, ndyn, dyn[18]; VkDescriptorSet set; } binding;
static binding bound[4];
static unsigned calls, count;
static void vkCmdBindDescriptorSets(VkCommandBuffer c, unsigned bp, VkPipelineLayout pl,
                                    uint32_t first, uint32_t n, const VkDescriptorSet *sets,
                                    uint32_t ndyn, const uint32_t *dyn) {
    assert(c == 21 && bp == VK_PIPELINE_BIND_POINT_GRAPHICS && pl == 42);
    assert(n == 1 || (n == 2 && first == 0 && !ndyn && !dyn));
    assert(count + n <= 4 && ndyn <= 18);
    calls++;
    for (unsigned i = 0; i < n; ++i) {
        binding *b = &bound[count++];
        b->slot = first + i;
        b->set = sets[i];
        b->ndyn = ndyn;
        if (ndyn) memcpy(b->dyn, dyn, ndyn * sizeof *dyn);
    }
}
#include "../bind_pair.h"

static unsigned cases;
static void check(vshader *sh[4], VkDescriptorSet sets[4], int enabled, int pair) {
    uint32_t offsets[4][18];
    for (unsigned i = 0; i < 4; ++i)
        for (unsigned j = 0; j < 18; ++j) offsets[i][j] = i * 100 + j + 1;
    calls = count = 0;
    int merged = gfx_bind_stages(21, 42, sh, sets, offsets, enabled);
    assert(merged == pair);
    unsigned n = 0;
    for (int i = 0; i < 4; ++i) if (sh[i]) {
        assert(n < count);
        const binding *b = &bound[n++];
        assert(b->slot == (unsigned)(sh[i]->set & 3) && b->set == sets[i]);
        assert(b->ndyn == sh[i]->ndyn);
        assert(!memcmp(b->dyn, offsets[i], b->ndyn * sizeof(uint32_t)));
    }
    assert(count == n && calls + pair == count);
    ++cases;
}

int main(void) {
    vshader stage[4] = {{SH_VS,0,0}, {SH_PS,1,0}, {SH_GS,2,0}, {SH_TS,3,0}};
    vshader *sh[4] = {stage, stage+1, NULL, NULL};
    VkDescriptorSet sets[4] = {12,23,34,45};
    check(sh, sets, 1, 1);
    check(sh, sets, 0, 0);
    for (int i = 0; i < 2; ++i) {
        VkDescriptorSet saved = sets[i];
        sets[i] = 0; check(sh, sets, 1, 0); sets[i] = saved;
        stage[i].stage = SH_GS; check(sh, sets, 1, 0); stage[i].stage = i ? SH_PS : SH_VS;
    }
    for (unsigned mask = 0; mask < 16; ++mask) {
        for (int i = 0; i < 4; ++i) sh[i] = (mask & (1u << i)) ? &stage[i] : NULL;
        for (int v = -1; v <= 4; ++v) for (int f = -1; f <= 5; ++f) {
            stage[0].set = v; stage[1].set = f;
            for (unsigned dyn = 0; dyn < 4; ++dyn) {
                stage[0].ndyn = (dyn & 1) ? 18 : 0;
                stage[1].ndyn = (dyn & 2) ? 1 : 0;
                check(sh, sets, 1, mask == 3 && v == 0 && f == 1 && !dyn);
            }
        }
    }
    printf("PASS: %u descriptor sequences, pair batching and unchanged fallback offsets\n", cases);
    return 0;
}
