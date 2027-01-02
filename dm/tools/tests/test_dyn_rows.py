"""dm/gfx/nvn/dyn_rows.h (the Dynamic 3D resolution's rule: DM_RENDER_ROWS=dynamic, hle_nvn.c dyn_tick), built for the PC with the system's clang and driven through ctypes over
Ocarina of Time's eight handheld levels (810 to 480 rows) at a 30 fps hold of a 120 Hz screen (4 refreshes), each frame's GPU time at the top clock from a model: a part that
does not depend on the size plus one that grows with the pixels, with some noise and a slow frame now and then. POSIX only: skipped on Windows, and without a C compiler."""
import ctypes
import os
from pathlib import Path
import random
import shutil
import subprocess
import sys
import tempfile
import unittest

REPO = Path(__file__).resolve().parents[3]
CC = ['xcrun', 'clang'] if sys.platform == 'darwin' and shutil.which('xcrun') else [shutil.which('clang') or shutil.which('cc') or '']
LEVELS = [810, 768, 720, 672, 630, 576, 540, 480]
HOLD = 4   # 30 fps on a 120 Hz screen
SRC = '''#include "dyn_rows.h"
#define X __attribute__((visibility("default")))
static dr_state s;
X void r_init(const int *rows, int n, int at) { dr_init(&s, rows, n, at); }
X int r_frame(double g, double shown, int hold, unsigned long long now) { return dr_frame(&s, g, shown, hold, now); }
X int r_changes(void) { return s.changes; }
X int r_undone(void) { return s.undone; }
X int r_level_of(int rows) { return dr_level_of(&s, rows); }
X int r_blocked(void) { return s.blocked; }
X int r_forced(void) { return s.forced; }
X int r_idle(void) { return s.idle; }
X void r_flags(int idle_guard, int prop_down) { s.idle_guard = idle_guard; s.prop_down = prop_down; }
X int r_levels_under(const int *levels, int n, int ceil, int *out) { return dr_levels_under(levels, n, ceil, out); }
X void r_game_floor(int rows) { s.game_floor = rows; }
X int r_sub_held(void) { return s.sub_held; }
X int r_nw(void) { return s.nw; }
X void r_shown_gate(int v) { s.shown_gate = v; }
X void r_damp(int v) { s.damp_on = v; }
X int r_retries(void) { return s.retries; }
X int r_shown_held(void) { return s.shown_held; }
'''


@unittest.skipIf(os.name == 'nt' or not CC[0], 'needs a POSIX C compiler')
class DynRows(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        src, lib = Path(cls.tmp.name) / 'r.c', Path(cls.tmp.name) / 'r.so'
        src.write_text(SRC)
        subprocess.run(CC + ['-O1', '-shared', '-fPIC', '-I', str(REPO / 'dm/gfx/nvn'), '-o', str(lib), str(src)], check=True)
        cls.lib = ctypes.CDLL(str(lib))
        cls.lib.r_frame.argtypes = [ctypes.c_double, ctypes.c_double, ctypes.c_int, ctypes.c_ulonglong]

    @classmethod
    def tearDownClass(cls): cls.tmp.cleanup()

    def run_scene(self, cost, seconds, at=0, t0=0.0, fps=30, hitch_every=0, shown_of=None):
        """cost(rows) -> the GPU's time a frame at the top clock, refreshes; frames at fps for seconds -> (the levels' rows each frame, the time after)"""
        lib, rng, out, t = self.lib, random.Random(7), [], t0
        if at is not None: lib.r_init((ctypes.c_int * len(LEVELS))(*LEVELS), len(LEVELS), at)
        rows = LEVELS[at or 0] if at is not None else None
        at_now = at or 0
        for i in range(int(seconds * fps)):
            t += 1.0 / fps
            g = cost(LEVELS[at_now]) * (1 + rng.uniform(-0.04, 0.04))
            shown = HOLD * 4.0 if hitch_every and i % hitch_every == hitch_every - 1 else shown_of(LEVELS[at_now], g) if shown_of else HOLD
            at_now = lib.r_frame(g, shown, HOLD, int(t * 1e9))
            out.append(LEVELS[at_now])
        return out, t

    def test_fits_at_the_top(self):
        # the frame fits at 810 rows with room to spare: no change at all
        rows, _ = self.run_scene(lambda r: 2.0 + 0.8 * (r / 810) ** 2, 120)
        self.assertEqual(set(rows), {810})
        self.assertEqual(self.lib.r_changes(), 0)

    def test_heavy_scene_settles(self):
        # 810 rows take 4.3 refreshes at the top clock, 540 3.4: down to the largest level whose 90th percentile (the cost and its noise) is under the hold, and it stays
        cost = lambda r: 2.6 + 1.7 * (r / 810) ** 2
        fit = max(l for l in LEVELS if cost(l) * 1.04 <= HOLD)
        rows, _ = self.run_scene(cost, 240)
        late = rows[len(rows) // 3:]
        self.assertEqual(rows[-1], fit)
        self.assertGreater(late.count(fit) / len(late), 0.9)
        self.assertLess(self.lib.r_changes(), 12)

    def test_lighter_scene_climbs_back(self):
        heavy = lambda r: 2.6 + 1.7 * (r / 810) ** 2
        rows, t = self.run_scene(heavy, 60)
        self.assertLess(rows[-1], 810)
        rows, _ = self.run_scene(lambda r: 1.8 + 0.9 * (r / 810) ** 2, 60, at=None, t0=t)
        self.assertEqual(rows[-1], 810)

    def test_failed_level_waits(self):
        # 768 rows over the hold, 720 under the fit with room by the rows' ratio: the climb to 768 fails, and 768 is tried again only after its wait, doubled each time
        cost = lambda r: 3.2 if r <= 720 else 4.2
        rows, _ = self.run_scene(cost, 400, at=2)
        tries = sum(1 for a, b in zip(rows, rows[1:]) if a == 720 and b == 768)
        self.assertGreaterEqual(tries, 2)
        self.assertLessEqual(tries, 8)   # 20, 40, then 60 s waits (1.9.11 cap, was 160) in 400 s
        self.assertGreater(rows.count(720) / len(rows), 0.9)

    def test_a_size_that_frees_nothing_is_undone(self):
        # over the hold at every level by the same time (what holds the frame is not the size), but not severe: one step down, back up after a window, and
        # down again only after a wait that doubles from 5 s to 20 s (1.9.7: was 20 to 160, which trapped a heavy scene at the ceiling); the windows the
        # guard blocks are counted for the log, and most of the time is at 810
        rows, _ = self.run_scene(lambda r: 4.3 + 0.05 * (r / 810), 400)
        downs = sum(1 for a, b in zip(rows, rows[1:]) if b < a)
        self.assertGreaterEqual(downs, 5)
        self.assertGreater(self.lib.r_blocked(), 0)
        self.assertEqual(min(rows), 720)   # 1.9.8: the proportional step from 810 at 1.09 of the hold lands on 720, and is undone from there
        self.assertGreater(rows.count(810) / len(rows), 0.8)

    def test_a_hitch_loses_only_its_sample(self):
        # a slow frame every 20 (a load's hitch) is left out of the window, not the window discarded (1.9.7): the heavy scene still steps down
        rows, _ = self.run_scene(lambda r: 4.5, 60, hitch_every=20)
        self.assertLess(min(rows), 810)

    def test_fallback_walks_below_its_ceiling_only(self):
        # DM_RENDER_FALLBACK=1 at a fixed 630p: dyn_tick hands the rule
        # only the levels at or below the ceiling. A heavy scene steps
        # down towards the 480 floor, a light one climbs back to 630
        # and never above it.
        levels = [630, 576, 540, 480]
        self.lib.r_init((ctypes.c_int * len(levels))(*levels), len(levels), 0)
        at, t, seen = 0, 0.0, []
        for phase, cost in enumerate((lambda r: 3.4 + 1.6 * (r / 630) ** 2,
                                      lambda r: 1.6 + 0.8 * (r / 630) ** 2)):
            for _ in range(120 * 30):
                t += 1 / 30
                at = self.lib.r_frame(cost(levels[at]), HOLD, HOLD, int(t * 1e9))
                seen.append(levels[at])
            if phase == 0:
                self.assertLess(seen[-1], 630)
        self.assertEqual(max(seen), 630)
        self.assertEqual(seen[-1], 630)
        self.assertGreaterEqual(min(seen), 480)

    def test_shown_slip_steps_down_in_the_gpu_dead_band(self):
        # GPU p90 at 92 % of the hold never stepped down before 1.9.7, though every frame slipped a refresh (shown 5 of 4): now the shown time decides
        # with the GPU, where the GPU is most of the hold. A slip the GPU is not most of (3.0 of 4: the CPU holds the frame) steps nothing down.
        rows, _ = self.run_scene(lambda r: 3.7 if r >= 810 else 3.4, 30,
                                 shown_of=lambda r, g: 5.0 if r >= 810 else HOLD)
        self.assertLess(rows[-1], 810)
        rows, _ = self.run_scene(lambda r: 3.0, 30, shown_of=lambda r, g: 5.0)
        self.assertEqual(set(rows), {810})

    def test_severe_mesh_bound_scene_keeps_stepping_down(self):
        # over the hold by a quarter at every level by the same time (mesh-bound): a step that frees nothing is not undone while severe (1.9.7), it
        # steps further down to the floor and stays there, where before it returned to the ceiling and waited out the guard
        rows, _ = self.run_scene(lambda r: 5.0, 120, shown_of=lambda r, g: 5.0)
        self.assertEqual(rows[-1], 480)
        self.assertEqual(self.lib.r_undone(), 0)
        self.assertGreater(self.lib.r_forced(), 0)

    def test_a_step_that_reaches_the_hold_stays(self):
        # a step freeing under 3 % of the hold that lands inside it (about 4.05 to 3.96 of 4 with the noise) is kept (1.9.7): undoing it put the frame back over
        rows, _ = self.run_scene(lambda r: 3.92 if r >= 810 else 3.84, 60)
        self.assertEqual(rows[-1], 768)
        self.assertEqual(self.lib.r_undone(), 0)

    def test_early_judgement_at_a_low_frame_rate(self):
        # at 15 fps a window is judged once 12 frames span 0.6 s (1.9.7), so the first step down lands in about 1.3 s with the settle frames, not 2.8 s
        rows, _ = self.run_scene(lambda r: 4.5, 10, fps=15)
        first = next(i for i, r in enumerate(rows) if r < 810)
        self.assertLess(first / 15, 1.6)

    def test_a_two_level_jump_leaves_the_skipped_level_waiting(self):
        # severe at 810, fitting below: the proportional jump (1.9.8; the window's p90 with its noise lands on 672) leaves the skipped 720 and 768
        # waiting too (1.9.7), so the climb back does not try them at once
        rows, t = self.run_scene(lambda r: 5.0 if r >= 810 else 2.5, 10)
        self.assertEqual(rows[-1], 672)
        rows, _ = self.run_scene(lambda r: 5.0 if r >= 810 else 2.5, 25, at=None, t0=t)
        self.assertIn(768, rows)   # tried again once its wait is out

    def test_an_idle_window_does_not_climb(self):
        # 1.9.8: a load's windows (GPU p90 at 4 % of the hold) climbed 480 to 630 in about 4 s on the Y700, and the heavy scene's re-entry at the
        # ceiling was the worst stretch. Idle windows now count apart, six in a row to a level: 4 s of idle stays at the floor, and the windows
        # held are counted for the log. With the guard off (DM_RENDER_IDLE_GUARD=0) the same idle climbs at once, as before.
        rows, _ = self.run_scene(lambda r: 0.16, 4, at=7)
        self.assertEqual(set(rows), {480})
        self.assertGreater(self.lib.r_idle(), 0)
        rows, _ = self.run_scene(lambda r: 0.16, 30, at=7)   # a scene that light for half a minute is play: it does climb, slowly
        self.assertGreater(rows[-1], 480)
        self.lib.r_init((ctypes.c_int * len(LEVELS))(*LEVELS), len(LEVELS), 7)
        self.lib.r_flags(0, 1)
        rows, _ = self.run_scene(lambda r: 0.16, 4, at=None)
        self.assertGreater(rows[-1], 480)

    def test_a_severe_window_steps_to_its_level_at_once(self):
        # 1.9.8: at 1.5 of the hold under a 630 ceiling the rule goes straight to the 480 floor in one window (the Y700 took 2.4-6.3 s of single
        # steps); a mild excess still steps one level, and with the proportional rule off (DM_RENDER_PROP_DOWN=0) the old two-level step returns
        levels = [630, 576, 540, 480]
        for cost, want in ((6.0, 480), (5.2, 540), (4.4, 576)):
            self.lib.r_init((ctypes.c_int * len(levels))(*levels), len(levels), 0)
            at, t = 0, 0.0
            for _ in range(38):   # settle and the first window
                t += 1 / 30
                at = self.lib.r_frame(cost, HOLD, HOLD, int(t * 1e9))
            self.assertEqual(levels[at], want, cost)
        self.lib.r_init((ctypes.c_int * len(levels))(*levels), len(levels), 0)
        self.lib.r_flags(1, 0)
        at, t = 0, 0.0
        for _ in range(38):   # settle and one window: the old rule's first step
            t += 1 / 30
            at = self.lib.r_frame(6.0, HOLD, HOLD, int(t * 1e9))
        self.assertEqual(levels[at], 540)

    def feed(self, levels, at, g, windows, t=0.0, shown=None):
        """windows judged windows at a constant GPU time g (refreshes), from level index at (None: keep the state) -> (rows, t)"""
        if at is not None:
            self.lib.r_init((ctypes.c_int * len(levels))(*levels), len(levels), at)
            self.lib.r_game_floor(480)
            at_now = at
        else:
            at_now = levels.index(self.last_rows)
        judged = 0
        while judged < windows:   # count judged windows (the window empties), however many frames they take
            t += 1.0 / 30
            before = self.lib.r_nw()
            at_now = self.lib.r_frame(g, HOLD if shown is None else shown, HOLD, int(t * 1e9))
            if before and not self.lib.r_nw():
                judged += 1
        self.last_rows = levels[at_now]
        return self.last_rows, t

    def test_below_the_games_floor(self):
        # 1.9.10: 420 and 360 under the game's own 480 floor. A merely over window (4.4 of a 4-refresh hold, not severe) at 480 crosses to 420
        # only after three over windows in a row; deeper than that takes a severe window; a severe window at 480 goes under at once, as far as
        # its excess asks; and it climbs back out when it fits
        levels = [630, 576, 540, 480, 420, 360]
        rows, t = self.feed(levels, 3, 4.4, 2)
        self.assertEqual(rows, 480)
        self.assertGreaterEqual(self.lib.r_sub_held(), 1)
        rows, t = self.feed(levels, None, 4.4, 1, t)
        self.assertEqual(rows, 420)
        rows, t = self.feed(levels, None, 4.2, 3, t)   # the step freed a little (else the guard undoes it), still merely over at 420: no deeper without a severe window
        self.assertEqual(rows, 420)
        rows, t = self.feed(levels, None, 5.2, 1, t)   # severe: further down
        self.assertEqual(rows, 360)
        rows, t = self.feed(levels, None, 2.0, 6, t + 200)   # fits, past the levels' waits: back up out of the host sizes
        self.assertGreaterEqual(rows, 480)
        rows, _ = self.feed(levels, 3, 5.2, 1)          # severe at the game's floor: under it in one window
        self.assertEqual(rows, 420)
        rows, _ = self.feed(levels, 3, 6.4, 1)          # severe enough: straight to 360
        self.assertEqual(rows, 360)
        # Without a game floor named, every level is the game's own: one over window steps down, as before
        self.lib.r_init((ctypes.c_int * len(levels))(*levels), len(levels), 3)
        at = 3
        for i in range(40):
            at = self.lib.r_frame(4.4, HOLD, HOLD, int((i + 1) / 30 * 1e9))
        self.assertEqual(levels[at], 420)


    def test_the_1910_stuck_at_360_recovers(self):
        # The 1.9.10 Y700 log (2027-01-02): at 360 rows for about 170 s,
        # source 30 fps, GPU 21-26 ms of the 33.3 ms hold (p90 about
        # 3.0-3.5 of 4 refreshes), shown p90 a refresh late (5.0) in
        # window after window. Before 1.9.11 every such window reset
        # the climb count and nothing ever climbed. Now the GPU fit
        # climbs, level by level, back to the 630 ceiling; with the
        # old shown gate asked for, it stays at the floor (the retry
        # still rescues it after DR_RETRY windows, so feed fewer).
        levels = [630, 576, 540, 480, 420, 360]
        rows, t = self.feed(levels, 5, 3.0, 40, shown=5.0)
        self.assertEqual(rows, 630)
        self.assertGreater(self.lib.r_shown_held(), 0)
        self.lib.r_init((ctypes.c_int * len(levels))(*levels), len(levels), 5)
        self.lib.r_game_floor(480)
        self.lib.r_shown_gate(1)
        self.last_rows = 360
        rows, t = self.feed(levels, None, 3.0, 10, shown=5.0)
        self.assertEqual(rows, 360)

    def test_shown_severity_does_not_force_a_useless_step_down(self):
        # The other half of the 1.9.10 log: 480 -> 420 freed nothing
        # (GPU p90 3.72 -> 3.75 of 4, shown 5.88 -> 6.36) and shown
        # severity forced 360. The GPU is inside DR_SEVERE, so the
        # step is undone to 480 instead, and the down-ban holds it.
        levels = [630, 576, 540, 480, 420, 360]
        rows, t = self.feed(levels, 3, 3.72, 3, shown=5.88)   # over by shown: crosses under the floor after 3
        self.assertEqual(rows, 420)
        rows, t = self.feed(levels, None, 3.75, 1, t, shown=6.36)
        self.assertEqual(rows, 480)
        self.assertEqual(self.lib.r_undone(), 1)

    def test_dead_band_at_the_floor_retries_upwards(self):
        # GPU p90 inside the hold but over DR_FIT (3.8 of 4) at the
        # 480 floor, shown fitting: no fit window ever climbs, so
        # after DR_RETRY windows one level up is retried; from there
        # a fitting scene climbs to the ceiling. The same at a level
        # whose projection does not fit (3.4 at 480 projects over
        # DR_FIT at 540) also retries instead of sitting there.
        levels = [630, 576, 540, 480]
        rows, t = self.feed(levels, 3, 3.8, 35)
        self.assertGreater(rows, 480)
        self.assertGreaterEqual(self.lib.r_retries(), 1)
        rows, t = self.feed(levels, None, 2.0, 10, t + 200)
        self.assertEqual(rows, 630)
        rows, t = self.feed(levels, 3, 3.4, 40)
        self.assertGreater(rows, 480)

    def test_a_failed_level_is_damped_not_denied(self):
        # 1.9.12: 576 rows over the hold, 540 fitting with a marginal
        # projection (3.3 of 4 at 540 projects to 3.52, inside the
        # 3.6 fit line but outside the damped 0.95 of it). Undamped,
        # 540 and 576 trade places every wait; damped, the climb
        # back waits for the retry and the doubled wait, so the
        # trades are far fewer, and a lighter scene still climbs to
        # the ceiling (recovery delayed, never denied).
        levels = [576, 540, 480]
        cost = lambda r: 4.2 if r >= 576 else 3.3
        def trades(damp, seconds=240):
            self.lib.r_init((ctypes.c_int * len(levels))(*levels), len(levels), 0)
            self.lib.r_damp(damp)
            at, t, seen = 0, 0.0, []
            for _ in range(seconds * 30):
                t += 1 / 30
                at = self.lib.r_frame(cost(levels[at]), HOLD, HOLD, int(t * 1e9))
                seen.append(levels[at])
            return seen, t
        damped, t = trades(1)
        up = lambda rows: sum(1 for a, b in zip(rows, rows[1:]) if a == 540 and b == 576)
        self.assertLessEqual(up(damped), 3)
        self.assertGreater(damped.count(540) / len(damped), 0.9)
        # The retry still tries 576 (not stuck at 540 for good), and
        # when the scene lightens the climb to the ceiling completes.
        self.assertGreaterEqual(up(damped), 1)
        at = levels.index(damped[-1])
        for _ in range(60 * 30):
            t += 1 / 30
            at = self.lib.r_frame(2.0, HOLD, HOLD, int(t * 1e9))
        self.assertEqual(levels[at], 576)
        undamped, _ = trades(0)
        self.assertGreaterEqual(up(undamped), 4)
        self.assertLess(up(damped), up(undamped))

    def test_levels_under_a_ceiling(self):
        # a ceiling that is not a level is walked from and climbed back to (960 over the game's levels, a size between two); below every level, alone
        out = (ctypes.c_int * 17)()
        for ceil, want in ((960, [960] + LEVELS), (700, [700, 672, 630, 576, 540, 480]),
                           (630, [630, 576, 540, 480]), (450, [450]), (0, LEVELS)):
            m = self.lib.r_levels_under((ctypes.c_int * len(LEVELS))(*LEVELS), len(LEVELS), ceil, out)
            self.assertEqual(list(out[:m]), want, ceil)

    def test_level_of(self):
        self.lib.r_init((ctypes.c_int * len(LEVELS))(*LEVELS), len(LEVELS), 0)
        self.assertEqual([self.lib.r_level_of(r) for r in (960, 810, 780, 700, 480, 300)], [0, 0, 1, 2, 7, 7])


if __name__ == '__main__':
    unittest.main()
