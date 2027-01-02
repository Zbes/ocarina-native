// ---------------- A game's upscaler network in three parts, its matrix work apart (included by gfx_vk.c after gfx_vk_upsq.inc) ----------------
// Ocarina of Time's NDSR networks (gfx_vk_upsq.inc; one a range of render sizes: fa3033d05c0a41d6 at 1440x810, 8df148d58b7cbe8e at 1707x960, aad7ea7e5c02f41d at 1280x720
// and 1365x768, b106afba1a18faa9 at 1120x630 and 1194x672, 04135bb812a0d66e at 960x540; each size of one its own count of workgroups: aad7ea7e5c02f41d and b106afba1a18faa9
// 40x23 at their first size, 43x24 at their second) are the frame's largest compute step: about 5 ms of the Odin 3's GPU frame at 810 rows, which the bilinear replacement gives back as 3-6
// fps at the tour's places. Their matrix work (176 to 192 HMMA calls between two workgroup barriers) runs on the Odin 3's NPU in 1.5 ms at 810 rows; the rest (the tile
// read from the scene, the output's blend) stays on the GPU. dm/android/tools/spv_npu_split.py cuts each network at pack time into the overlay (spv.over,
// over_init): <key>.npu_in.spv (up to the matrix work, each workgroup's tile written to the dump buffer), <key>.npu_mid.spv and .npu_mid.qcom.spv (the matrix work alone,
// from the dump to the result buffer: the GPU's stand-in for the NPU) and <key>.npu_out.spv (the network with the matrix work's results read from the result buffer),
// and <key>.npu.json (tile_words, local_size, the frame layout, the network's shape for npu_rt.c). Set 0 is the network's own; set 1 holds the buffers: 0 the dump,
// 1 the result, 2 the weights (spv_npu_split.py).
// DM_VK_NPU:
//   0 / unset  the network as it is
//   gpu        the three parts in turn on the GPU, where the overlay has them: the same picture as the network's, bit for bit, through the buffers the NPU shares
//   npu        the middle on the NPU (npu_rt.c), once its runtime is in <files>/npu (the launcher's NPU section) and the NPU's device is there. A network's first dispatch
//              runs the in-part copying its weights out, then the network whole (the frame waits for the copy once); an NPU thread keeps the weights and builds the graph
//              for that count of workgroups (or loads it as compiled at an earlier start) while the network runs whole. Each other count of the network (another of its
//              sizes: the Dynamic 3D resolution walks them) gets its own graph from the kept weights the same way, the network whole meanwhile, and every graph made stays
//              (npu_size): a size taken again runs on the NPU at once. Then each dispatch records the in-part, a barrier to the host and event A, a wait for event B and the
//              out-part. The NPU thread sees A set, runs the middle from the dump into the result (mapped memory both) and sets B. The GPU processes independent
//              rows while the NPU works and resets both events after the out-part. A chunk that completes without its in-part having run is skipped.
// DM_VK_NPU_CHECK=n: every n-th network dispatch run split is run whole as well, on the same input, and the two outputs compared (the frame waits for it: a diagnostic)
// DM_VK_NPU_SAVE=n: the n-th one's buffers (the dump, the result, the network's weights) written to <external files>/npu_<key>_{dump,res,wts}.bin, with the group counts in
// npu_<key>.txt: what the NPU's network is checked against (game data: they go to the work folder, never into the repository)
enum { NPU_OFF, NPU_GPU, NPU_NPU };
#include "npu_balance.h"
static _Atomic unsigned g_npu_epoch;
static void npu_report_send(int state, uint64_t count);
static _Atomic int g_npu_m = -1;   // the mode in effect: DM_VK_NPU's at the first call, then the in-game menu's (vk_npu_live)
static _Atomic int g_npu_base_unavailable;
static int npu_mode(void) {
    int m = atomic_load(&g_npu_m); if (m >= 0) return m;
    const char *e = getenv("DM_VK_NPU"); m = NPU_OFF;
    if (e && *e && strcmp(e, "0")) { if (!strcmp(e, "gpu")) m = NPU_GPU; else if (!strcmp(e, "npu")) m = NPU_NPU; else LOG("[RED] [vk] DM_VK_NPU=%s: not gpu or npu: the upscaler network runs whole", e); }
    int was = -1; if (!atomic_compare_exchange_strong(&g_npu_m, &was, m)) return was;   // the menu's choice came first
    if (m) LOG("[vk] DM_VK_NPU=%s: the upscaler network in three parts where the overlay has them (spv_npu_split.py), its matrix work on the %s", e, m == NPU_NPU ? "NPU (npu_rt.c)" : "GPU");
    return m;
}
// The in-game menu's switch (GameMenu.java, front_android.c n_live): 1 the matrix work on the NPU (DM_VK_NPU=npu), 0 the network whole on the GPU, from the next dispatch
// on; -1 only reads. -> 1 / 0, or -1 where the menu has none: the launcher wrote no DM_VK_NPU (its NPU runtime not downloaded, or not a game whose upscaler it offers),
// DM_VK_NPU=gpu (a test). Turned on after the start, the next dispatch reads the weights back and the NPU thread makes the graph,
// as at a start (npu_run_npu, weights not read); its buffers are made mapped, as the NPU's are (npu_bufs), when they are first made under it. Turned off, what was made stays for
// the next time; a run in flight completes, and its chunk's wait was recorded with it
int vk_npu_live(int v) {
    if (!getenv("DM_VK_NPU")) return -1;   // QNN decides availability, as at startup
    int m = npu_mode(); if (m == NPU_GPU) return -1;
    int want = v > 0 ? NPU_NPU : NPU_OFF;
    if (v >= 0 && want != m) {
        atomic_fetch_add(&g_npu_epoch, 1);
        atomic_store(&g_npu_m, want); m = want;
        npu_report_send(m == NPU_NPU ? NPU_STAT_WAITING : NPU_STAT_OFF, 0);
        LOG("[vk] DM_VK_NPU: the upscaler network's matrix work %s (the in-game menu)", m == NPU_NPU ? "on the NPU from the next dispatch" : "back on the GPU: the network whole"); }
    return m == NPU_NPU;
}
#include "npu_rt.h"
// One count of workgroups of a network on the NPU (NPU_NPU): its graph's state, 1 being made, 2 ready, -1 not to be (the network runs whole at that size); its session
typedef struct { uint32_t gx, rows; _Atomic int st; npu_sess *sess; } npu_size;
#define NPU_SIZES 6   // graphs a network keeps, one a dispatch size: the variable resolution's walk (630 to 360 since 1.9.10) can ask for most of them, so each new size is logged with its slot; a size past them runs whole on the GPU (the RED line below), which the log then shows
void dm_render_rows_busy(int d);   // loader.c
// wst: the network's weights (NPU_NPU), 0 not read yet, 1 being read (the in-part that copies them recorded), 2 kept in w, -1 not to be (the network runs whole at every size)
typedef struct { char key[17]; uint32_t words, ls; VkPipelineLayout pl; VkPipeline p[3], pw; lmod *m[3]; int failed; _Atomic int wst; uint32_t w[4096]; npu_size sz[NPU_SIZES]; int nsz;
                uint32_t base, in_step, in_extra, in_x, in_x_extra, out_step, out_x, in_pitch, out_pitch; npu_shape sh; } npu_net;   // the frame layout (spv_npu_split.py): where tiles and blocks lie in the dump and the result; the tile's row pitches (halves); the network's shape   // pw: the in-part copying the weights too (SpecId 901)
#define NPU_NETS 8
static npu_net g_npu_net[NPU_NETS]; static int g_npu_nnet;
static VkDescriptorSetLayout g_npu_dsl; static VkDescriptorPool g_npu_dp; static VkDescriptorSet g_npu_set;
typedef struct { VkBuffer b; VkDeviceMemory m; VkDeviceSize n; void *map; } npu_buf;   // map: the dump and the result mapped, for the NPU (NPU_NPU)
enum { NPU_DUMP, NPU_RES, NPU_WTS, NPU_NB };
static npu_buf g_npu_b[NPU_NB];
static uint64_t g_npu_runs;   // network dispatches run split
static const char *const k_npu_part[3] = {"npu_in", "npu_mid", "npu_out"};
static int npu_init(void) {   // set 1's layout and a pool for its sets, once
    static int failed; if (g_npu_dsl) return 1; if (failed) return 0;
    VkDescriptorSetLayoutBinding b[NPU_NB];
    for (int i = 0; i < NPU_NB; i++) b[i] = (VkDescriptorSetLayoutBinding){(uint32_t)i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL};
    VkDescriptorSetLayoutCreateInfo dl = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = NPU_NB, .pBindings = b};
    VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 16 * NPU_NB};
    VkDescriptorPoolCreateInfo pc = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 16, .poolSizeCount = 1, .pPoolSizes = &ps};
    if (vkCreateDescriptorSetLayout(g_vk.dev, &dl, NULL, &g_npu_dsl) != VK_SUCCESS || vkCreateDescriptorPool(g_vk.dev, &pc, NULL, &g_npu_dp) != VK_SUCCESS) {
        failed = 1; g_npu_dsl = VK_NULL_HANDLE; LOG("[RED] [vk] DM_VK_NPU: set 1's layout or pool could not be made: the upscaler network runs whole"); return 0; }
    return 1;
}
// The buffers at least n bytes (the dump and the result; the weights 16 KB) and a set of them. Buffers outgrown go when the current chunk completes; their set stays
// allocated (a pool of 16: the sizes only grow, with the scene's)
static VkDeviceSize npu_dump_bytes(const npu_net *e, uint32_t gx, uint32_t gy) { return ((VkDeviceSize)e->base + (VkDeviceSize)(e->in_step * gy + e->in_extra) * ((e->in_x * gx + e->in_x_extra) / 2)) * 4; }
static VkDeviceSize npu_res_bytes(const npu_net *e, uint32_t gx, uint32_t gy) { return ((VkDeviceSize)e->base + (VkDeviceSize)e->out_step * gy * (e->out_x * gx / 2)) * 4; }
static int npu_bufs(VkDeviceSize nd, VkDeviceSize nr, int mode) {
    VkDeviceSize want[NPU_NB] = {nd, nr, 4096 * 4};
    int grow = !g_npu_set; for (int i = 0; i < NPU_NB; i++) grow |= g_npu_b[i].n < want[i];
    if (!grow) return 1;
    VkDescriptorSet set; VkDescriptorSetAllocateInfo ai = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = g_npu_dp, .descriptorSetCount = 1, .pSetLayouts = &g_npu_dsl};
    if (vkAllocateDescriptorSets(g_vk.dev, &ai, &set) != VK_SUCCESS) { RED_ONCE(230, "DM_VK_NPU: no descriptor set left for its buffers (16 sizes): the upscaler network runs whole"); return 0; }
    VkDescriptorBufferInfo bi[NPU_NB]; VkWriteDescriptorSet w[NPU_NB];
    for (int i = 0; i < NPU_NB; i++) {
        npu_buf *b = &g_npu_b[i];
        if (b->n < want[i]) {
            npu_buf nb = {.n = want[i]};
            VkBufferCreateInfo bc = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = nb.n, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT};
            VkMemoryRequirements mr = {0}; int ok = vkCreateBuffer(g_vk.dev, &bc, NULL, &nb.b) == VK_SUCCESS;
            int host = mode == NPU_NPU;   // the NPU's buffers: host-visible and coherent (cached where a type has it), mapped for good
            uint32_t mt = UINT32_MAX;   // the memory type actually allocated, for the npu_buf line below
            if (ok) { vkGetBufferMemoryRequirements(g_vk.dev, nb.b, &mr);
                const VkMemoryPropertyFlags hv = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
                mt = host ? vkb_mem_type(mr.memoryTypeBits, hv | VK_MEMORY_PROPERTY_HOST_CACHED_BIT) : vkb_mem_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
                if (host && mt == UINT32_MAX) mt = vkb_mem_type(mr.memoryTypeBits, hv);
                if (mt == UINT32_MAX && !host) mt = vkb_mem_type(mr.memoryTypeBits, 0);
                VkMemoryAllocateInfo ma = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = mt};
                ok = mt != UINT32_MAX && vkAllocateMemory(g_vk.dev, &ma, NULL, &nb.m) == VK_SUCCESS && vkBindBufferMemory(g_vk.dev, nb.b, nb.m, 0) == VK_SUCCESS;
                if (ok && host) ok = vkMapMemory(g_vk.dev, nb.m, 0, VK_WHOLE_SIZE, 0, &nb.map) == VK_SUCCESS; }
            if (!ok) { if (nb.b) vkDestroyBuffer(g_vk.dev, nb.b, NULL); if (nb.m) vkFreeMemory(g_vk.dev, nb.m, NULL);
                RED_ONCE(231, "DM_VK_NPU: no %llu-byte buffer for it: the upscaler network runs whole", (unsigned long long)want[i]); return 0; }
            if (b->b) { dead_add(5, (uint64_t)b->b); dead_add(4, (uint64_t)b->m); }
            *b = nb;
            {   // where the buffer landed: its type's properties and heap, so a log shows whether the NPU's share is cached / device-local
                static const char *const nm[NPU_NB] = {"dump", "res", "wts"};
                uint32_t heap = mt < g_vk.mp.memoryTypeCount ? g_vk.mp.memoryTypes[mt].heapIndex : UINT32_MAX;
                LOG("[perf] npu_buf name=%s bytes=%llu alloc_bytes=%llu mem_type=%u mem_flags=%#x heap=%u heap_flags=%#x heap_mib=%llu host=%d mapped=%d",
                    nm[i], (unsigned long long)nb.n, (unsigned long long)mr.size, mt,
                    mt < g_vk.mp.memoryTypeCount ? g_vk.mp.memoryTypes[mt].propertyFlags : 0, heap,
                    heap < g_vk.mp.memoryHeapCount ? g_vk.mp.memoryHeaps[heap].flags : 0,
                    (unsigned long long)(heap < g_vk.mp.memoryHeapCount ? g_vk.mp.memoryHeaps[heap].size >> 20 : 0),
                    host, nb.map != NULL);
            }
        }
        bi[i] = (VkDescriptorBufferInfo){b->b, 0, VK_WHOLE_SIZE};
        w[i] = (VkWriteDescriptorSet){VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, (uint32_t)i, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, NULL, &bi[i], NULL};
    }
    vkUpdateDescriptorSets(g_vk.dev, NPU_NB, w, 0, NULL);
    g_npu_set = set;
    LOG("[vk] DM_VK_NPU: its buffers %.1f MB (dump) and %.1f MB (result)", nd / 1e6, nr / 1e6);
    return 1;
}
// The network's three parts, made at its first dispatch: NULL when the overlay has none of it (the network then runs whole) or they cannot be made (said once)
static npu_net *npu_net_get(const vshader *s, int mode) {
    for (int i = 0; i < g_npu_nnet; i++) if (!memcmp(g_npu_net[i].key, s->key, 16)) return g_npu_net[i].failed ? NULL : &g_npu_net[i];
    if (g_npu_nnet == NPU_NETS) return NULL;
    npu_net *e = &g_npu_net[g_npu_nnet++]; memset(e, 0, sizeof *e); memcpy(e->key, s->key, 16); e->failed = 1;
    char p[700]; snprintf(p, sizeof p, "%s/%s.npu.json", g_spv_dir, s->key);
    size_t n = 0; char *j = spv_file(p, &n); jv v; memset(&v, 0, sizeof v);
    if (!j) { LOG("[vk] DM_VK_NPU: upscaler network %s has no parts in the shaders' overlay (%s.over): it runs whole", s->key, g_spv_dir); return NULL; }
    if (js_parse(j, &v)) {
        e->words = (uint32_t)js_int(&v, "tile_words", 0); e->ls = (uint32_t)js_int(&v, "local_size", 0); e->base = (uint32_t)js_int(&v, "frame_base", 0);
        e->in_step = (uint32_t)js_int(&v, "in_step", 0); e->in_extra = (uint32_t)js_int(&v, "in_extra", 0); e->in_x = (uint32_t)js_int(&v, "in_x", 0); e->in_x_extra = (uint32_t)js_int(&v, "in_x_extra", 0);
        e->out_step = (uint32_t)js_int(&v, "out_step", 0); e->out_x = (uint32_t)js_int(&v, "out_x", 0);
        // the network's shape and the tile's pitches: an older spv_npu_split.py wrote none, and cut only the three-stage network (fa3033d05c0a41d6)
        e->sh.stages = (int)js_int(&v, "stages", 3); e->sh.stride = (int)js_int(&v, "stride", 6); e->sh.block = (int)js_int(&v, "block", 8);
        e->sh.transposed = (int)js_int(&v, "transposed", e->sh.stages == 3);
        e->in_pitch = (uint32_t)js_int(&v, "in_pitch", 72); e->out_pitch = (uint32_t)js_int(&v, "out_pitch", 88); }
    js_free(&v); free(j);
    if (!e->words || !e->ls || !e->base || !e->in_step || !e->in_x || !e->out_step || !e->out_x || (e->in_x_extra & 1)) {
        LOG("[RED] [vk] DM_VK_NPU: %s has no frame layout (tile_words, local_size, frame_base, in_*, out_*: an older spv_npu_split.py's): upscaler network %s runs whole", p, s->key); return NULL; }
    if (s->pool || (s->gm && g_gm_np)) { LOG("[RED] [vk] DM_VK_NPU: upscaler network %s takes the texture pool's or raw memory's sets: its parts have set 1 of their own, so it runs whole", s->key); return NULL; }
    if (!npu_init()) return NULL;
    VkDescriptorSetLayout sl[2] = {s->dsl, g_npu_dsl};
    VkPipelineLayoutCreateInfo lc = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 2, .pSetLayouts = sl};
    if (vkCreatePipelineLayout(g_vk.dev, &lc, NULL, &e->pl) != VK_SUCCESS) { LOG("[RED] [vk] DM_VK_NPU: no pipeline layout for upscaler network %s: it runs whole", s->key); return NULL; }
    static int qcom = -1; if (qcom < 0) { const char *q = getenv("DM_VK_SPV_QCOM"); qcom = g_qcom_driver && !(q && *q == '0'); }
    uint64_t t0 = clock_gettime_nsec_np(CLOCK_MONOTONIC);
    for (int i = 0; i < 3; i++) {
        if (i == 1 && mode == NPU_NPU) continue;   // the NPU's: the GPU's stand-in is not made
        for (int k = i == 1 && qcom ? 0 : 1; k < 2 && !e->m[i]; k++) {   // the middle's form for Qualcomm's driver first there (spv_qcom_file)
            snprintf(p, sizeof p, "%s/%s.%s%s.spv", g_spv_dir, s->key, k_npu_part[i], k ? "" : ".qcom");
            e->m[i] = lm_new(p, 0, s->bmap, NULL); }
        if (!e->m[i]) { LOG("[RED] [vk] DM_VK_NPU: %s of upscaler network %s is not in the overlay or not a module: it runs whole", k_npu_part[i], s->key); return NULL; }
        VkComputePipelineCreateInfo pc = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .layout = e->pl,
            .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .pName = "main"}};
        if (lm_pipeline(NULL, &pc, &pc.stage, &e->m[i], 1, &e->p[i]) != VK_SUCCESS) { LOG("[RED] [vk] DM_VK_NPU: the pipeline of %s of upscaler network %s failed: it runs whole", k_npu_part[i], s->key); return NULL; }
    }
    e->failed = 0;
    LOG("[vk] DM_VK_NPU: upscaler network %s in three parts (tile %u words, workgroup %u; %d stages, patches %d apart, %dx%d blocks; pipelines in %.0f ms)", s->key, e->words, e->ls,
        e->sh.stages, e->sh.stride, e->sh.block, e->sh.block, (clock_gettime_nsec_np(CLOCK_MONOTONIC) - t0) / 1e6);
    return e;
}
static VkPipeline npu_pw(npu_net *e) {   // the in-part with SpecId 901 true: each workgroup copies the network's weights into set 1's binding 2 as well; made at first use
    static int failed; if (e->pw || failed) return e->pw;
    VkBool32 on = VK_TRUE; VkSpecializationMapEntry me = {901, 0, sizeof on}; VkSpecializationInfo si = {1, &me, sizeof on, &on};
    VkComputePipelineCreateInfo pc = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .layout = e->pl,
        .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .pName = "main", .pSpecializationInfo = &si}};
    if (lm_pipeline(NULL, &pc, &pc.stage, &e->m[0], 1, &e->pw) != VK_SUCCESS) { failed = 1; e->pw = VK_NULL_HANDLE; LOG("[RED] [vk] DM_VK_NPU: the in-part copying the weights of %s failed", e->key); }
    return e->pw;
}
static void npu_disp(VkCommandBuffer c, VkPipeline p, VkPipelineLayout pl, uint32_t nset, const VkDescriptorSet *sets, const vshader *s, const uint32_t *dyn, const uint32_t g[3], const char *name) {
    cs_scratch_order(p);
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, p);
    vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, nset, sets, s->ndyn, dyn);
    int pr_i = -1;
    if (prof_on() && C->pq && C->npq + 2 <= 512 && g_nprof < 1024) { prof_rec *r = &g_prof[pr_i = g_nprof++]; memset(r, 0, sizeof *r); r->c = C; r->cseq = C->seq; r->ncolor = -1; r->w = g[0]; r->h = g[1]; r->draws = (int)g[2]; r->seq = g_prof_seq++; r->bigfs = name;
        r->s0 = C->npq++; vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, C->pq, (uint32_t)r->s0); }
    vkCmdDispatch(c, g[0], g[1], g[2]);
    crumb('c', name, s->key, g[0], g[1] * g[2]);
    if (pr_i >= 0) { g_prof[pr_i].s1 = C->npq++; vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, C->pq, (uint32_t)g_prof[pr_i].s1); }
    cb_barrier();
}
static void npu_parts(VkCommandBuffer c, const npu_net *e, const vshader *s, VkDescriptorSet set, const uint32_t *dyn, const uint32_t g[3], VkPipeline in) {   // in: the in-part to run (e->p[0] or e->pw)
    VkDescriptorSet sets[2] = {set, g_npu_set};
    for (int i = 0; i < 3; i++) npu_disp(c, i ? e->p[i] : in, e->pl, 2, sets, s, dyn, g, k_npu_part[i]);
}
// DM_VK_NPU_OUT_DL=1 (npu_out_dl.h, off by default): a device-local copy of the result for the out-part, made after the wait on event b. Its set is
// g_npu_set's with binding 1 the copy; a set is remade (never rewritten: an earlier chunk may still read it) whenever a buffer it names is replaced,
// as npu_bufs does. Any failure latches the experiment off and the out-part reads the mapped result, as without it
#include "npu_out_dl.h"
static npu_out_dl g_npu_dl;
static npu_buf g_npu_dl_buf;
static VkDescriptorSet g_npu_dl_set;
static VkBuffer g_npu_dl_named[3];   // the buffers g_npu_dl_set's bindings name: dump, the copy, weights
static VkDescriptorSet npu_dl_ensure(VkDeviceSize bytes) {
    static int read_env;
    if (!read_env) { read_env = 1; g_npu_dl.wanted = npu_out_dl_env(getenv("DM_VK_NPU_OUT_DL"), vk_safe());
        if (g_npu_dl.wanted) LOG("[vk] DM_VK_NPU_OUT_DL=1: the out-part reads a device-local copy of the NPU's result (the copy inside its timed span)"); }
    if (!g_npu_dl.wanted || g_npu_dl.failed) return VK_NULL_HANDLE;
    if (g_npu_dl_buf.n < bytes) {
        npu_buf nb = {.n = bytes};
        VkBufferCreateInfo bc = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = nb.n, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT};
        VkMemoryRequirements mr = {0}; int ok = vkCreateBuffer(g_vk.dev, &bc, NULL, &nb.b) == VK_SUCCESS;
        if (ok) { vkGetBufferMemoryRequirements(g_vk.dev, nb.b, &mr);
            uint32_t mt = vkb_mem_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            VkMemoryAllocateInfo ma = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size, .memoryTypeIndex = mt};
            ok = mt != UINT32_MAX && vkAllocateMemory(g_vk.dev, &ma, NULL, &nb.m) == VK_SUCCESS && vkBindBufferMemory(g_vk.dev, nb.b, nb.m, 0) == VK_SUCCESS; }
        if (!ok) { if (nb.b) vkDestroyBuffer(g_vk.dev, nb.b, NULL); if (nb.m) vkFreeMemory(g_vk.dev, nb.m, NULL);
            npu_out_dl_fail(&g_npu_dl);
            RED_ONCE(239, "DM_VK_NPU_OUT_DL: no %llu-byte device-local buffer for the result copy: the out-part reads the mapped result from here", (unsigned long long)bytes);
            return VK_NULL_HANDLE; }
        if (g_npu_dl_buf.b) { dead_add(5, (uint64_t)g_npu_dl_buf.b); dead_add(4, (uint64_t)g_npu_dl_buf.m); }
        g_npu_dl_buf = nb;
    }
    VkBuffer named[3] = {g_npu_b[NPU_DUMP].b, g_npu_dl_buf.b, g_npu_b[NPU_WTS].b};
    if (!g_npu_dl_set || memcmp(g_npu_dl_named, named, sizeof named)) {
        VkDescriptorSet set; VkDescriptorSetAllocateInfo ai = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = g_npu_dp, .descriptorSetCount = 1, .pSetLayouts = &g_npu_dsl};
        if (vkAllocateDescriptorSets(g_vk.dev, &ai, &set) != VK_SUCCESS) {
            npu_out_dl_fail(&g_npu_dl);
            RED_ONCE(239, "DM_VK_NPU_OUT_DL: no descriptor set left for the result copy: the out-part reads the mapped result from here");
            return VK_NULL_HANDLE; }
        VkDescriptorBufferInfo bi[3]; VkWriteDescriptorSet w[3];
        for (int i = 0; i < 3; i++) { bi[i] = (VkDescriptorBufferInfo){named[i], 0, VK_WHOLE_SIZE};
            w[i] = (VkWriteDescriptorSet){VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, set, (uint32_t)i, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, NULL, &bi[i], NULL}; }
        vkUpdateDescriptorSets(g_vk.dev, 3, w, 0, NULL);
        g_npu_dl_set = set; memcpy(g_npu_dl_named, named, sizeof named);
    }
    return g_npu_dl_set;
}
// DM_VK_NPU_SAVE: after the parts, the three buffers read back and written as files (the frame waits for it)
static void npu_save(VkCommandBuffer c, const npu_net *e, const uint32_t g[3]) {
    const char *dm_android_ext_dir(void); const char *dir = dm_android_ext_dir(); if (!dir || !*dir) return;
    VkDeviceSize n[NPU_NB] = {npu_dump_bytes(e, g[0], g[1]), npu_res_bytes(e, g[0], g[1]), 4096 * 4}; stg_t st[NPU_NB]; int ok = 1;
    for (int i = 0; i < NPU_NB; i++) if (ok && !stg_new(&st[i], n[i])) { ok = 0; for (int k = 0; k < i; k++) stg_free(&st[k]); }
    if (!ok) { LOG("[RED] [vk] DM_VK_NPU_SAVE: no staging for the buffers"); return; }
    for (int i = 0; i < NPU_NB; i++) { VkBufferCopy r = {0, 0, n[i]}; vkCmdCopyBuffer(c, g_npu_b[i].b, st[i].b, 1, &r); }
    cb_barrier(); submit_wait();
    static const char *const nm[NPU_NB] = {"dump", "res", "wts"}; char p[700];
    for (int i = 0; i < NPU_NB; i++) { snprintf(p, sizeof p, "%s/npu_%s_%s.bin", dir, e->key, nm[i]); FILE *f = fopen(p, "wb"); if (f) { fwrite(st[i].p, 1, (size_t)n[i], f); fclose(f); } stg_free(&st[i]); }
    snprintf(p, sizeof p, "%s/npu_%s.txt", dir, e->key); FILE *f = fopen(p, "w");
    if (f) { fprintf(f, "groups %u %u %u\ntile_words %u\nlocal_size %u\nlayout frame\nframe_base %u\nin %u x %u halves\nout %u x %u halves\n", g[0], g[1], g[2], e->words, e->ls, e->base,
                     e->in_x * g[0] + e->in_x_extra, e->in_step * g[1] + e->in_extra, e->out_x * g[0], e->out_step * g[1]); fclose(f); }
    LOG("[vk] DM_VK_NPU_SAVE: upscaler network %s's dump, result and weights written to %s/npu_%s_*.bin (%ux%u groups)", e->key, dir, e->key, g[0], g[1]);
}
// DM_VK_NPU_CHECK: the output image before (restored after the whole network ran), after the whole network and after the parts, read back and compared
static int npu_check(VkCommandBuffer c, const npu_net *e, const vshader *s, VkDescriptorSet set, const uint32_t *dyn, const uint32_t g[3], VkPipeline whole, VkPipelineLayout wpl) {
    vtex *d = g_upsq_dst;
    const VkImageUsageFlags tu = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (!d || (d->usage & tu) != tu || d->samples > 1) { LOG("[RED] [vk] DM_VK_NPU_CHECK: the network's output cannot be copied: not checked"); return 0; }
    VkDeviceSize sz = (VkDeviceSize)d->w * d->h * 4; stg_t b0, bw, bp;   // B10G11R11: 4 bytes a texel
    if (!stg_new(&b0, sz)) return 0;
    if (!stg_new(&bw, sz)) { stg_free(&b0); return 0; }
    if (!stg_new(&bp, sz)) { stg_free(&b0); stg_free(&bw); return 0; }
    memset(bw.p, 0xAB, (size_t)sz); memset(bp.p, 0xCD, (size_t)sz);
    VkBufferImageCopy r = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {d->w, d->h, 1}};
    vkCmdCopyImageToBuffer(c, d->img, VK_IMAGE_LAYOUT_GENERAL, b0.b, 1, &r); cb_barrier();
    npu_disp(c, whole, wpl, 1, &set, s, dyn, g, "npu_check_whole");
    vkCmdCopyImageToBuffer(c, d->img, VK_IMAGE_LAYOUT_GENERAL, bw.b, 1, &r); cb_barrier();
    vkCmdCopyBufferToImage(c, b0.b, d->img, VK_IMAGE_LAYOUT_GENERAL, 1, &r); cb_barrier();
    npu_parts(c, e, s, set, dyn, g, e->p[0]);
    vkCmdCopyImageToBuffer(c, d->img, VK_IMAGE_LAYOUT_GENERAL, bp.b, 1, &r); cb_barrier();
    submit_wait();
    const uint32_t *a = (const uint32_t *)(void *)bw.p, *b = (const uint32_t *)(void *)bp.p, *o = (const uint32_t *)(void *)b0.p;
    uint64_t n = sz / 4, diff = 0, moved = 0; int maxd = 0; char first[160]; size_t fw = 0; first[0] = 0;
    for (uint64_t i = 0; i < n; i++) {
        moved += a[i] != o[i];
        if (a[i] == b[i]) continue;
        diff++;
        for (int ch = 0; ch < 3; ch++) {   // B10G11R11: R bits 0-10, G 11-21, B 22-31; the difference of the packed fields (their order is the value's)
            int sh = ch == 0 ? 0 : ch == 1 ? 11 : 22, bits = ch == 2 ? 10 : 11; int x = (int)((a[i] >> sh) & ((1u << bits) - 1)), y = (int)((b[i] >> sh) & ((1u << bits) - 1));
            if (abs(x - y) > maxd) maxd = abs(x - y); }
        if (diff <= 4 && fw < sizeof first) fw += (size_t)snprintf(first + fw, sizeof first - fw, " (%llu,%llu)", (unsigned long long)(i % d->w), (unsigned long long)(i / d->w));
    }
    LOG("%s[vk] DM_VK_NPU_CHECK: upscaler network %s, %ux%u groups, output %ux%u: %llu of %llu texels differ between the whole network and its parts (largest field step %d;%s%s); the whole network wrote %llu texels",
        diff ? "[RED] " : "", s->key, g[0], g[1], d->w, d->h, (unsigned long long)diff, (unsigned long long)n, maxd, diff ? " first at" : " none", first, (unsigned long long)moved);
    stg_free(&b0); stg_free(&bw); stg_free(&bp);
    return 1;
}
// ---- DM_VK_NPU=npu: the NPU thread. Jobs from the replay's thread: NJ_BUILD (the weights in once chunk seq completes: the runtime loaded, the graph made) and NJ_RUN
// (slot k: event a seen set, the middle run from the dump into the result, event b set)
#define NPU_RING 4
typedef struct {
    VkEvent a, b; _Atomic int busy; uint64_t seq;
    int sampled; npu_profile profile; _Atomic uint32_t htp_us;
} npu_slot;
static npu_slot g_npu_slot[NPU_RING]; static unsigned g_npu_next;
// The watchdog (npu_watch): a run the NPU has not finished in NPU_STUCK_MS would hold the GPU in its wait on b until the driver calls it a GPU hang (the game lost). The
// thread marks the run it is in (g_npu_in_run: the slot + 1, its start in ms); the watchdog takes a run that is too long by clearing that mark, sets its b and every
// queued run's, and gives the NPU up for the session (g_npu_gave_up: later dispatches run whole; jobs still queued only have their b set)
#define NPU_STUCK_MS 250
static double npu_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
// The performance overlay's NPU row (front_android.c nativeNpu, Hud.java): the runs' NPU time since the overlay last asked, taken whole by each ask
static _Atomic uint64_t g_npu_hud_us, g_npu_hud_n;
int vk_hud_npu(float *ms, float *busy) {   // runs since the last call (0: no row); ms: their mean; busy: their share of the time since the last call, %
    static double last; double now = npu_ms(), span = last > 0 ? now - last : 0; last = now;
    uint64_t us = atomic_exchange(&g_npu_hud_us, 0), n = atomic_exchange(&g_npu_hud_n, 0);
    if (!n) return 0;
    *ms = (float)(us / 1e3 / (double)n); *busy = span > 0 ? (float)(us / 1e3 / span * 100) : 0;
    return (int)n;
}
static _Atomic int g_npu_in_run, g_npu_gave_up; static _Atomic uint64_t g_npu_run_t0; static npu_size *_Atomic g_npu_run_sz;
enum { NJ_BUILD, NJ_RUN };
typedef struct { int kind, slot, read; npu_net *e; npu_size *z; uint64_t seq; uint32_t gx, rows, epoch; const void *dump; void *res; } npu_job;
#define NPU_JOBS 16
static npu_job g_npu_q[NPU_JOBS]; static unsigned g_npu_qh, g_npu_qt;   // g_npu_mx's
static pthread_mutex_t g_npu_mx = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t g_npu_cv = PTHREAD_COND_INITIALIZER;
static _Atomic uint64_t g_npu_success, g_npu_failure, g_npu_graph_ok, g_npu_graph_fail;
// Only one worker owns the HTP runtime. Never queue an event the GPU must wait
// for behind startup or a graph build (including a different resolution).
static _Atomic int g_npu_worker_ready, g_npu_building;
static _Atomic uint64_t g_npu_done, g_npu_skipped, g_npu_whole;   // runs on the NPU; runs whose chunk completed unseen; dispatches run whole for want of a slot
static void npu_nap(void) { struct timespec t = {0, 40000}; nanosleep(&t, NULL); }   // 40 us asked; Android's timer slack makes it about 100
// The thread's polls of event a began at the job, which the replay queues when it records the dispatch: about 11.6 ms before the GPU reached the in-part in Castle Town on the
// Odin 3, about 116 wakes a frame (5,400 a second) on the fast cores that the replay and the recorder share with DM_FAST_CORES=1, where each took one of them off its core.
// It sleeps instead until NPU_LEAD_MS before the shortest time from job to in-part of its last NPU_DHIST runs, looking at the event every 2 ms on the way, then polls as
// before: an in-part done earlier than that is seen at most 2 ms late (g_npu_late counts them). DM_VK_NPU_NAP=0 (env.txt): polls from the job, as before
enum { NPU_DHIST = 32 }; static const double NPU_LEAD_MS = 2.0;
static double g_npu_dh[NPU_DHIST]; static unsigned g_npu_dw, g_npu_dn; static uint64_t g_npu_naps, g_npu_late;   // the thread's
static int npu_nap_on(void) { static int v = -1; if (v < 0) { const char *e = getenv("DM_VK_NPU_NAP"); v = !(e && *e == '0'); if (!v) LOG("[vk] DM_VK_NPU_NAP=0: the NPU thread polls the in-part's event from the job on, as before"); } return v; }
static char g_npu_dir[600], g_npu_ext[600];
#include "gfx_vk_npu_feedback.inc"
// The selftest: <ext>/npu/npu_<key>_dump.bin and _res.bin (a frame DM_VK_NPU=gpu DM_VK_NPU_SAVE wrote, pushed back) run through the session once its graph is made: the
// NPU's result against the GPU's for the NPU's rows (its blocks' out_x halves a row), and 20 runs timed. The files are in either layout: the frame layout's (as the
// buffers are now) or the earlier tiles one after another (fa3033d05c0a41d6's: 1408 words each, 34 x 72 halves of luma, results in rows of 88 halves; the tile's pitches
// from its .npu.json), told apart by their size
static void npu_selftest(npu_net *e, npu_sess *ss, uint32_t gx, uint32_t rows) {
    char p[700]; uint32_t ih = e->in_step * rows + e->in_extra, iw = e->in_x * gx + e->in_x_extra, oh = e->out_step * rows, ow = e->out_x * gx;
    size_t ib = (size_t)ih * iw * 2, ob = (size_t)oh * ow * 2, nf[2] = {0, 0}; uint8_t *f[2] = {NULL, NULL}; _Float16 *in = NULL, *ref = NULL, *out = NULL; int ok = 0, tiles = 0;
    for (int k = 0; k < 2; k++) {
        snprintf(p, sizeof p, "%s/npu_%s_%s.bin", g_npu_ext, e->key, k ? "res" : "dump");
        FILE *fp = fopen(p, "rb"); if (!fp) { if (!k) return; LOG("[RED] [npu] selftest: %s missing", p); goto out; }
        fseek(fp, 0, SEEK_END); nf[k] = (size_t)ftell(fp); fseek(fp, 0, SEEK_SET);
        f[k] = malloc(nf[k] ? nf[k] : 1); if (!f[k] || fread(f[k], 1, nf[k], fp) != nf[k]) { fclose(fp); LOG("[RED] [npu] selftest: %s not read", p); goto out; }
        fclose(fp);
    }
    in = calloc(1, ib); ref = calloc(1, ob); out = calloc(1, ob); if (!in || !ref || !out) goto out;
    size_t gyall = nf[0] / ((size_t)gx * e->words * 4);
    if (nf[0] == nf[1] && nf[0] % ((size_t)gx * e->words * 4) == 0 && gyall >= rows) {   // tiles one after another (the earlier layout)
        tiles = 1;
        const _Float16 *d = (const _Float16 *)(const void *)f[0], *r = (const _Float16 *)(const void *)f[1]; uint32_t hw = e->words * 2;   // halves a tile
        for (uint32_t gy = 0; gy < rows; gy++) for (uint32_t x = 0; x < gx; x++) {
            const _Float16 *t = d + ((size_t)gy * gx + x) * hw, *rt = r + ((size_t)gy * gx + x) * hw;
            for (uint32_t row = 0; row < e->in_step + e->in_extra; row++) memcpy(in + ((size_t)(gy * e->in_step + row)) * iw + (size_t)x * e->in_x, t + (size_t)row * e->in_pitch, (size_t)(e->in_x + e->in_x_extra) * 2);
            for (uint32_t row = 0; row < e->out_step; row++) memcpy(ref + ((size_t)(gy * e->out_step + row)) * ow + (size_t)x * e->out_x, rt + (size_t)row * e->out_pitch, (size_t)e->out_x * 2);
        }
    } else if (nf[0] >= (size_t)e->base * 4 + ib && nf[1] >= (size_t)e->base * 4 + ob) {   // the frame layout, the full frame's: its first rows (row pitches as the NPU's)
        memcpy(in, f[0] + e->base * 4, ib); memcpy(ref, f[1] + e->base * 4, ob);
    } else { LOG("[RED] [npu] selftest: %s's files (%zu, %zu bytes) are neither %u-row tiles nor a frame of %ux%u", e->key, nf[0], nf[1], rows, iw, ih); goto out; }
    char why[300]; double t0 = npu_ms();
    if (!npu_rt_run(ss, in, out, why, sizeof why)) { LOG("[RED] [npu] selftest: %s", why); goto out; }
    double first = npu_ms() - t0, best = 1e9, sum = 0;
    for (int i = 0; i < 20; i++) { double t = npu_ms(); if (!npu_rt_run(ss, in, out, why, sizeof why)) { LOG("[RED] [npu] selftest: %s", why); goto out; } t = npu_ms() - t; sum += t; if (t < best) best = t; }
    double maxd = 0, mean = 0, lo = 1e9, hi = -1e9, su = 0, sv = 0, suu = 0, svv = 0, suv = 0; uint64_t n = 0, nan = 0;
    for (size_t i = 0; i < (size_t)oh * ow; i++) {
        double u = out[i], v = ref[i];
        if (u != u) { nan++; continue; }
        double dd = u > v ? u - v : v - u; if (dd > maxd) maxd = dd; mean += dd; n++; if (v < lo) lo = v; if (v > hi) hi = v;
        su += u; sv += v; suu += u * u; svv += v * v; suv += u * v;
    }
    double cu = n ? suu - su * su / n : 0, cv = n ? svv - sv * sv / n : 0, corr = cu > 0 && cv > 0 ? (suv - su * sv / n) / sqrt(cu * cv) : 0;
    // fp16 against fp16 in another order: the six-stage networks' outputs are small differences of large sums, so a texel may differ by several percent of the range
    // (8df148d58b7cbe8e's GPU result against the exact model: 0.016 of 0.55 at most, mean 0.0001); a wrong graph shows in the correlation
    ok = nan == 0 && corr >= 0.995;
    LOG("%s[npu] selftest %s, %u rows of %u groups (%ux%u to %ux%u, %s): NPU against the GPU's result: correlation %.6f, largest difference %.5f (%.2f%% of its range %.4f..%.4f), mean %.6f, %llu NaN; a run %.2f ms (mean %.2f of 20; the first %.1f)",
        ok ? "" : "[RED] ", e->key, rows, gx, iw, ih, ow, oh, tiles ? "tiles" : "frame", corr, maxd, 100 * maxd / (hi - lo > 0 ? hi - lo : 1), lo, hi, n ? mean / n : 0, (unsigned long long)nan, best, sum / 20, first);
out:
    free(f[0]); free(f[1]); free(in); free(ref); free(out);
}
static void *npu_watch(void *arg);
static void *npu_thread(void *arg) {
    (void)arg; pthread_setname_np(pthread_self(), "dm_npu"); { void dm_android_host_thread_cpus(const char *who); dm_android_host_thread_cpus("npu"); }   // its CPUs, not its creator's (plat_android.c: the replay's are the fast cores with DM_FAST_CORES=1)
    char why[400];
    if (!npu_rt_load(g_npu_dir, g_npu_ext, why, sizeof why)) {
        atomic_store(&g_npu_unavailable, 1);
        LOG("[RED] [npu] runtime initialization failed (%s): using GPU", npu_rt_load_status());
        return NULL;
    }
    pthread_t watch;
    if (pthread_create(&watch, NULL, npu_watch, NULL)) {
        atomic_store(&g_npu_unavailable, 1);
        LOG("[RED] [npu] no watchdog thread: using GPU");
        return NULL;
    }
    pthread_detach(watch);
    npu_profile_read();
    atomic_store(&g_npu_worker_ready, 1);
    double wait_sum = 0, run_sum = 0, run_max = 0; uint64_t nwin = 0;
    for (;;) {
        pthread_mutex_lock(&g_npu_mx);
        while (g_npu_qh == g_npu_qt) pthread_cond_wait(&g_npu_cv, &g_npu_mx);
        npu_job j = g_npu_q[g_npu_qh++ % NPU_JOBS];
        pthread_mutex_unlock(&g_npu_mx);
        npu_net *e = j.e;
        if (j.kind == NJ_BUILD) {
            if (j.read) {
                while (atomic_load(&g_seq_done_a) < j.seq) usleep(1000);   // the in-part that copied the weights has run
                memcpy(e->w, g_npu_b[NPU_WTS].map, sizeof e->w); atomic_store(&e->wst, 2);   // (kept: the network's other sizes are made from them)
            }
            npu_sess *ss = NULL; double t0 = npu_ms();
            if (!(ss = npu_rt_make(g_npu_dir, e->key, e->w, 4096, &e->sh, e->in_step * j.rows + e->in_extra, e->in_x * j.gx + e->in_x_extra, e->out_step * j.rows, e->out_x * j.gx, why, sizeof why)))
                LOG("[RED] [npu] upscaler network %s, %ux%u groups: %s: it runs whole on the GPU at that size", e->key, j.gx, j.rows, why);
            // The first weight copy also produced a complete dump. Its GPU chunk
            // finished above and g_npu_building prevents reuse or resize until
            // publication. Exercise HTP once without a waiting GPU or HUD credit.
            if (ss && j.read) {
                double start = npu_ms();
                if (npu_rt_run(ss, j.dump, j.res, why, sizeof why)) {
                    LOG("[npu] warmup=ok ms=%.2f", npu_ms() - start);
                } else {
                    LOG("[RED] [npu] warmup=failed ms=%.2f", npu_ms() - start);
                    npu_rt_free(ss); ss = NULL;
                }
            }
            if (!ss) {
                atomic_store(&g_npu_last_failed, 1);
                atomic_fetch_add(&g_npu_graph_fail, 1);
                atomic_store(&j.z->st, -1); dm_render_rows_busy(-1);
                atomic_store(&g_npu_building, 0);
                continue;
            }
            npu_selftest(e, ss, j.gx, j.rows);
            atomic_store(&g_npu_last_failed, 0);
            atomic_fetch_add(&g_npu_graph_ok, 1);
            j.z->sess = ss; atomic_store(&j.z->st, 2); dm_render_rows_busy(-1);
            atomic_store(&g_npu_building, 0);
            LOG("[npu] upscaler network %s on the NPU at %ux%u groups (its graph %d of the network's, ready %.0f ms after it was asked for)", e->key, j.gx, j.rows, (int)(j.z - e->sz) + 1, npu_ms() - t0);
            continue;
        }
        npu_slot *sl = &g_npu_slot[j.slot]; double t0 = npu_ms(); int seen = 0;
        if (npu_nap_on() && g_npu_dn == NPU_DHIST) {   // asleep until shortly before the earliest the in-part was done after its job of the last runs, its event looked at every 2 ms
            double dmin = 1e9; for (int i = 0; i < NPU_DHIST; i++) if (g_npu_dh[i] < dmin) dmin = g_npu_dh[i];
            for (double until = t0 + dmin - NPU_LEAD_MS, now = t0; now < until; now = npu_ms()) {
                double ms = until - now > 2.0 ? 2.0 : until - now; struct timespec t = {0, (long)(ms * 1e6)}; nanosleep(&t, NULL); g_npu_naps++;
                if (vkGetEventStatus(g_vk.dev, sl->a) == VK_EVENT_SET) { g_npu_late++; break; } } }   // (the polls below see it at once)
        for (;;) {   // the in-part done: event a, which the GPU sets after it; or the chunk completed without it (lost)
            VkResult r = vkGetEventStatus(g_vk.dev, sl->a);
            if (r == VK_EVENT_SET) { seen = 1; break; }
            if (r != VK_EVENT_RESET || atomic_load(&g_seq_done_a) >= j.seq) break;
            npu_nap();
        }
        if (!seen) {   // nothing waits on b: both left reset for the slot's next run
            vkResetEvent(g_vk.dev, sl->a); vkResetEvent(g_vk.dev, sl->b); atomic_fetch_add(&g_npu_skipped, 1);
            RED_ONCE(234, "DM_VK_NPU: a chunk with the NPU's run completed without its in-part's event: run skipped");
            atomic_store(&sl->busy, 0); continue;
        }
        double t1 = npu_ms(); g_npu_dh[g_npu_dw++ % NPU_DHIST] = t1 - t0; if (g_npu_dn < NPU_DHIST) g_npu_dn++;
        if (atomic_load(&g_npu_gave_up)) { vkSetEvent(g_vk.dev, sl->b); atomic_store(&sl->busy, 0); continue; }   // the watchdog gave the NPU up: this frame's result is not made
        atomic_store(&g_npu_run_sz, j.z); atomic_store(&g_npu_run_t0, (uint64_t)t1); atomic_store(&g_npu_in_run, j.slot + 1);
        static long stall = -2; if (stall == -2) { const char *v = getenv("DM_VK_NPU_STALL"); stall = v && *v ? atol(v) : 0; }
        if (stall > 0 && atomic_load(&g_npu_done) + 1 == (uint64_t)stall) { LOG("[npu] DM_VK_NPU_STALL=%ld: this run held 1 s (the watchdog's test)", stall); sleep(1); }
        int ran_ok = npu_rt_run(j.z->sess, j.dump, j.res, why, sizeof why);
        if (!ran_ok) { LOG("[RED] [npu] upscaler network %s, %ux%u groups: %s: it runs whole on the GPU at that size from the next frame", e->key, j.gx, j.rows, why); atomic_store(&j.z->st, -1); }
        double t2 = npu_ms();
        if (atomic_exchange(&g_npu_in_run, 0) == 0) { LOG("[npu] the run the watchdog gave up on returned after %.0f ms", t2 - t1); continue; }   // its b set by the watchdog
        vkSetEvent(g_vk.dev, sl->b);   // (also after a failed run: the GPU waits on it)
        if (ran_ok) {
            atomic_store(&sl->htp_us, (uint32_t)((t2 - t1) * 1e3));
            atomic_store(&g_npu_success_epoch, j.epoch);
        }
        atomic_store(&g_npu_last_failed, !ran_ok);
        atomic_store(&sl->busy, 0); atomic_fetch_add(&g_npu_done, 1);
        atomic_fetch_add_explicit(ran_ok ? &g_npu_success : &g_npu_failure, 1, memory_order_relaxed);
        atomic_fetch_add(&g_npu_hud_us, (uint64_t)((t2 - t1) * 1e3)); atomic_fetch_add(&g_npu_hud_n, 1);
        wait_sum += t1 - t0; run_sum += t2 - t1; if (t2 - t1 > run_max) run_max = t2 - t1;
        if (++nwin == 300) {
            LOG("[npu] %llu runs on the NPU: the middle %.2f ms a run (largest %.2f), from the job to its in-part done %.2f ms; %llu dispatches run whole for want of a slot, %llu skipped; slept %llu times before polling, %llu in-parts seen asleep (DM_VK_NPU_NAP)",
                (unsigned long long)atomic_load(&g_npu_done), run_sum / nwin, run_max, wait_sum / nwin, (unsigned long long)atomic_load(&g_npu_whole), (unsigned long long)atomic_load(&g_npu_skipped), (unsigned long long)g_npu_naps, (unsigned long long)g_npu_late);
            nwin = 0; wait_sum = run_sum = run_max = 0;
        }
    }
    return NULL;
}
static int npu_push(npu_job j) {   // 0: the queue is full (the job not taken)
    pthread_mutex_lock(&g_npu_mx);
    int ok = g_npu_qt - g_npu_qh < NPU_JOBS;
    if (ok) {
        j.epoch = atomic_load(&g_npu_epoch);
        if (j.kind == NJ_BUILD) atomic_store(&g_npu_building, 1);
        g_npu_q[g_npu_qt++ % NPU_JOBS] = j;
        pthread_cond_signal(&g_npu_cv);
    }
    pthread_mutex_unlock(&g_npu_mx);
    return ok;
}
static void *npu_watch(void *arg) {   // see NPU_STUCK_MS
    (void)arg; pthread_setname_np(pthread_self(), "dm_npu_watch"); { void dm_android_host_thread_cpus(const char *who); dm_android_host_thread_cpus("npu-watch"); }   // its CPUs, not its creator's (plat_android.c: the replay's are the fast cores with DM_FAST_CORES=1)
    for (;;) {
        struct timespec t = {0, 50 * 1000000}; nanosleep(&t, NULL);
        int in = atomic_load(&g_npu_in_run); if (!in) continue;
        double took = npu_ms() - (double)atomic_load(&g_npu_run_t0); if (took < NPU_STUCK_MS) continue;
        int want = in; if (!atomic_compare_exchange_strong(&g_npu_in_run, &want, 0)) continue;   // it returned meanwhile
        atomic_store(&g_npu_gave_up, 1); npu_size *z = atomic_load(&g_npu_run_sz); if (z) atomic_store(&z->st, -1);
        vkSetEvent(g_vk.dev, g_npu_slot[in - 1].b); atomic_store(&g_npu_slot[in - 1].busy, 0);
        int queued = 0; pthread_mutex_lock(&g_npu_mx);
        for (unsigned q = g_npu_qh; q != g_npu_qt; q++) { npu_job *j = &g_npu_q[q % NPU_JOBS]; if (j->kind == NJ_RUN) { vkSetEvent(g_vk.dev, g_npu_slot[j->slot].b); queued++; } }
        pthread_mutex_unlock(&g_npu_mx);
        LOG("[RED] [npu] a run on the NPU took over %d ms (%.0f so far): the GPU let go of its wait (and %d queued runs'), the upscaler network whole on the GPU from now on",
            NPU_STUCK_MS, took, queued);
        return NULL;
    }
}
static int npu_npu_init(void) {   // the slots' events and the thread, once
    static int st; if (st) return st > 0; st = -1;
    const char *dm_android_int_dir(void), *dm_android_ext_dir(void); const char *in = dm_android_int_dir(), *ex = dm_android_ext_dir();
    if (!in || !*in) { LOG("[RED] [npu] no app folder: the upscaler network runs whole"); return 0; }
    snprintf(g_npu_dir, sizeof g_npu_dir, "%s/npu", in); snprintf(g_npu_ext, sizeof g_npu_ext, "%s/npu", ex && *ex ? ex : in);
    npu_sample_init();
    VkEventCreateInfo ec = {.sType = VK_STRUCTURE_TYPE_EVENT_CREATE_INFO};
    for (int i = 0; i < NPU_RING; i++)
        if (vkCreateEvent(g_vk.dev, &ec, NULL, &g_npu_slot[i].a) != VK_SUCCESS || vkCreateEvent(g_vk.dev, &ec, NULL, &g_npu_slot[i].b) != VK_SUCCESS) {
            LOG("[RED] [npu] no events for the NPU's hand-over: the upscaler network runs whole"); return 0; }
    pthread_t t; if (pthread_create(&t, NULL, npu_thread, NULL)) { LOG("[RED] [npu] no NPU thread: the upscaler network runs whole"); return 0; }
    pthread_detach(t);
    st = 1; return 1;
}
// DM_VK_NPU_ROWS=k: the row split. The NPU takes the first k rows of workgroups (their in-part, its middle, their out-part), and the GPU runs the network whole on the
// rest (vkCmdDispatchBase from row k: the network reads WorkgroupId, never NumWorkgroups, which a base dispatch would change) while the NPU works, between event a and
// the wait on b. Unset: share rows. Zero keeps the previous all-NPU policy.
static uint32_t npu_rows(uint32_t ny, const char *key) {
    static long k = -2;
    if (k == -2) {
        const char *v = getenv("DM_VK_NPU_ROWS");
        k = -1;
        if (v && *v) { k = atol(v); if (k < 0) k = 0; }
    }
    if (k < 0 && g_npu_boot_profile.total == ny && !strcmp(g_npu_boot_profile.key, key))
        return g_npu_boot_profile.rows;
    return npu_parallel_rows(ny, k);
}
static void npu_disp_base(VkCommandBuffer c, VkPipeline p, VkPipelineLayout pl, VkDescriptorSet set, const vshader *s, const uint32_t *dyn, uint32_t gx, uint32_t y0, uint32_t ny) {
    cs_scratch_order(p);
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, p);
    vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &set, s->ndyn, dyn);
    int pr_i = -1;
    if (prof_on() && C->pq && C->npq + 2 <= 512 && g_nprof < 1024) { prof_rec *r = &g_prof[pr_i = g_nprof++]; memset(r, 0, sizeof *r); r->c = C; r->cseq = C->seq; r->ncolor = -1; r->w = gx; r->h = ny; r->draws = 1; r->seq = g_prof_seq++; r->bigfs = "npu_gpu_rows";
        r->s0 = C->npq++; vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, C->pq, (uint32_t)r->s0); }
    vkCmdDispatchBase(c, 0, y0, 0, gx, ny, 1);
    crumb('c', "npu_gpu_rows", s->key, gx, ny);
    if (pr_i >= 0) { g_prof[pr_i].s1 = C->npq++; vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, C->pq, (uint32_t)g_prof[pr_i].s1); }
}
// DM_VK_NPU=npu: the dispatch. 1 when recorded (the network or its parts), 0 when the caller runs it whole
static int npu_run_npu(npu_net *e, const vshader *s, VkDescriptorSet set, const uint32_t *dyn, const uint32_t g[3], VkPipeline whole, VkPipelineLayout wpl, uint32_t k) {
    int ws = atomic_load(&e->wst); uint32_t gk[3] = {g[0], k, 1};
    if (ws < 0) return 0;   // no weights: the network whole at every size
    VkDescriptorSet sets[2] = {set, g_npu_set};
    npu_size *z = NULL; for (int i = 0; i < e->nsz; i++) if (e->sz[i].gx == g[0] && e->sz[i].rows == k) { z = &e->sz[i]; break; }
    if (!z) {   // a count of workgroups the network has no graph for yet: the thread makes one (the network whole meanwhile)
        if (ws == 1) return 0;   // the weights being read for another size: this one is asked for once they are kept
        if (e->nsz == NPU_SIZES) { RED_ONCE(235, "DM_VK_NPU: upscaler network %s dispatched %ux%u groups (the NPU's rows %u), its %d graphs made for other sizes: it runs whole at this one", e->key, g[0], g[1], k, NPU_SIZES); return 0; }
        VkCommandBuffer c = cb(); if (!c) return 0;   // establish C->seq before publishing the weight-copy job
        cb_barrier();
        // (until the graph is made the network runs whole, its frames dearer than they will be: the Dynamic 3D resolution judges none of them, loader.c dm_render_rows_busy)
        z = &e->sz[e->nsz++]; z->gx = g[0]; z->rows = k; atomic_store(&z->st, 1); dm_render_rows_busy(1);
        LOG("[npu] upscaler network %s dispatched %ux%u groups (the NPU's rows %u): graph %d of %d for this size (a size under the game's floor has no network of its own; this dispatch is the one the game chose)",
            e->key, g[0], g[1], k, e->nsz, NPU_SIZES);
        npu_job j = {.kind = NJ_BUILD, .read = ws == 0, .e = e, .z = z, .seq = C->seq, .gx = g[0], .rows = k,
                     .dump = (const uint8_t *)g_npu_b[NPU_DUMP].map + e->base * 4,
                     .res = (uint8_t *)g_npu_b[NPU_RES].map + e->base * 4};
        if (ws == 2) { if (!npu_push(j)) { atomic_store(&z->st, -1); dm_render_rows_busy(-1); } return 0; }
        VkPipeline pw = npu_pw(e); if (!pw) { atomic_store(&e->wst, -1); atomic_store(&z->st, -1); dm_render_rows_busy(-1); return 0; }   // the weights read: the in-part copying them, then the network whole; the thread takes them once this chunk completes
        npu_disp(c, pw, e->pl, 2, sets, s, dyn, gk, "npu_in_weights");   // (the weights are copied by every workgroup: the NPU's rows are enough)
        VkMemoryBarrier hb = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &hb, 0, NULL, 0, NULL);
        npu_disp(c, whole, wpl, 1, &set, s, dyn, g, "npu_whole");
        atomic_store(&e->wst, 1);
        if (!npu_push(j)) { atomic_store(&e->wst, -1); atomic_store(&z->st, -1); dm_render_rows_busy(-1); }
        return 1;
    }
    if (atomic_load(&z->st) != 2) return 0;   // being made, or not to be: the network whole
    npu_slot *sl = &g_npu_slot[g_npu_next % NPU_RING];
    if (atomic_load(&sl->busy) || atomic_load(&g_seq_done_a) < sl->seq) { atomic_fetch_add(&g_npu_whole, 1); return 0; }   // its last run not done by the thread, or its resets not by the GPU
    // Until a graph and slot are ready, leave the game's compute chain intact.
    npu_sample_finish(sl);
    atomic_store(&sl->htp_us, 0);
    // Its ordinary dispatch supplies its own barriers on the fallback path.
    VkCommandBuffer c = cb(); if (!c) return 0;
    cb_barrier();
    npu_job j = {.kind = NJ_RUN, .slot = (int)(g_npu_next % NPU_RING), .e = e, .z = z, .seq = C->seq, .gx = g[0], .rows = k,
                 .dump = (const uint8_t *)g_npu_b[NPU_DUMP].map + e->base * 4, .res = (uint8_t *)g_npu_b[NPU_RES].map + e->base * 4};   // (the frames past their first words)
    atomic_store(&sl->busy, 1); sl->seq = C->seq;
    if (!npu_push(j)) { atomic_store(&sl->busy, 0); atomic_fetch_add(&g_npu_whole, 1); return 0; }
    g_npu_next++;
    uint32_t q0 = (uint32_t)j.slot * 5;
    if (g_npu_timing && k < g[1] && g_npu_next % 16 == 0) {
        sl->sampled = 1;
        memcpy(sl->profile.key, e->key, sizeof sl->profile.key);
        sl->profile.total = g[1]; sl->profile.rows = k;
        vkCmdResetQueryPool(c, g_npu_timing, q0, 5);
    }
    static uint32_t prev_k, prev_rows;
    if (k != prev_k || g[1] != prev_rows) {
        LOG("[npu] row_split npu_rows=%u gpu_rows=%u total_rows=%u", k, g[1] - k, g[1]);
        prev_k = k; prev_rows = g[1];
    }
    if (sl->sampled) vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, g_npu_timing, q0);
    npu_disp(c, e->p[0], e->pl, 2, sets, s, dyn, gk, k_npu_part[0]);
    VkMemoryBarrier hb = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &hb, 0, NULL, 0, NULL);
    vkCmdSetEvent(c, sl->a, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
    if (sl->sampled) vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, g_npu_timing, q0 + 1);
    if (k < g[1]) npu_disp_base(c, whole, wpl, set, s, dyn, g[0], k, g[1] - k);   // the GPU's rows, while the NPU runs (no barrier: its writes are other texels than the out-part's)
    // DM_VK_NPU_OUT_DL: the copy is recorded after the wait, inside the out-part's timed span (q0+3..q0+4), so npu_split's out_us is the A/B.
    // A failed or watchdog-released run copies the same stale result the out-part would have read mapped: the picture is unchanged either way
    VkDeviceSize dl_bytes = npu_res_bytes(e, g[0], k);
    VkDescriptorSet dl_set = npu_dl_ensure(dl_bytes);
    int use_dl = dl_set && npu_out_dl_use(&g_npu_dl, dl_bytes, g_npu_b[NPU_RES].n, g_npu_dl_buf.n);
    if (g_npu_dl.wanted && !use_dl) g_npu_dl.fallbacks++;
    VkMemoryBarrier wb = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_HOST_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | (use_dl ? VK_ACCESS_TRANSFER_READ_BIT : 0)};
    if (sl->sampled) vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, g_npu_timing, q0 + 2);
    vkCmdWaitEvents(c, 1, &sl->b, VK_PIPELINE_STAGE_HOST_BIT,
        VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | (use_dl ? VK_PIPELINE_STAGE_TRANSFER_BIT : 0), 1, &wb, 0, NULL, 0, NULL);
    if (sl->sampled) vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, g_npu_timing, q0 + 3);
    if (use_dl) {
        VkMemoryBarrier pre = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_SHADER_READ_BIT, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT};
        vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &pre, 0, NULL, 0, NULL);   // the last out-part's reads of the copy done
        VkBufferCopy rc = {0, 0, dl_bytes};
        vkCmdCopyBuffer(c, g_npu_b[NPU_RES].b, g_npu_dl_buf.b, 1, &rc);
        VkMemoryBarrier post = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_SHADER_READ_BIT};
        vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &post, 0, NULL, 0, NULL);
        VkDescriptorSet out_sets[2] = {set, dl_set};
        npu_disp(c, e->p[2], e->pl, 2, out_sets, s, dyn, gk, k_npu_part[2]);
        if (!g_npu_dl.copies) LOG("[vk] DM_VK_NPU_OUT_DL: first copy recorded (%llu bytes, %llu mapped fallbacks before it)",
            (unsigned long long)dl_bytes, (unsigned long long)g_npu_dl.fallbacks);
        g_npu_dl.copies++;
    } else npu_disp(c, e->p[2], e->pl, 2, sets, s, dyn, gk, k_npu_part[2]);
    if (sl->sampled) vkCmdWriteTimestamp(c, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, g_npu_timing, q0 + 4);
    vkCmdResetEvent(c, sl->a, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT); vkCmdResetEvent(c, sl->b, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);   // after the out-part: its wait has passed
    return 1;
}
// In place of the network's dispatch (vk_dispatch, after upsq_run left it to the game's network: g_up_post): 1 when its parts were recorded (they are the dispatch), 0
// when the network runs whole
static int npu_run(const vshader *s, VkDescriptorSet set, const uint32_t *dyn, const uint32_t g[3], VkPipeline whole, VkPipelineLayout wpl, int base_enabled) {
    if (!g_up_post) return 0;
    // The menu can switch off during pipeline creation. Keep this dispatch's
    // pipeline set, mapped buffers and execution path on the same mode.
    const int mode = npu_mode();
    if (mode == NPU_OFF) return 0;
    if (mode == NPU_NPU) {
        if (!npu_npu_init()) { atomic_store(&g_npu_unavailable, 1); return 0; }
        if (!atomic_load(&g_npu_worker_ready) || atomic_load(&g_npu_gave_up) || atomic_load(&g_npu_building)) return 0;
    }
    const uint32_t rows = mode == NPU_NPU ? npu_rows(g[1], s->key) : g[1];
    if (rows < g[1] && !base_enabled) {
        if (!atomic_exchange(&g_npu_base_unavailable, 1))
            LOG("[perf] npu_pipeline base=0 fallback=whole_gpu key=%s", s->key);
        return 0;
    }
    if (mode == NPU_NPU) atomic_store(&g_npu_base_unavailable, 0);
    npu_net *e = npu_net_get(s, mode); if (!e) return 0;
    if (g[2] != 1) { RED_ONCE(232, "DM_VK_NPU: upscaler network %s dispatched %ux%ux%u groups: the parts number workgroups across x and y only, so it runs whole", s->key, g[0], g[1], g[2]); return 0; }
    if (!npu_bufs(npu_dump_bytes(e, g[0], rows), npu_res_bytes(e, g[0], rows), mode)) return 0;
    static long check = -2, save = -2; if (check == -2) { const char *k = getenv("DM_VK_NPU_CHECK"), *v = getenv("DM_VK_NPU_SAVE"); check = k && *k ? atol(k) : 0; save = v && *v ? atol(v) : 0; }
    if (mode == NPU_NPU) {
        if (check > 0 || save > 0) RED_ONCE(233, "DM_VK_NPU_CHECK and DM_VK_NPU_SAVE are DM_VK_NPU=gpu's: not with npu");
        int r = npu_run_npu(e, s, set, dyn, g, whole, wpl, rows);
        if (r) { g_npu_runs++; bf_reset(); }
        return r;
    }
    VkCommandBuffer c = cb(); if (!c) return 0;
    cb_barrier();
    g_npu_runs++;
    if (check > 0 && g_npu_runs % (uint64_t)check == 0 && (long)g_npu_runs != save && npu_check(c, e, s, set, dyn, g, whole, wpl)) { bf_reset(); return 1; }   // (the run to save is not a check's)
    VkPipeline pw = save > 0 && (long)g_npu_runs == save ? npu_pw(e) : VK_NULL_HANDLE;
    npu_parts(c, e, s, set, dyn, g, pw ? pw : e->p[0]);
    if (pw) npu_save(c, e, g);
    bf_reset();   // the next draw or dispatch binds its own state again
    if (g_npu_runs <= 2) LOG("[vk] DM_VK_NPU: upscaler network %s run in three parts, %ux%u groups", s->key, g[0], g[1]);
    return 1;
}
