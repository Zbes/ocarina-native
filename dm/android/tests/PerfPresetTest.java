package org.nxnative.android;

import java.util.Arrays;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.Set;

/** JVM-only checks of the performance presets (PerfPreset.java). No app data or network needed. */
public class PerfPresetTest {
    static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }
    static Map<String, String> map(String... kv) {
        Map<String, String> m = new LinkedHashMap<>();
        for (int i = 0; i < kv.length; i += 2) m.put(kv[i], kv[i + 1]);
        return m;
    }
    public static void main(String[] args) {
        Set<String> all = new HashSet<>(Arrays.asList(PerfPreset.KEYS));
        Map<String, String> env = new HashMap<>();

        // The three presets: Smooth and Quality at a 40 cap without generation, both the game's own upscaler
        // with the NPU on (720 ceiling, or 810 -- the game's own size -- for Quality), FG 60 at a 30 cap with
        // adaptive generation (630 ceiling, SGSR, NPU off); variable resolution, low shadows, fast cores and
        // Original AA in all three.
        check(PerfPreset.values(PerfPreset.SMOOTH).equals(map(
            "DM_FPS_CAP", "40", "DM_VK_FG", "0", "DM_VK_FG_ADAPTIVE", "0", "DM_RENDER_ROWS", "720",
            "DM_RENDER_FALLBACK", "1", "DM_VK_UPSCALER", "game", "DM_VK_NPU", "npu", "DM_SHADOW_TIER", "0",
            "DM_FAST_CORES", "1", "DM_ANTIALIAS", "game")), "smooth preset");
        check(PerfPreset.values(PerfPreset.FG60).equals(map(
            "DM_FPS_CAP", "30", "DM_VK_FG", "1", "DM_VK_FG_ADAPTIVE", "1", "DM_RENDER_ROWS", "630",
            "DM_RENDER_FALLBACK", "1", "DM_VK_UPSCALER", "sgsr", "DM_VK_NPU", "0", "DM_SHADOW_TIER", "0",
            "DM_FAST_CORES", "1", "DM_ANTIALIAS", "game")), "fg60 preset");
        check(PerfPreset.values(PerfPreset.QUALITY).equals(map(
            "DM_FPS_CAP", "40", "DM_VK_FG", "0", "DM_VK_FG_ADAPTIVE", "0", "DM_RENDER_ROWS", "810",
            "DM_RENDER_FALLBACK", "1", "DM_VK_UPSCALER", "game", "DM_VK_NPU", "npu", "DM_SHADOW_TIER", "0",
            "DM_FAST_CORES", "1", "DM_ANTIALIAS", "game")), "quality preset");
        // No preset names docked mode's profile or the console mode itself.
        for (String id : PerfPreset.IDS)
            for (String key : PerfPreset.values(id).keySet())
                check(!key.equals("dock_render_rows") && !key.equals("DM_OPMODE"), "preset stays handheld: " + key);

        // A plan against the FG 60 values changes only what differs.
        Map<String, String> current = PerfPreset.values(PerfPreset.FG60);
        PerfPreset.Plan plan = PerfPreset.plan(PerfPreset.SMOOTH, all, env, current);
        check(plan.skipped.isEmpty(), "nothing skipped with every setting present");
        check(plan.changed.keySet().equals(new HashSet<>(Arrays.asList(
            "DM_FPS_CAP", "DM_VK_FG", "DM_VK_FG_ADAPTIVE", "DM_RENDER_ROWS", "DM_VK_UPSCALER", "DM_VK_NPU"))),
            "smooth over fg60 changes six: " + plan.changed);
        check(PerfPreset.matches(PerfPreset.FG60, all, env, current), "fg60 matches itself");
        check(!PerfPreset.matches(PerfPreset.SMOOTH, all, env, current), "smooth does not match fg60");

        // env.txt fixes a key: skipped, never written, and the preset no longer counts as matching even at
        // the preset's own value. DM_RENDER_SCALE fixes the rows the same way.
        Map<String, String> fixed = map("DM_FPS_CAP", "40");
        plan = PerfPreset.plan(PerfPreset.SMOOTH, all, fixed, PerfPreset.values(PerfPreset.SMOOTH));
        check(PerfPreset.ENV.equals(plan.skipped.get("DM_FPS_CAP")) && !plan.apply.containsKey("DM_FPS_CAP"),
            "env.txt cap skipped");
        check(plan.changed.isEmpty() && !PerfPreset.matches(PerfPreset.SMOOTH, all, fixed,
            PerfPreset.values(PerfPreset.SMOOTH)), "env-fixed preset does not match");
        plan = PerfPreset.plan(PerfPreset.SMOOTH, all, map("DM_RENDER_SCALE", "0.77778"), current);
        check(PerfPreset.ENV.equals(plan.skipped.get("DM_RENDER_ROWS")), "render scale alias fixes rows");

        // The upscaler/NPU pair locks across keys, as UpscaleChoice.action has it.
        plan = PerfPreset.plan(PerfPreset.FG60, all, map("DM_VK_NPU", "npu"), current);
        check(PerfPreset.ENV.equals(plan.skipped.get("DM_VK_UPSCALER")), "env NPU on keeps SGSR out");
        check(PerfPreset.ENV.equals(plan.skipped.get("DM_VK_NPU")), "env NPU itself skipped");
        plan = PerfPreset.plan(PerfPreset.SMOOTH, all, map("DM_VK_NPU", "npu"), current);
        check("game".equals(plan.apply.get("DM_VK_UPSCALER")), "env NPU on does not keep the game's upscaler out");
        plan = PerfPreset.plan(PerfPreset.QUALITY, all, map("DM_VK_UPSCALER", "sgsr"), current);
        check(PerfPreset.ENV.equals(plan.skipped.get("DM_VK_NPU")), "env SGSR keeps NPU on out");
        check(PerfPreset.ENV.equals(plan.skipped.get("DM_VK_UPSCALER")), "env upscaler itself skipped");

        // A setting this phone lacks (the NPU toggle before its runtime is downloaded, docked mode's missing
        // shadow and variable-resolution rows) is skipped as unavailable; the rest still applies.
        Set<String> noNpu = new HashSet<>(all); noNpu.remove("DM_VK_NPU");
        plan = PerfPreset.plan(PerfPreset.QUALITY, noNpu, env, current);
        check(PerfPreset.UNAVAILABLE.equals(plan.skipped.get("DM_VK_NPU")), "missing NPU toggle unavailable");
        check("game".equals(plan.apply.get("DM_VK_UPSCALER")), "quality still picks the game's upscaler");
        plan = PerfPreset.plan(PerfPreset.SMOOTH, noNpu, env, current);
        check(PerfPreset.UNAVAILABLE.equals(plan.skipped.get("DM_VK_NPU"))
            && "game".equals(plan.apply.get("DM_VK_UPSCALER")), "smooth without the NPU toggle still picks the game's upscaler");
        Set<String> docked = new HashSet<>(all);
        docked.remove("DM_SHADOW_TIER"); docked.remove("DM_RENDER_FALLBACK");
        plan = PerfPreset.plan(PerfPreset.SMOOTH, docked, env, current);
        check(PerfPreset.UNAVAILABLE.equals(plan.skipped.get("DM_SHADOW_TIER"))
            && PerfPreset.UNAVAILABLE.equals(plan.skipped.get("DM_RENDER_FALLBACK")), "docked rows unavailable");

        // The backup round-trips saved choices and absences, and ignores lines that are not preset keys.
        Map<String, String> saved = new LinkedHashMap<>();
        saved.put("DM_FPS_CAP", "30"); saved.put("DM_RENDER_ROWS", null); saved.put("DM_VK_UPSCALER", "fsr");
        Map<String, String> back = PerfPreset.decodeBackup(PerfPreset.encodeBackup(saved));
        check(back.equals(saved), "backup round-trip: " + back);
        check(PerfPreset.decodeBackup(null).isEmpty() && PerfPreset.decodeBackup("").isEmpty(), "no backup");
        check(PerfPreset.decodeBackup("DM_OPMODE\t1\t1\ngarbage\nDM_FPS_CAP\t2\t40\n").isEmpty(),
            "foreign and malformed backup lines ignored");
        System.out.println("PASS: performance presets");
    }
}
