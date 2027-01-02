// The variable 3D resolution's rule (DM_RENDER_FALLBACK=1 under a fixed ceiling, or the legacy DM_RENDER_ROWS=dynamic over the profile's DM_RENDER_LEVELS;
// hle_nvn.c dyn_tick runs it once a frame from the unlocked pacer): which of the game's own 3D sizes to draw at, so that the frame rate the player chose
// holds. The game's own controller cannot be used as it is: Ocarina of Time's load is the GPU's time a frame in percent of 1/60 s (main+0x5a8f0: the span
// between two of its timestamps, ns x 0.001 x 100 / 16666.67), held under a threshold of 108 (18 ms) in handheld mode, which the Odin 3's 22-37 ms frames are
// always over: it would sit at its floor. Nor can a frame's GPU time alone: at a frame rate the GPU has time to spare for, its governor lowers the clock
// until the frame fills most of its time, and the time read says "full" at any size. So each frame's GPU time is taken at the GPU's top clock (the pacer's
// clock scale, as its top-clock trials take it), in refreshes, against the hold of the chosen rate (unlocked: 30 fps's).
// Windows of up to DR_WIN frames, judged early once DR_EARLY_N frames span DR_EARLY_S seconds (1.9.7: 30 frames at 15 fps took 2 s to judge, 2.8 s with the
// settle frames; a heavy scene is where the frame rate is already low). A window's 90th percentiles decide, the GPU's and the frame's time on screen
// (shown) together (1.9.7: the GPU alone left a 90-100 % of the hold dead band where frames visibly slipped a refresh and nothing stepped down):
// - over the hold (DR_DOWN), or shown over DR_SHOWN_DOWN of the hold while the GPU is over DR_SHOWN_GPU of it (the slip is the GPU's to fix, not the
//   CPU's): down to the level the excess asks for in one step (1.9.8: the target rows are the current rows times the cube root of DR_FIT of the hold
//   over the window's p90 -- between the rows' ratio and the pixels', the cost growing more slowly than the pixels -- so a severe scene reaches the
//   floor in one window instead of 2.4-6.3 s of single steps, Y700 2027-01-02; DM_RENDER_PROP_DOWN=0 keeps the old one level, two when over by a
//   quarter again). Only the level left downwards doubles its wait; levels a jump skips were never measured, so they wait the same time undoubled;
// - the first window after a step down checks that the step freed GPU time, DR_GAIN of the hold at least. Where it did not, the size is not what holds the
//   frame there (in this game the GPU's time hardly follows the size in places: on the Odin 3 at Zora's Fountain, 810 to 576 rows freed about 1 ms of a
//   33 ms 90th percentile, 2026-12-15). While the GPU itself is still severe (DR_SEVERE) it does not go back up to a worse size: it steps further down, where
//   the steps add up, or stays at the floor. A shown-severe window whose GPU is inside DR_SEVERE is not that case (1.9.11): in the 1.9.10 logs
//   480 to 420 rows freed nothing (GPU p90 3.72 to 3.75 of a 4-refresh hold, shown 5.88) and the shown severity forced 360 rows, where the
//   slips stayed. Where it is over but the GPU is not severe it goes back up, and that level is not left downwards again for DR_DBACK0 s,
//   doubled each time (to DR_DBACK_MAX): a smaller picture for nothing. Where the step reached the hold, or the shown time now fits, it stays: undoing it
//   would put the frame back over. A step the guard blocks (the level waiting out its time) is counted in blocked, for dyn_tick's log;
// - under DR_FIT of the hold, twice in a row: one level up, if the level above is not waiting out its time and the window's time grown
//   by the two sizes' ratio of rows still fits. A level that failed last time it was left downwards is damped (1.9.12): in the 1.9.11
//   logs 540 and 576 rows traded places on marginal projections, so climbing back to it needs DR_DAMP_FITS fit windows and a
//   projection inside DR_DAMP_PROJ of the fit line (DR_DAMP_IDLE more idle windows on idle evidence); the DR_RETRY path still
//   retries it, and a fit window in play at the level clears the damping. DM_RENDER_DAMP=0 restores the undamped climb. The shown time does not gate the climb (1.9.11): in the 1.9.10 Y700 logs the rule sat at
//   360 rows for about 170 s with the GPU at 21-26 ms of a 33.3 ms hold and the source at 30 fps, because shown p90 stayed over 1.05 of
//   the hold (over 37.5 ms in about 14 % of frames, the serial chain slipping a refresh the size cannot fix) and every such window reset
//   the climb count. A GPU window that fits, projected to the level above, is the evidence that level fits; shown slips still step down
//   where the GPU is over DR_SHOWN_GPU of the hold, and the gain guard below undoes a step that freed nothing. DM_RENDER_SHOWN_GATE=1
//   restores the shown gate. A level below the ceiling whose GPU window is inside the hold but over DR_FIT (the dead band), or whose
//   projection does not fit, is retried one level up after DR_RETRY such windows in a row (about 30 s), respecting the level above's
//   wait: a size-insensitive scene is not left at the floor for ever, and a failed retry steps back down and waits longer. The cost grows more slowly than the pixels in this game, mesh and compute work being most of it (at Lake
//   Hylia on the Odin 3 Portal, 30.1 fps at 540 rows and 28.3 at 810, unlocked: the game note, Render scale), so the pixels' ratio would keep it below
//   sizes that fit; a guess too low comes back down after a window. A level left downwards waits DR_BACK0 s before it is tried again, doubled each time it
//   does not hold (to DR_BACK_MAX); a jump leaves every level it left waiting. A window under DR_IDLE of the hold is a load or an idle screen, not
//   evidence the level above fits in play (1.9.8: on the Y700 such windows at 3-5 % of the hold climbed 480 to 630 rows in about 4 s, and re-entering
//   the heavy scene at the ceiling was the worst stretch of the session, three times over): idle windows do not count towards the climb, and only
//   DR_IDLE_FITS of them in a row -- a scene that stays that light for seconds on end -- step up one level (DM_RENDER_IDLE_GUARD=0: as before).
// Below the game's own floor (game_floor, the smallest size the game itself has: 480 rows here; 1.9.10 adds 420 and 360 under it, drawn by scaling that
// floor's views down, loader.c rows_put) the picture is the host's, not the game's, so those levels are reached mainly while severe: a severe window steps
// there (or deeper) at once, a merely over window at the game's floor needs DR_SUB_WINDOWS in a row to cross to the first of them, and deeper than that
// only a severe window goes. Windows held at or below the floor by this are counted in sub_held, for dyn_tick's log. game_floor 0: every level is the
// game's own, as before.
// After a change DR_SETTLE frames count for nothing (the GPU's time is read up to 8 frames late, and the first frames at a size make its render targets); a
// load or a hitch (a frame on screen for more than DR_GAP_HOLDS holds) loses only its own sample, not the window (1.9.7: one 100 ms hitch discarded the
// whole window). dm/tools/tests/test_dyn_rows.py checks it
#pragma once
#include <stdint.h>
#include <string.h>

#define DR_MAX 17           // levels (the profile's, plus a ceiling that is not one of them: dyn_tick inserts it)
#define DR_WIN 30           // frames a window at most (1 s at 30 fps)
#define DR_EARLY_N 12       // frames a window at least, once they span DR_EARLY_S: judged then, however slow they came
#define DR_EARLY_S 0.6      // s
#define DR_SETTLE 8         // frames left out after a change (the GPU's time is read up to 8 frames late)
#define DR_DOWN 1.0         // a window over this much of the hold (its 90th percentile GPU time at the top clock): a level down
#define DR_SHOWN_DOWN 1.05  // shown over this much of the hold (90th percentile), with the GPU over DR_SHOWN_GPU of it: a level down too
#define DR_SHOWN_GPU 0.90   // 1.9.11: was 0.85; a window at or under DR_FIT fits and must not also count as over
#define DR_SEVERE 1.15      // GPU over this much of the hold: no undoing a step that freed little, and the sub-floor gate opens at once (1.9.11: shown severity alone does neither)
#define DR_FIT 0.9          // a window at most this much of the hold fits, and the level above is tried once its time grown by the rows' ratio fits too
#define DR_GAIN 0.03        // a step down that freed less GPU time than this much of the hold did not help
#define DR_GAP_HOLDS 3.0    // a frame on screen for more than this many holds: a load or a hitch, its sample left out
#define DR_BACK0 20.0       // s a level waits before it is tried again upwards (it did not hold); doubled each time
#define DR_BACK_MAX 60.0    // 1.9.11: was 160; sequential levels each waiting 160 s read as never recovering
#define DR_DBACK0 5.0       // s a level waits before it is left downwards again (going down from it did not help); doubled each time (1.9.7: was 20 to 160)
#define DR_DBACK_MAX 20.0
#define DR_IDLE 0.25        // a window under this much of the hold is a load or idle, not a fit: it does not count towards climbing (1.9.8)
#define DR_IDLE_FITS 6      // idle windows in a row (about 6 s at 30 fps) before one level up: a scene that light for that long is play, not a load
#define DR_SUB_WINDOWS 3    // windows in a row over the hold at the game's own floor before crossing below it without a severe window (1.9.10)
#define DR_RETRY 30         // dead-band windows in a row below the ceiling before one level up is retried anyway (1.9.11, about 30 s)
#define DR_DAMP_FITS 3      // fit windows in a row to climb back to a level that failed last time (1.9.12; 2 for a level that has not)
#define DR_DAMP_PROJ 0.95   // and its projected time must fit this much of DR_FIT of the hold, not all of it (1.9.12)
#define DR_DAMP_IDLE 3      // extra idle windows in a row to climb back to a failed level on idle evidence (1.9.12)

typedef struct {
    int n, at;                       // levels (rows, largest first) and the one in effect
    int rows[DR_MAX];
    int settle, nw, fits;            // frames still left out; samples in the window; windows in a row that fitted at this level
    int from;                        // the level a step down came from, until the first window after it has said whether it helped (-1: none)
    float w[DR_WIN], ws[DR_WIN];     // the window: GPU time at the top clock and time on screen, refreshes
    float p90[DR_MAX], sp90[DR_MAX]; // each level's last window's 90th percentiles (0: never measured)
    uint64_t win_t0;                 // when the window's first sample came (ns)
    double back[DR_MAX], dback[DR_MAX];      // s the level waits after its next failure upwards / its next step down that did not help
    uint64_t until[DR_MAX], duntil[DR_MAX];  // when it may be tried again upwards / left downwards again (ns)
    int changes, undone;             // changes; steps down undone for not helping
    int blocked, forced;             // windows the guard kept from stepping down; steps kept or pushed further down while severe
    int idle_fits, idle;             // idle windows in a row; idle windows that did not count towards climbing (for dyn_tick's log)
    int idle_guard, prop_down;       // 1.9.8's rules, on unless dyn_tick's env switches turn them off (DM_RENDER_IDLE_GUARD / DM_RENDER_PROP_DOWN)
    int shown_gate;                  // 1.9.11: shown p90 gates the climb only where dyn_tick's DM_RENDER_SHOWN_GATE=1 asks for the old rule
    int damp_on;                     // 1.9.12: a level that failed is climbed back to only on stronger evidence (DM_RENDER_DAMP=0: as before)
    int damp[DR_MAX];                // the level failed last time it was left downwards: its next climb is damped until it fits there
    int held, retries, shown_held;   // dead-band windows in a row below the ceiling; retry steps up; fit windows shown would have held (for dyn_tick's log)
    int game_floor, sub_wait, sub_held;   // the game's own smallest size in rows (0: none named); over windows in a row at it; windows held at/below it (1.9.10)
} dr_state;

static inline void dr_init(dr_state *s, const int *rows, int n, int at) {
    memset(s, 0, sizeof *s); if (n > DR_MAX) n = DR_MAX; s->n = n > 0 ? n : 0; memcpy(s->rows, rows, (size_t)s->n * sizeof *rows);
    s->at = at < 0 ? 0 : at >= s->n ? s->n - 1 : at; s->settle = DR_SETTLE; s->from = -1; s->idle_guard = s->prop_down = s->damp_on = 1;
    for (int i = 0; i < DR_MAX; i++) { s->back[i] = DR_BACK0; s->dback[i] = DR_DBACK0; }
}
// The levels a ceiling walks: those at or below it, with the ceiling itself first where it is not one of them (960 over the game's 810 to 480, or a size
// between two levels), so the climb back reaches the size chosen and not only the level under it. ceil 0: the levels as they are. -> how many
static inline int dr_levels_under(const int *levels, int n, int ceil, int *out) {
    int m = 0, placed = ceil <= 0;
    for (int i = 0; i < n && m < DR_MAX; i++) {
        if (ceil > 0 && levels[i] > ceil) continue;
        if (!placed && levels[i] < ceil) { out[m++] = ceil; placed = 1; if (m >= DR_MAX) break; }
        if (levels[i] == ceil) placed = 1;
        out[m++] = levels[i];
    }
    if (!placed && m < DR_MAX) out[m++] = ceil;   // below every level: nothing under it to walk to
    return m;
}
// The level nearest a number of rows (a tie: the larger)
static inline int dr_level_of(const dr_state *s, int rows) {
    int best = 0; for (int i = 1; i < s->n; i++) { int d = s->rows[i] - rows, b = s->rows[best] - rows; if ((d < 0 ? -d : d) < (b < 0 ? -b : b)) best = i; }
    return best;
}
static inline void dr_restart(dr_state *s) { s->nw = 0; s->fits = 0; s->idle_fits = 0; s->sub_wait = 0; s->held = 0; s->settle = DR_SETTLE; }
static inline double dr_twice(double b, double max) { return b * 2 > max ? max : b * 2; }
static inline float dr_p90(const float *w, int n) {
    float v[DR_WIN]; memcpy(v, w, (size_t)n * sizeof *v);
    for (int i = 1; i < n; i++) for (int j = i; j > 0 && v[j - 1] > v[j]; j--) { float t = v[j]; v[j] = v[j - 1]; v[j - 1] = t; }
    return v[(n * 9 + 9) / 10 - 1];
}
// Leave the levels at..at+step-1 downwards: each waits before it is tried again upwards, the skipped ones of a jump too (1.9.7: they had no wait, so
// the climb back tried them at once). Only the level left from doubles its wait (1.9.8): a skipped level was never measured, so its next failure is
// its first. -> the level stepped to
static inline int dr_down(dr_state *s, int step, uint64_t now) {
    // The level left from failed here (1.9.12): in the 1.9.11 logs
    // 540 and 576 rows traded places, each climb on two fit windows
    // and a projection that barely fit, each failure resetting the
    // wait on one fit window. Its next climb needs stronger
    // evidence (DR_DAMP_FITS / DR_DAMP_PROJ below); the retry path
    // still retries it, so recovery is delayed, never denied.
    s->damp[s->at] = 1;
    for (int i = s->at; i < s->at + step; i++) { s->until[i] = now + (uint64_t)(s->back[i] * 1e9); if (i == s->at) s->back[i] = dr_twice(s->back[i], DR_BACK_MAX); }
    s->from = s->at; s->at += step; s->fits = 0; s->idle_fits = 0; s->sub_wait = 0; s->held = 0; s->settle = DR_SETTLE; s->changes++;
    return s->at;
}
// How many levels down a window at p (refreshes, against the hold) asks for: to the largest level at or under the target rows, the current rows
// times the cube root of DR_FIT of the hold over p, at least one and at most the floor. With the proportional rule off, the old one level, two
// when over by a quarter again (and never straight to the floor from two above it, as before)
static inline int dr_step(const dr_state *s, float p, int hold) {
    if (!s->prop_down) return p > 1.15f * hold && s->at + 2 < s->n ? 2 : 1;
    double x = p > 0 ? DR_FIT * hold / p : 1.0; if (x > 1.0) x = 1.0;
    double y = 1.0; for (int i = 0; i < 8; i++) y = (2.0 * y + x / (y * y)) / 3.0;   // the cube root, no libm in a header
    const double target = s->rows[s->at] * y;
    for (int j = s->at + 1; j < s->n; j++) if (s->rows[j] <= target) return j - s->at;
    return s->n - 1 - s->at;
}
// One frame: g its GPU time at the top clock in refreshes (< 0: not known), shown its time on screen in refreshes, hold the chosen rate's hold in refreshes, now in ns.
// -> the level to draw at (s->at)
static inline int dr_frame(dr_state *s, double g, double shown, int hold, uint64_t now) {
    if (s->n < 2 || hold <= 0) return s->at;
    if (s->settle > 0) { s->settle--; return s->at; }
    if (shown > DR_GAP_HOLDS * hold) return s->at;   // a load or a hitch: this sample only is left out
    if (g < 0) return s->at;
    if (!s->nw) s->win_t0 = now;
    s->w[s->nw] = (float)g; s->ws[s->nw] = (float)shown; s->nw++;
    if (s->nw < DR_WIN && !(s->nw >= DR_EARLY_N && now - s->win_t0 >= (uint64_t)(DR_EARLY_S * 1e9))) return s->at;
    const int n = s->nw; s->nw = 0;
    const float p = dr_p90(s->w, n), sp = dr_p90(s->ws, n);
    const float down = (float)(DR_DOWN * hold), fit = (float)(DR_FIT * hold);
    const int shown_over = sp > (float)(DR_SHOWN_DOWN * hold) && p > (float)(DR_SHOWN_GPU * hold);
    const int over = p > down || shown_over;
    const int severe = p > (float)(DR_SEVERE * hold);   // the GPU itself (1.9.11): shown severity with the GPU inside this is the chain's, not the size's
    s->p90[s->at] = p; s->sp90[s->at] = sp;
    if (s->from >= 0) {   // the first window after a step down: did it free GPU time?
        const int u = s->from; s->from = -1;
        if (s->p90[u] - p < (float)(DR_GAIN * hold) && s->sp90[u] - sp < (float)(DR_GAIN * hold)) {
            if (severe) {   // no: but going back up is worse, so further down (the steps add up), or stay at the floor
                s->forced++; s->fits = 0;
                if (s->at < s->n - 1) return dr_down(s, dr_step(s, p, hold), now);
                return s->at;
            }
            if (over) {   // no: back up, and not down from there again for a while
                s->duntil[u] = now + (uint64_t)(s->dback[u] * 1e9); s->dback[u] = dr_twice(s->dback[u], DR_DBACK_MAX);
                s->until[u] = 0; s->at = u; s->fits = 0; s->idle_fits = 0; s->sub_wait = 0; s->held = 0; s->settle = DR_SETTLE; s->changes++; s->undone++;
                return s->at;
            }
            // it reached the hold, or the shown time fits now: the step stays, however little it freed
        } else s->dback[u] = DR_DBACK0;   // it helped: the size holds the frame there
    }
    if (over) {   // too slow here: down, if that is not known not to help from here, and this level waits before it is tried again
        s->fits = 0; s->idle_fits = 0;
        // At the floor with the GPU inside the hold, the over window is shown's alone: count it towards the retry below, so a
        // size-insensitive slip at the floor is retried upwards instead of sitting there (1.9.11); a GPU-over window clears it.
        if (s->at >= s->n - 1 && s->at > 0 && p <= (float)hold) {
            if (++s->held >= DR_RETRY && now >= s->until[s->at - 1]) {
                s->at--; s->held = 0; s->retries++; s->settle = DR_SETTLE; s->changes++; return s->at;
            }
        } else s->held = 0;
        if (s->at >= s->n - 1) return s->at;
        if (now < s->duntil[s->at]) { s->blocked++; return s->at; }
        int step = dr_step(s, p, hold);
        if (s->game_floor > 0 && s->rows[s->at + step] < s->game_floor && !severe) {
            // Below the game's own floor is the host's size, not the game's (1.9.10): a severe window goes there at once (above), a merely over
            // one lands at the game's floor first, crosses to the first level under it only after DR_SUB_WINDOWS over windows in a row there,
            // and never goes deeper than that without a severe window
            int sub = 0; while (sub < s->n && s->rows[sub] >= s->game_floor) sub++;
            if (s->at < sub - 1) step = sub - 1 - s->at;
            else if (s->at == sub - 1 && ++s->sub_wait >= DR_SUB_WINDOWS) step = 1;
            else { s->sub_held++; return s->at; }
        }
        return dr_down(s, step, now);   // as far down as the excess asks, in one window
    }
    s->sub_wait = 0;
    if (p <= fit && sp > (float)(DR_SHOWN_DOWN * hold)) s->shown_held++;   // shown would have held this climb before 1.9.11; counted for the log
    if (p > fit || (s->shown_gate && sp > (float)(DR_SHOWN_DOWN * hold))) {
        // The dead band (GPU inside the hold, over DR_FIT), or the old shown gate: stays, but not for ever. Below the ceiling,
        // DR_RETRY such windows in a row retry one level up, once that level's wait is out; a failed retry steps back down
        // under the ordinary rule and the level waits longer, so the retry cannot oscillate quickly.
        s->fits = 0; s->idle_fits = 0;
        if (s->at > 0 && p <= (float)hold && ++s->held >= DR_RETRY && now >= s->until[s->at - 1]) {
            s->at--; s->held = 0; s->retries++; s->settle = DR_SETTLE; s->changes++;
        }
        return s->at;
    }
    s->back[s->at] = DR_BACK0;   // it fits: a later failure here waits the shortest time again
    const int damped = s->damp_on && s->at > 0 && s->damp[s->at - 1];   // the level above failed last time (1.9.12)
    if (s->idle_guard && p < (float)(DR_IDLE * hold)) {   // a load or idle screen: not evidence for the climb, counted apart and much slower
        s->idle++; s->fits = 0;
        if (s->at == 0) { s->idle_fits = 0; return s->at; }
        const int need = DR_IDLE_FITS + (damped ? DR_DAMP_IDLE : 0);   // idle evidence climbs back to a failed level slower still, so a load does not undo the damping
        if (now < s->until[s->at - 1]) { if (s->idle_fits < need) s->idle_fits++; return s->at; }   // banked (1.9.11): a long load outlasts the wait, and the climb then needs no second load
        if (++s->idle_fits < need) return s->at;
        if (p * (float)s->rows[s->at - 1] / (float)s->rows[s->at] > fit) return s->at;
        s->at--; s->idle_fits = 0; s->held = 0; s->settle = DR_SETTLE; s->changes++;
        return s->at;
    }
    s->idle_fits = 0;
    s->damp[s->at] = 0;   // it fits in play here: this level's next failure starts the damping afresh, an idle window alone does not clear it
    if (++s->fits < (damped ? DR_DAMP_FITS : 2) || s->at == 0 || now < s->until[s->at - 1]) return s->at;
    if (p * (float)s->rows[s->at - 1] / (float)s->rows[s->at] > fit * (float)(damped ? DR_DAMP_PROJ : 1.0)) {
        // Fits here, projected not to fit above: the projection assumes the cost follows the rows, which this game often
        // does not. DR_RETRY such windows retry the level above anyway (1.9.11), under the same wait as the dead band
        // (the wait is checked since 1.9.12: a damped level's doubled wait outlasts the retry count, and retrying
        // inside it would undo the damping).
        if (++s->held >= DR_RETRY && now >= s->until[s->at - 1]) { s->at--; s->fits = 0; s->held = 0; s->retries++; s->settle = DR_SETTLE; s->changes++; }
        return s->at;
    }
    s->at--; s->fits = 0; s->held = 0; s->settle = DR_SETTLE; s->changes++;
    return s->at;
}
