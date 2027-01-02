// The launcher's performance presets (1.9.13): one tap sets the recommended handheld settings together, instead
// of the player matching a recommended list row by row. Pure logic, no Android: Launcher.java draws the row,
// confirms with the player, and writes the preferences; dm/android/tests/PerfPresetTest.java checks the plans
// here on a JVM.
//
// The three presets, from the heavy-scene logs: with frame generation the relative jitter of the shown gaps was
// CV 0.34 and the source ran 26.6 fps, against CV 0.15 and a 33.3 fps source at a 40 fps cap with generation off.
// So Smooth and Quality take the 40 cap without generation, and FG 60 keeps the 30 cap generation needs to split
// evenly at 120 Hz, at the lower 630-row ceiling with Snapdragon GSR. Smooth and Quality both run the game's own
// upscaler with the NPU on -- the two differ clearly, so the NPU is named, not left to whatever was saved --
// Smooth at a 720-row ceiling and Quality at 810 rows, the game's own size and the top variable-resolution
// level. All three share variable resolution on, low shadows, fast CPU cores on and the game's own
// anti-aliasing. Nothing else is touched: the GSR sharpness and direct output, the GPU clock
// floor, the overlay and every control keep the player's choices, and docked mode's own profile (its 864-row
// default, dock_render_rows) is never written -- the presets are handheld only and Launcher disables them docked.
package org.nxnative.android;

import java.util.LinkedHashMap;
import java.util.Map;
import java.util.Set;

final class PerfPreset {
    static final String SMOOTH = "smooth", FG60 = "fg60", QUALITY = "quality";
    static final String[] IDS = {SMOOTH, FG60, QUALITY};
    // The preferences the row keeps beside the settings themselves, in the game's own preferences file: the
    // settings as they were before the first preset was applied (encodeBackup), and the last preset applied.
    static final String BACKUP = "perf_preset_backup", LAST = "perf_preset_last";

    // Every key a preset sets, in the order the confirmation lists them.
    static final String[] KEYS = {"DM_FPS_CAP", "DM_VK_FG", "DM_VK_FG_ADAPTIVE", "DM_RENDER_ROWS",
        "DM_RENDER_FALLBACK", "DM_VK_UPSCALER", "DM_VK_NPU", "DM_SHADOW_TIER", "DM_FAST_CORES", "DM_ANTIALIAS"};

    // What one preset asks for. The adaptive hold (Prioritize 30 game FPS) only means anything with generation
    // on at a 30 cap, so the 40-cap presets turn it off rather than leaving a stale on behind.
    static Map<String, String> values(String id) {
        Map<String, String> v = new LinkedHashMap<>();
        boolean fg = FG60.equals(id);
        v.put("DM_FPS_CAP", fg ? "30" : "40");
        v.put("DM_VK_FG", fg ? "1" : "0");
        v.put("DM_VK_FG_ADAPTIVE", fg ? "1" : "0");
        v.put("DM_RENDER_ROWS", fg ? "630" : QUALITY.equals(id) ? "810" : "720");
        v.put("DM_RENDER_FALLBACK", "1");
        v.put("DM_VK_UPSCALER", fg ? "sgsr" : UpscaleChoice.GAME);
        v.put("DM_VK_NPU", fg ? UpscaleChoice.OFF : UpscaleChoice.ON);
        v.put("DM_SHADOW_TIER", "0");
        v.put("DM_FAST_CORES", "1");
        v.put("DM_ANTIALIAS", "game");
        return v;
    }

    // Why a key is not applied: env.txt fixes it (the screen shows it greyed out, and writing the preference
    // would only surprise the player when env.txt goes away), or this phone or game has no such setting (no NPU
    // runtime downloaded, no fast-core row, docked mode's missing shadow and variable-resolution rows).
    static final String ENV = "env", UNAVAILABLE = "unavailable";

    static final class Plan {
        final Map<String, String> apply = new LinkedHashMap<>();    // key -> the value to write
        final Map<String, String> skipped = new LinkedHashMap<>();  // key -> ENV or UNAVAILABLE
        final Map<String, String> changed = new LinkedHashMap<>();  // the part of apply that differs from now
    }

    // The plan for one preset: available is the keys this screen has (Launcher's settings), env is env.txt, and
    // current is what the screen shows now. env.txt also locks the upscaler/NPU pair across keys
    // (UpscaleChoice.action): env.txt holding the NPU on keeps a non-game upscaler out, and env.txt naming
    // another upscaler keeps the NPU on out; both read as ENV here. The 3D resolution's earlier variable,
    // DM_RENDER_SCALE, fixes the rows the same way (Launcher.fixedBy).
    static Plan plan(String id, Set<String> available, Map<String, String> env, Map<String, String> current) {
        Plan p = new Plan();
        for (Map.Entry<String, String> e : values(id).entrySet()) {
            String key = e.getKey(), value = e.getValue();
            if (env.containsKey(key) || ("DM_RENDER_ROWS".equals(key) && env.containsKey("DM_RENDER_SCALE"))
                    || (UpscaleChoice.UP.equals(key) && !UpscaleChoice.GAME.equals(value) && UpscaleChoice.ON.equals(env.get(UpscaleChoice.NPU)))
                    || (UpscaleChoice.NPU.equals(key) && UpscaleChoice.ON.equals(value) && UpscaleChoice.otherFixed(env)))
                p.skipped.put(key, ENV);
            else if (!available.contains(key))
                p.skipped.put(key, UNAVAILABLE);
            else {
                p.apply.put(key, value);
                if (!value.equals(current.get(key))) p.changed.put(key, value);
            }
        }
        return p;
    }

    // Whether the screen already shows exactly this preset, for highlighting its button. A key env.txt fixes or
    // the screen lacks keeps it from matching, even at the preset's value: what is shown is then not the
    // preset's doing, and applying it would still have something to say.
    static boolean matches(String id, Set<String> available, Map<String, String> env, Map<String, String> current) {
        Plan p = plan(id, available, env, current);
        return p.skipped.isEmpty() && p.changed.isEmpty();
    }

    // The backup of the settings a preset is about to overwrite, as one preference string: a line per key,
    // "key<TAB>1<TAB>value" where a choice was saved and "key<TAB>0" where none was (the default showed), so
    // restoring puts back the absence too and the defaults -- and their guards, as the frame-generation one in
    // Launcher.showSettings -- decide again exactly as before. Only the keys a plan applies are backed up, so a
    // restore never writes a key env.txt fixed or the screen lacked when the preset was applied.
    static String encodeBackup(Map<String, String> saved) {   // key -> saved value, null where none was saved
        StringBuilder sb = new StringBuilder();
        for (String key : KEYS) if (saved.containsKey(key)) {
            String v = saved.get(key);
            sb.append(key).append('\t').append(v == null ? "0" : "1\t" + v).append('\n');
        }
        return sb.toString();
    }

    // The inverse: key -> the value to write back, null where the saved choice is to be removed. Lines that are
    // not a preset key, or do not parse, are left out rather than guessed at.
    static Map<String, String> decodeBackup(String text) {
        Map<String, String> out = new LinkedHashMap<>();
        if (text == null) return out;
        for (String line : text.split("\n")) {
            String[] parts = line.split("\t", 3);
            if (parts.length < 2 || !isKey(parts[0])) continue;
            if ("0".equals(parts[1])) out.put(parts[0], null);
            else if ("1".equals(parts[1]) && parts.length == 3) out.put(parts[0], parts[2]);
        }
        return out;
    }

    private static boolean isKey(String key) {
        for (String k : KEYS) if (k.equals(key)) return true;
        return false;
    }
}
