"""dm/android/gpu_floor.h (the GPU clock floor's rules: DM_VK_GPU_FLOOR, the Android launcher's Keep the GPU clock up), built for the PC with the system's clang and driven
through ctypes against a stand-in for Qualcomm's kernel driver: which contexts get the floor (the Vulkan device's, not the ones the process's descriptors owned before), the
level each is sent where the GMU or the kernel decides the clock, a refusal, no call at all when the setting is off, and AutoTDP turning it off and on. POSIX only: skipped on Windows, and without a C compiler."""
import ctypes
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

REPO = Path(__file__).resolve().parents[3]
CC = ['xcrun', 'clang'] if sys.platform == 'darwin' and shutil.which('xcrun') else [shutil.which('clang') or shutil.which('cc') or '']
# The stand-in: descriptors 0-7, each owning the contexts k_own gives it. Like KGSL, the constraint call answers EINVAL for a context its descriptor doesn't own; a kernel
# that decides the clock itself (host DCVS) answers EINVAL to any level but the highest; k_refuse makes it refuse every level (EPERM)
SRC = '''#include "gpu_floor.h"
#define X __attribute__((visibility("default")))
enum { FDS = 8 };
static unsigned char own[FDS][GF_IDS]; static unsigned lvl[FDS][GF_IDS]; static int host, refuse, calls;
static int fake(int fd, unsigned id, unsigned type, unsigned level) {
    calls++;
    if (fd < 0 || fd >= FDS || id >= GF_IDS || !own[fd][id]) return -EINVAL;
    if (type == GF_CONSTRAINT_NONE) { lvl[fd][id] = 0; return 0; }
    if (refuse) return -EPERM;
    if (host && level != GF_LEVEL_MAX) return -EINVAL;
    lvl[fd][id] = level; return 0;
}
static gf_state s;
X void k_reset(void) { memset(own, 0, sizeof own); memset(lvl, 0, sizeof lvl); host = refuse = calls = 0; memset(&s, 0, sizeof s); }
X void k_own(int fd, unsigned id) { own[fd][id] = 1; }
X void k_mode(int h, int r) { host = h; refuse = r; }
X int k_calls(void) { return calls; }
X unsigned k_level(int fd, unsigned id) { return lvl[fd][id]; }
X int g_pct(const char *v) { return gf_pct(v); }
X unsigned g_level(int pct, int h) { return gf_level(pct, h); }
X void g_set_pct(int p) { s.pct = p; }
X void g_before(const int *fd, int n) { gf_before(&s, fake, fd, n); }
X int g_after(const int *fd, int n) { return gf_after(&s, fake, fd, n); }
X int g_apply(void) { return s.n ? gf_apply(&s, fake) : 0; }
X void g_clear(void) { gf_clear(&s, fake); }
X int g_host(void) { return s.host; }
X int g_last(void) { return s.last; }
X int g_ctx(int k, int *fd) { *fd = s.ctx[k].fd; return (int)s.ctx[k].id; }
X unsigned long long g_sent(void) { return s.sent; }
X unsigned long long g_refused(void) { return s.refused; }
static gf_thermal th;
X int g_thermal_at(const char *v) { return gf_thermal_at(v); }
X void g_thermal_reset(int at) { memset(&th, 0, sizeof th); th.at = at; }
X int g_thermal_allow(int state) { return gf_thermal_allow(&th, state); }
X int g_thermal_held(void) { return th.held; }
X unsigned long long g_thermal_clears(void) { return th.clears; }
X unsigned long long g_thermal_restores(void) { return th.restores; }
X int g_thermal_cool(void) { return GF_THERMAL_COOL; }
static gf_dyn dyn;
X int g_dyn_enabled(const char *v) { return gf_dyn_enabled(v); }
X void g_dyn_reset(void) { memset(&dyn, 0, sizeof dyn); }
X int g_dyn_frame(double top, double raw, double shown, double clock, int below, int at_ceiling,
                  unsigned long long now_ns) {
    return gf_dyn_frame(&dyn, top, raw, shown, clock, below, at_ceiling, now_ns);
}
X void g_dyn_force_off(unsigned long long now_ns) { gf_dyn_force_off(&dyn, now_ns); }
X unsigned long long g_dyn_opens(void) { return dyn.opens; }
X unsigned long long g_dyn_closes(void) { return dyn.closes; }
'''
EINVAL, EPERM, MAX = 22, 1, 1


@unittest.skipIf(os.name == 'nt' or not CC[-1], 'a C compiler needed')
class GpuFloor(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = Path(tempfile.mkdtemp())
        (cls.tmp / 'g.c').write_text(SRC)
        subprocess.run([*CC, '-shared', '-fPIC', '-O1', '-Wall', '-Wextra', '-Werror', '-I', REPO / 'dm/android', cls.tmp / 'g.c', '-o', cls.tmp / 'g.so'], check=True)
        L = cls.lib = ctypes.CDLL(str(cls.tmp / 'g.so'))
        L.g_pct.argtypes = [ctypes.c_char_p]
        L.g_level.restype = L.k_level.restype = ctypes.c_uint
        L.g_sent.restype = L.g_refused.restype = ctypes.c_ulonglong
        L.g_thermal_clears.restype = L.g_thermal_restores.restype = ctypes.c_ulonglong
        L.g_thermal_at.argtypes = [ctypes.c_char_p]
        L.g_dyn_enabled.argtypes = [ctypes.c_char_p]
        L.g_dyn_frame.argtypes = [ctypes.c_double] * 4 + [ctypes.c_int] * 2 + [ctypes.c_ulonglong]
        L.g_dyn_force_off.argtypes = [ctypes.c_ulonglong]
        L.g_dyn_opens.restype = L.g_dyn_closes.restype = ctypes.c_ulonglong
        L.g_ctx.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_int)]

    @classmethod
    def tearDownClass(cls): shutil.rmtree(cls.tmp, ignore_errors=True)

    def setUp(self): self.lib.k_reset(); self.lib.g_dyn_reset()

    @staticmethod
    def fds(*fd): return (ctypes.c_int * max(len(fd), 1))(*fd), len(fd)

    def start(self, pct, before, after):   # the replay's steps around vkCreateDevice (gfx_vk_floor.inc): ownership before, the driver's new contexts, then the floor
        L = self.lib; L.g_set_pct(pct)
        for fd, ids in before.items():
            for i in ids: L.k_own(fd, i)
        L.g_before(*self.fds(*before))
        for fd, ids in after.items():
            for i in ids: L.k_own(fd, i)
        return L.g_after(*self.fds(*sorted(set(before) | set(after))))

    def ctxs(self):
        out = []
        for k in range(8):
            fd = ctypes.c_int(); i = self.lib.g_ctx(k, ctypes.byref(fd))
            if not i: break
            out.append((fd.value, i))
        return out

    def test_the_value_off_and_its_range(self):
        for v, want in [(None, 0), (b'', 0), (b'0', 0), (b'off', 0), (b'-5', 0), (b'100', 100), (b'250', 100), (b'60', 60), (b'1', 1)]:
            with self.subTest(v=v): self.assertEqual(self.lib.g_pct(v), want)

    def test_the_level_sent(self):
        self.assertEqual(self.lib.g_level(100, 0), MAX)      # the launcher's value: the highest clock, on either kind of GPU
        self.assertEqual(self.lib.g_level(100, 1), MAX)
        self.assertEqual(self.lib.g_level(60, 0), 60)        # a floor in % where the GMU takes one
        self.assertEqual(self.lib.g_level(60, 1), MAX)       # the highest clock where the kernel takes nothing else
        self.assertEqual(self.lib.g_level(1, 0), 2)          # never 1 (the highest) or 0 (the lowest) by accident

    def test_off_makes_no_call_at_all(self):
        self.assertEqual(self.start(0, {5: [1, 2]}, {5: [3]}), 0)
        self.assertEqual(self.lib.g_apply(), 0)
        self.assertEqual(self.lib.k_calls(), 0)

    def test_only_the_devices_new_contexts_get_the_floor(self):
        n = self.start(100, {5: [1, 2]}, {5: [7], 6: [9]})   # contexts 1 and 2 were the front end's before the device; 7 on the same descriptor and 9 on a new one are the device's
        self.assertEqual((n, self.ctxs()), (2, [(5, 7), (6, 9)]))
        self.assertEqual([self.lib.k_level(5, i) for i in (1, 2, 7)] + [self.lib.k_level(6, 9)], [0, 0, MAX, MAX])
        self.assertEqual((self.lib.g_last(), self.lib.g_host(), self.lib.g_sent()), (0, 0, 2))

    def test_a_gmu_takes_a_floor_in_percent(self):
        self.start(60, {}, {5: [4]})
        self.assertEqual((self.lib.g_host(), self.lib.k_level(5, 4), self.lib.g_last()), (0, 60, 0))

    def test_where_the_kernel_decides_the_clock_the_highest_is_sent(self):
        self.lib.k_mode(1, 0)
        self.start(60, {}, {5: [4]})
        self.assertEqual((self.lib.g_host(), self.lib.k_level(5, 4), self.lib.g_last()), (1, MAX, 0))

    def test_a_refusal_is_reported_and_counted(self):
        self.lib.k_mode(0, 1)
        self.assertEqual(self.start(100, {}, {5: [4]}), 1)
        self.assertEqual((self.lib.g_last(), self.lib.g_refused(), self.lib.g_sent()), (-EPERM, 1, 0))

    def test_no_context_of_the_devices_own_sends_nothing(self):
        self.assertEqual(self.start(100, {5: [1]}, {}), 0)
        calls = self.lib.k_calls(); self.assertEqual(self.lib.g_apply(), 0); self.assertEqual(self.lib.k_calls(), calls)
        self.assertEqual(self.lib.k_level(5, 1), 0)

    def test_autotdp_clears_the_floor_and_sends_it_again(self):   # DM_AUTOTDP (gfx_vk_floor.inc vk_gpu_floor_auto): off is KGSL_CONSTRAINT_NONE on every context, on the floor again
        self.assertEqual(self.start(100, {5: [1]}, {5: [7, 8]}), 2)
        self.assertEqual((self.lib.k_level(5, 7), self.lib.k_level(5, 8)), (MAX, MAX))
        self.lib.g_clear()
        self.assertEqual((self.lib.k_level(5, 7), self.lib.k_level(5, 8), self.lib.k_level(5, 1)), (0, 0, 0))
        self.lib.g_apply()
        self.assertEqual((self.lib.k_level(5, 7), self.lib.k_level(5, 8), self.lib.k_level(5, 1)), (MAX, MAX, 0))

    def test_the_floor_is_sent_again_to_the_same_contexts(self):   # every 30 presents (fl_poll): the GMU forgets a context's rule while it is not registered
        self.start(100, {}, {5: [4]})
        self.assertEqual(self.lib.g_apply(), 0)
        self.assertEqual((self.lib.g_sent(), self.lib.k_level(5, 4)), (2, MAX))

    def test_the_thermal_guard_value_off_and_its_range(self):   # DM_VK_GPU_FLOOR_THERMAL: off unless a plain 1..3
        for v, want in [(None, 0), (b'', 0), (b'0', 0), (b'off', 0), (b'2x', 0), (b'1', 1), (b'2', 2), (b'9', 3)]:
            with self.subTest(v=v): self.assertEqual(self.lib.g_thermal_at(v), want)

    def test_no_thermal_guard_never_holds_the_floor(self):
        self.lib.g_thermal_reset(0)
        for state in (-1, 0, 1, 2, 3):
            self.assertEqual(self.lib.g_thermal_allow(state), 1)
        self.assertEqual((self.lib.g_thermal_held(), self.lib.g_thermal_clears()), (0, 0))

    def test_the_thermal_guard_clears_and_returns_after_a_cool_run(self):
        L = self.lib
        L.g_thermal_reset(2)   # clear at serious (2), as DM_VK_GPU_FLOOR_THERMAL=2
        self.assertEqual(L.g_thermal_allow(0), 1)
        self.assertEqual(L.g_thermal_allow(1), 1)
        self.assertEqual(L.g_thermal_allow(-1), 1)   # unknown never clears
        self.assertEqual(L.g_thermal_allow(2), 0)
        self.assertEqual((L.g_thermal_held(), L.g_thermal_clears()), (1, 1))
        self.assertEqual(L.g_thermal_allow(3), 0)
        self.assertEqual(L.g_thermal_clears(), 1)   # one clear per heat episode, not per present
        cool = L.g_thermal_cool()
        for _ in range(cool - 1):
            self.assertEqual(L.g_thermal_allow(1), 0)   # below the line, but not long enough yet
        self.assertEqual(L.g_thermal_allow(-1), 0)   # unknown neither cools nor resets the run
        self.assertEqual(L.g_thermal_allow(1), 1)
        self.assertEqual((L.g_thermal_held(), L.g_thermal_restores()), (0, 1))
        # Heating again during the cool run starts it over
        self.assertEqual(L.g_thermal_allow(2), 0)
        for _ in range(cool - 1):
            self.assertEqual(L.g_thermal_allow(0), 0)
        self.assertEqual(L.g_thermal_allow(2), 0)
        for _ in range(cool - 1):
            self.assertEqual(L.g_thermal_allow(0), 0)
        self.assertEqual(L.g_thermal_allow(0), 1)
        self.assertEqual((L.g_thermal_clears(), L.g_thermal_restores()), (2, 2))

    # The dynamic gate (DM_VK_GPU_CLOCK_DYN=1): a rolling 30-frame window's p90 shares of the budget
    def dyn_frames(self, n, top, raw, shown, clock, below, at_ceiling, now_s):
        gate = None
        for _ in range(n):
            gate = self.lib.g_dyn_frame(top, raw, shown, clock, below, at_ceiling,
                                        int(now_s * 1_000_000_000))
        return gate

    def test_the_dynamic_gate_value(self):
        for v, want in [(None, 0), (b'', 0), (b'0', 0), (b'1', 1), (b'yes', 0), (b'10', 0)]:
            with self.subTest(v=v): self.assertEqual(self.lib.g_dyn_enabled(v), want)

    def test_the_dynamic_gate_opens_on_sustained_top_clock_load(self):
        # Light frames: the gate stays closed however long they run
        self.assertEqual(self.dyn_frames(90, 0.40, 0.45, 1.00, 0.90, 0, 1, 10), 0)
        # Heavy at the top clock: a few heavy frames in the window do not open it (the p90 still
        # reads light), sustained heavy frames do, three judging windows in a row
        self.assertEqual(self.dyn_frames(3, 0.95, 1.00, 1.10, 0.95, 0, 1, 11), 0)
        self.assertEqual(self.dyn_frames(10, 0.95, 1.00, 1.10, 0.95, 0, 1, 11), 1)
        self.assertEqual((self.lib.g_dyn_opens(), self.lib.g_dyn_closes()), (1, 0))

    def test_the_dynamic_gate_opens_when_shown_slips_under_a_held_down_clock(self):
        # Shown slipping, raw GPU high, the governor holding the clock under 0.92 of its top
        self.assertEqual(self.dyn_frames(40, 0.70, 0.80, 1.10, 0.85, 0, 1, 10), 1)

    def test_the_dynamic_gate_stays_closed_at_the_top_clock_without_gpu_load(self):
        # Shown slipping but the clock already at its top and the GPU share low: no clock to gain
        self.assertEqual(self.dyn_frames(60, 0.60, 0.60, 1.10, 1.00, 0, 1, 10), 0)
        # An unknown clock does not count as held down
        self.lib.g_dyn_reset()
        self.assertEqual(self.dyn_frames(60, 0.70, 0.80, 1.10, 0.0, 0, 1, 10), 0)

    def test_the_dynamic_gate_opens_below_the_resolution_ceiling(self):
        # Below the ceiling with GPU load beside it: the clock helps resolution climb back
        self.assertEqual(self.dyn_frames(40, 0.75, 0.80, 1.00, 0.90, 1, 0, 10), 1)

    def test_the_dynamic_gate_stays_closed_below_the_ceiling_without_load(self):
        # 1.9.18's log: resolution below its ceiling opened the gate in a light scene on its own
        self.assertEqual(self.dyn_frames(90, 0.06, 0.06, 1.08, 0.00, 1, 0, 10), 0)
        self.assertEqual(self.lib.g_dyn_opens(), 0)

    def test_the_dynamic_gate_closes_on_sustained_ease_at_the_ceiling(self):
        self.assertEqual(self.dyn_frames(40, 0.95, 1.00, 1.10, 0.95, 0, 1, 10), 1)
        # Ease inside the 5 s minimum hold: still open
        self.assertEqual(self.dyn_frames(60, 0.40, 0.45, 1.00, 0.90, 0, 1, 13), 1)
        # Ease past it, three judging windows: closed
        self.assertEqual(self.dyn_frames(10, 0.40, 0.45, 1.00, 0.90, 0, 1, 16), 0)
        self.assertEqual((self.lib.g_dyn_opens(), self.lib.g_dyn_closes()), (1, 1))
        # Load again inside the 1 s closed minimum: still closed, then it opens
        self.assertEqual(self.dyn_frames(60, 0.95, 1.00, 1.10, 0.95, 0, 1, 16.5), 0)
        self.assertEqual(self.dyn_frames(10, 0.95, 1.00, 1.10, 0.95, 0, 1, 17.5), 1)

    def test_the_dynamic_gate_does_not_close_below_the_ceiling_or_under_load(self):
        self.assertEqual(self.dyn_frames(40, 0.75, 0.80, 1.00, 0.90, 1, 0, 10), 1)
        # Eased but still below the ceiling long past the hold: the gate stays open to climb back
        self.assertEqual(self.dyn_frames(90, 0.40, 0.45, 1.00, 0.90, 1, 0, 30), 1)
        # Back at the ceiling and light: it closes
        self.assertEqual(self.dyn_frames(40, 0.40, 0.45, 1.00, 0.90, 0, 1, 31), 0)

    def test_the_dynamic_gate_closes_in_a_light_scene_whose_shown_slips(self):
        # 1.9.18's log never closed: shown is quantised to refreshes, so its p90 sat at 1.08 in a
        # light window (p_top 0.06) and the old shown condition blocked the close for the session
        self.assertEqual(self.dyn_frames(40, 0.95, 1.00, 1.20, 0.00, 0, 1, 10), 1)
        self.assertEqual(self.dyn_frames(90, 0.06, 0.06, 1.08, 0.00, 0, 1, 20), 0)
        self.assertEqual((self.lib.g_dyn_opens(), self.lib.g_dyn_closes()), (1, 1))

    def test_the_dynamic_gate_closes_on_deep_ease_below_the_ceiling(self):
        self.assertEqual(self.dyn_frames(40, 0.75, 0.80, 1.00, 0.90, 1, 0, 10), 1)
        # Deep ease below the ceiling: no clock is needed to climb, so it closes there too
        self.assertEqual(self.dyn_frames(90, 0.20, 0.25, 1.08, 0.00, 1, 0, 20), 0)

    def test_the_thermal_guard_forces_the_dynamic_gate_closed(self):
        self.assertEqual(self.dyn_frames(40, 0.95, 1.00, 1.10, 0.95, 0, 1, 10), 1)
        self.lib.g_dyn_force_off(11_000_000_000)   # serious thermal state, inside the minimum hold
        self.assertEqual(self.lib.g_dyn_closes(), 1)
        # Fresh load evidence inside the closed minimum does not reopen it; after it, it does
        self.assertEqual(self.dyn_frames(60, 0.95, 1.00, 1.10, 0.95, 0, 1, 11.5), 0)
        self.assertEqual(self.dyn_frames(10, 0.95, 1.00, 1.10, 0.95, 0, 1, 12.5), 1)

    def test_a_load_frame_says_nothing_to_the_dynamic_gate(self):
        # Shown far past the budget (a load) and no GPU time yet: left out of the window
        self.assertEqual(self.dyn_frames(60, 0.95, 1.00, 9.00, 0.95, 0, 1, 10), 0)
        self.assertEqual(self.dyn_frames(60, -1, -1, 1.00, 0.95, 0, 1, 10), 0)
        self.assertEqual(self.dyn_frames(40, 0.95, 1.00, 1.10, 0.95, 0, 1, 10), 1)


if __name__ == '__main__':
    unittest.main()
