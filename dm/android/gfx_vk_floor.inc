// ---------------- The GPU clock floor: DM_VK_GPU_FLOOR, the launcher's Keep the GPU clock up (a game setting, off by default) ----------------
// DM_VK_GPU_FLOOR=<pct> (0 or unset = off: no call at all): the device's own KGSL contexts get a power constraint, 100 (the launcher's) the highest clock, 2-99 a floor at that
// share of it where the GMU decides the clock (the highest clock elsewhere). Why: the Adreno's governor sizes the clock to the GPU's busy share, and a replay that keeps the
// GPU waiting for the CPU between chunks never shows it busy enough: Ocarina of Time's Kokiri Forest ran at 460-600 MHz of 1,300 on a Galaxy Z Fold 8 (21 fps), and at 26-29.5
// fps over 15 minutes with the floor, the battery 1 °C warmer against 1.2 °C cooler without it; a Galaxy S25 Edge gained nothing (its governor already ramps there) and ran
// 0.6 °C warmer. So it is a setting per game, never a default. The rules (which contexts, which level) are gpu_floor.h's; this file is the kernel's side: the
// process's /dev/kgsl-3d* descriptors (the driver's own, found in /proc/self/fd) and the ioctl. The rule reaches the GMU only while the context is registered with it (after
// its first submission, again after the GPU slept), so it is sent again every 30 presents. Written after BananaNative's vka_dev.c (MIT, Banana Native contributors), which does
// this through VK_QCOM_queue_perf_hint or this ioctl; neither the S25 Edge's nor the Fold 8's driver lists the extension. No root: the constraint is the process's own contexts'.
#include <dirent.h>
#include <sys/ioctl.h>
#include "gpu_floor.h"
struct fl_constraint { unsigned int type, context_id; void *data; size_t size; };     // kgsl_device_constraint
struct fl_prop { unsigned int type; void *value; size_t sizebytes; };                 // kgsl_device_getproperty
#define FL_IOCTL_SETPROPERTY _IOW(0x09, 0x32, struct fl_prop)
enum { FL_PROP_PWR_CONSTRAINT = 0x12 };
static gf_state g_fl;
// AutoTDP's say over the floor (DM_AUTOTDP; autotdp.c vk_gpu_floor_auto, from its worker thread): −1 none, the setting decides; 0 off; 1 on. With AutoTDP on, the device's
// contexts are found whatever the setting (the floor is then the highest clock), so that AutoTDP can turn the floor on and off: holding the GPU only, where AYN's
// PServerBinder is absent, it is AutoTDP's GPU path; holding the GPU through PServerBinder, it is off (it would pin the GPU at AutoTDP's ceiling). Sent by the present
// thread (fl_poll) when it changes, and again every 30 presents while on
static _Atomic int g_fl_auto = -1; static int g_fl_auto_sent = -1, g_fl_track;
void vk_gpu_floor_auto(int on) { atomic_store(&g_fl_auto, on ? 1 : 0); }
// The in-game menu's say (vk_gpu_floor_live, its Keep the GPU clock up): -1 none, the setting's floor; 0 off; 1 on. So that the menu can turn it on, the device's contexts
// are found with the setting off too, as for AutoTDP (fl_before_device: the floor sent as they are found, then cleared at the first present); g_fl_menu marks that case.
// Sent by the present thread (fl_poll) when it changes, and again every 30 presents while on
static _Atomic int g_fl_live = -1; static int g_fl_live_sent = 1, g_fl_menu;
// The dynamic gate (gpu_floor.h gf_dyn; DM_VK_GPU_CLOCK_DYN=1, off by default, restart to apply): where
// the player has already turned the floor or the turbo on, they apply only while the frame is GPU-bound
// (hle_nvn.c feeds each frame's shares through dm_gpu_clock_dyn_frame), instead of for the whole session.
// The gate starts closed, opens on sustained load and closes on sustained ease, and the thermal guard
// forces it closed. AutoTDP holds the clocks itself, so with it on the gate is ignored. The gate alone
// turns nothing on. Sent by the present thread (fl_poll) as the floor and turbo already are.
static gf_dyn g_dyn; static int g_dyn_on; static _Atomic int g_dyn_gate = 1;
static pthread_mutex_t g_dyn_mu = PTHREAD_MUTEX_INITIALIZER;
// Whether the gate is actually applying anything (1.9.19): the gate open with an actuator on -- the
// floor setting, the turbo, or the in-game menu's floor. The 1.9.18 log counted opens=1 with the floor
// and turbo both off, which read as an effect that never happened; applied opens are counted apart, in
// fl_poll where the menu's say and the turbo's state are known.
static int g_fl_setting_pct;   // DM_VK_GPU_FLOOR as set, before the menu-discovery override below
static int g_dyn_applied; static uint64_t g_dyn_applied_opens, g_dyn_applied_closes;
static int dyn_actuator(void) {
    const char *t = getenv("DM_VK_GPU_TURBO");
    return g_fl_setting_pct > 0 || (t && *t == '1') ||
           (g_fl_menu && atomic_load(&g_fl_live) != 0);
}
static uint64_t dyn_now_ns(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}
// One frame's load shares (hle_nvn.c): the gate's only input. The game thread calls; the present thread
// reads the gate.
void dm_gpu_clock_dyn_frame(double top, double raw, double shown, double clock, int below, int at_ceiling) {
    if (!g_dyn_on) return;
    pthread_mutex_lock(&g_dyn_mu);
    int was = g_dyn.on;
    int on = gf_dyn_frame(&g_dyn, top, raw, shown, clock, below, at_ceiling, dyn_now_ns());
    if (on != was) {
        atomic_store(&g_dyn_gate, on);
        LOG("[vk] GPU clock dynamic gate %s: top-clock GPU %.2f, raw GPU %.2f, shown %.2f of the frame budget, clock %.2f of its top, resolution %s its ceiling (90th percentiles of %d frames; %llu opens, %llu closes)",
            on ? (dyn_actuator() ? "open: the floor/turbo the player turned on now apply"
                                 : "open, but neither the floor nor the turbo is on: nothing applies")
               : "closed: the governor keeps the clock",
            g_dyn.p_top, g_dyn.p_raw, g_dyn.p_shown, g_dyn.p_clock,
            below ? "below" : "at", GF_DYN_WIN,
            (unsigned long long)g_dyn.opens, (unsigned long long)g_dyn.closes);
    }
    pthread_mutex_unlock(&g_dyn_mu);
}
static int fl_set(int fd, unsigned id, unsigned type, unsigned level) {
    unsigned lv = level; struct fl_constraint c = {type, id, &lv, sizeof lv}; struct fl_prop p = {FL_PROP_PWR_CONSTRAINT, &c, sizeof c};
    int r; do r = ioctl(fd, FL_IOCTL_SETPROPERTY, &p); while (r < 0 && (errno == EINTR || errno == EAGAIN));
    return r < 0 ? -errno : 0;
}
static int fl_fds(int *fd) {   // this process's descriptors on /dev/kgsl-3d*
    int n = 0; DIR *d = opendir("/proc/self/fd"); if (!d) return 0;
    struct dirent *de; char path[64], to[64];
    while ((de = readdir(d)) && n < GF_FDS) {
        int f = atoi(de->d_name); if (f <= 2) continue;
        snprintf(path, sizeof path, "/proc/self/fd/%d", f); ssize_t k = readlink(path, to, sizeof to - 1); if (k <= 0) continue; to[k] = 0;
        if (!strncmp(to, "/dev/kgsl-3d", 12)) fd[n++] = f;
    }
    closedir(d); return n;
}
static void fl_before_device(void) {
    g_fl.pct = gf_pct(getenv("DM_VK_GPU_FLOOR"));
    g_fl_setting_pct = g_fl.pct;
    // the setting off and AutoTDP on: the floor is AutoTDP's alone, off until it wants it (also if AutoTDP stops at its start: the setting stays)
    { const char *a = getenv("DM_AUTOTDP"); g_fl_track = a && (!strcmp(a, "1") || !strcmp(a, "gpu")); if (g_fl_track && !g_fl.pct) { g_fl.pct = 100; atomic_store(&g_fl_auto, 0); } }
    if (gf_dyn_enabled(getenv("DM_VK_GPU_CLOCK_DYN"))) {
        if (g_fl_track) LOG("[vk] GPU clock dynamic gate (DM_VK_GPU_CLOCK_DYN=1) ignored: AutoTDP holds the clocks itself");
        else {
            g_dyn_on = 1; atomic_store(&g_dyn_gate, 0);
            const char *t = getenv("DM_VK_GPU_TURBO");
            LOG("[vk] GPU clock dynamic gate (DM_VK_GPU_CLOCK_DYN=1): the GPU clock floor and turbo apply only under sustained GPU load and clear when it eases, instead of for the whole session; the thermal guard forces them off at serious or the player's own DM_VK_GPU_FLOOR_THERMAL line. Heat and battery use can still rise while the gate is open.%s",
                !g_fl.pct && !(t && *t == '1') ? " Neither the floor nor the turbo is on, so the gate has nothing to apply yet: turn one of them on too." : "");
        }
    }
    if (!g_fl.pct && !access("/dev/kgsl-3d0", F_OK)) { g_fl.pct = 100; g_fl_menu = 1; atomic_store(&g_fl_live, 0); }   // off: found for the in-game menu's switch, cleared at once
    if (!g_fl.pct) return;
    int fd[GF_FDS], n = fl_fds(fd); gf_before(&g_fl, fl_set, fd, n);
}
static void fl_device_made(void) {   // the one line a report shows: taken, refused, or no context to constrain
    if (!g_fl.pct) return;
    int fd[GF_FDS], nfd = fl_fds(fd);
    if (!gf_after(&g_fl, fl_set, fd, nfd)) {
        LOG("[vk] GPU clock floor (DM_VK_GPU_FLOOR=%d): %s: no floor", g_fl.pct, nfd ? "no KGSL context of the device's own found" : "no descriptor on /dev/kgsl-3d0 (not Qualcomm's kernel GPU driver)");
        return;
    }
    char b[96]; size_t o = 0; b[0] = 0; for (int k = 0; k < g_fl.n && o < sizeof b; k++) o += (size_t)snprintf(b + o, sizeof b - o, "%s%u", k ? "," : "", g_fl.ctx[k].id);
    const char *kind = g_fl.host ? "the kernel decides the clock: the highest clock only" : "the GMU decides the clock: a floor in % of the highest";
    if (g_fl_menu) LOG("[vk] GPU clock floor: off (DM_VK_GPU_FLOOR); the device's KGSL context%s %s found for the in-game menu's switch (%s)%s", g_fl.n > 1 ? "s" : "", b, kind,
                       g_fl.last ? ": the kernel refused the floor, so the switch does nothing" : "");
    else if (g_fl.last) LOG("[RED] [vk] GPU clock floor (DM_VK_GPU_FLOOR=%d): refused by the kernel (%d) on the device's KGSL context%s %s (%s): the governor keeps the clock", g_fl.pct, g_fl.last, g_fl.n > 1 ? "s" : "", b, kind);
    else LOG("[vk] GPU clock floor (%s%d): taken on the device's KGSL context%s %s (%s)%s", g_fl_track ? "AutoTDP's, at " : "DM_VK_GPU_FLOOR=", g_fl.pct, g_fl.n > 1 ? "s" : "", b, kind, g_fl_track ? "; AutoTDP turns it on and off" : "");
}
// The GPU turbo: KGSL's power control off (KGSL_PROP_PWRCTRL 0), as libadrenotools' adrenotools_set_turbo and Eden's "Force maximum clocks (Adreno only)" do (Eden
// sends it again for as long as the game submits). DM_VK_GPU_TURBO=1, off by default: on the Odin3 Portal, with the highest-clock floor on, alternating runs of Ocarina of
// Time's save scene took 34.3 / 34.3 ms of GPU time a frame without it and 34.4 / 34.4 with it (one earlier run's 31.1 did not come again), at the same 900 MHz: the clock
// is capped there by KGSL's thermal level, which neither this nor the floor passes (Eden's text says the thermal limits apply). It is the device's setting, not the
// process's: turned back on when the app pauses (vk_gpu_turbo_off), and once at a start that does not want it, which clears what a session killed by force left
enum { FL_PROP_PWRCTRL = 0xE };
static int g_tb_on = -1, g_tb_fd = -1, g_tb_last; static uint64_t g_tb_sent, g_tb_refused;
static int tb_set(int turbo) {
    if (g_tb_fd < 0) g_tb_fd = open("/dev/kgsl-3d0", O_RDWR | O_CLOEXEC);
    if (g_tb_fd < 0) return -errno;
    unsigned v = turbo ? 0 : 1; struct fl_prop p = {FL_PROP_PWRCTRL, &v, sizeof v};
    int r; do r = ioctl(g_tb_fd, FL_IOCTL_SETPROPERTY, &p); while (r < 0 && (errno == EINTR || errno == EAGAIN));
    return r < 0 ? -errno : 0;
}
static int g_tb_applied;   // power control is off now (the thermal guard below can hold it back)
static void tb_poll(uint64_t presents, int allow) {
    if (g_tb_on < 0) { const char *e = getenv("DM_VK_GPU_TURBO"); g_tb_on = e && *e == '1';
        if (!g_tb_on && !access("/dev/kgsl-3d0", F_OK)) { tb_set(0); if (g_tb_fd >= 0) { close(g_tb_fd); g_tb_fd = -1; } }   // power control on: what a killed session left cleared
        if (g_tb_on) { int r = allow ? tb_set(1) : 0; g_tb_applied = allow;
                       if (r) LOG("[RED] [vk] GPU turbo: KGSL_PROP_PWRCTRL refused (%d): the governor keeps the clock", r);
                       else LOG("[vk] GPU turbo (DM_VK_GPU_TURBO=1): KGSL's power control off (KGSL_PROP_PWRCTRL 0), sent again every 30 presents"); } }
    if (g_tb_on > 0 && allow && !g_tb_applied) { tb_set(1); g_tb_applied = 1; }
    if (g_tb_on > 0 && !allow && g_tb_applied) { tb_set(0); g_tb_applied = 0; }
    if (g_tb_on > 0 && allow && presents % 30 == 0) { int r = tb_set(1); g_tb_sent++; if (r) { g_tb_refused++; g_tb_last = r; } }
}
void vk_gpu_turbo_off(void) { if (g_tb_on > 0) { tb_set(0); g_tb_applied = 0; } }   // the app paused or the device goes: power control back on (tb_poll turns it off again at the next present)
// The thermal guard (gpu_floor.h gf_thermal; DM_VK_GPU_FLOOR_THERMAL=<state>, off unless set): at or past that
// Android thermal state the floor and the turbo are cleared whatever else wants them, and return after a cool
// run below it. Read here, on the present thread, at most once a second inside dm_thermal_now.
int dm_thermal_now(void);   // plat_android.c: 0 nominal, 1 fair, 2 serious, 3 critical, -1 unknown
static gf_thermal g_fl_th; static int g_fl_th_init, g_fl_th_held;
static int fl_thermal_allow(void) {
    if (!g_fl_th_init) { g_fl_th_init = 1; g_fl_th.at = gf_thermal_at(getenv("DM_VK_GPU_FLOOR_THERMAL"));
        // The dynamic gate's own heat line is serious; an explicit DM_VK_GPU_FLOOR_THERMAL, stricter or
        // looser, is the player's and wins over it
        if (!g_fl_th.at && g_dyn_on) g_fl_th.at = 2;
        if (g_fl_th.at) LOG("[vk] GPU clock floor thermal guard (%s=%d): the floor and the turbo clear at thermal state %d and return after %d cooler presents",
                            gf_thermal_at(getenv("DM_VK_GPU_FLOOR_THERMAL")) ? "DM_VK_GPU_FLOOR_THERMAL" : "the dynamic gate's line",
                            g_fl_th.at, g_fl_th.at, GF_THERMAL_COOL); }
    if (!g_fl_th.at) return 1;
    int state = dm_thermal_now();
    int allow = gf_thermal_allow(&g_fl_th, state);
    if (g_fl_th.held && g_dyn_on) {   // heat forces the dynamic gate closed, on fresh evidence after
        pthread_mutex_lock(&g_dyn_mu);
        if (g_dyn.on) { gf_dyn_force_off(&g_dyn, dyn_now_ns()); atomic_store(&g_dyn_gate, 0);
            LOG("[vk] GPU clock dynamic gate forced closed by the thermal guard (thermal state %d)", state); }
        pthread_mutex_unlock(&g_dyn_mu);
    }
    if (g_fl_th.held != g_fl_th_held) { g_fl_th_held = g_fl_th.held;
        LOG("[vk] GPU clock floor thermal guard: %s (thermal state %d, guard at %d; %llu clears, %llu returns)",
            g_fl_th.held ? "the floor cleared" : "the floor may return", state, g_fl_th.at,
            (unsigned long long)g_fl_th.clears, (unsigned long long)g_fl_th.restores); }
    return allow;
}
static void fl_poll(uint64_t presents) {
    int allow = fl_thermal_allow() && atomic_load(&g_dyn_gate);
    if (g_dyn_on) {   // applied apart from the gate's own opens (above)
        int applied = allow && dyn_actuator();
        if (applied != g_dyn_applied) {
            g_dyn_applied = applied;
            if (applied) g_dyn_applied_opens++; else g_dyn_applied_closes++;
        }
    }
    tb_poll(presents, allow);
    int a = atomic_load(&g_fl_auto);
    if (g_fl.n && a >= 0) {
        int on = a && allow;
        if (on != g_fl_auto_sent) { if (on) gf_apply(&g_fl, fl_set); else gf_clear(&g_fl, fl_set); g_fl_auto_sent = on; }
        else if (on && presents % 30 == 0) gf_apply(&g_fl, fl_set);
        return;
    }
    if (!g_fl.n) return;
    int on = (atomic_load(&g_fl_live) != 0) && allow;
    if (on != g_fl_live_sent) { if (on) gf_apply(&g_fl, fl_set); else gf_clear(&g_fl, fl_set); g_fl_live_sent = on; }
    else if (on && presents % 30 == 0) gf_apply(&g_fl, fl_set);
}
// The in-game menu's Keep the GPU clock up (GameMenu.java, front_android.c n_live): 1 on, 0 off, from the next present; -1 only reads. -> 1 / 0, or -1 where the menu has
// none: no context of the device's found (not Qualcomm's kernel GPU driver), or AutoTDP holds the clocks (its say over the floor, above). The level is the setting's (the
// highest clock where it was off)
int vk_gpu_floor_live(int v) {
    if (!g_fl.n || g_fl_track) return -1;
    if (v >= 0 && (v > 0) != (atomic_load(&g_fl_live) != 0)) { atomic_store(&g_fl_live, v > 0); LOG("[vk] GPU clock floor %s (the in-game menu)", v > 0 ? "on" : "off"); }
    return atomic_load(&g_fl_live) != 0;
}
int vk_gpu_floor_pct(void) { return g_fl.pct; }   // panel.txt's DM_VK_GPU_FLOOR while on
static void fl_stats(void) { if (g_dyn_on) { pthread_mutex_lock(&g_dyn_mu);
        LOG("[perf] gpu_clock_dyn gate=%d opens=%llu closes=%llu applied=%d actuator=%d applied_opens=%llu applied_closes=%llu p_top=%.2f p_raw=%.2f p_shown=%.2f p_clock=%.2f (cumulative)",
            g_dyn.on, (unsigned long long)g_dyn.opens, (unsigned long long)g_dyn.closes,
            g_dyn_applied, dyn_actuator(),
            (unsigned long long)g_dyn_applied_opens, (unsigned long long)g_dyn_applied_closes,
            g_dyn.p_top, g_dyn.p_raw, g_dyn.p_shown, g_dyn.p_clock);
        pthread_mutex_unlock(&g_dyn_mu); }
    if (g_tb_on > 0) LOG("[vk] GPU turbo: %llu sent, %llu refused (last %d)", (unsigned long long)g_tb_sent, (unsigned long long)g_tb_refused, g_tb_last);
    if (g_fl_th.at) LOG("[perf] gpu_floor_thermal at=%d held=%d clears=%llu restores=%llu", g_fl_th.at, g_fl_th.held,
                        (unsigned long long)g_fl_th.clears, (unsigned long long)g_fl_th.restores);
    if (g_fl.n) LOG("[vk] GPU clock floor (%s%d, now %s): %llu constraints sent, %llu refused (cumulative)", g_fl_menu ? "off at the start; the in-game menu's at " : "DM_VK_GPU_FLOOR=", g_fl.pct,
                    g_fl_track ? "AutoTDP's" : atomic_load(&g_fl_live) != 0 ? "on" : "off", (unsigned long long)g_fl.sent, (unsigned long long)g_fl.refused); }
