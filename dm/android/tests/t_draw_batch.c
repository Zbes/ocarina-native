#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef unsigned VkCommandBuffer;
typedef uint64_t VkPipelineLayout;
typedef uint64_t VkDescriptorSet;
enum { VK_PIPELINE_BIND_POINT_GRAPHICS, SH_VS, SH_PS, SH_GS };
enum { VK_STENCIL_FACE_FRONT_BIT = 1, VK_STENCIL_FACE_BACK_BIT, VK_STENCIL_FACE_FRONT_AND_BACK };
typedef struct { int stage, set; uint8_t ndyn; } vshader;
static unsigned calls, n_offsets;
static VkDescriptorSet one_set;
static uint32_t one_first;
static uint32_t copied[36], faces[2];
static void vkCmdBindDescriptorSets(VkCommandBuffer c, unsigned bp, VkPipelineLayout pl,
                                    uint32_t first, uint32_t count, const VkDescriptorSet *sets,
                                    uint32_t n, const uint32_t *dyn) {
    assert(c == 4 && bp == VK_PIPELINE_BIND_POINT_GRAPHICS && pl == 7);
    if (count == 1) {
        assert(first < 2 && !n && !dyn);
        one_set = sets[0];
        one_first = first;
        ++calls;
        return;
    }
    assert(!first && count == 2 && sets[0] == 45 && sets[1] == 55);
    assert(n && n <= 36 && dyn);
    n_offsets = n;
    memcpy(copied, dyn, n * sizeof *dyn);
    calls++;
}
static void stencil(unsigned c, unsigned mask, uint32_t v) {
    assert(c == 4 && mask && mask <= 3);
    for (int i = 0; i < 2; ++i) if ((mask >> i) & 1) faces[i] = v;
    calls++;
}
#include "../draw_batch.h"
#include "../load_clear.h"

static void test_load_clear(void) {
    const load_clear_scope full = {.mask = 15, .samples = 1, .layers = 1, .w = 1280, .h = 720, .width = 1280, .height = 720};
    assert(load_clear_eligible(full));
    for (unsigned mask = 0; mask < 16; ++mask) {
        load_clear_scope s = full;
        s.mask = mask;
        assert(load_clear_eligible(s) == (mask == 15));
    }
    for (int slot = -1; slot <= 8; ++slot) {
        load_clear_scope s = full;
        s.slot = slot;
        assert(load_clear_eligible(s) == (slot >= 0 && slot < 8));
    }
    load_clear_scope s = full;
    s.active = 1; assert(!load_clear_eligible(s));
    s = full; s.layered = 1; assert(!load_clear_eligible(s));
    s = full; s.layers = 2; assert(!load_clear_eligible(s));
    s = full; s.samples = 4; assert(!load_clear_eligible(s));
    s = full; s.copied_depth = 1; assert(!load_clear_eligible(s));
    s = full; s.x = 1; assert(!load_clear_eligible(s));
    s = full; s.y = 1; assert(!load_clear_eligible(s));
    s = full; s.width--; assert(!load_clear_eligible(s));
    s = full; s.height--; assert(!load_clear_eligible(s));
    s = full; s.w = s.width = 0; assert(!load_clear_eligible(s));
    s = full; s.h = s.height = 0; assert(!load_clear_eligible(s));
}

int main(void) {
    test_load_clear();
    vshader vs = {SH_VS, 0, 0}, ps = {SH_PS, 1, 0}, gs = {SH_GS, 2, 0};
    vshader *sh[4] = {&vs, &ps, NULL, NULL};
    VkDescriptorSet sets[4] = {45,55,65,0};
    uint32_t dyn[4][18];
    for (unsigned n = 0; n < 18; ++n) {
        dyn[0][n] = 31 + n;
        dyn[1][n] = UINT32_MAX - n;
    }
    for (unsigned a = 0; a <= 18; ++a) for (unsigned b = 0; b <= 18; ++b) {
        calls = 0;
        vs.ndyn = a;
        ps.ndyn = b;
        assert(draw_bind_dynamic_pair(4, 7, sh, sets, dyn) == !!(a+b));
        assert(calls == !!(a+b));
        if (calls) {
            assert(n_offsets == a+b);
            assert(!memcmp(copied, dyn[0], a * sizeof *copied));
            assert(!memcmp(copied + a, dyn[1], b * sizeof *copied));
        }
    }
    ps.ndyn = 19;
    assert(!draw_bind_dynamic_pair(4, 7, sh, sets, dyn));
    ps.ndyn = 1;
    sh[2] = &gs;
    assert(!draw_bind_dynamic_pair(4, 7, sh, sets, dyn));
    sh[2] = NULL;
    vs.ndyn = ps.ndyn = 0;
    draw_set_pair pair = {0};
    uint32_t valid = 1;
    for (int i = 0; i < 10; ++i) {
        unsigned prior = draw_static_kept(&pair, &valid, 8, 1, 7, sh, sets);
        assert(prior == (i == 2 ? 2u : i == 3 ? 1u : 0u));
        assert(draw_static_kept(&pair, &valid, 8, 1, 7, sh, sets) == 3u);
        assert(valid == 9);
        if (i == 0) { valid = 1; continue; } // new pass or pipeline
        if (i == 1) sets[0] += 1ull << 32;
        if (i == 2) sets[1] += 1ull << 32;
        if (i == 3) ps.ndyn = 1;
        if (i == 4) sh[3] = &gs;
        if (i == 5) sh[1] = NULL;
        if (i == 6) sets[1] = 0;
        if (i == 7) vs.set = 1;
        unsigned kept = draw_static_kept(&pair, &valid, 8, i != 8, i == 9 ? 8 : 7, sh, sets);
        assert(kept == (i == 1 ? 2u : i == 2 ? 1u : 0u));
        if (kept) {
            calls = 0;
            draw_bind_changed_stage(4, 7, sets, kept);
            assert(calls == 1 && one_first == (unsigned)(i - 1) && one_set == sets[one_first]);
        }
        if (i >= 3 && i <= 8) assert(valid == 1);
        sets[0] = 45; sets[1] = 55;
        sh[3] = NULL; sh[1] = &ps; vs.set = ps.ndyn = 0;
    }
    for (unsigned i = 0; i < 16; ++i) {
        uint32_t v[2] = {5, (i & 4) ? 5u : 6u};
        unsigned saved = 0;
        calls = faces[0] = faces[1] = 0;
        DRAW_STENCIL_PAIR(stencil, 4, v, i & 1, i & 2, i & 8, saved);
        assert(faces[0] == ((i & 1) ? v[0] : 0));
        assert(faces[1] == ((i & 2) ? v[1] : 0));
        assert(saved == (i == 15));
        assert(calls + saved == (i & 1u) + ((i >> 1) & 1u));
    }
    puts("PASS: load clear scope, dynamic offset order, exact static pairs, invalidation, both stencil faces");
    return 0;
}
