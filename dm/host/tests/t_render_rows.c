// The 3D render size in the frame step state page (loader.c dm_fps_state_apply): DM_RENDER_ROWS over the profile's render_base rows for the operation mode, DM_RENDER_SCALE
// when it is unset, the stub's largest scale, a factor above 1.0 at +0x294 for a build with view-size stubs (the RENDER_VIEW_SCALE capability) and refused there in console
// mode. No game files: a state page of zeros and the fixups table's values. Build with the profile's header (GAME=<base game title ID>)
#include "../loader.c"
#include <assert.h>
#include <math.h>

void mtl_present_screen(uint32_t w, uint32_t h) { (void)w; (void)h; }   // loader.c: a screen taller than 16:9; no renderer here
static int g_mode;
int dm_opmode(void) { return g_mode; }
struct dm_flags g_flag;
uint64_t now_ns(void) { return 0; }
void gate_register(uint64_t a, const char *k, int n, uint64_t o) { (void)a; (void)k; (void)n; (void)o; }
void hlecount_seal(void) {}
void *hlecount_wrap(const char *kind, const char *name, void *fn) { (void)kind; (void)name; return fn; }
uint64_t resolve_import(module_t *m, const char *name) { (void)m; (void)name; return 0; }
int hle_implements(const char *name) { (void)name; return 0; }

static uint8_t image[0x4000 + 0x1000];   // a key page and the state page after it
typedef struct { float level, view; } fields;   // state +0x10 (the whole factor) and +0x294 (the part above 1.0, for view-size stubs)

// One start: a main whose fixups table says RENDER_SCALE <largest> and, with view, RENDER_VIEW_SCALE; the operation mode; the two variables (NULL = unset)
static fields start(uint32_t largest, int view, int docked, const char *rows, const char *scale) {
    module_t m = {.base = image, .size = sizeof image, .key_page_off = 0, .key_page_size = 0x4000, .fps_state_off = 0x4000, .render_scale_max = largest, .render_view_scale = (uint32_t)view, .shadow_tier = 1};
    snprintf(m.name, sizeof m.name, "main");
    memset(image, 0, sizeof image); g_render_scale_max = 1.0f; install_fps_state(&m); g_mode = docked;
    if (rows) setenv("DM_RENDER_ROWS", rows, 1); else unsetenv("DM_RENDER_ROWS");
    if (scale) setenv("DM_RENDER_SCALE", scale, 1); else unsetenv("DM_RENDER_SCALE");
    dm_fps_state_apply();
    fields f; memcpy(&f.level, dm_fps_state + 0x10, 4); memcpy(&f.view, dm_fps_state + 0x294, 4);
    return f;
}
static int is(fields f, float level, float view) { return f.level == level && f.view == view; }

int main(void) {
    unsetenv("DM_RENDER_FALLBACK"); unsetenv("DM_RENDER_LEVELS"); unsetenv("DM_RENDER_GAME_FLOOR"); unsetenv("DM_RENDER_FLOOR");
    char s[32]; fields f;
    const int hh = DM_GAME_RENDER_ROWS_HANDHELD, dk = DM_GAME_RENDER_ROWS_DOCKED;
    // The factor alone, whatever the profile: as before for a stub that only lowers the size, and its largest scale holds
    assert(is(start(1, 0, 0, NULL, NULL), 1.0f, 0.0f));
    assert(is(start(1, 0, 0, NULL, "0.75"), 0.75f, 0.0f));
    assert(is(start(1, 0, 0, NULL, "1.25"), 1.0f, 0.0f));          // above its largest scale: refused
    assert(is(start(1, 0, 0, NULL, "0.4"), 1.0f, 0.0f) && is(start(1, 0, 0, NULL, "x"), 1.0f, 0.0f) && is(start(1, 0, 0, NULL, "0.75x"), 1.0f, 0.0f));
    assert(is(start(3, 0, 1, NULL, "2.5"), 2.5f, 0.0f));           // a stub that raises the size itself (Hades II's): the whole factor at +0x10 in console mode too, +0x294 left alone
    // View-size stubs: a factor above 1.0 at both fields, 1.0 at +0x294 otherwise; console mode refuses one above 1.0
    assert(is(start(2, 1, 0, NULL, NULL), 1.0f, 1.0f));
    assert(is(start(2, 1, 0, NULL, "0.75"), 0.75f, 1.0f));
    assert(is(start(2, 1, 0, NULL, "1.25"), 1.25f, 1.25f));
    assert(is(start(2, 1, 0, NULL, "2.5"), 1.0f, 1.0f));
    assert(is(start(2, 1, 1, NULL, "1.25"), 1.0f, 1.0f));
    assert(is(start(2, 1, 1, NULL, "0.75"), 0.75f, 1.0f));
    if (!hh || !dk) {   // a profile without render_base: rows are refused, the factor is not
        assert(!hh && !dk);
        assert(is(start(2, 1, 0, "900", NULL), 1.0f, 1.0f));
        assert(is(start(2, 1, 0, "900", "0.75"), 1.0f, 1.0f));     // (the rows were named: the factor beside them is not taken instead)
        printf("t_render_rows: PASS (no render_base in this profile)\n");
        return 0;
    }
    // Rows over the mode's own: the level stub's factor below them, the view-size stubs' above (Ocarina of Time handheld: 810 own, 1080 the output's)
    snprintf(s, sizeof s, "%d", hh); assert(is(start(2, 1, 0, s, NULL), 1.0f, 1.0f));
    snprintf(s, sizeof s, "%d", hh * 4 / 3); f = start(2, 1, 0, s, NULL); assert(f.level == f.view && f.view == (float)(hh * 4 / 3) / (float)hh && f.view > 1.33f && f.view < 1.34f);
    snprintf(s, sizeof s, "%d", hh * 8 / 9); f = start(2, 1, 0, s, NULL); assert(f.view == 1.0f && f.level == (float)(hh * 8 / 9) / (float)hh);
    snprintf(s, sizeof s, "%d", hh * 4 / 3); assert(is(start(2, 1, 0, s, "0.75"), (float)(hh * 4 / 3) / (float)hh, (float)(hh * 4 / 3) / (float)hh));   // rows win over the factor
    snprintf(s, sizeof s, "%d", (hh + 1) / 2); assert(is(start(2, 1, 0, s, NULL), (float)((hh + 1) / 2) / (float)hh, 1.0f));   // the range is the factor's, 0.5 to the stub's largest
    snprintf(s, sizeof s, "%d", (hh + 1) / 2 - 1); assert(is(start(2, 1, 0, s, NULL), 1.0f, 1.0f));
    snprintf(s, sizeof s, "%d", 2 * hh); assert(is(start(2, 1, 0, s, NULL), 2.0f, 2.0f));
    snprintf(s, sizeof s, "%d", 2 * hh + 1); assert(is(start(2, 1, 0, s, NULL), 1.0f, 1.0f));
    snprintf(s, sizeof s, "%d", hh + 90); assert(is(start(1, 0, 0, s, NULL), 1.0f, 0.0f));   // a rewrite whose stub only lowers the size: rows above its own refused
    snprintf(s, sizeof s, "%dp", hh); assert(is(start(2, 1, 0, s, "0.75"), 1.0f, 1.0f));   // not a number: refused, and the factor beside it is not taken instead
    assert(is(start(2, 1, 0, "", NULL), 1.0f, 1.0f));
    // Console mode counts from its own rows, and takes none above them here
    snprintf(s, sizeof s, "%d", dk); assert(is(start(2, 1, 1, s, NULL), 1.0f, 1.0f));
    snprintf(s, sizeof s, "%d", dk * 5 / 6); f = start(2, 1, 1, s, NULL); assert(f.view == 1.0f && f.level == (float)(dk * 5 / 6) / (float)dk);
    snprintf(s, sizeof s, "%d", dk * 5 / 4); assert(is(start(2, 1, 1, s, NULL), 1.0f, 1.0f));
    // DM_RENDER_FALLBACK (the variable-resolution toggle): the chosen
    // size is a ceiling for the rule (hle_nvn.c dyn_tick); off, the
    // rule sees no levels. A live read answers the ceiling, the
    // toggle flips live, and the legacy Dynamic is the largest
    // level's ceiling with the toggle on. Docked mode quietly
    // ignores the toggle: no levels, no toggle to make.
    if (hh == 810) {
    setenv("DM_RENDER_LEVELS", "810,768,720,672,630,576,540,480", 1);
    start(2, 1, 0, "630", NULL);
    { const int *lv; int now, busy; assert(dm_render_rows_dyn(&lv, &now, &busy) == 0 && dm_render_rows_ceiling() == 0); }
    assert(dm_render_fallback_live(-1) == 0);
    setenv("DM_RENDER_FALLBACK", "1", 1);
    start(2, 1, 0, "960", NULL);
    { const int *lv; int now, busy;
      assert(dm_render_rows_ceiling() == 960);          // a ceiling that is not a level: dyn_tick inserts it
      assert(dm_render_rows_dyn(&lv, &now, &busy) == 8 && now == 960 && lv[7] == 480);
      assert(dm_render_rows_auto(540) == 540);          // the rule steps below the ceiling
      assert(dm_render_rows_live(-1) == 960);           // a live read answers the ceiling, not the step
      assert(dm_render_rows_live(720) == 720);          // a menu pick is the new ceiling
      assert(dm_render_rows_ceiling() == 720);
      assert(dm_render_rows_auto(576) == 576);
      assert(dm_render_fallback_live(0) == 0);          // toggle off: back up to the ceiling at once
      assert(dm_render_rows_live(-1) == 720 && dm_render_rows_ceiling() == 0);
      assert(dm_render_rows_dyn(&lv, &now, &busy) == 0);
      assert(dm_render_fallback_live(1) == 1);          // and on again, at the same ceiling
      assert(dm_render_rows_ceiling() == 720);
      assert(dm_render_rows_live(0) == 810);            // the legacy Dynamic: the largest level's ceiling, toggle on
      assert(dm_render_rows_ceiling() == 810 && dm_render_fallback_live(-1) == 1); }
    start(2, 1, 0, "dynamic", NULL);                    // ... and from the start, whatever the toggle says
    assert(dm_render_rows_live(-1) == 810 && dm_render_rows_ceiling() == 810 && dm_render_fallback_live(-1) == 1);
    setenv("DM_RENDER_FALLBACK", "0", 1);
    start(2, 1, 0, "dynamic", NULL);
    assert(dm_render_rows_ceiling() == 810 && dm_render_fallback_live(-1) == 1);
    setenv("DM_RENDER_FALLBACK", "1", 1);
    start(2, 1, 1, "720", NULL);                        // docked: the toggle is quietly ignored
    assert(dm_render_fallback_live(-1) == -1 && dm_render_fallback_live(1) == -1);
    assert(dm_render_rows_ceiling() == 0 && dm_render_rows_live(-1) == 720);
    unsetenv("DM_RENDER_FALLBACK"); unsetenv("DM_RENDER_LEVELS");
    // Below the game's own floor (1.9.10, opt-in since 1.9.11):
    // DM_RENDER_GAME_FLOOR=480 with 420 and 360 in the levels. By
    // default the walk stops at 480; DM_RENDER_FLOOR=360 opts in
    // under it. The level stub is held at the floor's level
    // (+0x10 = 480/810) and the view-size stubs scale it
    // (+0x294 = rows/480); +0x290 is cleared after a factor other
    // than 1.0 so a step between scaled sizes recomputes, and kept on
    // the return to 1.0, which is what makes that return recompute.
    // Docked mode and a stub without the view sizes keep the old range
    setenv("DM_RENDER_LEVELS", "810,768,720,672,630,576,540,480,420,360", 1);
    setenv("DM_RENDER_GAME_FLOOR", "480", 1);
    setenv("DM_RENDER_FALLBACK", "1", 1);
    start(2, 1, 0, "630", NULL);
    { const int *lv; int now, busy;   // 1.9.11: 480 is the default floor, no env asked for less
      assert(dm_render_rows_dyn(&lv, &now, &busy) == 8 && lv[7] == 480); }
    setenv("DM_RENDER_FLOOR", "360", 1);   // opt-in under the game's floor
    start(2, 1, 0, "630", NULL);
    { const int *lv; int now, busy; float level, view; uint32_t stored;
      assert(dm_render_game_floor() == 480);
      assert(dm_render_rows_dyn(&lv, &now, &busy) == 10 && lv[9] == 360);
      stored = 0x3f000000; memcpy(dm_fps_state + 0x290, &stored, 4);
      assert(dm_render_rows_auto(420) == 420);
      memcpy(&level, dm_fps_state + 0x10, 4); memcpy(&view, dm_fps_state + 0x294, 4); memcpy(&stored, dm_fps_state + 0x290, 4);
      assert(level == 480.0f / 810.0f && view == 420.0f / 480.0f && stored == 0);
      stored = 0x3f000000; memcpy(dm_fps_state + 0x290, &stored, 4);
      assert(dm_render_rows_auto(360) == 360);
      memcpy(&level, dm_fps_state + 0x10, 4); memcpy(&view, dm_fps_state + 0x294, 4); memcpy(&stored, dm_fps_state + 0x290, 4);
      assert(level == 480.0f / 810.0f && view == 360.0f / 480.0f && stored == 0);
      stored = 0x3f000000; memcpy(dm_fps_state + 0x290, &stored, 4);
      assert(dm_render_rows_auto(480) == 480);
      memcpy(&level, dm_fps_state + 0x10, 4); memcpy(&view, dm_fps_state + 0x294, 4); memcpy(&stored, dm_fps_state + 0x290, 4);
      assert(level == 480.0f / 810.0f && view == 1.0f && stored == 0x3f000000);
      assert(dm_render_rows_live(-1) == 630);
      assert(dm_render_fallback_live(0) == 0);
      memcpy(&view, dm_fps_state + 0x294, 4); assert(view == 1.0f); }
    f = start(2, 1, 0, "360", NULL);
    assert(f.level == 480.0f / 810.0f && f.view == 360.0f / 480.0f);
    f = start(2, 1, 0, NULL, "0.45");
    assert(f.level == 480.0f / 810.0f && f.view == 365.0f / 480.0f);
    assert(is(start(2, 1, 0, NULL, "0.44"), 1.0f, 1.0f));
    assert(is(start(2, 1, 0, "359", NULL), 1.0f, 1.0f));
    setenv("DM_RENDER_FLOOR", "480", 1);
    start(2, 1, 0, "630", NULL);
    { const int *lv; int now, busy;
      assert(dm_render_rows_dyn(&lv, &now, &busy) == 8 && lv[7] == 480);
      assert(is(start(2, 1, 0, "360", NULL), 1.0f, 1.0f)); }
    unsetenv("DM_RENDER_FLOOR");
    // Dynamic shadow tier (1.9.11, opt-in): the chosen tier is a
    // ceiling, 0 below the resolution ceiling, restored at it --
    // a pure function of the flag, so recovery cannot stick. Off
    // by default, and docked mode is untouched.
    setenv("DM_SHADOW_TIER", "1", 1);
    start(2, 1, 0, "630", NULL);
    { uint32_t tier; memcpy(&tier, dm_fps_state + 0x298, 4); assert(tier == 1); }
    assert(dm_shadow_dynamic(1) == -1);   // not asked for: nothing moves
    setenv("DM_SHADOW_DYNAMIC", "1", 1);
    start(2, 1, 0, "630", NULL);
    { uint32_t tier;
      assert(dm_shadow_dynamic(1) == 0);
      memcpy(&tier, dm_fps_state + 0x298, 4); assert(tier == 0);
      assert(dm_shadow_dynamic(1) == 0);
      assert(dm_shadow_dynamic(0) == 1);   // back at the ceiling: the chosen tier again
      memcpy(&tier, dm_fps_state + 0x298, 4); assert(tier == 1);
      assert(dm_shadow_dynamic(1) == 0 && dm_shadow_dynamic(0) == 1); }
    unsetenv("DM_SHADOW_DYNAMIC"); unsetenv("DM_SHADOW_TIER");
    start(2, 1, 1, "720", NULL);
    assert(dm_render_game_floor() == 0 && dm_render_fallback_live(-1) == -1);
    assert(is(start(2, 1, 1, "360", NULL), 1.0f, 1.0f));
    assert(is(start(1, 0, 0, "360", NULL), 1.0f, 0.0f));
    unsetenv("DM_RENDER_FALLBACK"); unsetenv("DM_RENDER_LEVELS");
    unsetenv("DM_RENDER_GAME_FLOOR"); unsetenv("DM_RENDER_FLOOR");
    }
    printf("t_render_rows: PASS (own rows %d handheld, %d console)\n", hh, dk);
    return 0;
}
