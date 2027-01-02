// The GPU clock floor's rules (gfx_vk_floor.inc; DM_VK_GPU_FLOOR, the launcher's Keep the GPU clock up), apart from the kernel: which KGSL contexts are the Vulkan device's,
// the level each is sent, and when nothing is sent at all. The kernel lets a file descriptor constrain only the contexts it owns (kgsl_context_get_owner), so the device's
// contexts are the ones this process's /dev/kgsl-3d0 descriptors own after vkCreateDevice and did not own before it (the front end's and any other library's stay as they
// are). Ownership is asked with the same call and KGSL_CONSTRAINT_NONE, which changes nothing on a context without a constraint. A GPU whose clock the kernel decides (host
// DCVS: the Galaxy S25 Edge's Adreno 830) takes only the highest clock (KGSL_CONSTRAINT_PWR_MAX) and answers EINVAL to a scaled level; one whose GMU decides it (the Galaxy
// Z Fold 8's 840) takes a level in % of the highest clock too. The call is the caller's function, so dm/tools/tests/test_gpu_floor.py drives these rules with a stand-in for
// Qualcomm's kernel driver.
#pragma once
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { GF_CONSTRAINT_NONE = 0, GF_CONSTRAINT_PWRLEVEL = 1, GF_LEVEL_MAX = 1, GF_PROBE = 50, GF_FDS = 4, GF_IDS = 1024, GF_CTX = 8 };

// One KGSL_PROP_PWR_CONSTRAINT on descriptor fd for context id: 0, or -errno
typedef int (*gf_set_fn)(int fd, unsigned id, unsigned type, unsigned level);

typedef struct { uint8_t bit[GF_IDS / 8]; } gf_ids;
typedef struct {
    int pct;                                   // 0 off, 100 the highest clock, 2-99 a floor at that share of it (where the GMU takes it)
    int host;                                  // the kernel took no scaled level: the highest clock is sent instead
    int nwas, wasfd[GF_FDS]; gf_ids was[GF_FDS];   // the descriptors before vkCreateDevice, and the contexts each owned then
    int n; struct { int fd; unsigned id; } ctx[GF_CTX];   // the device's contexts
    uint64_t sent, refused; int last;          // calls taken and refused, the last refusal's -errno
} gf_state;

// DM_VK_GPU_FLOOR's value: 0 (unset, empty, not a number, 0 or less) to 100
static int gf_pct(const char *v) {
    if (!v || !*v) return 0;
    char *end; long p = strtol(v, &end, 10); if (end == v) return 0;
    return p < 0 ? 0 : p > 100 ? 100 : (int)p;
}

// The level a context is sent: KGSL_CONSTRAINT_PWR_MAX for 100 or where only that is taken, else the share (at least 2: 1 would read as the maximum, 0 as the minimum)
static unsigned gf_level(int pct, int host) { return pct >= 100 || host ? GF_LEVEL_MAX : (unsigned)(pct < 2 ? 2 : pct); }

// The thermal guard (DM_VK_GPU_FLOOR_THERMAL=<state>, off unless set): while Android's thermal state
// (dm_thermal_now: 0 nominal, 1 fair, 2 serious, 3 critical, -1 unknown) is at or past the state, the floor is
// cleared whatever the setting, the menu or AutoTDP says, and it comes back only once the state has stayed
// below it for GF_THERMAL_COOL presents in a row, so a state hovering at the line does not flap the
// constraint. An unknown state never clears it: the guard acts on a reading, not on the absence of one. The
// floor's own log line already names the heat as its cost; this is the automatic return for a long session
// that heats up past where the player chose it (the 2027-01-02 log stayed at thermal_status=0 with the floor
// off, so the guard is for the runs that turn it on).
enum { GF_THERMAL_COOL = 600 };   // presents below the line before the floor returns (about 15 s at 40 fps)
typedef struct { int at; int held; unsigned cool; uint64_t clears, restores; } gf_thermal;
// DM_VK_GPU_FLOOR_THERMAL's value: 0 (unset, empty, not a number, 0 or less: no guard) to 3
static int gf_thermal_at(const char *v) {
    if (!v || !*v) return 0;
    char *end; long s = strtol(v, &end, 10); if (end == v || *end) return 0;
    return s < 1 ? 0 : s > 3 ? 3 : (int)s;
}
// One present's reading -> the floor may be on (1) or is held off by the guard (0)
static int gf_thermal_allow(gf_thermal *t, int state) {
    if (!t->at) return 1;
    if (state >= t->at) {
        if (!t->held) { t->held = 1; t->clears++; }
        t->cool = 0;
        return 0;
    }
    if (!t->held) return 1;
    if (state >= 0 && ++t->cool >= GF_THERMAL_COOL) {   // below the line (the branch above took at-or-past)
        t->held = 0; t->cool = 0; t->restores++;
        return 1;
    }
    return 0;   // an unknown reading neither cools nor resets: the floor stays held
}

// The dynamic gate (DM_VK_GPU_CLOCK_DYN=1, off by default; gfx_vk_floor.inc): the floor and the turbo
// above, where the player has already turned them on, apply only while the frame is actually GPU-bound,
// instead of for the whole session. Each frame feeds its GPU time at the top clock, its raw GPU time and
// its time on screen, each as a share of the frame budget (the chosen rate's hold), the clock's share of
// its top (0: not known), and whether variable resolution sits below its ceiling or at it. A rolling
// 30-frame window's 90th percentiles judge: the gate opens after GF_DYN_RUN windows in a row where the
// top-clock GPU share is at least 0.90, or shown is at least 1.05 with raw GPU at least 0.75 while the
// governor holds the clock at or under 0.92 of its top, or resolution is below its ceiling with the
// top-clock share at least 0.70 (the clock then helps it climb back); it closes after GF_DYN_RUN windows
// where the top-clock share is at most 0.55 and resolution is back at its ceiling, or at most 0.35
// whatever the resolution. An open gate holds at least GF_DYN_HOLD_NS and a closed one GF_DYN_OFF_NS, so
// a scene on the line does not flap the constraint. The gate alone never turns anything on: with the
// floor and the turbo both off it has nothing to gate, and AutoTDP, which holds the clocks itself,
// ignores it (gfx_vk_floor.inc). Heat still wins: the thermal guard above forces it closed
// (gf_dyn_force_off) at serious or the player's own earlier line.
//
// 1.9.19: the 1.9.18 log opened the gate once and never closed it, with the floor and turbo both off, so
// nothing was ever applied and the log read as if something had. The close also could not fire: it asked
// shown at most 1.00 at the 90th percentile, but shown is quantised to refreshes -- at a 40 cap's
// three-refresh hold, more than a tenth of frames slipping one refresh puts the p90 at 1.08 or more even
// in a light scene (that log's light window: p_top 0.06, p_shown 1.08), and resolution below its ceiling
// blocked the close on its own while opening the gate with no GPU load at all. Shown no longer gates the
// close (a low top-clock share already says the GPU is not what slips), below-ceiling opening needs GPU
// load beside it, and deep ease closes below the ceiling too. Whether anything is actually applied --
// gate open with an actuator on -- is counted apart from the gate's own opens (gfx_vk_floor.inc).
enum { GF_DYN_WIN = 30, GF_DYN_RUN = 3 };
#define GF_DYN_HOLD_NS 5000000000ull   // an open gate holds at least this long
#define GF_DYN_OFF_NS 1000000000ull    // a closed gate stays closed at least this long
typedef struct {
    float top[GF_DYN_WIN], raw[GF_DYN_WIN], shown[GF_DYN_WIN], clock[GF_DYN_WIN];
    int n, at;                 // samples held, and the ring's next slot
    int on, on_run, off_run;   // the gate, and the judging windows in a row each way
    uint64_t since_ns;         // when the gate last opened
    uint64_t off_since_ns; int off_known;   // when it last closed (never: the first opening waits for nothing)
    uint64_t opens, closes;
    float p_top, p_raw, p_shown, p_clock;   // the last window judged, for the log
} gf_dyn;
// DM_VK_GPU_CLOCK_DYN's value: on only for a plain 1
static int gf_dyn_enabled(const char *v) { return v && v[0] == '1' && !v[1]; }
static float gf_dyn_clamp(double x) { return x < 0 ? 0.0f : x > 4 ? 4.0f : (float)x; }
static float gf_dyn_p90(const float *v, int n) {
    float s[GF_DYN_WIN];
    for (int i = 0; i < n; i++) s[i] = v[i];
    for (int i = 1; i < n; i++) { float x = s[i]; int j = i - 1; while (j >= 0 && s[j] > x) { s[j + 1] = s[j]; j--; } s[j + 1] = x; }
    return s[(9 * n + 9) / 10 - 1];   // the 90th percentile, the dyn_rows.h way
}
// One frame -> the gate (1: the floor/turbo may apply). A load's frame (shown far past the budget) and a
// frame with no GPU time yet say nothing about the load and are left out of the window.
static int gf_dyn_frame(gf_dyn *d, double top, double raw, double shown, double clock,
                        int below_ceiling, int at_ceiling, uint64_t now_ns) {
    if (!(shown > 0) || shown > 4 || raw < 0 || top < 0) return d->on;
    d->top[d->at] = gf_dyn_clamp(top);
    d->raw[d->at] = gf_dyn_clamp(raw);
    d->shown[d->at] = gf_dyn_clamp(shown);
    d->clock[d->at] = gf_dyn_clamp(clock);
    d->at = (d->at + 1) % GF_DYN_WIN;
    if (d->n < GF_DYN_WIN) { d->n++; if (d->n < GF_DYN_WIN) return d->on; }
    d->p_top = gf_dyn_p90(d->top, d->n);
    d->p_raw = gf_dyn_p90(d->raw, d->n);
    d->p_shown = gf_dyn_p90(d->shown, d->n);
    d->p_clock = gf_dyn_p90(d->clock, d->n);
    if (!d->on) {
        int want = d->p_top >= 0.90f ||
                   (d->p_shown >= 1.05f && d->p_raw >= 0.75f && d->p_clock > 0 && d->p_clock <= 0.92f) ||
                   (below_ceiling && d->p_top >= 0.70f);
        d->on_run = want ? d->on_run + 1 : 0;
        if (d->on_run >= GF_DYN_RUN && (!d->off_known || now_ns - d->off_since_ns >= GF_DYN_OFF_NS)) {
            d->on = 1; d->on_run = 0; d->off_run = 0; d->since_ns = now_ns; d->opens++;
        }
    } else {
        int done = (d->p_top <= 0.55f && at_ceiling) || d->p_top <= 0.35f;
        d->off_run = done ? d->off_run + 1 : 0;
        if (d->off_run >= GF_DYN_RUN && now_ns - d->since_ns >= GF_DYN_HOLD_NS) {
            d->on = 0; d->off_run = 0; d->on_run = 0;
            d->off_since_ns = now_ns; d->off_known = 1; d->closes++;
        }
    }
    return d->on;
}
// The thermal guard's force: the gate closes at once, whatever the window says, and the closed minimum
// runs from there, so the clock returns only on fresh load evidence after the heat has cleared.
static void gf_dyn_force_off(gf_dyn *d, uint64_t now_ns) {
    if (d->on) { d->on = 0; d->closes++; }
    d->on_run = 0; d->off_run = 0;
    d->off_since_ns = now_ns; d->off_known = 1;
}

static int gf_has(const gf_ids *s, unsigned id) { return s->bit[id / 8] >> (id % 8) & 1; }

// The contexts descriptor fd owns
static void gf_owned(gf_set_fn set, int fd, gf_ids *own) {
    memset(own, 0, sizeof *own);
    for (unsigned id = 1; id < GF_IDS; id++) if (!set(fd, id, GF_CONSTRAINT_NONE, 0)) own->bit[id / 8] |= (uint8_t)(1u << (id % 8));
}

// Before vkCreateDevice: the process's KGSL descriptors (fd[0..nfd)) and what they own. Off (pct 0): nothing is asked
static void gf_before(gf_state *s, gf_set_fn set, const int *fd, int nfd) {
    s->nwas = 0; s->n = 0; if (!s->pct) return;
    for (int i = 0; i < nfd && i < GF_FDS; i++) { s->wasfd[s->nwas] = fd[i]; gf_owned(set, fd[i], &s->was[s->nwas]); s->nwas++; }
}

// The floor sent to every context of the device's: 0, or the last refusal's -errno
static int gf_apply(gf_state *s, gf_set_fn set) {
    int bad = 0; unsigned lv = gf_level(s->pct, s->host);
    for (int k = 0; k < s->n; k++) { int r = set(s->ctx[k].fd, s->ctx[k].id, GF_CONSTRAINT_PWRLEVEL, lv); if (r) { bad = r; s->refused++; } else s->sent++; }
    if (bad) s->last = bad;
    return bad;
}

// Every context of the device's freed of the floor (KGSL_CONSTRAINT_NONE): AutoTDP turning it off (autotdp.c, gfx_vk_floor.inc vk_gpu_floor_auto)
static void gf_clear(gf_state *s, gf_set_fn set) { for (int k = 0; k < s->n; k++) set(s->ctx[k].fd, s->ctx[k].id, GF_CONSTRAINT_NONE, 0); }

// After vkCreateDevice: the contexts the descriptors own now and did not before, the level form the kernel takes (a scaled level on the first, then cleared), and the floor
// sent. → the device's contexts found (0: none, nothing sent); s->last says whether the kernel took it. Off: nothing is asked
static int gf_after(gf_state *s, gf_set_fn set, const int *fd, int nfd) {
    s->n = 0; s->host = 0; s->last = 0; if (!s->pct) return 0;
    for (int i = 0; i < nfd && i < GF_FDS; i++) {
        gf_ids now, *was = NULL; gf_owned(set, fd[i], &now);
        for (int j = 0; j < s->nwas; j++) if (s->wasfd[j] == fd[i]) was = &s->was[j];
        for (unsigned id = 1; id < GF_IDS && s->n < GF_CTX; id++)
            if (gf_has(&now, id) && !(was && gf_has(was, id))) { s->ctx[s->n].fd = fd[i]; s->ctx[s->n].id = id; s->n++; }
    }
    if (!s->n) return 0;
    s->host = set(s->ctx[0].fd, s->ctx[0].id, GF_CONSTRAINT_PWRLEVEL, GF_PROBE) == -EINVAL;
    set(s->ctx[0].fd, s->ctx[0].id, GF_CONSTRAINT_NONE, 0);
    gf_apply(s, set);
    return s->n;
}
