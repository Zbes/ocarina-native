// ---------------- A game's upscaler network replaced: bicubic, Snapdragon GSR 1, AMD FSR 1 or bilinear, chosen live (included by gfx_vk.c after gfx_vk_bcdec.inc) ----------------
// Ocarina of Time upscales its 1440x810 scene to 1920x1080 with a neural network in one compute dispatch (agl's NDSR, fa3033d05c0a41d6: HMMA tiles through shared
// memory). It draws the picture right since its input is written (#193) and its warp operations fit 64-lane subgroups (#189), but it is the frame's slowest step: on the
// OnePlus Pad 3's Adreno 830 21 of a frame's 45 ms of GPU work (Kokiri Forest 10.4 fps, 15.8 replaced), on the Galaxy Z Fold 8's Adreno 840 GPU 73 against 41-48 ms (11.0
// fps, 16.0-17.8 replaced). DeathKhan's nx2android fork replaced it on the Odin 3's Adreno 830 (8569eeb); the idea is theirs, written anew here.
// - Which dispatches: in a game that names the switch (DM_VK_UPSCALER or DM_VK_UPSCALER_SQUARE in its android_defaults.txt, the launcher's Upscaler), a compute shader with
//   the network's interface: one combined 2D texture, one 2D storage image it loads and stores (no atomics), one read-only storage buffer, and nothing else. The game picks
//   one of four networks by its dynamic resolution (fa3033d05c0a41d6, 7c511cc23ff85d14, b106afba1a18faa9, d99fbeeb53d38847), all of that interface, as BananaNative matches
//   them (ndsr_iface); so do 49 more of its compute shaders, other networks. So a dispatch is replaced only when its input is E5B9G9R9 (a335c1db6270c355's square-root
//   colour, the networks' input) and its output a larger B10G11R11 image; any other runs as it is (one of the output's own size too, the network for a scene drawn at
//   the output's size: there is nothing to scale). DM_VK_UPSCALER_SQUARE_CS lists keys to replace besides (comma
//   separated). stage_set notes the shader's first texture and first image as it binds them (g_upsq_src, g_upsq_dst), and vk_dispatch records this in place of the
//   network's dispatch, or lets the network run.
// - What (DM_VK_UPSCALER, read at the start; the in-game menu changes it while the game runs: vk_upscaler, front_android.c):
//     game      the network, as the game made it (the default)
//     bicubic   shaders/up_bicubic.comp: Catmull-Rom over the 4x4 texels around each output pixel (DM_VK_UPSCALER_SQUARE=1, the old switch, means this one now)
//     sgsr      shaders/up_sgsr.comp: Qualcomm's Snapdragon Game Super Resolution 1, 12 taps along the edge's direction; DM_VK_UPSCALER_SGSR_SHARP, its edge
//               sharpness (Qualcomm's 2.0)
//     fsr       shaders/up_easu.comp, then up_rcas.comp: AMD's FidelityFX Super Resolution 1, edge-adaptive upsampling and contrast-adaptive sharpening;
//               DM_VK_UPSCALER_FSR_SHARP, RCAS's sharpness in stops (0 the most; 0.25 as BananaNative runs it), below 0 no RCAS
//     bilinear  shaders/upscale_square.comp: a bilinear sample (what DM_VK_UPSCALER_SQUARE=1 did before)
//   Each works on the network's input, square-root encoded colour (close to the gamma-2 space the filters are made for), and its last pass squares it into the linear
//   colour the network writes (only an E5B9G9R9 input is that encoding: a B10G11R11 one is linear). SGSR alone and final FXAA or RCAS can
//   store B10G11R11 directly on supporting devices. DM_VK_SGSR_DIRECT=0 and DM_VK_UP_FINAL_DIRECT=0 respectively force RGBA16F and a blit.
// - Anti-aliasing (DM_ANTIALIAS, the launcher's and the in-game menu's, as the Mac build has it): game (the default: the game's own anti-aliasing, which runs before the network)
//   or fxaa_light (65% blend) or fxaa ("Original + FXAA": the game's own and shaders/up_fxaa.comp after the upscaler step, whoever drew it, before the game draws its HUD on the picture). After a
//   replacement it is its last pass, on the square-root picture; after the game's network, the network's output is blitted into an intermediate, FXAA reads it through square
//   roots and writes the squares back, directly when possible or through a second intermediate and a blit (upsq_post).
// DM_VK_UPSCALER_SQUARE_CS=0 (env.txt): nothing is matched, every network runs as the game made it, and the in-game menu's choice does nothing
static const uint32_t k_upsq_cs[] =
#include "shaders/upscale_square.comp.inc"
;
static const uint32_t k_up_bicubic[] =
#include "shaders/up_bicubic.comp.inc"
;
static const uint32_t k_up_sgsr[] =
#include "shaders/up_sgsr.comp.inc"
;
static const uint32_t k_up_sgsr_direct[] =
#include "shaders/up_sgsr_direct.comp.inc"
;
static const uint32_t k_up_sgsr_plain[] =
#include "shaders/up_sgsr_plain.comp.inc"
;
static const uint32_t k_up_sgsr_direct_plain[] =
#include "shaders/up_sgsr_direct_plain.comp.inc"
;
static const uint32_t k_up_fxaa_plain[] =
#include "shaders/up_fxaa_plain.comp.inc"
;
static const uint32_t k_up_fxaa_direct_plain[] =
#include "shaders/up_fxaa_direct_plain.comp.inc"
;
static const uint32_t k_up_rcas_direct[] =
#include "shaders/up_rcas_direct.comp.inc"
;
static const uint32_t k_up_fxaa_direct[] =
#include "shaders/up_fxaa_direct.comp.inc"
;
static const uint32_t k_up_easu[] =
#include "shaders/up_easu.comp.inc"
;
static const uint32_t k_up_rcas[] =
#include "shaders/up_rcas.comp.inc"
;
static const uint32_t k_up_fxaa[] =
#include "shaders/up_fxaa.comp.inc"
;
enum { UP_GAME, UP_BICUBIC, UP_SGSR, UP_FSR, UP_BILINEAR, UP_N, UP_RCAS = UP_N, UP_FXAA, UP_SGSR_DIRECT, UP_RCAS_DIRECT, UP_FXAA_DIRECT, UP_PIPE_COUNT };   // DM_VK_UPSCALER's values in this order; UP_RCAS: FSR's second pass, UP_FXAA: the anti-aliasing pass (pipelines of their own)
static const char *const k_up_name[UP_N] = {"game", "bicubic", "sgsr", "fsr", "bilinear"};
static const char *const k_up_what[UP_N] = {"the game's network", "bicubic (Catmull-Rom)", "Snapdragon GSR 1", "AMD FSR 1", "a bilinear scale"};
static VkShaderModule g_upsq_m; static VkDescriptorSetLayout g_upsq_dsl; static VkPipelineLayout g_upsq_pl; static VkPipeline g_upsq_p; static VkSampler g_upsq_smp;
typedef struct { VkImage img; VkDeviceMemory mem; VkImageView iv; uint32_t w, h; VkFormat format; } up_img;
static up_img g_upsq_tmp, g_up_mid;   // intermediates keyed by size and format: the passes write them in turn, and the last one written is blitted into the output
static int g_up_tiled[UP_PIPE_COUNT];
static uint64_t g_sgsr_dispatches, g_sgsr_compact;   // replay thread, like g_dispatches
static uint64_t g_game_up_dispatches;   // game's own network, including full GPU and split NPU work
static VkPipeline g_up_p[UP_PIPE_COUNT]; static int g_up_failed[UP_PIPE_COUNT];   // the upscalers' pipelines, made at first use (UP_BILINEAR's is g_upsq_p)
enum { AA_GAME, AA_FXAA, AA_LIGHT, AA_N };   // DM_ANTIALIAS's values in this order
static const char *const k_aa_name[AA_N] = {"game", "fxaa", "fxaa_light"};
static const char *const k_aa_log[AA_N] = {"the game's own", "the game's own and FXAA", "the game's own and light FXAA"};
static _Atomic int g_aa_mode = -1;
static vtex *g_up_post;   // the output of a network dispatch left to the game's shader (the game's upscaler chosen) whose formats upsq_run checked: upsq_post's FXAA after it
static uint64_t g_upsq_n;   // dispatches replaced
static _Atomic int g_up_mode = -1;   // DM_VK_UPSCALER as a UP_* value; -1 before it is read
static _Atomic uint32_t g_up_size[4];   // the last network dispatch's input and output sizes (the in-game menu shows them: vk_upscaler_info)
typedef struct { uint32_t con[16]; uint32_t w, h; float sharp; uint32_t flags; } up_pc;   // shaders/up_common.h's push constants (80 bytes)
static int up_mode(void) {
    int m = atomic_load(&g_up_mode); if (m >= 0) return m;
    const char *e = getenv("DM_VK_UPSCALER"), *q = getenv("DM_VK_UPSCALER_SQUARE"); m = UP_GAME;
    if (e && *e) { int k = -1; for (int i = 0; i < UP_N; i++) if (!strcmp(e, k_up_name[i])) k = i;
        if (k < 0) LOG("[RED] [vk] DM_VK_UPSCALER=%s: not one of game, bicubic, sgsr, fsr, bilinear: the game's network", e); else m = k; }
    else if (q && *q == '1') m = UP_BICUBIC;   // the old switch's stand-in, bicubic since 2026-12-01
    int was = -1; if (atomic_compare_exchange_strong(&g_up_mode, &was, m)) LOG("[vk] upscaler: %s (DM_VK_UPSCALER=%s)", k_up_what[m], k_up_name[m]);
    return atomic_load(&g_up_mode);
}
// The in-game menu's (front_android.c): set (0 to UP_N - 1; -1 only reads) and the choice in effect, applied from the next network dispatch on
int vk_upscaler(int set) {
    int was = up_mode();
    if (set >= 0 && set < UP_N && set != was) { atomic_store(&g_up_mode, set); LOG("[vk] upscaler: %s (was %s; the in-game menu)", k_up_what[set], k_up_what[was]); }
    return up_mode();
}
int dm_gfx_upscaler(const char *name) {   // DM_CTL "upscaler <name>" (hle_hid.c): as the in-game menu's choice, for a scripted run
    for (int i = 0; i < UP_N; i++) if (!strcmp(name, k_up_name[i])) { LOG("DM_CTL: upscaler %s", name); return vk_upscaler(i); }
    LOG("[RED] DM_CTL upscaler %s: not one of game, bicubic, sgsr, fsr, bilinear", name); return -1;
}
static int aa_mode(void) {
    int m = atomic_load(&g_aa_mode); if (m >= 0) return m;
    const char *e = getenv("DM_ANTIALIAS"); m = AA_GAME;
    if (e && *e) { int k = -1; for (int i = 0; i < AA_N; i++) if (!strcmp(e, k_aa_name[i])) k = i;
        if (k < 0) LOG("[RED] [vk] DM_ANTIALIAS=%s: expected game, fxaa or fxaa_light: the game's own", e); else m = k; }
    int was = -1; if (atomic_compare_exchange_strong(&g_aa_mode, &was, m)) LOG("[vk] anti-aliasing: %s (DM_ANTIALIAS=%s)", k_aa_log[m], k_aa_name[m]);
    return atomic_load(&g_aa_mode);
}
int vk_antialias(int set) {   // the in-game menu's: as vk_upscaler, for DM_ANTIALIAS
    int was = aa_mode();
    if (set >= 0 && set < AA_N && set != was) { atomic_store(&g_aa_mode, set); LOG("[vk] anti-aliasing: %s (the in-game menu)", k_aa_log[set]); }
    return aa_mode();
}
void vk_upscaler_info(uint32_t v[4]) { for (int i = 0; i < 4; i++) v[i] = atomic_load(&g_up_size[i]); }   // input w, h, output w, h; 0 before the first network dispatch
static float up_envf(const char *k, float d) { const char *e = getenv(k); return e && *e ? (float)atof(e) : d; }
// The live choice travels in tenths. Keep the shader parameter and the
// full-resolution pipeline unchanged when switching sharpness.
static _Atomic int g_sgsr_tenths;
int vk_sgsr_sharp_live(int value) {
    if (value == 16 || value == 20 || value == 22 || value == 24) atomic_store(&g_sgsr_tenths, value);
    int v = atomic_load(&g_sgsr_tenths);
    if (!v) {
        float f = up_envf("DM_VK_UPSCALER_SGSR_SHARP", 2.0f);
        int initial = f == 1.6f ? 16 : f == 2.2f ? 22 : f == 2.4f ? 24 : f == 2.0f ? 20 : -1;
        int empty = 0;
        atomic_compare_exchange_strong(&g_sgsr_tenths, &empty, initial);
        v = atomic_load(&g_sgsr_tenths);
    }
    return v;
}
static float up_sgsr_sharp(void) {
    // Preserve custom env.txt values outside the UI presets.
    int v = vk_sgsr_sharp_live(-1);
    return v < 0 ? up_envf("DM_VK_UPSCALER_SGSR_SHARP", 2.0f) : v * 0.1f;
}
static int upsq_off(void) { const char *b = getenv("DM_VK_UPSCALER_SQUARE_CS"); return b && !strcmp(b, "0"); }
static int upsq_listed(const char *key) {   // whether DM_VK_UPSCALER_SQUARE_CS lists the compute shader key (16 hex digits)
    static char l[1024]; static int init;
    if (!init) { init = 1; const char *e = getenv("DM_VK_UPSCALER_SQUARE_CS"); snprintf(l, sizeof l, "%s", e && strcmp(e, "0") ? e : "");
        if (l[0]) LOG("[vk] upscaler networks replaced by the chosen upscaler (bicubic if it is the game's): %s (DM_VK_UPSCALER_SQUARE_CS)", l); }
    for (const char *p = l; *p; ) { if (!strncmp(p, key, 16) && (p[16] == ',' || !p[16])) return 1; p = strchr(p, ','); if (!p) break; p++; }
    return 0;
}
// 1: a listed key; 2: the network's interface in a game that names the switch (the dispatch still checks its formats and sizes: upsq_run); 0: neither, or switched off
static int upsq_match(const vshader *s) {
    // The profile and explicit diagnostic key list are fixed at game start.
    // Only up_mode() changes at runtime, not the set of matching shaders.
    static int on = -1, off;
    if (on < 0) { off = upsq_off(); on = !off && (getenv("DM_VK_UPSCALER") || getenv("DM_VK_UPSCALER_SQUARE"));
        if (off) LOG("[vk] DM_VK_UPSCALER_SQUARE_CS=0: a game's upscaler network runs as it is, whatever the upscaler chosen");
        else if (on) up_mode(); }
    if (s->stage != SH_CS || off) return 0;
    if (upsq_listed(s->key)) return 1;
    if (!on) return 0;
    return s->nsb == 1 && !(s->sb[0].flags & 1) && s->ntx == 1 && s->tx[0].type == 3 && s->tx[0].array <= 1 && !s->tx[0].separate
        && s->nim == 1 && s->im[0].type == 3 && s->im[0].array <= 1 && s->im[0].flags == 7 ? 2 : 0;   // images' flags 7: loaded and stored, no atomics
}
static int upsq_init(void) {   // the bilinear shader, the sampler, the layouts and the bilinear pipeline, once; 0 when they cannot be made (the network then runs)
    static int failed; if (g_upsq_p) return 1; if (failed) return 0;
    VkShaderModuleCreateInfo mc = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof k_upsq_cs, .pCode = k_upsq_cs};
    VkSamplerCreateInfo sc = {.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR, .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
                              .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    VkDescriptorSetLayoutBinding b[2] = {{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL}, {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL}};
    VkDescriptorSetLayoutCreateInfo dl = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2, .pBindings = b};
    VkPushConstantRange pr = {VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(up_pc)};   // the upscalers' 80 bytes; the bilinear and movie resamplers read the first 8 (their size)
    VkPipelineLayoutCreateInfo pl = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pushConstantRangeCount = 1, .pPushConstantRanges = &pr};
    int ok = vkCreateShaderModule(g_vk.dev, &mc, NULL, &g_upsq_m) == VK_SUCCESS && vkCreateSampler(g_vk.dev, &sc, NULL, &g_upsq_smp) == VK_SUCCESS
          && vkCreateDescriptorSetLayout(g_vk.dev, &dl, NULL, &g_upsq_dsl) == VK_SUCCESS;
    pl.pSetLayouts = &g_upsq_dsl;
    ok = ok && vkCreatePipelineLayout(g_vk.dev, &pl, NULL, &g_upsq_pl) == VK_SUCCESS;
    VkComputePipelineCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .layout = g_upsq_pl,
                                      .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = g_upsq_m, .pName = "main"}};
    ok = ok && vkCreateComputePipelines(g_vk.dev, pcache(), 1, &ci, NULL, &g_upsq_p) == VK_SUCCESS;
    if (!ok) { failed = 1; g_upsq_p = VK_NULL_HANDLE; RED_ONCE(126, "upscaler replacement: its shader, layouts or pipeline could not be made: the network runs"); }
    return ok;
}
typedef struct { const uint32_t *code; size_t size; } up_module;
static int up_compile(int k, up_module module) {
    VkShaderModuleCreateInfo mc = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = module.size, .pCode = module.code};
    VkShaderModule m = VK_NULL_HANDLE;
    if (vkCreateShaderModule(g_vk.dev, &mc, NULL, &m) != VK_SUCCESS) return 0;
    VkComputePipelineCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .layout = g_upsq_pl,
        .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = m, .pName = "main"}};
    VkResult result = vkCreateComputePipelines(g_vk.dev, pcache(), 1, &ci, NULL, &g_up_p[k]);
    vkDestroyShaderModule(g_vk.dev, m, NULL);
    return result == VK_SUCCESS;
}
static VkPipeline up_pipe(int k) {   // UP_BICUBIC, UP_SGSR, UP_FSR (EASU), UP_RCAS or UP_BILINEAR, made at first use; VK_NULL_HANDLE when it cannot be (the network then runs)
    if (!upsq_init()) return VK_NULL_HANDLE;
    if (k == UP_BILINEAR) return g_upsq_p;
    if (g_up_p[k] || g_up_failed[k]) return g_up_p[k];
    // Shader pointer and length stay paired for every pipeline variant.
#define UP_SHADER(id, spv) [id] = {spv, sizeof spv}
    static const up_module modules[UP_PIPE_COUNT] = {
        UP_SHADER(UP_BICUBIC, k_up_bicubic), UP_SHADER(UP_SGSR, k_up_sgsr), UP_SHADER(UP_FSR, k_up_easu),
        UP_SHADER(UP_RCAS, k_up_rcas), UP_SHADER(UP_FXAA, k_up_fxaa), UP_SHADER(UP_SGSR_DIRECT, k_up_sgsr_direct),
        UP_SHADER(UP_RCAS_DIRECT, k_up_rcas_direct), UP_SHADER(UP_FXAA_DIRECT, k_up_fxaa_direct)
    };
    static const up_module plain[UP_PIPE_COUNT] = {
        UP_SHADER(UP_SGSR, k_up_sgsr_plain), UP_SHADER(UP_SGSR_DIRECT, k_up_sgsr_direct_plain),
        UP_SHADER(UP_FXAA, k_up_fxaa_plain), UP_SHADER(UP_FXAA_DIRECT, k_up_fxaa_direct_plain)
    };
#undef UP_SHADER
    int ok;
    if (!plain[k].code) ok = up_compile(k, modules[k]);
    else {
        const char *opt = getenv("DM_VK_UP_TILES");
        int tiled = !vk_safe() && (!opt || strcmp(opt, "0"));
        ok = tiled && up_compile(k, modules[k]);
        if (!ok) {
            if (tiled) LOG("[RED] [vk] upscaler: shared shader creation failed, trying per-pixel shader");
            tiled = 0;
            ok = up_compile(k, plain[k]);
        }
        if (ok) g_up_tiled[k] = tiled;
        if (ok) LOG("[vk] upscaler: stage=%s direct=%d tiles=%d",
            k == UP_SGSR || k == UP_SGSR_DIRECT ? "SGSR" : "FXAA", k >= UP_SGSR_DIRECT, tiled);
    }
    if (!ok) {
        g_up_p[k] = VK_NULL_HANDLE; g_up_failed[k] = 1;
        const char *name = k == UP_SGSR_DIRECT ? "GSR direct" : k == UP_RCAS_DIRECT ? "RCAS direct" : k == UP_FXAA_DIRECT ? "FXAA direct" :
                           k == UP_RCAS ? "FSR 1's RCAS pass" : k == UP_FXAA ? "FXAA" : k_up_what[k];
        LOG("[RED] [vk] upscaler %s: its pipeline could not be made: %s", name,
            k >= UP_SGSR_DIRECT ? "using the intermediate" : k == UP_FXAA ? "no FXAA" : "the game's network runs instead");
    }
    return g_up_p[k];
}
// A storage intermediate at the output's size (usage: storage and what reads it next); the one it replaces goes when the current chunk completes
static int up_img_format(up_img *t, uint32_t w, uint32_t h, VkImageUsageFlags usage, VkFormat format) {
    if (t->img && t->w == w && t->h == h && t->format == format) return 1;
    VkImageCreateInfo ic = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = format, .extent = {w, h, 1}, .mipLevels = 1, .arrayLayers = 1,
                            .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_STORAGE_BIT | usage,
                            .sharingMode = VK_SHARING_MODE_EXCLUSIVE, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED};
    VkImage img = VK_NULL_HANDLE; VkDeviceMemory mem = VK_NULL_HANDLE; VkImageView iv = VK_NULL_HANDLE; VkMemoryRequirements mr;
    int ok = vkCreateImage(g_vk.dev, &ic, NULL, &img) == VK_SUCCESS;
    if (ok) { vkGetImageMemoryRequirements(g_vk.dev, img, &mr); uint32_t mt = vkb_mem_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        VkMemoryAllocateInfo ma = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = mt == UINT32_MAX ? vkb_mem_type(mr.memoryTypeBits, 0) : mt};
        ok = vkAllocateMemory(g_vk.dev, &ma, NULL, &mem) == VK_SUCCESS && vkBindImageMemory(g_vk.dev, img, mem, 0) == VK_SUCCESS; }
    VkImageViewCreateInfo vc = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = format,
                                .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    ok = ok && vkCreateImageView(g_vk.dev, &vc, NULL, &iv) == VK_SUCCESS;
    VkCommandBuffer c = ok ? cb() : VK_NULL_HANDLE;
    if (!c) { if (iv) vkDestroyImageView(g_vk.dev, iv, NULL); if (img) vkDestroyImage(g_vk.dev, img, NULL); if (mem) vkFreeMemory(g_vk.dev, mem, NULL);
        if (format == VK_FORMAT_R16G16B16A16_SFLOAT) {
            RED_ONCE(127, "upscaler replacement: no %ux%u intermediate: the network runs", w, h);
        }
        return 0; }
    VkImageMemoryBarrier b = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_GENERAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = img, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
    if (t->img) { dead_add(1, (uint64_t)t->iv); dead_add(3, (uint64_t)t->img); dead_add(4, (uint64_t)t->mem); }
    t->img = img; t->mem = mem; t->iv = iv; t->w = w; t->h = h; t->format = format;
    return 1;
}
static int up_img_at(up_img *t, uint32_t w, uint32_t h, VkImageUsageFlags usage) {
    return up_img_format(t, w, h, usage, VK_FORMAT_R16G16B16A16_SFLOAT);
}
static VkDescriptorSet upsq_set_to(VkImageView src, VkImageView dst) {   // one of the current chunk's own sets, written now (as bcd_set): src sampled, dst stored
    chunk *c = cur(); if (!c) return VK_NULL_HANDLE;
    if (c->ups_used == c->nups) {
        VkDescriptorSet s = ds_alloc(g_upsq_dsl); if (!s) return VK_NULL_HANDLE;
        if (c->nups == c->cups) { c->cups = c->cups ? 2 * c->cups : 4; c->ups = realloc(c->ups, (size_t)c->cups * sizeof *c->ups); }
        c->ups[c->nups++] = s;
    }
    VkDescriptorSet set = c->ups[c->ups_used++];
    VkDescriptorImageInfo ii[2] = {{g_upsq_smp, src, VK_IMAGE_LAYOUT_GENERAL}, {VK_NULL_HANDLE, dst, VK_IMAGE_LAYOUT_GENERAL}};
    VkWriteDescriptorSet w[2] = {{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &ii[0], NULL, NULL},
                                 {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &ii[1], NULL, NULL}};
    vkUpdateDescriptorSets(g_vk.dev, 2, w, 0, NULL);
    return set;
}
#include "up_dependency.h"
#include "sgsr_patch.h"
#include "sgsr_route.h"

static void sgsr_report(enum sgsr_route route, const vtex *src, const vtex *dst, uint64_t frame) {
    static uint64_t last_frame, direct_count, fallback_count;
    static int reason = -1;
    static uint32_t width, height;
    if (route == SGSR_STORE) direct_count++; else fallback_count++;
    if (reason == (int)route && width == src->w && height == src->h && frame - last_frame < 150) return;
    reason = (int)route; last_frame = frame; width = src->w; height = src->h;
    LOG("[perf] sgsr_route frame=%llu reason=%s direct_total=%llu other_total=%llu extended=%d src=%ux%u dst=%ux%u",
        (unsigned long long)frame, sgsr_route_name(route), (unsigned long long)direct_count,
        (unsigned long long)fallback_count, (int)g_vk_feat.shaderStorageImageExtendedFormats,
        src->w,src->h,dst->w,dst->h);
}
static int up_pass(VkCommandBuffer c, VkPipeline p, VkImageView src, VkImageView dst, const up_pc *pc, int after_gsr) {
    VkDescriptorSet set = upsq_set_to(src, dst); if (!set) return 0;
    if (after_gsr) up_compute_dependency(c);
    else cb_barrier();
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, p);
    vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, g_upsq_pl, 0, 1, &set, 0, NULL);
    vkCmdPushConstants(c, g_upsq_pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof *pc, pc);
    vkCmdDispatch(c, (pc->w + 7) / 8, (pc->h + 7) / 8, 1);
    return 1;
}
static uint32_t up_bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static int up_final_direct(void) {
    static int enabled = -1;
    if (enabled < 0) {
        const char *opt = getenv("DM_VK_UP_FINAL_DIRECT");
        enabled = !opt || strcmp(opt, "0");
    }
    return enabled;
}
// In place of a network's dispatch, with what stage_set noted: 1 when recorded, 0 when it cannot be or the game's network is chosen (the caller dispatches the network)
static int upsq_run(const vshader *sh) {
    vtex *s = g_upsq_src, *d = g_upsq_dst; VkImageView siv = g_upsq_src_iv;
    g_up_post = NULL;   // (set below only for this dispatch, when its network runs)
    if (!s || !d || !siv || s == d || s->conv || d->conv || s->samples > 1 || d->samples > 1 || d->type != VK_IMAGE_TYPE_2D || d->aspect != VK_IMAGE_ASPECT_COLOR_BIT || d->w < s->w || d->h < s->h) return 0;
    if (s->fmt != VK_FORMAT_E5B9G9R9_UFLOAT_PACK32 || d->fmt != VK_FORMAT_B10G11R11_UFLOAT_PACK32) {   // not the NDSR networks' square-root input
        if (sh->upsq == 1) RED_ONCE(128, "upscaler replacement: input format %d and output format %d are not the pair it decodes (E5B9G9R9 square-root colour in, B10G11R11 out): the network runs", s->fmt, d->fmt);
        return 0; }
    uint64_t probe_frame = atomic_load_explicit(&g_presents, memory_order_relaxed) + 1;
    oc_tp_stats probe;
    if (oc_tp_finish(&g_temporal_probe, probe_frame, s->w, s->h, &probe))
        LOG("[perf] temporal_probe frame=%llu scene=%ux%u output=%ux%u passes=%u depth_passes=%u first_depth_vk=%u "
            "rg_passes=%u first_rg_vk=%u rg_slot_mask=%u paired_passes=%u cs_rg_binds=%u first_cs_vk=%u motion=unknown jitter=unknown",
            (unsigned long long)probe_frame, s->w, s->h, d->w, d->h, probe.passes, probe.depth, probe.first_depth_fmt,
            probe.rg, probe.first_rg_fmt, probe.rg_slots, probe.paired, probe.cs_rg, probe.first_cs_fmt);
    // Only the replay thread publishes these dimensions. Avoid four atomic
    // stores per dispatch while the scene and output sizes stay the same.
    static uint32_t said_sw, said_sh, said_dw, said_dh;
    if (said_sw != s->w || said_sh != s->h || said_dw != d->w || said_dh != d->h) {
        said_sw = s->w; said_sh = s->h; said_dw = d->w; said_dh = d->h;
        atomic_store(&g_up_size[0], s->w); atomic_store(&g_up_size[1], s->h); atomic_store(&g_up_size[2], d->w); atomic_store(&g_up_size[3], d->h);
        LOG("[vk] upscaler network %s (%s): s%llu %ux%u (vk%d) to s%llu %ux%u (vk%d)", sh->key, sh->upsq == 1 ? "listed" : "by its interface",
            (unsigned long long)s->serial, s->w, s->h, s->fmt, (unsigned long long)d->serial, d->w, d->h, d->fmt); }
    // The scene at the output's own size (Ocarina of Time's 3D resolution at the output's rows, where its 8df148d58b7cbe8e still runs): nothing to scale, so no replacement
    // has a job; the game's network runs whatever is chosen, its sizes are the in-game menu's and FXAA follows it as after any network dispatch (upsq_post)
    if (d->w == s->w && d->h == s->h) { g_up_post = d; return 0; }
    int m = up_mode(); if (m == UP_GAME && sh->upsq == 1) m = UP_BICUBIC;   // a listed key is replaced whatever is chosen
    if (m == UP_GAME) { g_up_post = d; return 0; }   // the network runs (FXAA after it: upsq_post)
    // Snapshot the menu once so a toggle cannot change the last pass mid-dispatch.
    const int aa = aa_mode(), fxaa = aa != AA_GAME;
    static int allow_direct = -1, direct_last = -1, compute_dep;
    if (allow_direct < 0) {
        const char *opt = getenv("DM_VK_SGSR_DIRECT");
        allow_direct = !opt || strcmp(opt, "0");
        opt = getenv("DM_VK_UP_DEP");
        compute_dep = !vk_safe() && (!opt || strcmp(opt, "0"));
    }
    VkFormatProperties ip, op, tp; dm_format_props(g_vk.pd, s->fmt, &ip); dm_format_props(g_vk.pd, d->fmt, &op);
    // The pair of formats and the image type were checked above. Probe the
    // actual packed destination, retaining the original safe-mode policy.
    const int extended = g_vk_feat.shaderStorageImageExtendedFormats;
    const int linear = (ip.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0;
    const int packed_store = (op.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) != 0;
    const int storage = (d->usage & VK_IMAGE_USAGE_STORAGE_BIT) != 0;
    const int can_store = extended && d->layers == 1 && storage && s->img != d->img && linear && packed_store;
    enum sgsr_route sg = SGSR_OFF;
    if (m == UP_SGSR)
        sg = sgsr_route_check(allow_direct, fxaa, !extended && vk_safe(), extended, d->layers,
                              storage, s->img == d->img, linear, packed_store);
    if (sg == SGSR_STORE) {
        VkPipeline direct = up_pipe(UP_SGSR_DIRECT);
        VkImageView dst = direct ? storage_view(d, NULL, VK_IMAGE_VIEW_TYPE_2D, d->fmt) : VK_NULL_HANDLE;
        VkCommandBuffer cmd = dst ? cb() : VK_NULL_HANDLE;
        up_pc pc = {.w = d->w, .h = d->h, .sharp = up_sgsr_sharp(), .flags = 1u | sgsr_patch_flag(s->w,s->h,d->w,d->h)};
        if (cmd && up_pass(cmd, direct, siv, dst, &pc, 0)) {
            g_sgsr_dispatches++;
            if (g_up_tiled[UP_SGSR_DIRECT] && (pc.flags & SGSR_COMPACT_PATCH)) g_sgsr_compact++;
            cb_barrier(); bf_reset();
            crumb('c', k_up_name[m], "direct", (d->w+7)/8, (d->h+7)/8);
            sgsr_report(SGSR_STORE, s, d, probe_frame);
            if (direct_last != 1) LOG("[vk] upscaler: SGSR direct=1 input=%ux%u output=%ux%u", s->w,s->h,d->w,d->h);
            direct_last = 1;
            g_upsq_n++;
            return 1;
        }
        sg = !direct ? SGSR_PIPE : !dst ? SGSR_VIEW : !cmd ? SGSR_CMD : SGSR_BIND;
    }
    if (m == UP_SGSR) sgsr_report(sg, s, d, probe_frame);
    if (m == UP_SGSR && direct_last != 0) {
        LOG("[vk] upscaler: SGSR direct=0 fxaa=%d", fxaa);
        direct_last = 0;
    }
    dm_format_props(g_vk.pd, VK_FORMAT_R16G16B16A16_SFLOAT, &tp);
    const int can_blit = (op.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT) && (d->usage & VK_IMAGE_USAGE_TRANSFER_DST_BIT) &&
                         (tp.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT);
    if (!(ip.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) ||
        !(tp.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) || !(tp.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) {
        RED_ONCE(129, "upscaler replacement: cannot filter format %d or store and sample RGBA16F: the network runs", s->fmt); return 0; }
    float rcas = m == UP_FSR ? up_envf("DM_VK_UPSCALER_FSR_SHARP", 0.25f) : -1;
    VkPipeline p1 = up_pipe(m), p2 = m == UP_FSR && rcas >= 0 ? up_pipe(UP_RCAS) : VK_NULL_HANDLE, pf = fxaa ? up_pipe(UP_FXAA) : VK_NULL_HANDLE;
    const VkImageUsageFlags use = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (!p1 || (m == UP_FSR && rcas >= 0 && !p2)) return 0;
    // Only the last pass can target the game image. In a three-pass chain RCAS
    // still writes FP16 for FXAA.
    VkPipeline final_pipe = VK_NULL_HANDLE;
    VkImageView final_dst = VK_NULL_HANDLE;
    if (can_store && up_final_direct() && (pf || p2) && (tp.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT)) {
        final_pipe = up_pipe(pf ? UP_FXAA_DIRECT : UP_RCAS_DIRECT);
        if (final_pipe) final_dst = storage_view(d, NULL, VK_IMAGE_VIEW_TYPE_2D, d->fmt);
    }
    if (!final_dst && !can_blit) return 0;
    // Only light FXAA opts into packed input. The direct SGSR shader stores
    // R11G11B10 without squaring when flags=0. FXAA does the single square.
    // Never bind an FP16 pipeline to the packed view, even on fallback.
    int packed = 0;
    static uint32_t failed_w, failed_h;
    if (aa == AA_LIGHT && pf && m == UP_SGSR && allow_direct && final_dst &&
        (op.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) &&
        (op.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) &&
        (d->w != failed_w || d->h != failed_h)) {
        VkPipeline packed_pass = up_pipe(UP_SGSR_DIRECT);
        if (packed_pass && up_img_format(&g_upsq_tmp, d->w, d->h, VK_IMAGE_USAGE_SAMPLED_BIT, d->fmt)) {
            p1 = packed_pass;
            packed = 1;
        } else {
            failed_w = d->w; failed_h = d->h;
            LOG("[RED] [vk] packed GSR intermediate unavailable, using RGBA16F");
        }
    }
    if ((!packed && !up_img_at(&g_upsq_tmp, d->w, d->h, use)) || ((p2 && pf) && !up_img_at(&g_up_mid, d->w, d->h, use))) return 0;
    VkCommandBuffer c = cb(); if (!c) return 0;
    // The passes in order, each into the other intermediate: the upscaler (FSR: EASU, then RCAS), then FXAA; the last one squares (bilinear's shader squares itself, so FXAA
    // after it reads through square roots)
    VkPipeline pass[3]; up_pc pc[3]; int n = 0;
    memset(pc, 0, sizeof pc);
    pass[n] = p1; pc[n].w = d->w; pc[n].h = d->h;
    if (m == UP_SGSR) {
        pc[n].sharp = up_sgsr_sharp();
        pc[n].flags |= sgsr_patch_flag(s->w,s->h,d->w,d->h);
    }
    if (m == UP_FSR) {   // AMD's FsrEasuCon for the whole image (the input texture's size is the scene's)
        float sx = (float)s->w / d->w, sy = (float)s->h / d->h, rw = 1.0f / s->w, rh = 1.0f / s->h;
        float con[16] = {sx, sy, 0.5f * sx - 0.5f, 0.5f * sy - 0.5f, rw, rh, rw, -rh, -rw, 2 * rh, rw, 2 * rh, 0, 4 * rh, 0, 0};
        for (int i = 0; i < 16; i++) pc[n].con[i] = up_bits(con[i]);
    }
    if (m == UP_BILINEAR) { pc[n].con[0] = d->w; pc[n].con[1] = d->h; }   // (upscale_square.comp reads its size from the first 8 bytes, and squares)
    n++;
    if (p2) { pass[n] = p2; pc[n].w = d->w; pc[n].h = d->h; pc[n].sharp = rcas; n++; }
    if (pf) { pass[n] = pf; pc[n].w = d->w; pc[n].h = d->h; pc[n].flags = (m == UP_BILINEAR ? 2 : 0) | (aa == AA_LIGHT ? 4 : 0); n++; }
    pc[n - 1].flags |= 1;
    up_img *img[2] = {&g_upsq_tmp, &g_up_mid};
    // This route owns its intermediate. Other upscalers, blits and any
    // fallback retain the existing full synchronization.
    const int gsr_pair = compute_dep && m == UP_SGSR && pf && n == 2;
    int ok = 1, wrote_final = 0;
    for (int i = 0; i < n && ok; i++) {
        VkImageView src = i ? img[(i - 1) & 1]->iv : siv;
        if (i == n - 1 && final_dst && src != final_dst && up_pass(c, final_pipe, src, final_dst, &pc[i], i == 1 && gsr_pair)) {
            wrote_final = 1;
            break;
        }
        // up_pass can only fail before recording. Lazily allocate the second
        // scratch image for a two-pass fallback, never for a successful direct store.
        if (i == n - 1 && !can_blit) { ok = 0; break; }
        if (i == 1 && n == 2 && !up_img_at(&g_up_mid, d->w, d->h, use)) { ok = 0; break; }
        ok = up_pass(c, pass[i], src, img[i & 1]->iv, &pc[i], 0);
    }
    if (!ok) { bf_reset(); return 0; }   // (a pass may have bound its pipeline: the network's dispatch binds its own again)
    if (!wrote_final) {
        cb_barrier();
        const up_img *last = img[(n - 1) & 1];
        VkImageBlit bl = {{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {{0, 0, 0}, {(int32_t)d->w, (int32_t)d->h, 1}}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {{0, 0, 0}, {(int32_t)d->w, (int32_t)d->h, 1}}};
        vkCmdBlitImage(c, last->img, VK_IMAGE_LAYOUT_GENERAL, d->img, VK_IMAGE_LAYOUT_GENERAL, 1, &bl, VK_FILTER_NEAREST);
    }
    cb_barrier(); bf_reset();   // the next draw or dispatch binds its own state again (a compute pipeline and push constants through another layout)
    if (m == UP_SGSR) {
        g_sgsr_dispatches++;
        if (g_up_tiled[packed ? UP_SGSR_DIRECT : UP_SGSR] && (pc[0].flags & SGSR_COMPACT_PATCH)) g_sgsr_compact++;
    }
    static int last_final = -1;
    int route = (pf ? 4 : p2 ? 2 : 0) + wrote_final + (packed << 3) + (aa << 4) + (gsr_pair << 6);
    if (route != last_final && (pf || p2))
        LOG("[vk] upscaler: %s final_direct=%d output=%ux%u aa=%s mid_bits=%d compute_dep=%d", pf ? "FXAA" : "RCAS", wrote_final, d->w, d->h, k_aa_name[aa], packed ? 32 : 64, wrote_final && gsr_pair);
    last_final = route;
    crumb('c', k_up_name[m], pf ? "fxaa" : "", (d->w + 7) / 8, (d->h + 7) / 8);
    static int logged_mode = -1; static uint32_t logged_w;
    if (g_upsq_n++ < 4 || m * 2 + !!pf != logged_mode || s->w != logged_w) {
        logged_mode = m * 2 + !!pf; logged_w = s->w;
        LOG("[vk] upscaler network %s replaced (%s) by %s%s%s: s%llu %ux%u (vk%d) scaled to s%llu %ux%u (vk%d)", sh->key, sh->upsq == 1 ? "listed" : "by its interface", k_up_what[m],
            m == UP_FSR ? (p2 ? " (EASU + RCAS)" : " (EASU alone)") : "", pf ? ", then FXAA" : "", (unsigned long long)s->serial, s->w, s->h, s->fmt, (unsigned long long)d->serial, d->w, d->h, d->fmt); }
    return 1;
}
// The game network's packed linear output must be copied before FXAA reads
// its neighbourhood. Keep the filter input in FP16, but when possible let the
// last pass write directly back into the packed image. AA_GAME needs neither.
static void upsq_post(const vshader *sh) {
    vtex *d = g_up_post; g_up_post = NULL;
    if (!d) return;
    g_game_up_dispatches++;
    const int aa = aa_mode();
    if (aa == AA_GAME) return;
    VkFormatProperties op, tp;
    dm_format_props(g_vk.pd, d->fmt, &op);
    dm_format_props(g_vk.pd, VK_FORMAT_R16G16B16A16_SFLOAT, &tp);
    const VkImageUsageFlags use = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    const VkFormatFeatureFlags input = VK_FORMAT_FEATURE_BLIT_DST_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT | VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT;
    if ((tp.optimalTilingFeatures & input) != input || !(op.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT)
        || !(d->usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) {
        RED_ONCE(209, "FXAA after the game's upscaler network: its output (format %d) cannot be blitted here: no FXAA", d->fmt); return;
    }
    VkImageView dst = VK_NULL_HANDLE;
    VkPipeline pf = VK_NULL_HANDLE;
    if (up_final_direct() && !vk_safe() && g_vk_feat.shaderStorageImageExtendedFormats && d->layers == 1 &&
        d->fmt == VK_FORMAT_B10G11R11_UFLOAT_PACK32 && (d->usage & VK_IMAGE_USAGE_STORAGE_BIT) &&
        (op.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT)) {
        pf = up_pipe(UP_FXAA_DIRECT);
        if (pf) dst = storage_view(d, NULL, VK_IMAGE_VIEW_TYPE_2D, d->fmt);
    }
    if (!dst) {
        if (!(tp.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT) || !(op.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT)
            || !(d->usage & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) return;
        pf = up_pipe(UP_FXAA);
        if (!pf || !up_img_at(&g_upsq_tmp, d->w, d->h, use)) return;
    }
    if (!up_img_at(&g_up_mid, d->w, d->h, use)) return;
    VkCommandBuffer c = cb(); if (!c) return;   // (closes the dispatch run with its barrier: cs_chain_close)
    VkImageBlit bl = {{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {{0, 0, 0}, {(int32_t)d->w, (int32_t)d->h, 1}}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {{0, 0, 0}, {(int32_t)d->w, (int32_t)d->h, 1}}};
    cb_barrier();
    vkCmdBlitImage(c, d->img, VK_IMAGE_LAYOUT_GENERAL, g_up_mid.img, VK_IMAGE_LAYOUT_GENERAL, 1, &bl, VK_FILTER_NEAREST);
    up_pc pc = {.w = d->w, .h = d->h, .flags = 3 | (aa == AA_LIGHT ? 4 : 0)};   // square roots in, squares out
    if (!up_pass(c, pf, g_up_mid.iv, dst ? dst : g_upsq_tmp.iv, &pc, 0)) { bf_reset(); return; }
    if (!dst) {
        cb_barrier();
        vkCmdBlitImage(c, g_upsq_tmp.img, VK_IMAGE_LAYOUT_GENERAL, d->img, VK_IMAGE_LAYOUT_GENERAL, 1, &bl, VK_FILTER_NEAREST);
    }
    cb_barrier(); bf_reset();
    crumb('c', "fxaa", sh->key, (d->w + 7) / 8, (d->h + 7) / 8);
    static int last_route = -1;
    int route = 2 * aa + !!dst;
    if (last_route != route) {
        last_route = route;
        LOG("[vk] upscaler: game aa=%s final_direct=%d output=%ux%u", k_aa_name[aa], !!dst, d->w, d->h);
    }
    (void)sh;
}

// ---------------- nn::ndve's movie network: its picture through, its correction left out ----------------
// Ocarina of Time's title and opening movies go through nn::ndve (Movie/Ndve/Ndve-Nvn2-vid_seq5.dat): each movie frame is 14 dispatches, the colour conversion 49dff010b9832251
// (the decoded NV12 planes into a 1920x1080 RGBA8 picture), eleven of a U-Net over it, 5a7d69b067a7f011 (the U-Net's last convolution added to the picture, into a 1920x1080
// RGB10A2 image) and the resampler 4f41ccf24f163e0d (that image to 2560x1440 RGBA8, the picture the title draws its menu over). Qualcomm's compiler did not finish the U-Net's
// largest layer (e6be82d835fbe4d3, 2.2 MB of SPIR-V), so every dispatch of the model was left out and the movie behind the title menu stayed black. Now the colour
// conversion runs as the game made it, the U-Net stays left out, and its last convolution and the resampler are replaced by what they do to the picture without the
// network's correction (the residual the U-Net adds): the picture copied into the RGB10A2 image, and that image scaled to the resampler's output by a linear blit. The
// movie shows; what the network adds (its sharpening) is not there yet: the host's own engine of the model, as nvn_ndve.inc runs it on the Mac, is the way to it.
// The two are found by their keys, and their images as stage_set notes a replaced shader's first texture and first image (g_upsq_src, g_upsq_dst): the picture and the
// image for the last convolution, the image and the output for the resampler. DM_VK_NDVE=0 (env.txt): every dispatch of the model left out as before; =1: the game's run
static int ndve_mode(void) { static int m = -2; if (m == -2) { const char *e = getenv("DM_VK_NDVE"); m = e && *e == '0' ? 0 : e && *e == '1' ? 1 : 2; } return m; }   // 2: through
static int ndve_role(const char *key) {   // 3: the last convolution, 4: the resampler, replaced (upsq values of their own); 0: any other shader
    if (ndve_mode() != 2) return 0;
    if (!memcmp(key, "5a7d69b067a7f011", 16)) return 3;
    if (!memcmp(key, "4f41ccf24f163e0d", 16)) return 4;
    return 0;
}
static uint64_t g_ndve_through[2];   // movie frames: pictures copied, pictures resampled
// The resampler into an sRGB output, in one dispatch: shaders/ndve_resample.comp samples the picture bilinearly and stores through the output's UNORM view (storage_view),
// on the upscaler replacement's layout and sampler (upsq_init). It was a blit into a UNORM image of the output's size and a vkCmdCopyImage from it into the output:
// Qualcomm's driver (0x80320048) allocated GPU memory from the kernel inside that copy and freed it at the command pool's reset, a 2560x1440 picture every movie
// frame, and on the Odin 3 the two replay threads spent about 0.6 of a core there (simpleperf: vkCmdCopyImage → kgsl_sharedmem_alloc 24 % of the process's samples,
// vkResetCommandPool → ioctl_kgsl_sharedmem_free 18 %), while the game waited on them: the title held 24-40 fps with 1.5 ms of GPU work a frame
static const uint32_t k_ndve_rs_cs[] =
#include "shaders/ndve_resample.comp.inc"
;
static VkPipeline g_ndve_rs_p;
static int ndve_rs_init(void) {   // the pipeline, once; 0 when it cannot be made (the blit and copy then)
    static int failed; if (g_ndve_rs_p) return 1; if (failed || !upsq_init()) return 0;
    VkShaderModuleCreateInfo mc = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof k_ndve_rs_cs, .pCode = k_ndve_rs_cs};
    VkShaderModule m = VK_NULL_HANDLE; int ok = vkCreateShaderModule(g_vk.dev, &mc, NULL, &m) == VK_SUCCESS;
    VkComputePipelineCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .layout = g_upsq_pl,
                                      .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = m, .pName = "main"}};
    ok = ok && vkCreateComputePipelines(g_vk.dev, pcache(), 1, &ci, NULL, &g_ndve_rs_p) == VK_SUCCESS;
    if (m) vkDestroyShaderModule(g_vk.dev, m, NULL);
    if (!ok) { failed = 1; g_ndve_rs_p = VK_NULL_HANDLE; RED_ONCE(208, "nn::ndve movie network: the resampler's compute form could not be made: a blit and a copy instead"); }
    return ok;
}
static int ndve_rs_compute(vtex *s, vtex *d, VkFormat unorm) {   // 1 when recorded
    // the output, an sRGB target made without storage use, takes it once (vt_storage_up: STORAGE for views in its UNORM twin; the game's own resampler, which this
    // replaces, binds it to an image slot the same way)
    if (!g_upsq_src_iv || !ndve_rs_init() || !vt_storage_up(d)) return 0;
    VkImageView dv = storage_view(d, NULL, VK_IMAGE_VIEW_TYPE_2D, unorm); if (!dv) return 0;
    VkDescriptorSet set = upsq_set_to(g_upsq_src_iv, dv); VkCommandBuffer c = cb(); if (!set || !c) return 0;
    uint32_t pc[2] = {d->w, d->h};
    cb_barrier();
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, g_ndve_rs_p);
    vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, g_upsq_pl, 0, 1, &set, 0, NULL);
    vkCmdPushConstants(c, g_upsq_pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof pc, pc);
    vkCmdDispatch(c, (d->w + 7) / 8, (d->h + 7) / 8, 1);
    cb_barrier(); bf_reset();   // the next draw or dispatch binds its own state again
    crumb('c', "ndve_resample", "", (d->w + 7) / 8, (d->h + 7) / 8);
    (void)s; return 1;
}
static int ndve_run(const vshader *sh) {   // in place of the dispatch: 1 when recorded, 0 when it cannot be (the dispatch is then left out: its pipeline is never made)
    vtex *s = g_upsq_src, *d = g_upsq_dst; int rs = sh->upsq == 4;
    if (!s || !d || s == d || s->conv || d->conv || s->samples > 1 || d->samples > 1 || d->type != VK_IMAGE_TYPE_2D || s->aspect != VK_IMAGE_ASPECT_COLOR_BIT || d->aspect != VK_IMAGE_ASPECT_COLOR_BIT
        || s->w != 1920 || s->h != 1080 || d->w != (rs ? 2560u : 1920u) || d->h != (rs ? 1440u : 1080u)) {
        RED_ONCE(205, "nn::ndve movie network: %s's picture or image is not the model's (%s s%llu %ux%u vk%d, image s%llu %ux%u vk%d): its dispatch is left out", sh->key,
                 s ? "picture" : "no picture", (unsigned long long)(s ? s->serial : 0), s ? s->w : 0, s ? s->h : 0, s ? s->fmt : 0, (unsigned long long)(d ? d->serial : 0), d ? d->w : 0, d ? d->h : 0, d ? d->fmt : 0);
        return 0; }
    VkFormatProperties ip, op; dm_format_props(g_vk.pd, s->fmt, &ip); dm_format_props(g_vk.pd, d->fmt, &op);
    // the resampler writes the picture's values as they are through a UNORM view of its sRGB output (the shader stores rint(255 v) / 255), so a blit into that sRGB image,
    // which would encode them, goes into an RGBA8 UNORM image of the output's size instead and is copied across bit for bit (the formats are of one size)
    int srgb = d->fmt == VK_FORMAT_R8G8B8A8_SRGB || d->fmt == VK_FORMAT_B8G8R8A8_SRGB;
    VkFormat bf = srgb ? (d->fmt == VK_FORMAT_R8G8B8A8_SRGB ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_B8G8R8A8_UNORM) : d->fmt;
    VkFormatProperties bp; dm_format_props(g_vk.pd, bf, &bp);
    if (!(ip.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT) || (rs && !(ip.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT))
        || !((srgb ? bp : op).optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT) || !(s->usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) || !(d->usage & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
        RED_ONCE(206, "nn::ndve movie network: the GPU cannot blit format %d into format %d (%s): its dispatch is left out", s->fmt, srgb ? bf : d->fmt, sh->key); return 0; }
    static int rs_cs = -1; if (rs_cs < 0) { const char *e = getenv("DM_VK_NDVE_RS_CS"); rs_cs = !(e && *e == '0'); }   // DM_VK_NDVE_RS_CS=0: the blit and copy, as before
    { const char *f = getenv("DM_VK_NDVE_FLIP"); if (f && *f == '1') rs_cs = 0; }   // the flip test is the blit's
    if (rs && srgb && rs_cs && ndve_rs_compute(s, d, bf)) {
        if (!g_ndve_through[rs]++) LOG("[vk] nn::ndve movie network: %s replaced: s%llu %ux%u (vk%d) scaled into s%llu %ux%u (vk%d) by a compute pass through its UNORM view; the U-Net "
                                       "stays left out, so the movie shows without its correction (gfx_vk_upsq.inc)", sh->key, (unsigned long long)s->serial, s->w, s->h, s->fmt,
                                       (unsigned long long)d->serial, d->w, d->h, d->fmt);
        return 1;
    }
    static struct { VkImage img; VkDeviceMemory mem; uint32_t w, h; VkFormat f; } t;   // the UNORM image an sRGB output's blit goes into, kept while its size and format stay
    if (srgb && (!t.img || t.w != d->w || t.h != d->h || t.f != bf)) {
        VkImageCreateInfo ic = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = bf, .extent = {d->w, d->h, 1}, .mipLevels = 1, .arrayLayers = 1,
                                .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                .sharingMode = VK_SHARING_MODE_EXCLUSIVE, .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED};
        VkImage img = VK_NULL_HANDLE; VkDeviceMemory mem = VK_NULL_HANDLE; VkMemoryRequirements mr;
        int ok = vkCreateImage(g_vk.dev, &ic, NULL, &img) == VK_SUCCESS;
        if (ok) { vkGetImageMemoryRequirements(g_vk.dev, img, &mr); uint32_t mt = vkb_mem_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            VkMemoryAllocateInfo ma = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = mt == UINT32_MAX ? vkb_mem_type(mr.memoryTypeBits, 0) : mt};
            ok = vkAllocateMemory(g_vk.dev, &ma, NULL, &mem) == VK_SUCCESS && vkBindImageMemory(g_vk.dev, img, mem, 0) == VK_SUCCESS; }
        VkCommandBuffer c0 = ok ? cb() : VK_NULL_HANDLE;
        if (!c0) { if (img) vkDestroyImage(g_vk.dev, img, NULL); if (mem) vkFreeMemory(g_vk.dev, mem, NULL); RED_ONCE(207, "nn::ndve movie network: no %ux%u image for the resampler's blit: left out", d->w, d->h); return 0; }
        VkImageMemoryBarrier b = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_GENERAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = img, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        vkCmdPipelineBarrier(c0, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
        if (t.img) { dead_add(3, (uint64_t)t.img); dead_add(4, (uint64_t)t.mem); }
        t.img = img; t.mem = mem; t.w = d->w; t.h = d->h; t.f = bf;
    }
    VkCommandBuffer c = cb(); if (!c) return 0;
    cb_barrier();
    VkImageBlit bl = {{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {{0, 0, 0}, {(int32_t)s->w, (int32_t)s->h, 1}}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {{0, 0, 0}, {(int32_t)d->w, (int32_t)d->h, 1}}};
    { const char *f = getenv("DM_VK_NDVE_FLIP"); if (rs && f && *f == '1') { bl.dstOffsets[0].y = (int32_t)d->h; bl.dstOffsets[1].y = 0; } }   // a test: the resampler's output upside down
    vkCmdBlitImage(c, s->img, VK_IMAGE_LAYOUT_GENERAL, srgb ? t.img : d->img, VK_IMAGE_LAYOUT_GENERAL, 1, &bl, rs ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
    if (srgb) { cb_barrier(); VkImageCopy cp = {{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {d->w, d->h, 1}};
        vkCmdCopyImage(c, t.img, VK_IMAGE_LAYOUT_GENERAL, d->img, VK_IMAGE_LAYOUT_GENERAL, 1, &cp); }
    cb_barrier(); bf_reset();   // the next draw or dispatch binds its own state again
    crumb('c', rs ? "ndve_resample_blit" : "ndve_picture_copy", "", d->w, d->h);
    if (!g_ndve_through[rs]++) LOG("[vk] nn::ndve movie network: %s replaced: s%llu %ux%u (vk%d) %s s%llu %ux%u (vk%d); the U-Net between them stays left out, so the movie shows "
                                   "without its correction (gfx_vk_upsq.inc)", sh->key, (unsigned long long)s->serial, s->w, s->h, s->fmt, rs ? "scaled into" : "copied into",
                                   (unsigned long long)d->serial, d->w, d->h, d->fmt);
    return 1;
}
