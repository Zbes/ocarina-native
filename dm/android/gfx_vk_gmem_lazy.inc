// ---- Pools placed in chunks as they are used (DM_VK_RAW_GMEM_LAZY) ----
// Placed memory is committed when it is allocated and can't go to swap. Placing whole pools pinned the pages the game never touched: in Ocarina of Time's Kokiri Forest only
// 571 of the 1,967 MiB placed had been resident before, the game's own anonymous memory sat 4.1 GB deep in swap (dumpsys meminfo), and the low-memory killer ended 2 of 11
// runs on a Galaxy Z Fold 8 (PSS about 11.2 GB on 10.8 GB). A pool is now placed in chunks of GM_CHUNK (one under it a single chunk; gm_lazy_min), each when it is first used:
// - when a storage buffer in a chunk is bound (gm_inplace → gm_lazy_bind), the chunks it covers, as one allocation so that it binds in place;
// - when a word in a storage or uniform buffer that a shader binding the raw pool table reads points into a chunk, or a word in the first 4 KiB at such a pointer does
//   (gm_lazy_ptrs, from stage_set): that chunk and the next, placed at once (a buffer is scanned again at most every 100 ms). Uniform buffers too: with storage buffers alone,
//   Link and the Mad Scrubs went dark in a fight in Ocarina of Time's Sacred Grove, lit with every written chunk placed (DM_VK_RAW_GMEM_WRITTEN=1);
// - in a pool a scanned pointer reached, every 200 ms the chunks the CPU has written (a page present or swapped out): a shader may index far into a pool from one pointer
//   (an array of light probes, say), past the two chunks placed for it;
// - every 200 ms or so at a submission's start (gm_lazy_tick), those a binding or a pointer wanted placed but which a pending write kept back (the swap waits for it there;
//   inside stage_set it may not).
// Chunks the CPU wrote but nothing binds or points to stay unplaced: a raw load from one reads 0. Placing every chunk the game had written (a page present or swapped out,
// /proc/self/pagemap) placed 1,172 MiB in Kokiri Forest, two thirds of it memory no draw, dispatch or copy reads (a test-only count on a Galaxy S25 Edge); placing on bindings
// alone drew Link and the Kokiri black again, since his data is reached through pointers, and the scan found it in 4 chunks: 693 MiB placed, the picture as before.
// DM_VK_RAW_GMEM_WRITTEN=1 (env.txt) places the chunks the CPU wrote too, as before. Two gaps remain: a pointer the scan doesn't see (deeper than two levels, or computed in
// the shader) reads 0 until its chunk is bound or written with DM_VK_RAW_GMEM_WRITTEN=1; raw stores into a chunk not placed go nowhere (DM_VK_RAW_GMEM_SINK counts them); and a
// buffer across a chunk placed earlier and one placed later is copied as before (two allocations) until its pool is merged.
// A chunk is placed while the game may be writing it, so the swap freezes it: read-only from the copy to the placed map, and a guest write meanwhile waits in gm_frz_hook, a
// host write in gm_frz_prep (a system call writing a read-only page fails rather than faults). This is the design of nx2android's lazy pool backing and its freeze window
// (vk_pool_of, nvn_dirty_freeze), written anew; it backs a chunk at its first GPU use as well, and backs every addressed pool once a shader uses raw memory, where this
// places what a binding or a pointer reaches. DM_VK_RAW_GMEM_LAZY=0 (env.txt): whole pools at their first buffer address, as before
typedef struct { uintptr_t lo, hi; const void *pool; uint8_t *st; uint32_t nch; int merge, want, raw, retry; uint64_t failed_ns, merge_since, place_since; } gm_lz;   // st: each chunk's state (LZ_*); merge: a binding crossed two of its pieces; raw: a scanned pointer reached it (its written chunks placed too); want: a chunk of it is LZ_WANT (gm_lazy_tick visits only those)
enum { LZ_NO, LZ_WANT, LZ_PLACED, LZ_REFUSED };
static gm_lz *g_lz; static int g_nlz, g_clz;   // under g_gm_pl
static int g_lz_pend;   // under g_gm_pl: a pool may have a wanted chunk or a merge asked (gm_lazy_tick visits the pools only then, or at its 200 ms scan)
static _Atomic int g_lz_any;
static uint64_t g_lz_ptr_scans, g_lz_ptr_hits, g_lz_ptr, g_lz_ptr_ns, g_lz_raw_pools;   // g_lz_raw_pools: pools a pointer reached   // gm_lazy_ptrs: buffers scanned, words pointing into a chunked pool, chunks wanted for them
static uint64_t g_lz_overlap;   // chunk runs refused for holding another pool's placed piece (gm_lz_run)
static uint64_t g_lz_pools, g_lz_bind, g_lz_res, g_lz_waited, g_lz_busy, g_lz_scans, g_lz_scan_ns, g_lz_refused, g_lz_cross, g_lz_merges, g_lz_merge_ns, g_lz_merge_bytes;
#include "pool_budget.h"
// Access to the single speculative result, and its owner, is serialized
// by g_gm_pl. The worker gets no pointer into the movable g_lz array.
static pool_budget_cycle g_gm_pool_budget_cycle;
static gm_prep_key g_gm_pool_budget_key;
// One address hint, owned by g_gm_pl and cleared at Finalize. Only a
// single job can own the existing allocator, including merge requests.
static struct {
    uintptr_t lo, hi;
    uint64_t next, probes, offered, used_kib, late, last_scan;
    int active;
} g_gm_ahead;
static struct {
    uint64_t ticks, tried, offered, used, missed, retry, spared, delayed, probes, peak, revisits, place_slices;
} g_gm_pool_budget;
static int gm_pool_budget_enabled(void) {
    static int enabled = -1;
    if (enabled < 0) {
        const char *v = getenv("DM_VK_POOL_BUDGET");
        enabled = !vk_safe() && (!v || strcmp(v, "0"));
    }
    return enabled;
}
// The tick/place budget's own switch (1.9.11 tick budget, 1.9.12
// place split): DM_VK_POOL_TICK_BUDGET=0 places every wanted pool
// and run whole, however long it takes, as before 1.9.11.
static int gm_pool_tick_budget_on(void) {
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("DM_VK_POOL_TICK_BUDGET");
        on = gm_pool_budget_enabled() && !(e && *e == '0');
        if (!on && e && *e == '0')
            LOG("[vk] DM_VK_POOL_TICK_BUDGET=0: a pool tick places every wanted pool and run whole, however long it takes");
    }
    return on;
}
static void gm_pool_budget_cancel(void) {
    if (!g_gm_pool_budget_key.owner) return;
    gm_prep_discard(g_gm_pool_budget_key.owner, g_gm_pool_budget_key.lo, g_gm_pool_budget_key.total);
    g_gm_pool_budget_key = (gm_prep_key){0};
    g_gm_ahead.active = 0;
    ++g_gm_pool_budget.missed;
}
static int gm_lazy_on(void) { static int v = -1; if (v < 0) { const char *e = getenv("DM_VK_RAW_GMEM_LAZY"); v = !(e && *e == '0'); if (!v) LOG("[vk] DM_VK_RAW_GMEM_LAZY=0: memory pools are placed whole at their first buffer address"); } return v; }

// ---- The freeze window: one at a time (placements hold g_gm_pl; fault_window.h) ----
#include "fault_window.h"
static fault_window g_frz;   // reads wait too in a merge: it gives pieces back through a moment the range is not mapped
static int gm_frz_hook(void *addr, int is_write, void *uc) { (void)uc; return fw_fault(&g_frz, (uintptr_t)addr, is_write); }   // a signal handler
static void gm_frz_prep(void *addr, size_t len) { fw_prep(&g_frz, (uintptr_t)addr, len); }   // the host is about to write guest memory itself
static void gm_frz_register(void) { static int done; if (done++ || !gm_lazy_on()) return; dm_fault_hook_register(gm_frz_hook); dm_guest_write_prep_register(gm_frz_prep); }
static int gm_frz_begin(uintptr_t lo, uintptr_t hi, int reads) {   // inside nvn_dirty_open: the tracker's pages of the range are writable and its protection held off
    fw_begin(&g_frz, lo, hi, reads);
    if (mprotect((void *)lo, hi - lo, PROT_READ)) { fw_end(&g_frz); return 0; }
    return 1;
}
static void gm_frz_end(uintptr_t lo, uintptr_t hi) { (void)lo; (void)hi; fw_end(&g_frz); }

// ---- The chunks (caller holds g_gm_pl) ----
// g_lz is kept sorted by address (pools don't overlap: none did in Ocarina of Time, counted on a Galaxy S25 Edge), so a lookup is a binary search. The pointer scan asks for
// every word it reads, and with every pool chunked there are thousands of them (4,041 in Kokiri Forest). A word below the first pool or past the last is no pointer into one,
// and most words are such (floats and small integers, where Ocarina of Time's pools lie past 0x4c00000000): they skip the search, which was 3% of its replay thread on a
// Galaxy Z Fold 8 in Kokiri Forest (the pointer scan's 132 buffers a frame, 512 words each, a search per word)
static gm_lz *gm_lz_of(uintptr_t a) {
    if (!g_nlz || a < g_lz[0].lo || a >= g_lz[g_nlz - 1].hi) return NULL;   // (sorted, no overlaps: the last pool ends the highest)
    int lo = 0, hi = g_nlz;   // the first pool starting above a
    while (lo < hi) { int m = (lo + hi) / 2; if (g_lz[m].lo <= a) lo = m + 1; else hi = m; }
    return lo > 0 && a < g_lz[lo - 1].hi ? &g_lz[lo - 1] : NULL;
}
// Every pool is placed in chunks by default, a pool under GM_CHUNK being a single chunk: placing the pools under 4 MiB whole at their first buffer address placed about 500 MiB in
// Kokiri Forest, 356 MiB of it memory no binding reads (a test-only count); chunked, 123 MiB is placed in all against 693, the picture as before and no raw store lost, for about
// 1-3 ms more of the replay thread a frame on a Galaxy S25 Edge. DM_VK_RAW_GMEM_LAZY_MIN=<bytes> (or whole K / M / G; env.txt): the smallest pool placed in chunks, the rest whole
static uint64_t gm_lazy_min(void) {
    static uint64_t v; static int done; if (!done) { done = 1; if (getenv("DM_VK_RAW_GMEM_LAZY_MIN")) { v = gm_size_env("DM_VK_RAW_GMEM_LAZY_MIN"); LOG("[vk] DM_VK_RAW_GMEM_LAZY_MIN: pools of %llu bytes or more are placed in chunks, the rest whole", (unsigned long long)v); } }
    return v ? v : 1;
}
static uintptr_t gm_lz_end(const gm_lz *L, uint32_t c) { uintptr_t e = L->lo + (uintptr_t)(c + 1) * GM_CHUNK; return e < L->hi ? e : L->hi; }
// Whether a page of [a, z) was ever written: present or swapped out, from /proc/self/pagemap's bits 63 and 62 (mincore misses a swapped page, and under this memory pressure
// much of the game's anonymous memory is in zram). A page the game only read maps the zero page and counts too
static int g_pm_fd = -2;
static int gm_lz_touched(uintptr_t a, uintptr_t z) {
    if (g_pm_fd == -2) g_pm_fd = open("/proc/self/pagemap", O_RDONLY | O_CLOEXEC);
    if (g_pm_fd >= 0) {
        uint64_t e[512];
        for (uintptr_t p = a; p < z;) { size_t np = (z - p) >> 12; if (np > 512) np = 512;
            ssize_t r = pread(g_pm_fd, e, np * 8, (off_t)((p >> 12) * 8)); if (r <= 0) break;
            for (size_t i = 0; i < (size_t)r / 8; i++) if (e[i] >> 62) return 1;
            p += ((uintptr_t)r / 8) << 12; }
        return 0; }
    unsigned char v[512]; for (uintptr_t p = a; p < z; p += (uintptr_t)512 << 12) { size_t len = z - p < ((uintptr_t)512 << 12) ? z - p : (size_t)512 << 12;
        if (!mincore((void *)p, len, v)) for (size_t i = 0; i < (len >> 12); i++) if (v[i] & 1) return 1; }
    return 0;
}
static int gm_lz_written(void) { static int v = -1; if (v < 0) { const char *e = getenv("DM_VK_RAW_GMEM_WRITTEN"); v = e && *e == '1'; if (v) LOG("[vk] DM_VK_RAW_GMEM_WRITTEN=1: chunks the CPU wrote are placed too"); } return v; }
// DM_VK_RAW_GMEM_REACHED=0 (env.txt): a pool a scanned pointer reached gets only the two chunks at the pointer, as before (to tell the two apart in a run)
static int gm_lz_reached(void) { static int v = -1; if (v < 0) { const char *e = getenv("DM_VK_RAW_GMEM_REACHED"); v = !(e && *e == '0'); if (!v) LOG("[vk] DM_VK_RAW_GMEM_REACHED=0: pools a pointer reached get no written chunks placed"); } return v; }
static void gm_lz_scan(gm_lz *L) {   // the chunks not placed with a page written: wanted. Every pool with DM_VK_RAW_GMEM_WRITTEN=1; else only those a pointer reached (L->raw)
    if (!gm_lz_written() && !(L->raw && gm_lz_reached())) return;
    uint64_t t0 = gm_now();
    for (uint32_t c = 0; c < L->nch; c++) if (L->st[c] == LZ_NO && gm_lz_touched(L->lo + (uintptr_t)c * GM_CHUNK, gm_lz_end(L, c))) { L->st[c] = LZ_WANT; L->want = 1; g_lz_res++; }
    g_lz_scans++; g_lz_scan_ns += gm_now() - t0;
}
// A pointer can arrive between two busy submissions. The ordinary
// round-robin predictor may not see the pool before the next scan.
// Remember it while walking pointers. Sample only after the immediate
// pointer chunks have been placed, so the inferred run excludes them.
static void gm_pool_ahead_watch(gm_lz *L) {
    if (L->hi-L->lo < GM_AHEAD_MIN || L->nch > GM_AHEAD_CHUNKS ||
        L->hi-L->lo <= g_gm_ahead.hi-g_gm_ahead.lo || g_gm_mode != 2 ||
        !lab_textures_v2() || !gm_pool_budget_enabled() || !gm_prep_on() ||
        !(gm_lz_written() || gm_lz_reached()) || !scene_high_end(ram_level(),ram_total_bytes())) return;
    static int enabled = -1;
    if (enabled < 0) {
        const char *v = getenv("DM_VK_POOL_AHEAD");
        enabled = !v || strcmp(v,"0");
    }
    if (!enabled) return;
    g_gm_ahead.lo = L->lo;
    g_gm_ahead.hi = L->hi;
    g_gm_ahead.next = 0;
}
static int gm_pool_ahead_touched(void *arg, unsigned k) {
    const gm_lz *L = arg;
    ++g_gm_ahead.probes;
    return gm_lz_touched(L->lo + (uintptr_t)k * GM_CHUNK, gm_lz_end(L,k));
}
static void gm_pool_ahead_pump(uint64_t now) {
    if (!g_gm_ahead.lo || now < g_gm_ahead.next || g_gm_pool_budget_key.owner ||
        atomic_load(&g_prep_st) != GM_EMPTY || g_mp_level || atomic_load(&g_reload_pressure) ||
        atomic_load(&g_sp_avail) < 2304 || now-g_gm_ahead.last_scan >= UINT64_C(180000000)) return;
    g_gm_ahead.next = now + UINT64_C(12000000);
    gm_lz *L = gm_lz_of(g_gm_ahead.lo);
    if (!L || L->lo != g_gm_ahead.lo || L->hi != g_gm_ahead.hi || !L->raw || L->merge || L->want) return;
    unsigned first, end;
    if (!pool_ahead_run(L->st,L->nch,LZ_NO,GM_AHEAD_MIN/GM_CHUNK,
                        gm_pool_ahead_touched,L,&first,&end)) return;
    uintptr_t a = L->lo + (uintptr_t)first * GM_CHUNK;
    size_t n = gm_lz_end(L,end-1) - a;
    if (!pool_ahead_room(n,g_gm_piece,atomic_load(&g_sp_avail),g_mp_level,
                         g_gm_bytes,g_gm_cap,g_gm_reserve.bytes) || gm_prep_size(n,0) != n) return;
    gm_prep_key key = {(uintptr_t)L->pool,a,n,0,n};
    if (!gm_prep_start_job(key,1)) return;
    g_gm_pool_budget_key = key;
    g_gm_ahead.active = 1;
    ++g_gm_ahead.offered;
    ++g_gm_pool_budget.offered;
    g_gm_ahead.lo = g_gm_ahead.hi = 0;
}
// chunks [c, e), all wanted, as one swap. may_wait 0 (inside stage_set): when a pending write overlaps them they stay wanted, -1. → chunks placed
static int gm_lz_run(gm_lz *L, uint32_t c, uint32_t e, int live, int may_wait) {
    uintptr_t a = L->lo + (uintptr_t)c * GM_CHUNK; size_t n = gm_lz_end(L, e - 1) - a; int got = 0;
    if (g_gm_cap && g_gm_bytes + n > g_gm_cap) {
        for (uint32_t k = c; k < e; k++) L->st[k] = LZ_REFUSED; g_lz_refused += e - c; g_gm_capped++;
        RED_ONCE(162, "raw global memory: %.2f GiB placed and DM_VK_RAW_GMEM_MAX is %.2f GiB: chunks from %#lx+%#zx on stay anonymous, raw accesses to them read 0",
                 g_gm_bytes / 1073741824.0, g_gm_cap / 1073741824.0, (unsigned long)a, n);
        return 0; }
    // a piece of another pool placed inside the run already (a smaller pool over the same storage, placed whole at its own buffer address): placing over it would map the
    // range twice, and the table would list both. Refused: the placed piece serves its own range, and raw accesses to the rest of the run read 0
    { int ov = 0; pthread_mutex_lock(&g_gm_mu); for (int i = 0; i < g_ngm && !ov; i++) ov = g_gm[i].lo < a + n && a < g_gm[i].hi; pthread_mutex_unlock(&g_gm_mu);
      if (ov) { for (uint32_t k = c; k < e; k++) L->st[k] = LZ_REFUSED; g_lz_refused += e - c; g_lz_overlap++;
                RED_ONCE(164, "raw global memory: chunks %#lx+%#zx of a chunked pool hold a piece of another pool placed already: not placed, raw accesses to the rest read 0", (unsigned long)a, n);
                return 0; } }
    gm_note fail = {0}, probe = {0};
    // A predicted buffer is only storage. The normal pending-write check,
    // freeze, copy from live pages, import and commit still run in gm_swap.
    // Exactly one complete piece, so no speculative tail can be queued.
    int match = live && g_gm_pool_budget_key.owner &&
        gm_same_pool(g_gm_pool_budget_key, (uintptr_t)L->pool, a, n);
    int warm = match && !g_mp_level &&
        atomic_load(&g_prep_st) == GM_READY && gm_same_piece(g_prep.key, g_gm_pool_budget_key);
    // Demand never waits for a prediction. Abandon an unfinished build
    // or one whose sampled range overlaps a differently sized run.
    if (g_gm_ahead.active && !warm &&
        ((g_gm_pool_budget_key.lo < a+n && a < g_gm_pool_budget_key.lo+g_gm_pool_budget_key.n) ||
         !gm_fits(g_gm_bytes,n + g_gm_pool_budget_key.n,g_gm_cap))) {
        if (match) ++g_gm_ahead.late;
        gm_pool_budget_cancel();
    }
    int r = gm_swap(L->pool, a, n, live, live, may_wait, warm, &fail, &probe);
    if (warm && r >= 0) {
        if (atomic_load(&g_prep_st) == GM_EMPTY) {
            if (g_gm_ahead.active) g_gm_ahead.used_kib += n>>10;
            g_gm_ahead.active = 0;
            g_gm_pool_budget_key = (gm_prep_key){0};
            g_gm_pool_budget.used++;
        } else gm_pool_budget_cancel();
    }
    if (r < 0) { g_lz_waited++; return -1; }   // wanted still: the next tick waits for the write
    uintptr_t done = a + (uintptr_t)r * (uintptr_t)g_gm_piece; if (done > a + n) done = a + n;
    for (uint32_t k = c; k < e; k++) { int in = gm_lz_end(L, k) <= done; L->st[k] = in ? LZ_PLACED : LZ_REFUSED; if (in) got++; else g_lz_refused++; }
    if (fail.what) gm_note_log(&fail);
    if (probe.what) gm_note_log(&probe);
    return got;
}
// Wanted chunks placed in slices inside the tick budget (1.9.12,
// pool_budget.h pool_place_slice): start is when the caller's tick
// (or this call) began. A run a prepared buffer matches exactly
// places whole, warm; the rest of a long run stays wanted and the
// next tick or submission continues it, place_since dating the
// remainder so a late one gets a double slice. → chunks placed
static int gm_lz_place_at(gm_lz *L, int live, int may_wait, uint64_t start) {
    int got = 0, split = gm_pool_tick_budget_on();
    unsigned slices = 0;
    for (uint32_t c = 0; c < L->nch;) {
        if (L->st[c] != LZ_WANT) { c++; continue; }
        uint32_t e = c; while (e < L->nch && L->st[e] == LZ_WANT) e++;
        while (c < e) {
            uint32_t end = e;
            if (split && e - c > GM_POOL_PLACE_SLICE) {
                uintptr_t a = L->lo + (uintptr_t)c * GM_CHUNK;
                size_t n = gm_lz_end(L, e - 1) - a;
                int warm = live && g_gm_pool_budget_key.owner &&
                    gm_same_pool(g_gm_pool_budget_key, (uintptr_t)L->pool, a, n);
                if (!warm) {
                    uint64_t now = gm_now();
                    uint64_t age = L->place_since && now > L->place_since
                                       ? now - L->place_since : 0;
                    unsigned slice = pool_place_slice(now - start, slices, age);
                    if (!slice) { c = e; break; }   // the rest waits for the next tick
                    if (c + slice < end) end = c + slice;
                }
            }
            int r = gm_lz_run(L, c, end, live, may_wait); if (r > 0) got += r;
            ++slices; if (split) ++g_gm_pool_budget.place_slices;
            c = end;
            if (r < 0) break;   // a pending write kept this run back: as before, the next run still tries
        }
    }
    L->want = 0; for (uint32_t c = 0; c < L->nch && !L->want; c++) L->want = L->st[c] == LZ_WANT;   // a pending write, or the slice budget, kept some back: the tick tries again
    if (L->want && split) { if (!L->place_since) L->place_since = gm_now(); }
    else if (!L->want) L->place_since = 0;
    return got;
}
static int gm_lz_place(gm_lz *L, int live, int may_wait) {
    return gm_lz_place_at(L, live, may_wait, gm_now());
}
static void gm_lazy_add(const void *pool, uintptr_t lo, size_t size, int live) {   // gm_place, at the pool's first buffer address (or its Initialize)
    for (int i = 0; i < g_nlz; i++) if (g_lz[i].pool == pool) return;
    if (g_nlz == g_clz) { g_clz = g_clz ? 2 * g_clz : 32; g_lz = realloc(g_lz, (size_t)g_clz * sizeof *g_lz); if (!g_lz) die("raw global memory: the chunked pools"); }
    uint32_t nch = (uint32_t)((size + GM_CHUNK - 1) / GM_CHUNK); uint8_t *st = calloc(nch, 1); if (!st) return;
    int at = g_nlz; while (at > 0 && g_lz[at - 1].lo > lo) at--;   // sorted by address (gm_lz_of)
    memmove(g_lz + at + 1, g_lz + at, (size_t)(g_nlz - at) * sizeof *g_lz);
    gm_lz *L = &g_lz[at]; memset(L, 0, sizeof *L);
    L->lo = lo; L->hi = lo + size; L->pool = pool; L->nch = nch; L->st = st;
    g_nlz++; g_lz_pools++; atomic_store(&g_lz_any, 1); atomic_fetch_add(&g_gm_gen, 1);   // (the table's sink ranges: DM_VK_RAW_GMEM_SINK)
    gm_lz_scan(L);
    int got = gm_lz_place(L, live, 1); g_lz_pend |= L->want;
    static int nl; if (nl++ < 4) LOG("[vk] raw global memory: memory pool %#lx+%#zx placed in chunks of %u MiB as they are used: %d of %u now (DM_VK_RAW_GMEM_LAZY=0: whole)",
                                     (unsigned long)lo, size, GM_CHUNK >> 20, got, L->nch);
}
static void gm_lazy_drop(const void *pool) {   // gm_unplace, the pool's Finalize (its placed chunks are segments of the pool and given back with them)
    for (int i = 0; i < g_nlz; i++) if (g_lz[i].pool == pool) {
        if (g_gm_ahead.lo == g_lz[i].lo) g_gm_ahead.lo = g_gm_ahead.hi = 0;
        if (g_gm_pool_budget_key.owner == (uintptr_t)pool) gm_pool_budget_cancel();
        gm_prep_discard((uintptr_t)pool, g_lz[i].lo, g_lz[i].hi - g_lz[i].lo);
        free(g_lz[i].st); memmove(g_lz + i, g_lz + i + 1, (size_t)(--g_nlz - i) * sizeof *g_lz); atomic_fetch_add(&g_gm_gen, 1); return; }
}
// Start an idle preparation worker at the crossing, before the next
// submission. Only the speculative buffer is prepared. All actual pool
// changes still happen at the original boundary with the GPU drained.
// Caller holds g_gm_pl. Be conservative when a memory cap is in effect.
static void gm_lz_request(gm_lz *L) {
    if (L->merge) return;
    // A cross-piece binding can still use its normal copy path. Do not
    // allocate and drain on every crossing after a failed pool replacement.
    if (L->failed_ns && !gm_retry_merge(L->failed_ns, gm_now())) return;
    L->failed_ns = 0;
    gm_pool_budget_cancel();   // the crossing needs the single preparation slot first
    L->merge = 1; g_lz_cross++; g_lz_pend = 1;
    size_t n = L->hi - L->lo;
    if (!atomic_load(&g_prep_st) && gm_fits(g_gm_bytes, n, g_gm_cap))
        (void)gm_prep_merge((uintptr_t)L->pool, L->lo, n);
}
// the replay's thread, under g_bk, inside stage_set: a storage buffer [addr, addr + n) in no placed piece. → 1 when the chunks holding it were placed now (as one allocation)
static int gm_lazy_bind(uint64_t addr, size_t n) {
    if (!atomic_load(&g_lz_any)) return 0;
    if (pthread_mutex_trylock(&g_gm_pl)) { g_lz_busy++; return 0; }   // (lock order g_gm_pl before g_bk: a game thread placing a pool holds it and may wait for g_bk)
    gm_lz *L = gm_lz_of((uintptr_t)addr); int got = 0;
    if (L && addr + n <= L->hi) {
        uint32_t c0 = (uint32_t)((addr - L->lo) / GM_CHUNK), c1 = (uint32_t)((addr + n - 1 - L->lo) / GM_CHUNK); int ok = 1;
        for (uint32_t k = c0; k <= c1; k++) if (L->st[k] == LZ_PLACED || L->st[k] == LZ_REFUSED) ok = 0;
        if (!ok) gm_lz_request(L);   // part of it placed already (an allocation of its own) or refused: copied now, the pool made one allocation at the next tick
        else { for (uint32_t k = c0; k <= c1; k++) L->st[k] = LZ_WANT; L->want = 1;
               int r = gm_lz_run(L, c0, c1 + 1, 1, 0); got = r > 0 ? r : 0;   // this run alone now: the pool's other wanted chunks wait for the tick
               g_lz_pend = 1;   // (the tick looks at the pool's wanted chunks again)
               g_lz_bind += (uint64_t)got; }
    }
    pthread_mutex_unlock(&g_gm_pl);
    return got > 0;
}
// stage_set, the replay's thread under g_bk: a storage buffer [addr, addr + n) that a shader binding the raw pool table reads. Its first 4 KiB, and the first 4 KiB at each word
// in them pointing into a chunked pool, are read for such words; the chunk each lands in and the next (a record or an array may run on) are wanted and placed now, before the
// draw records its table. Each buffer is scanned again at most every 100 ms: in Kokiri Forest every binding scanned in every chunk cost the replay about 3-5 ms of CPU a frame
static void gm_lz_ptr_scan(uintptr_t addr, size_t n, int depth, gm_lz **hit, int *nhit) {   // g_gm_pl held
    const uint64_t *w = (const uint64_t *)(addr & ~(uintptr_t)7); size_t nw = (n < 4096 ? n : 4096) / 8; g_lz_ptr_scans++;
    for (size_t k = 0; k < nw; k++) {
        uint64_t v = w[k]; gm_lz *L = v >> 40 ? NULL : gm_lz_of((uintptr_t)v); if (!L) continue;
        g_lz_ptr_hits++; uint32_t c = (uint32_t)(((uintptr_t)v - L->lo) / GM_CHUNK); int got = 0;
        int newly_reached = !L->raw;
        if (newly_reached) {
            L->raw = 1; g_lz_raw_pools++; L->want = 1; g_lz_pend = 1;
            // Hint only. Immediate pointer chunks still go through
            // gm_lz_place. Probe the rest before the next 200 ms scan.
            if (L->hi-L->lo>=GM_POOL_BUDGET_MIN && gm_pool_budget_enabled() &&
                pool_budget_revisit(&g_gm_pool_budget_cycle,(unsigned)(L-g_lz),
                                    (unsigned)g_nlz,L->hi-L->lo,gm_now()))
                ++g_gm_pool_budget.revisits;
        }
        for (uint32_t x = c; x < L->nch && x <= c + 1; x++) if (L->st[x] == LZ_NO) { L->st[x] = LZ_WANT; L->want = 1; g_lz_ptr++; got = 1; g_lz_pend = 1; }
        // A newly addressed chunk in an old pool can start another
        // burst long after the first raw reference.
        if ((newly_reached || got) && !g_gm_ahead.active) gm_pool_ahead_watch(L);
        if (got) { int dup = 0; for (int i = 0; i < *nhit && !dup; i++) dup = hit[i] == L; if (!dup && *nhit < 8) hit[(*nhit)++] = L; }
        if (!depth) gm_lz_ptr_scan((uintptr_t)v, L->hi - (uintptr_t)v, 1, hit, nhit);
    }
}
static void gm_lazy_ptrs(uint64_t addr, size_t n) {
    if (!atomic_load(&g_lz_any) || !addr || !n || addr >> 40) return;
    static struct { uint64_t a, t; } memo[1024]; unsigned h = (unsigned)((addr >> 4) ^ (addr >> 14)) & 1023; uint64_t now = gm_now();
    if (memo[h].a == addr && now - memo[h].t < 100000000ull) return;
    if (pthread_mutex_trylock(&g_gm_pl)) { g_lz_busy++; return; }   // (lock order g_gm_pl before g_bk, as gm_lazy_bind)
    memo[h].a = addr; memo[h].t = now;
    gm_lz *hit[8]; int nhit = 0; gm_lz_ptr_scan((uintptr_t)addr, n, 0, hit, &nhit);
    for (int i = 0; i < nhit; i++) gm_lz_place(hit[i], 1, 0);   // a pending write over one keeps it wanted for the tick
    if (g_gm_ahead.lo) gm_pool_ahead_pump(now);
    g_lz_ptr_ns += gm_now() - now;   // the scans and their placements, on the replay's thread
    pthread_mutex_unlock(&g_gm_pl);
}
// A storage buffer across two placed pieces of a chunked pool can't be bound in place (two allocations), and it is copied as before: the game fills its dynamic pools a little
// further each frame, so the scan places neighbouring chunks at different times and buffers across them fell back to the per-draw copy and compare (Kokiri Forest: 26,420 such
// bindings in a run, 2.1 fps against 10.2 with whole pools). Such a pool is made one allocation at the next submission's start (gm_lz_merge), the whole pool: it is a pool the game
// writes all over in time. gm_inplace asks for it (the replay's thread, g_gm_mu not held)
static void gm_lazy_cross(uint64_t addr) {
    if (!atomic_load(&g_lz_any) || pthread_mutex_trylock(&g_gm_pl)) return;
    gm_lz *L = gm_lz_of((uintptr_t)addr); if (L) gm_lz_request(L);
    pthread_mutex_unlock(&g_gm_pl);
}
// Merge under g_bk and g_gm_pl at a submission boundary. With the GPU
// drained and a matching full AHB ready, copy once from the frozen pool.
// Other routes still give back each piece before placing the pool.
static const char *gm_prep_note(void) {   // the merge's log: its buffer made ahead (gm_prep_merge)
    static char b[256]; snprintf(b, sizeof b, "; its buffer made ahead in %.1f ms, the merge put off %.0f ms (merges given one %llu, made in the frame after waiting %llu, not made %llu)",
                                 g_prep_took_ns / 1e6, g_prep_off_ns / 1e6, (unsigned long long)g_prep_used, (unsigned long long)g_prep_late, (unsigned long long)g_prep_failed); return b; }
static void gm_lz_merge(gm_lz *L) {
    size_t size = L->hi - L->lo, add = 0;
    for (uint32_t k = 0; k < L->nch; k++) if (L->st[k] != LZ_PLACED) add += gm_lz_end(L, k) - (L->lo + (uintptr_t)k * GM_CHUNK);
    if (!gm_fits(g_gm_bytes, add, g_gm_cap)) {
        gm_prep_discard((uintptr_t)L->pool, L->lo, size);
        L->merge = 0; g_gm_capped++; return;
    }
    // Multiple crossings can otherwise evict the first pool's ready
    // buffer, or allocate a second one synchronously on the replay thread.
    int prep = atomic_load(&g_prep_st);
    if (prep && g_gm_mode == 2 && gm_prep_size(size, 0) &&
        !gm_same_pool(g_prep.key, (uintptr_t)L->pool, L->lo, size)) {
        gm_lz *owner = gm_lz_of(g_prep.key.lo);
        int live = owner && owner->merge && gm_same_pool(g_prep.key, (uintptr_t)owner->pool,
                                                         owner->lo, owner->hi - owner->lo);
        if (gm_queue_merge(prep, live, gm_now() - g_prep.asked, GM_PREP_WAIT_NS)) return;
    }
    if (gm_prep_merge((uintptr_t)L->pool, L->lo, size)) return;   // prepare before freezing or draining
    L->merge = 0;
    // A smaller pool may have claimed a refused chunk. Never replace
    // another owner's mapping or part of a segment. g_gm_pl excludes
    // placements between this check and the swap.
    int overlap = 0;
    pthread_mutex_lock(&g_gm_mu);
    for (int i = 0; i < g_ngm; ++i) {
        const gm_seg *s = &g_gm[i];
        if (s->lo >= L->hi) break;
        if (s->hi > L->lo && (s->pool != L->pool || s->lo < L->lo || s->hi > L->hi)) { overlap = 1; break; }
    }
    pthread_mutex_unlock(&g_gm_mu);
    if (overlap) {
        gm_prep_discard((uintptr_t)L->pool, L->lo, size);
        L->failed_ns = gm_now(); ++g_lz_overlap; return;
    }
    uint64_t t0 = gm_now();
    all_wait(); g_gm_waits++;   // the old pieces' last readers (in-place bindings, raw loads) and every pending write done
    uint64_t t1 = gm_now();
    nvn_dirty_open((const void *)L->lo, size);
    int frz = gm_frz_begin(L->lo, L->hi, 1);
    if (!frz) {
        // No safe snapshot. Leave the original mappings and owners intact.
        nvn_dirty_close();
        gm_prep_discard((uintptr_t)L->pool, L->lo, size);
        L->failed_ns = gm_now();
        LOG("[perf] pool_defer reason=freeze kib=%llu", (unsigned long long)(size >> 10));
        return;
    }
    static gm_seg *got; static int cap; int n = gm_seg_take(L->pool, L->lo, L->hi, &got, &cap), kept = 0;
    int ahb = n > 0;
    size_t old_bytes = 0;
    for (int k = 0; k < n; ++k) {
        if (!got[k].ahb) ahb = 0;
        old_bytes += got[k].hi - got[k].lo;
    }
    int direct = g_gm_mode == 2 && gm_on() && !vk_safe() && !g_mp_level &&
                 atomic_load(&g_prep_st) == GM_READY &&
                 gm_direct_ok(g_prep.key, (uintptr_t)L->pool, L->lo, size, g_gm_piece, frz, ahb);
    if (!direct) for (int k = 0; k < n; k++) kept += !gm_seg_giveback(&got[k]);
    uint64_t t2 = gm_now();
    gm_note fail = {0}, probe = {0}; int r = 0; memset(g_gp_ns, 0, sizeof g_gp_ns); g_gp_majflt = 0; g_fb_punch_ns = 0; uint64_t pre0 = g_prep_used;
    uint64_t kib0 = g_prep_kib, tails0 = g_prep_tails, ready0 = g_prep_tail_used;
    uint64_t paired0 = g_prep_paired;
    g_prep_copy_kib = g_prep_join_ns = 0;
    g_prep_copy_major = g_prep_copy_minor = g_gp_minflt = 0;
    g_prep_warm = g_prep_retries = 0;
    int keep_chunks = 0;
    if (direct) {
        // Keep the original read-only mappings alive until import and
        // MAP_FIXED succeed. Do not nest a second freeze over this one.
        gm_seg s;
        r = gm_place1_ahb(L->lo, size, &s, g_prep.key, frz);
        if (t_gn.what == 9) probe = t_gn;
        if (!r) { fail = t_gn; ++g_gm_failed; }
        int result = gm_direct_result(r, t_gn.what == 5);
        if (result == GM_KEEP_OLD) {
            // No map was replaced. Keep the same slots, last-read
            // stamps and chunk states. Undo only the freeze and take.
            if (mprotect((void *)L->lo, size, PROT_READ | PROT_WRITE))
                die("raw global memory: failed to thaw pool after AHB import failure");
            pthread_mutex_lock(&g_gm_mu);
            for (int k = 0; k < n; ++k) gm_seg_insert(&got[k]);
            g_gm_bytes += old_bytes;
            atomic_fetch_add(&g_gm_gen, 1);
            pthread_mutex_unlock(&g_gm_mu);
            keep_chunks = 1;
        } else {
            // New AHB or the importer's anonymous recovery mapping.
            for (int k = 0; k < n; ++k) gm_seg_retire(&got[k]);
            if (result == GM_USE_NEW) gm_seg_commit(&s, L->pool, size);
        }
    } else if (!kept) r = gm_swap(L->pool, L->lo, size, 0, 1, 1, 1, &fail, &probe);   // GPU idle and tracker open
    gm_prep_discard((uintptr_t)L->pool, L->lo, size);   // failed restore, import, or a late tail
    uint64_t t3 = gm_now();
    if (frz) gm_frz_end(L->lo, L->hi);
    nvn_dirty_close();
    uintptr_t done = L->lo + (uintptr_t)r * (uintptr_t)g_gm_piece; if (done > L->hi) done = L->hi;
    if (!keep_chunks) for (uint32_t k = 0; k < L->nch; k++) L->st[k] = gm_lz_end(L, k) <= done ? LZ_PLACED : LZ_REFUSED;
    if (t3 - t0 >= 4000000 || size > g_gm_piece) {
        LOG("[perf] pool_merge kib=%llu prep=%d drain_ms=%.3f restore_ms=%.3f place_ms=%.3f copy_ms=%.3f "
            "pieces=%d prep_kib=%llu tail_offered=%llu tail_used=%llu alloc_ms=%.3f "
            "copy_helper_kib=%llu copy_join_ms=%.3f copy_backoff=%d "
            "direct=%d bypass_kib=%llu warm_kib=%llu warm_retry=%u copy_minflt=%ld copy_majflt=%ld "
            "import_ms=%.3f map_ms=%.3f populate_ms=%.3f keep_chunks=%d tail_paired=%d",
            (unsigned long long)(size >> 10), g_prep_used != pre0, (t1-t0)*1e-6,
            (t2-t1)*1e-6, (t3-t2)*1e-6, g_gp_ns[1]*1e-6, r,
            (unsigned long long)(g_prep_kib-kib0), (unsigned long long)(g_prep_tails-tails0),
            (unsigned long long)(g_prep_tail_used-ready0), g_gp_ns[0]*1e-6,
            (unsigned long long)g_prep_copy_kib, g_prep_join_ns*1e-6, g_prep_backoff,
            direct, (unsigned long long)(direct && r ? old_bytes >> 10 : 0),
            (unsigned long long)(g_prep_warm >> 10), g_prep_retries, g_gp_minflt, g_gp_majflt,
            g_gp_ns[2]*1e-6, g_gp_ns[3]*1e-6, g_gp_ns[4]*1e-6, keep_chunks, g_prep_paired!=paired0);
    }
    g_lz_merges++; g_lz_merge_ns += gm_now() - t0; g_lz_merge_bytes += size;
    if (keep_chunks) {
        L->failed_ns = gm_now();
        LOG("[perf] pool_defer reason=import step=%d result=%d keep_chunks=1", fail.what, (int)fail.r);
        return;
    }
    if (kept) LOG("[RED] [vk] raw global memory: merging pool %#lx+%#zx: %d pieces could not be given back, so its chunks are left as they are", (unsigned long)L->lo, size, kept);
    if (fail.what) gm_note_log(&fail);
    if (probe.what) gm_note_log(&probe);
    static int nl; if (nl++ < 8) LOG("[vk] raw global memory: chunked pool %#lx+%#zx made one allocation (a binding crossed two of its %d pieces), %.1f ms (the GPU waited for %.1f, the pieces given back %.1f, placed whole %.1f: "
                                     "made %.1f, copied in %.1f with %ld major faults, imported %.1f, mapped %.1f, populated %.1f, the pool file's blocks punched %.1f)%s",
                                     (unsigned long)L->lo, size, n, (gm_now() - t0) / 1e6, (t1 - t0) / 1e6, (t2 - t1) / 1e6, (t3 - t2) / 1e6,
                                     g_gp_ns[0] / 1e6, g_gp_ns[1] / 1e6, g_gp_majflt, g_gp_ns[2] / 1e6, g_gp_ns[3] / 1e6, g_gp_ns[4] / 1e6, g_fb_punch_ns / 1e6,
                                     g_prep_used != pre0 ? gm_prep_note() : "");
}
// Probe a bounded subset between scans. Only request a spare AHB for an
// already-touched, unplaced run. No placement or wait here. At the normal
// deadline re-scan everything, even after a hit, and require the same run.
static void gm_pool_budget_predict(uint64_t now, uint64_t last) {
    pool_budget_cycle *cycle = &g_gm_pool_budget_cycle;
    if (g_gm_mode != 2 || g_gm_pool_budget_key.owner || !cycle->left || now < cycle->next ||
        !pool_budget_due(cycle, now, last, atomic_load(&g_sp_avail), g_mp_level, atomic_load(&g_prep_st)) ||
        !scene_high_end(ram_level(), ram_total_bytes()) || !gm_prep_on()) return;
    cycle->next = now + 200000;   // at most one lookahead slice per 200 us
    for (unsigned j = 0; j < GM_POOL_BUDGET_VISITS; ++j) {
        unsigned idx = pool_budget_next(cycle, (unsigned)g_nlz);
        if (idx >= (unsigned)g_nlz) break;
        gm_lz *L = &g_lz[idx];
        if (L->merge || L->want || L->hi-L->lo < GM_POOL_BUDGET_MIN ||
            !(gm_lz_written() || (L->raw && gm_lz_reached()))) continue;
        ++g_gm_pool_budget.tried;
        unsigned probes = 0;
        uint32_t first = L->nch, end = 0;
        uint64_t generation=atomic_load(&g_gm_gen);
        unsigned resume=pool_probe_resume(cycle,idx,(uintptr_t)L->pool,L->lo,L->hi,generation,&first);
        if (resume) ++g_gm_reserve.resumed;
        for (uint32_t k = resume; k < L->nch; ++k) {
            int touched = 0;
            if (L->st[k] == LZ_NO) {
                if (probes == GM_POOL_BUDGET_PROBES || gm_now()-now >= 300000) {
                    if (k && first!=L->nch && k-first<128 && gm_reserve_limit()>GM_POOL_BUDGET_MAX)
                        pool_probe_pause(cycle,idx,(uintptr_t)L->pool,L->lo,L->hi,generation,k,first);
                    break;
                }
                ++probes; ++g_gm_pool_budget.probes;
                touched = gm_lz_touched(L->lo + (uintptr_t)k * GM_CHUNK, gm_lz_end(L,k));
            }
            if (touched) {
                if (first == L->nch) first = k;
                if (k+1 == L->nch) end = k+1;
            } else if (first != L->nch) {
                end = k;
                if ((size_t)(end-first) * GM_CHUNK >= GM_POOL_BUDGET_MIN) break;
                first = L->nch; end = 0;
            }
        }
        if (end > first) {
            uintptr_t a = L->lo + (uintptr_t)first * GM_CHUNK;
            size_t n = gm_lz_end(L,end-1) - a;
            int wide=n>GM_POOL_BUDGET_MAX && n<=g_gm_piece && n<=gm_reserve_limit();
            if ((wide || pool_budget_candidate(n, g_gm_piece)) && gm_prep_size(n, 0) == n) {
                gm_prep_key key = {(uintptr_t)L->pool, a, n, 0, n};
                if (gm_prep_start(key)) {
                    g_gm_pool_budget_key = key;
                    ++g_gm_pool_budget.offered;
                    cycle->left = 0;
                }
            }
        }
        if (probes || cycle->resume || gm_now()-now >= 300000) break;
    }
}
// mtl_sub_begin, under g_bk. All required writes remain visible by
// the original boundary. Retrying a busy range after independent work
// lets a pending write retire without an immediate all_wait().
static void gm_lazy_tick(void) {
    if (!atomic_load(&g_lz_any)) {
        if (atomic_load(&g_gm_held) && !pthread_mutex_trylock(&g_gm_pl)) {
            gm_reserve_trim(gm_now());
            pthread_mutex_unlock(&g_gm_pl);
        }
        return;
    }
    static uint64_t last;
    uint64_t now = gm_now();
    int scan = now - last > GM_POOL_BUDGET_PERIOD_NS;
    if (pthread_mutex_trylock(&g_gm_pl)) { g_lz_busy++; return; }
    if (scan || g_mp_level) gm_reserve_trim(now);
    int budget = gm_pool_budget_enabled();
    if (g_gm_pool_budget_key.owner && (g_mp_level || (g_gm_ahead.active &&
        (atomic_load(&g_reload_pressure) || atomic_load(&g_sp_avail)<2304)))) gm_pool_budget_cancel();
    if (!scan && g_gm_ahead.lo) gm_pool_ahead_pump(now);
    if (!scan && !g_lz_pend) {
        if (budget) gm_pool_budget_predict(now, last);
        pthread_mutex_unlock(&g_gm_pl);
        return;
    }
    ++g_gm_pool_budget.ticks;
    int wr = scan && gm_lz_written();
    int pend = 0, retry = 0, merged = 0;
    uint64_t scans = g_lz_scan_ns, merges = g_lz_merge_ns, waits = g_gm_waits;
    uint64_t place = 0, alloc = 0, copy = 0, peak = 0, placed = 0;
    uint64_t cold0=g_prep_cold_kib;
    uint64_t ahead0=g_gm_ahead.used_kib;
    int visited = 0;   // the first pool of a tick always runs (1.9.11 tick budget)
    for (int pass = 0; pass == 0 || (pass == 1 && retry); ++pass) {
        for (int i = 0; i < g_nlz; i++) {
            gm_lz *L = &g_lz[i];
            if (pass && !L->retry) continue;
            if (!pass && L->merge) {
                // A crossing already works via its copy path. Do not stack
                // optional drains after an expensive placement on this tick.
                if (budget && pool_budget_defer_merge(merged || place >= 1000000, L->want, &L->merge_since, now)) {
                    ++g_gm_pool_budget.delayed; pend = 1; continue;
                }
                uint64_t before = g_lz_merges;
                gm_lz_merge(L);
                merged |= before != g_lz_merges;
                pend |= L->merge || L->want;
                continue;
            }
            if (!pass && (wr || (scan && L->raw))) gm_lz_scan(L);
            if (!L->want) continue;
            if (!pass && visited && gm_pool_tick_budget_on() &&
                pool_budget_defer_place(gm_now() - now, &L->place_since, gm_now())) {
                // This tick has spent its budget (1.9.11, pool_budget.h):
                // the rest of the pools wait for the next tick, inside
                // the 16 ms slack, instead of one 93 ms transition tick.
                // visited counts only pools that placed, so the first
                // wanted pool of a tick always runs (1.9.12).
                ++g_gm_pool_budget.delayed; pend = 1; continue;
            }
            visited = 1;
            uint64_t start = gm_now(), a0 = g_gp_ns[0], c0 = g_gp_ns[1], w0 = g_gm_waits;
            // Retain original cap allocation order when a cap is set.
            int wait = pass || !budget || g_gm_cap;
            int got = gm_lz_place_at(L, 1, wait, now);
            uint64_t cost = gm_now()-start;
            place += cost; if (cost > peak) peak = cost;
            alloc += g_gp_ns[0]-a0; copy += g_gp_ns[1]-c0; placed += (unsigned)got;
            if (!wait && L->want) { L->retry = 1; ++retry; ++g_gm_pool_budget.retry; }
            else {
                if (pass && got > 0 && w0 == g_gm_waits) ++g_gm_pool_budget.spared;
                L->retry = 0; pend |= L->want;
            }
        }
    }
    g_lz_pend = pend;
    if (scan) {
        gm_pool_budget_cancel();
        g_gm_ahead.last_scan = now;
        g_gm_ahead.lo = g_gm_ahead.hi = 0;
        last = now;
        pool_budget_restart(&g_gm_pool_budget_cycle, (unsigned)g_nlz, now);
    }
    uint64_t work = gm_now() - now;
    if (work > g_gm_pool_budget.peak) g_gm_pool_budget.peak = work;
    if (work >= 4000000) {
        LOG("[perf] pool_tick total_ms=%.3f scan_ms=%.3f merge_ms=%.3f pending=%d",
            work*1e-6, (g_lz_scan_ns-scans)*1e-6, (g_lz_merge_ns-merges)*1e-6, pend);
        LOG("[perf] pool_work frame=%llu chunks=%llu place_ms=%.3f peak_pool_ms=%.3f alloc_ms=%.3f "
            "copy_ms=%.3f retry=%d drains=%llu cold_helper_kib=%llu ahead_kib=%llu",
            (unsigned long long)atomic_load(&g_cur_frame), (unsigned long long)placed,
            place*1e-6, peak*1e-6, alloc*1e-6, copy*1e-6, retry, (unsigned long long)(g_gm_waits-waits),
            (unsigned long long)(g_prep_cold_kib-cold0),(unsigned long long)(g_gm_ahead.used_kib-ahead0));
    }
    pthread_mutex_unlock(&g_gm_pl);
}
static void gm_lazy_stat(void) {
    LOG("[vk] arena blocks kept by the chunks: %llu, %.1f MiB (gfx_vk_draw.inc ar_new)", (unsigned long long)g_ar_blocks, g_ar_bytes / 1048576.0);
    if (!g_lz_pools) return;
    uint64_t placed = 0, all = 0; pthread_mutex_lock(&g_gm_pl);
    LOG("[perf] pool_ahead probes=%llu offered=%llu used_kib=%llu late=%llu",
        (unsigned long long)g_gm_ahead.probes,(unsigned long long)g_gm_ahead.offered,
        (unsigned long long)g_gm_ahead.used_kib,(unsigned long long)g_gm_ahead.late);
    LOG("[perf] pool_reuse stored=%u taken=%u trimmed=%u held_kib=%llu reused_kib=%llu resumed_probes=%u raw_revisits=%llu paired=%llu",
        g_gm_reserve.stores,g_gm_reserve.takes,g_gm_reserve.trims,
        (unsigned long long)(g_gm_reserve.bytes>>10),(unsigned long long)(g_gm_reserve.reused_bytes>>10),
        g_gm_reserve.resumed,(unsigned long long)g_gm_pool_budget.revisits,(unsigned long long)g_prep_paired);
    for (int i = 0; i < g_nlz; i++) for (uint32_t k = 0; k < g_lz[i].nch; k++) { uint64_t len = gm_lz_end(&g_lz[i], k) - (g_lz[i].lo + (uintptr_t)k * GM_CHUNK); all += len; if (g_lz[i].st[k] == LZ_PLACED) placed += len; }
    LOG("[perf] pool_budget ticks=%llu tried=%llu probes=%llu offered=%llu used=%llu missed=%llu "
        "retries=%llu spared=%llu merge_deferred=%llu place_slices=%llu peak_ms=%.3f",
        (unsigned long long)g_gm_pool_budget.ticks, (unsigned long long)g_gm_pool_budget.tried, (unsigned long long)g_gm_pool_budget.probes,
        (unsigned long long)g_gm_pool_budget.offered, (unsigned long long)g_gm_pool_budget.used, (unsigned long long)g_gm_pool_budget.missed,
        (unsigned long long)g_gm_pool_budget.retry, (unsigned long long)g_gm_pool_budget.spared, (unsigned long long)g_gm_pool_budget.delayed,
        (unsigned long long)g_gm_pool_budget.place_slices, g_gm_pool_budget.peak*1e-6);
    int n = g_nlz; pthread_mutex_unlock(&g_gm_pl);
    LOG("[vk] raw global memory in chunks: %d pools of %.1f MiB, %.1f MiB of them placed; chunks placed for a binding %llu, wanted for pointers %llu (%llu buffers scanned in %.0f ms with the placements they made, %llu words pointing into chunked pools, %llu pools reached), wanted for written pages %llu, kept back by a pending write %llu, "
        "refused %llu (%llu runs over another pool's placed piece), pools merged for a binding across two pieces %llu (%.1f MiB, %.0f ms), bindings across a placed chunk %llu, placements put off (lock busy) %llu; %llu scans (%.2f ms in all); writes that waited for a swap %llu, host writes %llu, faults run again after their swap ended %llu; raw stores into chunks not placed "
        "(DM_VK_RAW_GMEM_SINK) %llu (cumulative; gfx_vk_gmem_lazy.inc)",
        n, all / 1048576.0, placed / 1048576.0, (unsigned long long)g_lz_bind, (unsigned long long)g_lz_ptr, (unsigned long long)g_lz_ptr_scans, g_lz_ptr_ns / 1e6, (unsigned long long)g_lz_ptr_hits, (unsigned long long)g_lz_raw_pools, (unsigned long long)g_lz_res, (unsigned long long)g_lz_waited, (unsigned long long)g_lz_refused, (unsigned long long)g_lz_overlap,
        (unsigned long long)g_lz_merges, g_lz_merge_bytes / 1048576.0, g_lz_merge_ns / 1e6, (unsigned long long)g_lz_cross, (unsigned long long)g_lz_busy, (unsigned long long)g_lz_scans, g_lz_scan_ns / 1e6,
        (unsigned long long)atomic_load(&g_frz.waits), (unsigned long long)atomic_load(&g_frz.preps), (unsigned long long)atomic_load(&g_frz.late), (unsigned long long)atomic_load(&g_sink_hits));
}

// ---- DM_VK_RAW_GMEM_SINK=1 (env.txt; a diagnostic): raw stores into chunks not placed, counted ----
// A raw store to an address missing from the table goes nowhere and leaves no trace. With the switch, each chunk not placed gets a table entry onto one zeroed 2 MiB sink buffer,
// so such a store sets that entry's bit in its write log, which gm_chunk_done reads: the stores a chunked pool would lose are counted and the first chunks named. Raw loads
// from those chunks then read the sink (zero unless such a store wrote it) instead of 0
static int gm_sink_on(void) { static int v = -1; if (v < 0) { const char *e = getenv("DM_VK_RAW_GMEM_SINK"); v = e && *e == '1'; if (v) LOG("[vk] DM_VK_RAW_GMEM_SINK=1: chunks not placed are in the raw pool table, onto a sink, so raw stores into them are counted"); } return v; }
static VkBuffer g_sink_b; static VkDeviceMemory g_sink_m; static uint64_t g_sink_gpu;   // (g_sink_hits: gfx_vk_gmem.inc)
static int gm_sink_make(void) {
    if (g_sink_gpu) return 1;
    VkBufferCreateInfo bc = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = GM_CHUNK, .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT_KHR};
    if (vkCreateBuffer(g_vk.dev, &bc, NULL, &g_sink_b) != VK_SUCCESS) return 0;
    VkMemoryRequirements mr; vkGetBufferMemoryRequirements(g_vk.dev, g_sink_b, &mr);
    uint32_t mt = vkb_mem_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkMemoryAllocateFlagsInfo fi = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, .flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT_KHR};
    VkMemoryAllocateInfo ma = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &fi, .allocationSize = mr.size, .memoryTypeIndex = mt};
    void *p = NULL;
    if (mt == UINT32_MAX || vkAllocateMemory(g_vk.dev, &ma, NULL, &g_sink_m) != VK_SUCCESS) { vkDestroyBuffer(g_vk.dev, g_sink_b, NULL); g_sink_b = VK_NULL_HANDLE; return 0; }
    vkBindBufferMemory(g_vk.dev, g_sink_b, g_sink_m, 0);
    if (vkMapMemory(g_vk.dev, g_sink_m, 0, VK_WHOLE_SIZE, 0, &p) == VK_SUCCESS) { memset(p, 0, (size_t)mr.size); vkUnmapMemory(g_vk.dev, g_sink_m); }
    VkBufferDeviceAddressInfoKHR ai = {.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO_KHR, .buffer = g_sink_b}; g_sink_gpu = g_gm_bda(g_vk.dev, &ai);
    if (g_gm_np && g_sink_gpu) { pthread_mutex_lock(&g_gm_mu); gm_np_write(0, g_sink_b, GM_CHUNK); pthread_mutex_unlock(&g_gm_mu); }   // slot 0 (gfx_vk_gmem_noptr.inc)
    return g_sink_gpu != 0;
}
// gm_table: the chunks not placed as ranges onto the sink, appended to *seg from n on (grown as needed). → the new count. Skipped when the placement lock is busy (the next build has them)
static int gm_sink_ranges(uint64_t (**seg)[3], int *cap, int n) {
    if (!gm_sink_on() || !atomic_load(&g_lz_any) || !gm_sink_make() || pthread_mutex_trylock(&g_gm_pl)) return n;
    for (int i = 0; i < g_nlz; i++) for (uint32_t k = 0; k < g_lz[i].nch; k++) {
        if (g_lz[i].st[k] == LZ_PLACED) continue;
        if (n == *cap) { *cap = *cap ? 2 * *cap : 1024; *seg = realloc(*seg, (size_t)*cap * sizeof **seg); if (!*seg) die("raw global memory: the table's ranges"); }
        uint64_t a = g_lz[i].lo + (uint64_t)k * GM_CHUNK; (*seg)[n][0] = a; (*seg)[n][1] = gm_lz_end(&g_lz[i], k); (*seg)[n++][2] = (g_gm_np ? 0 : g_sink_gpu) - a; }
    pthread_mutex_unlock(&g_gm_pl);
    return n;
}
static int gm_sink_is(const uint64_t e[3]) { return g_sink_gpu && e[0] + e[2] == (g_gm_np ? 0 : g_sink_gpu); }
