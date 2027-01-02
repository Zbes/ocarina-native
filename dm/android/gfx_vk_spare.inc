// ---------------- A freed image's memory kept as a spare (DM_VK_IMAGE_SPARE; included by gfx_vk.c after im_out) ----------------
// Every image here has its own vkAllocateMemory (vt_create), and a game that makes its render targets again keeps paying for it: Ocarina of Time moves its targets
// within one pool every frame, so about one image over 2 MB is made again each present, and vkAllocateMemory took 1.7 ms each on an Ayn Odin 3 (nx2android's
// e3b16fdf). With the frame bound by the replay's CPU, that is frame time. So a freed image's memory goes to a spare list once the chunks that may still use it
// have completed (dead kind 7, on the completion thread), and a new image takes the smallest spare of a memory type it allows that holds it with at most a quarter
// to spare (img_spare.h spare_pick), else allocates. A spare has one image at a time: nothing is aliased. vt_clear_new clears a reused spare as it does a new one.
// Spares unused for SPARE_AGE presents go at the next present, and the oldest while the list is over DM_VK_IMAGE_SPARE_MB (default 256), freed on the completion thread
// (mem_free_later, gfx_vk_iheap.inc). With the image heap (gfx_vk_iheap.inc) only images over 16 MB, and those the driver wants memory of their own for, come here. DM_VK_IMAGE_SPARE=0: freed as
// before. The periodic memory line gives image allocations and their time, and the spares taken, kept and let go. nx2android's e3b16fdf's idea, written anew
#include "img_spare.h"   // the rules, checked on the host (dm/tools/tests/test_img_spare.py)
#include "image_large.h"
static int image_ahead_on(void);
static il_slot g_large_spare; // under g_spare_mu, included in g_spare_bytes
static int g_mid_stage_on; // immutable after ia_boot_device
static unsigned g_mid_bind_failed; // replay thread
static uint64_t g_spare_explicit; // under g_bk
#define SPARE_AGE ram_empty_frames(ram_level())
#define SPARE_MIN (256u << 10)
struct spare_mem { VkDeviceMemory mem; uint64_t size, freed_present; uint32_t type; };   // (typedef at chunk_done)
static pthread_mutex_t g_spare_mu = PTHREAD_MUTEX_INITIALIZER;   // the list: pushed on the completion thread, taken and swept under g_bk
static spare_mem **g_spare; static uint32_t g_spare_n, g_spare_cap; static uint64_t g_spare_bytes, g_spare_taken, g_spare_taken_bytes, g_spare_expired;   // (under g_spare_mu)
static uint64_t g_ia_n, g_ia_ns;   // images' vkAllocateMemory calls and their time (under g_bk)
static uint64_t g_ia_sn[4], g_ia_sns[4];   // the same by size: under 256 KB, under 1 MB, under 8 MB, larger
static int spare_on(void) { static int v = -1; if (v < 0) { const char *e = getenv("DM_VK_IMAGE_SPARE"); v = !(e && *e == '0'); } return v; }
// Query only fully retired, unbound allocations. Do not reserve or move
// them on a prediction. Replay retains first choice and checks the live
// requirements again. A busy list defers allocation to normal replay.
static int ia_probe_retired(void *unused,uint64_t bytes,uint32_t type) {
    (void)unused;
    if (type>=32 || !bytes) return 0;
    if (pthread_mutex_trylock(&g_spare_mu)) return -1;
    int available=0;
    for (uint32_t i=0;i<g_spare_n;i++) {
        const spare_mem *s=g_spare[i];
        if (s->size==bytes && s->type==type) { available=1; break; }
    }
    pthread_mutex_unlock(&g_spare_mu);
    return available;
}
static uint64_t spare_cap(void) {
    static uint64_t c;
    if (!c) {
        const char *e = getenv("DM_VK_IMAGE_SPARE_MB");
        long m = e ? atol(e) : 0;
        c = (m > 0 ? (uint64_t)m : ram_spare_mib(ram_level())) << 20;
        if (m > 0) g_spare_explicit = c;
    }
    return c;
}
// On the observed Qualcomm profile the first large target is reached
// hundreds of presents after the menu. Stage one *unbound* allocation
// there. No VkImage, queue work or live transfer is moved to this thread.
static void ia_stage_first(void) {
    uint64_t now = atomic_load(&g_presents);
    if (now > IL_FIRST_LAST || atomic_load(&g_reload_pressure)) return;
    uint32_t mt = vkb_mem_type(UINT32_MAX, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mt >= 32 || (g_vk.mp.memoryTypes[mt].propertyFlags &
        (VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT | VK_MEMORY_PROPERTY_PROTECTED_BIT))) return;
    pthread_mutex_lock(&g_spare_mu);
    uint64_t avail=atomic_load(&g_sp_avail);
    int start = il_first_start(&g_large_spare, g_spare_bytes, avail);
    uint64_t bytes = start ? IL_FIRST_BYTES :
        (g_mid_stage_on ? il_mid_start(&g_large_spare,g_spare_bytes,avail) : 0);
    pthread_mutex_unlock(&g_spare_mu);
    if (!bytes) return;

    VkMemoryAllocateInfo ma = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = bytes, .memoryTypeIndex = mt};
    VkDeviceMemory m = VK_NULL_HANDLE;
    uint64_t t0 = clock_gettime_nsec_np(CLOCK_MONOTONIC);
    VkResult r = vkAllocateMemory(g_vk.dev, &ma, NULL, &m);
    uint64_t dt = clock_gettime_nsec_np(CLOCK_MONOTONIC) - t0;
    if (r != VK_SUCCESS) m = VK_NULL_HANDLE;
    pthread_mutex_lock(&g_spare_mu);
    uint64_t end=atomic_load(&g_presents);
    int stop=atomic_load(&g_reload_pressure) || atomic_load(&g_sp_avail)<3072 || end>IL_FIRST_LAST;
    int kept = start ? il_first_finish(&g_large_spare, &g_spare_bytes, m, mt, end, stop) :
        il_mid_finish(&g_large_spare,&g_spare_bytes,m,mt,stop);
    pthread_mutex_unlock(&g_spare_mu);
    if (!kept && m) vkFreeMemory(g_vk.dev, m, NULL);
    LOG("[perf] image_stage frame=%llu kib=%llu type=%u ready=%d result=%d alloc_ms=%.3f available_mib=%llu",
        (unsigned long long)now, (unsigned long long)(bytes >> 10), mt, kept, (int)r, dt * 1e-6,
        (unsigned long long)avail);
}
// Only replay takes an unbound allocation, and only after checking the
// actual driver's requirements. Fall back through vt_create_ on bind failure.
static VkDeviceMemory ia_take_mid(const VkMemoryRequirements *mr, int dedicated, unsigned cls, uint32_t *type) {
    int eligible=dedicated==0 && cls<=1 && !atomic_load(&g_reload_pressure) &&
        atomic_load(&g_sp_avail)>=2240 && atomic_load(&g_presents)<=IL_FIRST_LAST;
    pthread_mutex_lock(&g_spare_mu);
    VkDeviceMemory mem=il_mid_take(&g_large_spare,&g_spare_bytes,mr->size,mr->memoryTypeBits,eligible,type);
    if (mem) { ++g_spare_taken; g_spare_taken_bytes+=mr->size; }
    pthread_mutex_unlock(&g_spare_mu);
    return mem;
}
static void ia_trim_mid(uint64_t now) {
    VkDeviceMemory m;
    while ((m=il_mid_trim(&g_large_spare,&g_spare_bytes,now))) mem_free_later(m);
}
// An image's memory: a range of a heap block (gfx_vk_iheap.inc), else a spare that fits, else vkAllocateMemory (timed). The memory, the offset to bind the image at, its
// size and type, and its block (NULL: memory of its own) through the pointers; VK_NULL_HANDLE when none could be had
static VkDeviceMemory img_mem(VkImage img, int dedicated, const VkMemoryRequirements *mr, uint64_t *size, uint32_t *type, uint64_t *off, ih_blk **blk) {
    *off = 0; *blk = NULL;
    { VkDeviceMemory m; if (ih_alloc(img, dedicated, mr, &m, off, type, blk)) { *size = mr->size; return m; } }
    int large = mr->size > IL_MIN;
    int reusable = 1;
    if (large) {
        if (dedicated < 0) dedicated = ih_query2(ih_get_query2(), g_vk.dev, img, NULL);
        // Class 2 is a compressed GPU target that cannot be cleared.
        reusable = dedicated == 0 && g_ih_cls <= 1;
    }
    if (spare_on() && large) {
        pthread_mutex_lock(&g_spare_mu);
        VkDeviceMemory ready = il_take(&g_large_spare, &g_spare_bytes, mr->size, mr->memoryTypeBits, reusable, type);
        if (ready) {
            ++g_spare_taken;
            g_spare_taken_bytes += mr->size;
        } else if (g_large_spare.mem) {
            // An incompatible next target must not leave a second large
            // allocation idle while the driver allocates the new one.
            ++g_large_spare.trimmed;
            mem_free_later(il_detach(&g_large_spare, &g_spare_bytes));
        }
        pthread_mutex_unlock(&g_spare_mu);
        if (ready) { *size = mr->size; return ready; }
    } else if (spare_on() && mr->size >= SPARE_MIN && !(il_mid_size(mr->size) && dedicated>0)) {
        pthread_mutex_lock(&g_spare_mu);
        int pick = -1;
        if (ih_reuse_on()) {
            uint64_t best = 0;
            for (uint32_t i = 0; i < g_spare_n; ++i) {
                const spare_mem *s = g_spare[i];
                if (!ih_spare_better(s->size, s->type, mr->size, mr->memoryTypeBits, best)) continue;
                pick = (int)i;
                best = s->size;
                if (best == mr->size) break;
            }
        } else {
            uint64_t sz[64]; uint32_t ty[64]; uint32_t n = 0;
            for (uint32_t base = 0; base < g_spare_n; base += n) {   // in blocks of 64 (no array on the stack grows with the list), the smallest fit of all
                n = g_spare_n - base < 64 ? g_spare_n - base : 64;
                for (uint32_t i = 0; i < n; i++) { sz[i] = g_spare[base + i]->size; ty[i] = g_spare[base + i]->type; }
                int p = spare_pick(sz, ty, n, mr->size, mr->memoryTypeBits);
                if (p >= 0 && (pick < 0 || g_spare[base + p]->size < g_spare[pick]->size)) pick = (int)base + p;
            }
        }
        spare_mem *s = pick >= 0 ? g_spare[pick] : NULL;
        if (s) { g_spare[pick] = g_spare[--g_spare_n]; g_spare_bytes -= s->size; g_spare_taken++; g_spare_taken_bytes += s->size; }
        pthread_mutex_unlock(&g_spare_mu);
        if (s) { VkDeviceMemory m = s->mem; *size = s->size; *type = s->type; free(s); return m; }
    }
    uint32_t mt = vkb_mem_type(mr->memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT); if (mt == UINT32_MAX) mt = vkb_mem_type(mr->memoryTypeBits, 0);
    VkMemoryAllocateInfo ma = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr->size, .memoryTypeIndex = mt};
    VkMemoryDedicatedAllocateInfo own = {.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, .image = img};
    if ((large || il_mid_size(mr->size)) && dedicated > 0) { ma.pNext = &own; reusable=0; }
    VkDeviceMemory m = VK_NULL_HANDLE; uint64_t t0 = clock_gettime_nsec_np(CLOCK_MONOTONIC);
    VkResult r = vkAllocateMemory(g_vk.dev, &ma, NULL, &m);
    uint64_t dt = clock_gettime_nsec_np(CLOCK_MONOTONIC) - t0; g_ia_n++; g_ia_ns += dt; atomic_fetch_add(&g_ia_ns_a, dt);
    { int b = mr->size < (256u << 10) ? 0 : mr->size < (1u << 20) ? 1 : mr->size < (8u << 20) ? 2 : 3; g_ia_sn[b]++; g_ia_sns[b] += dt; }
    if (r != VK_SUCCESS) return VK_NULL_HANDLE;
    *size = mr->size; *type = reusable ? mt : UINT32_MAX; return m;
}
static uint64_t g_spare_sweep_deferred;   // expired/over-cap spares a present's budget left for the next present (1.9.12)
// Called with g_spare_mu held. The ordinary list may use its normal cap
// or the remainder of the combined budget, whichever is smaller.
// remaining bounds one present's frees where it is given (the sweep).
static void spare_trim_to_budget(uint64_t cap, unsigned *remaining) {
    while (g_spare_bytes > cap && g_spare_n) {
        if (remaining && !*remaining) { ++g_spare_sweep_deferred; return; }
        if (remaining) --*remaining;
        uint32_t o = 0;
        for (uint32_t i = 1; i < g_spare_n; i++)
            if (g_spare[i]->freed_present < g_spare[o]->freed_present) o = i;
        spare_mem *s = g_spare[o];
        g_spare[o] = g_spare[--g_spare_n];
        g_spare_bytes -= s->size;
        ++g_spare_expired;
        mem_free_later(s->mem);
        free(s);
    }
}
static void spare_trim_to(uint64_t cap) { spare_trim_to_budget(cap, NULL); }
static void spare_put(spare_mem *s) {   // dead kind 7, on the completion thread: nothing uses the memory any more
    if (!s) return;
    pthread_mutex_lock(&g_spare_mu);
    if (s->size > IL_MIN) {
        int kept = il_offer(&g_large_spare, &g_spare_bytes, s->mem, s->size, s->type, atomic_load(&g_presents));
        if (kept) {
            ia_trim_mid(atomic_load(&g_presents));
            spare_trim_to(il_combined_cap(&g_large_spare, UINT64_MAX));
        }
        pthread_mutex_unlock(&g_spare_mu);
        if (!kept) vkFreeMemory(g_vk.dev, s->mem, NULL);
        free(s);
        return;
    }
    if (g_spare_n == g_spare_cap) { uint32_t c = g_spare_cap ? 2 * g_spare_cap : 64; spare_mem **a = realloc(g_spare, c * sizeof *a); if (!a) { pthread_mutex_unlock(&g_spare_mu); vkFreeMemory(g_vk.dev, s->mem, NULL); free(s); return; } g_spare = a; g_spare_cap = c; }
    g_spare[g_spare_n++] = s; g_spare_bytes += s->size;
    if (g_large_spare.mem || g_large_spare.pending || g_large_spare.mid.held || g_large_spare.mid.pending)
        spare_trim_to(il_combined_cap(&g_large_spare, UINT64_MAX));
    pthread_mutex_unlock(&g_spare_mu);
}
// The image's memory goes (vt_destroy, vt_storage_up) when the chunks that may use it complete: to the spare list, or freed
static void vt_mem_drop(vtex *v) {
    if (v->mem_blk) {   // a heap range: back to its block (dead kind 8)
        ih_rel *r = malloc(sizeof *r);
        if (r) { *r = (ih_rel){v->mem_blk, v->mem_off, v->mem_bytes}; dead_add(8, (uint64_t)(uintptr_t)r); } else g_ih_lost++;
        v->mem_blk = NULL; im_out(v); return;
    }
    spare_mem *s = spare_on() && v->mem && v->mem_bytes >= SPARE_MIN && v->mem_type < 32 ? malloc(sizeof *s) : NULL;
    if (s) { *s = (spare_mem){v->mem, v->mem_bytes, atomic_load(&g_presents), v->mem_type}; dead_add(7, (uint64_t)(uintptr_t)s); }
    else dead_add(4, (uint64_t)v->mem);
    im_out(v);
}
static void spare_sweep_(uint64_t now);
static void spare_sweep(uint64_t now) { uint64_t t0 = clock_gettime_nsec_np(CLOCK_MONOTONIC); spare_sweep_(now); ih_sweep(now); atomic_fetch_add(&g_imf_ns, clock_gettime_nsec_np(CLOCK_MONOTONIC) - t0); }
static void spare_sweep_(uint64_t now) {   // under g_bk, at a present: spares unused for SPARE_AGE presents, then the oldest while over the cap
    const uint64_t age = SPARE_AGE;
    uint64_t cap = spare_cap();
    const uint64_t base = il_budget(spare_on() && image_ahead_on(), scene_high_end(ram_level(), ram_total_bytes()),
                                     ram_level(), g_mp_level, g_mp_avail, g_spare_explicit);
    pthread_mutex_lock(&g_spare_mu);
    const uint64_t limit=il_scene_held_limit(&g_large_spare,base,g_spare_explicit,g_mid_stage_on,now,g_mp_avail);
    VkDeviceMemory gone = il_tick(&g_large_spare, &g_spare_bytes, limit, now);
    if (gone) mem_free_later(gone);
    ia_trim_mid(now);
    // One present's frees are budgeted (1.9.12, render_budget.h):
    // expired spares and the over-cap trim share the budget, the
    // rest wait for the next present. Pressure frees all at once.
    unsigned remaining = present_sweep_budget_on()
        ? rb_spare_limit(g_mp_level, g_mp_avail, ram_level()) : UINT32_MAX;
    for (uint32_t i = 0; i < g_spare_n;) {
        if (!spare_expired(g_spare[i]->freed_present, now, age)) { i++; continue; }
        if (!remaining) { ++g_spare_sweep_deferred; break; }
        --remaining;
        spare_mem *s = g_spare[i]; g_spare[i] = g_spare[--g_spare_n]; g_spare_bytes -= s->size; g_spare_expired++; mem_free_later(s->mem); free(s);
    }
    spare_trim_to_budget(il_combined_cap(&g_large_spare, cap), &remaining);
    pthread_mutex_unlock(&g_spare_mu);
}
static void spare_stat(void) {   // the periodic line (mtl_mem_stat)
    pthread_mutex_lock(&g_spare_mu);
    il_slot ls = g_large_spare;
    uint32_t n = g_spare_n + !!ls.mem;
    for (unsigned i=0;i<IL_MID_COUNT;i++) n+=!!ls.mid.mem[i];
    uint64_t b = g_spare_bytes, tk = g_spare_taken, tb = g_spare_taken_bytes, ex = g_spare_expired, deferred = g_spare_sweep_deferred;
    pthread_mutex_unlock(&g_spare_mu);
    LOG("[perf] image_large limit_mib=%llu held_kib=%llu requests=%llu kept=%llu hits=%llu hit_kib=%llu excluded=%llu rejected=%llu mismatch=%llu expired=%llu trimmed=%llu cumulative=1 staged_hits=%u pending_kib=%llu "
        "mid_stage=%d mid_pending_kib=%llu mid_held_kib=%llu mid_kept=%u mid_requests=%u mid_65792=%u mid_66048=%u mid_excluded=%u mid_mismatch=%u mid_trim=%u mid_failed=%u mid_bind_failed=%u "
        "mid_resumed=%u mid_cap_skips=%u mid_low_skips=%u",
        (unsigned long long)(ls.limit >> 20), (unsigned long long)(ls.bytes >> 10),
        (unsigned long long)ls.requests, (unsigned long long)ls.kept, (unsigned long long)ls.hits,
        (unsigned long long)(ls.hit_bytes >> 10), (unsigned long long)ls.excluded, (unsigned long long)ls.rejected,
        (unsigned long long)ls.mismatch, (unsigned long long)ls.expired, (unsigned long long)ls.trimmed,
        ls.staged_hits, (unsigned long long)(ls.pending >> 10),g_mid_stage_on,(unsigned long long)(ls.mid.pending>>10),
        (unsigned long long)(ls.mid.held>>10),ls.mid.kept,ls.mid.requests,ls.mid.hits_a,ls.mid.hits_b,
        ls.mid.excluded,ls.mid.mismatch,ls.mid.trimmed,ls.mid.failed,g_mid_bind_failed,
        ls.mid.resumed,ls.mid.cap_skips,ls.mid.low_skips);
    LOG("[perf] image_reuse fast=%d combined=%llu existing_block=%llu exact=%llu blocks_skipped=%llu spare_hits=%llu sweep_deferred=%llu cumulative=1",
        ih_reuse_on(), (unsigned long long)g_ih_combined, (unsigned long long)g_ih_reused, (unsigned long long)g_ih_exact,
        (unsigned long long)g_ih_skipped, (unsigned long long)tk, (unsigned long long)deferred);
    LOG("[vk] image allocations: %llu, %.1f ms in all (%.2f ms each; by size <256 KB %llu / %.0f ms, <1 MB %llu / %.0f ms, <8 MB %llu / %.0f ms, larger %llu / %.0f ms); spares taken %llu (%.0f MB), kept %u (%.0f MB), let go %llu (cumulative; DM_VK_IMAGE_SPARE%s)", (unsigned long long)g_ia_n,
        g_ia_ns / 1e6, g_ia_n ? g_ia_ns / 1e6 / g_ia_n : 0.0, (unsigned long long)g_ia_sn[0], g_ia_sns[0] / 1e6, (unsigned long long)g_ia_sn[1], g_ia_sns[1] / 1e6,
        (unsigned long long)g_ia_sn[2], g_ia_sns[2] / 1e6, (unsigned long long)g_ia_sn[3], g_ia_sns[3] / 1e6, (unsigned long long)tk, tb / 1048576.0, n, b / 1048576.0, (unsigned long long)ex, spare_on() ? "" : "=0: off");
}
