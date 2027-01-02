package org.nxnative.android;

import android.content.Intent;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Locale;

/** JVM-only checks, using android.jar for constants. No app data or network needed. */
public class LauncherHomeTest {
    static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }
    public static void main(String[] args) throws Exception {
        java.nio.file.Path dir = java.nio.file.Files.createTempDirectory("pipeline");
        try {
            String stock = "pipeline.cache.fp0";
            String custom = stock + ".Test-driver.libvulkan.so";
            for (String name : new String[] {stock+".keys4", stock+".ckeys1", stock+".met4",
                    stock+".g12345678.s0.new", custom+".g12345678.s0", custom+".g12345678.s1"})
                java.nio.file.Files.write(dir.resolve(name), new byte[]{1});
            check(!Launcher.hasDriverCache(dir.toFile(), stock), "custom cache is not system cache");
            check(Launcher.hasDriverCache(dir.toFile(), custom), "paired custom shards");
            java.nio.file.Files.write(dir.resolve(stock+".g12345678.s0"), new byte[]{1});
            java.nio.file.Files.write(dir.resolve(stock+".gabcdef01.s1"), new byte[]{1});
            java.nio.file.Files.createFile(dir.resolve(stock+".g12345678.s1"));
            check(!Launcher.hasDriverCache(dir.toFile(), stock), "empty or mismatched shards");
            java.nio.file.Files.write(dir.resolve(stock+".g12345678.s1"), new byte[]{1});
            check(Launcher.hasDriverCache(dir.toFile(), stock), "paired system shards");
        } finally {
            for (java.io.File f : dir.toFile().listFiles()) java.nio.file.Files.delete(f.toPath());
            java.nio.file.Files.delete(dir);
        }
        check(ControllerRumble.testLevel("0", "3") < 0, "disable beats test strength");
        check(ControllerRumble.testLevel("1", "0") == 0 && ControllerRumble.testLevel("1", "-1") == 0, "silent gain");
        check(ControllerRumble.testLevel(null, null) == .6f && ControllerRumble.testLevel("1", "0.5") == .3f, "test gain");
        check(ControllerRumble.testLevel("1", "3") == 1 && ControllerRumble.testLevel("1", "NaN") == .6f, "test clamp");
        boolean ko = "ko".equals(Locale.getDefault().getLanguage());
        check(UiLang.ko() == ko && UiLang.t("en", "ko").equals(ko ? "ko" : "en"), "system locale");
        checkUpscaling(ko);
        checkNpuStatus(ko);
        checkTextures(ko);
        checkExperiments(ko);
        check(Launcher.gsrLabels().length == 4, "GSR sharpness presets");
        check(Launcher.presetSummary(PerfPreset.FG60).contains(ko ? "원본 30 유지가 전제" : "hold 30"),
            "FG 60 summary states the source-30 premise without an SGSR claim");
        long[] classes = {16L << 30, 12L << 30, 8L << 30};
        for (int i = 1; i <= classes.length; i++) {
            Launcher.Setting ram = Launcher.ramSaverSetting(classes[i-1]);
            check("auto".equals(ram.def) && "DM_VK_RAM_SAVER".equals(ram.key), "RAM saver defaults to auto");
            check(ram.labels[0].equals((ko ? "자동" : "Auto") + " (" + ram.labels[i] + ")"), "RAM class preview");
            check(Integer.toString(i-1).equals(ram.values[i]), "RAM saver mode order");
            for (String mode : ram.values) check(mode.equals(Launcher.nearest(ram, mode)), "RAM setting roundtrip");
            check("auto".equals(Launcher.nearest(ram, "9")), "invalid RAM setting");
        }
        check(Launcher.ramSaverSetting(0).labels[0].equals(ko ? "자동" : "Auto"), "unknown RAM class");
        for (int i = 0; i < Launcher.GSR_LEVELS.length; i++)
            check(Math.round(10 * Float.parseFloat(Launcher.GSR_SHARP_VALUES[i])) == Launcher.GSR_LEVELS[i], "SGSR panel roundtrip");
        check(LiveSettings.hudMode("wide", "1") == 3, "wide HUD beats a legacy FPS preference");
        check(LiveSettings.hudMode("1", null) == 2 && LiveSettings.hudMode("fps", null) == 1, "existing HUD settings");
        check(LiveSettings.hudMode("0", null) == 0, "disabled HUD");
        String main = Intent.ACTION_MAIN;
        check(Launcher.isAppLaunch(main, true, Intent.FLAG_ACTIVITY_NEW_TASK, false), "fresh app icon");
        check(!Launcher.isAppLaunch(main, false, 0, false), "desktop component");
        check(!Launcher.isAppLaunch(main, true, 0, true), "explicit game or test arguments");
        check(!Launcher.isAppLaunch(main, true, Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY, false), "recents");
        check(!Launcher.isAppLaunch(Launcher.ACTION_RETURN, true, 0, false), "return to launcher");
        check(!Launcher.isAppLaunch(null, true, 0, false), "missing action");
        check(!Launcher.recentAttempt(1000, 0), "first attempt");
        check(Launcher.recentAttempt(9000, 8000), "crash protection");
        check(!Launcher.recentAttempt(100000, 10000), "guard expires");
        check(!Launcher.recentAttempt(1000, 1500), "clock reset");
        check(Launcher.gameLanguage(null, "ko").def.equals("ko"), "explicit game language");
        check(Launcher.gameLanguage(null, "ja").def.equals("ja"), "independent game language");
        check(Launcher.gameLanguage(null, "ja").labels[12].equals(ko ? "한국어" : "Korean"), "localized options");
        check(Launcher.renderScaleMax(null) == 0, "no table");
        check(Launcher.renderScaleMax("value\t1\n  # RENDER_SCALE\t2\r\n".getBytes(StandardCharsets.UTF_8)) == 2, "scale marker");
        check(Launcher.scaleFromText("ignore # RENDER_SCALE\t2\n") == 0, "inline value");
        check(Launcher.scaleFromText("# RENDER_SCALE\t1") == 1, "no newline");
        String[][] sizes = Launcher.renderSizes("1440x810:1,1280x720:0.88889,1120x630:0.77778", 1080, 1);
        check("810".equals(sizes[0][0]) && sizes[0].length == 3, "render choices carry no Dynamic (1.9.7)");
        int[] levels = Launcher.renderLevels("810,768,720,672,630,576,540,480,420,360");
        check(levels != null && levels[0] == 810 && levels[9] == 360, "variable-resolution levels, host sizes under the game floor included (1.9.10)");
        check(Launcher.renderLevels("810") == null && Launcher.renderLevels("810,x") == null
            && Launcher.renderLevels("480,810") == null && Launcher.renderLevels(null) == null, "no levels, no toggle");
        Launcher.Setting variable = Launcher.variableSetting(levels, "480");
        check("DM_RENDER_FALLBACK".equals(variable.key) && "toggle".equals(variable.kind) && "1".equals(variable.def),
            "variable resolution is a toggle, on by default");
        check(variable.label.equals(ko ? "가변 해상도" : "Variable resolution"), "variable-resolution label");
        check(variable.note.contains("480p"), "the toggle note names the default floor, the game's own 480p (under it is opt-in since 1.9.11)");
        check(Launcher.variableFloor(levels, null) == 360 && Launcher.variableFloor(levels, "x") == 360
            && Launcher.variableFloor(levels, "480") == 480, "no game floor named: the smallest level is the floor");
        String[] mig = Launcher.legacyDynamic("dynamic", "810,768,720,672,630,576,540,480,420,360");
        check(mig != null && "810".equals(mig[0]) && "1".equals(mig[1]), "saved Dynamic migrates to the 810 ceiling, toggle on");
        check(Launcher.legacyDynamic("630", "810,480") == null && Launcher.legacyDynamic("dynamic", "810") == null,
            "only a saved Dynamic with levels migrates");
        check(java.util.Arrays.asList(LiveSettings.LIVE).contains("DM_RENDER_FALLBACK"), "the toggle is a live setting");
        check("1120 × 630 (58 %)".equals(sizes[1][2]) && "630".equals(sizes[0][2]), "630p label and rows");
        Launcher.Setting rows = new Launcher.Setting("DM_RENDER_ROWS", "choice", "Game", "", "");
        rows.values = sizes[0];
        check("630".equals(Launcher.nearest(rows, "540")), "migrate fixed 540p");
        check("630".equals(Launcher.nearest(rows, "648")), "migrate fixed 648p");
        check("630".equals(Launcher.nearest(rows, "630")), "keep 630p");
        check("720".equals(Launcher.nearest(rows, "720")), "keep 720p");
        check("630".equals(Launcher.rowsOfScale(sizes, "0.66667")), "legacy 540p scale");
        check("630".equals(Launcher.rowsOfScale(sizes, "0.8")), "legacy 648p scale");
        check("720".equals(Launcher.rowsOfScale(sizes, "0.88889")), "keep 720p scale");
        check(sizes[1][0].endsWith(ko ? "기본)" : "Original)"), "localized resolution");
        // Docked mode keeps its own 864p default: the handheld preset's
        // 630p must not overwrite it, and every other default applies.
        check("864".equals(Launcher.dockSizes()[3][0]), "dock default is 864p");
        check(!Launcher.defaultApplies("DM_RENDER_ROWS", true), "handheld rows default skips docked mode");
        check(Launcher.defaultApplies("DM_RENDER_ROWS", false), "handheld rows default applies handheld");
        check(Launcher.defaultApplies("DM_VK_FG", true), "other defaults apply docked");
        // The preset's generation default only where 30 fps splits evenly.
        check(Launcher.fgPresetFits(30, 60) && Launcher.fgPresetFits(30, 119.88f) && Launcher.fgPresetFits(30, 240),
            "generation preset fits even 30 fps holds");
        check(!Launcher.fgPresetFits(30, 90) && !Launcher.fgPresetFits(30, 144) && !Launcher.fgPresetFits(30, 165),
            "generation preset stays off uneven refreshes");
        check(!Launcher.fgPresetFits(40, 120) && !Launcher.fgPresetFits(0, 120) && !Launcher.fgPresetFits(30, 0),
            "generation preset needs the 30 fps cap on a known refresh");
        String[] limits = {"0", "60", "40", "30", "24", "20"};
        check(Launcher.fpsChoices(120, 30)[1][0].equals(ko ? "제한 해제" : "Unlocked"), "localized frame rate");
        for (float hz : new float[] {Float.NaN, Float.POSITIVE_INFINITY, 0, 48, 300})
            check(java.util.Arrays.equals(Launcher.fpsChoices(hz, 30)[0], limits), "unknown mode fallback");
        for (float hz : new float[] {59.94f, 60, 89.9f, 90, 119.88f, 120, 120.7f, 144, 165, 240}) {
            Launcher.Setting cap = Launcher.frameRateSetting(hz, "30");
            String[] expected = hz < 61 ? new String[] {"0","60","30","20"}
                              : hz < 91 ? new String[] {"0","45","30","23"}
                              : hz < 122 ? limits
                              : hz == 144 ? new String[] {"0","48","36","30","24","21"}
                              : hz == 165 ? new String[] {"0","55","41","33","30","24","21"}
                              : new String[] {"0","60","48","40","34","30","27","24","22","20"};
            check(java.util.Arrays.equals(cap.values, expected), "whole display intervals at " + hz);
            check("30".equals(cap.def) && "30".equals(Launcher.nearest(cap, cap.def)), "keep 30 at " + hz);
            check("30".equals(Launcher.frameRateSetting(hz, null).def), "missing cap defaults to 30");
            check("0".equals(Launcher.frameRateSetting(hz, "0").def), "keep unlocked");
            for (String kept : limits) check(kept.equals(Launcher.nearest(cap, kept)), "preserve " + kept);
            check(cap.note.contains("Hz") && cap.note.contains(ko ? "자동" : "automatically"), "refresh and auto note");
            check(Launcher.indexOf(Launcher.frameRateSetting(hz, "37").values, "37") >= 0, "keep custom");
            check("37".equals(Launcher.nearest(cap, "37")), "keep side-menu value across a mode change");
        }
        check("30 → 28.8 FPS".equals(Launcher.fpsLabel(144,30)), "144 Hz effective limit");
        check("30 → 27.5 FPS".equals(Launcher.fpsLabel(165,30)), "165 Hz effective limit");
        check("40 → 30 FPS".equals(Launcher.fpsLabel(90,40)), "kept request in a new mode");
        check("60 FPS".equals(Launcher.fpsLabel(59.94f,60)), "fractional panel tolerance");
        check(Launcher.fpsHold(90,23) == 4 && Launcher.fpsHold(90,22) == 5, "integer cap encoding");
        for (int i = 5880; i <= 24050; ++i) {
            float hz = i / 100f;
            int prev = 0;
            for (String request : Launcher.fpsChoices(hz,30)[0]) {
                int value = Integer.parseInt(request);
                if (value == 0) continue;
                int hold = (int)Math.ceil(hz / (value * 1.01));
                check(hold > prev && value >= 20 && value <= 60, "unique effective limits at " + hz);
                prev = hold;
            }
        }
        System.out.println("PASS: display-aware FPS choices, preserved requests and effective labels");
        System.out.println("PASS: launcher skip, return, recovery and display settings in " + (ko ? "Korean" : "English"));
    }

    static void checkTextures(boolean ko) throws Exception {
        Launcher.Setting scene = Launcher.sceneSetting();
        check("DM_SCENE_LAB".equals(scene.key) && "toggle".equals(scene.kind), "scene option");
        check(scene.label.equals(ko ? "장면 전환 최적화" : "Scene transition optimization"), "scene label");
        check("E".equals(scene.on) && "A".equals(scene.off) && "E".equals(scene.def), "combined scene default");
        check("E".equals(Launcher.nearest(scene, scene.def)) && "A".equals(Launcher.nearest(scene, "A"))
              && "A".equals(Launcher.nearest(scene, "B")), "preserve opt-out and reject unsupported selections");
        Launcher.Setting s = Launcher.textureCacheSetting();
        check("DM_VK_TEXTURE_CACHE_GB".equals(s.key) && "4".equals(s.def), "default texture limit");
        check("choice".equals(s.kind) && java.util.Arrays.equals(s.values, new String[]{"0","4","8"}),
            "texture cache limits");
        check(s.labels.length == s.values.length && s.labels[0].equals(ko ? "끄기" : "Off"), "localized off");
        String[] limits = OptionHints.picker(s.key, s.values, s.labels);
        check(limits[1].contains(ko ? "기본" : "Default") && limits[2].equals("8 GB"), "4 GB default");
        check("4".equals(Launcher.nearest(s,"2")) && "8".equals(Launcher.nearest(s,"16")) &&
              "8".equals(Launcher.nearest(s,"32")), "migrate obsolete cache limits");
        for (String limit : s.values) check(limit.equals(Launcher.nearest(s, limit)), "keep texture limit");
        check("4".equals(Launcher.nearest(s, "7")) && "4".equals(Launcher.nearest(s, "bad")), "invalid cache limit");
        check("0 B".equals(TextureCache.format(0)) && "32.00 GB".equals(TextureCache.format(32L << 30)), "64-bit usage");

        Path home = Files.createTempDirectory("texture-test");
        try {
            Path parent = home.resolve("cache"), dir = parent.resolve("textures-v1");
            Path lock = parent.resolve("textures-v1.lock");
            check(TextureCache.size(home.toFile()) == 0 && !Files.exists(parent), "read-only empty scan");
            Path saves = Files.createDirectory(home.resolve("saves"));
            Path save = Files.write(saves.resolve("slot0"), new byte[]{7});
            Path data = Files.createDirectories(dir.resolve("shard")).resolve("sample.tdc");
            Files.write(parent.resolve("pipeline.cache"), new byte[]{9});
            Files.write(data, new byte[1256]);
            Files.write(dir.resolve("order.v1"), new byte[24]);
            Files.createSymbolicLink(dir.resolve("link"), saves);
            check(TextureCache.size(home.toFile()) == 1280, "count only stored bytes, including index");
            try (java.nio.channels.FileChannel ch = java.nio.channels.FileChannel.open(lock,
                    java.nio.file.StandardOpenOption.WRITE, java.nio.file.StandardOpenOption.CREATE);
                 java.nio.channels.FileLock held = ch.lock()) {
                check(!TextureCache.clear(home.toFile()) && Files.exists(data), "active cache stays intact");
            }
            check(TextureCache.clear(home.toFile()) && TextureCache.size(home.toFile()) == 0, "clear stored textures");
            check(Files.exists(lock) && !Files.exists(data) && !Files.exists(dir.resolve("order.v1")), "keep lock outside store");
            Files.delete(dir);
            Files.createSymbolicLink(dir, saves);
            try { TextureCache.clear(home.toFile()); throw new AssertionError("followed linked store"); }
            catch (java.io.IOException expected) {}
            Files.delete(dir);
            Files.createDirectory(dir);
            Files.delete(lock);
            Files.createSymbolicLink(lock, save);
            try { TextureCache.clear(home.toFile()); throw new AssertionError("followed linked lock"); }
            catch (java.io.IOException expected) {}
            Files.move(parent, home.resolve("parked"));
            Files.createSymbolicLink(parent, saves);
            try { TextureCache.clear(home.toFile()); throw new AssertionError("followed linked parent"); }
            catch (java.io.IOException expected) {}
            check(Files.readAllBytes(save)[0] == 7 && Files.readAllBytes(home.resolve("parked/pipeline.cache"))[0] == 9,
                  "saves and shader cache preserved");
            System.out.println("PASS: texture limits, compressed size, exclusive clearing and path isolation");
        } finally {
            try (java.util.stream.Stream<Path> files = Files.walk(home)) {
                for (Path path : files.sorted(java.util.Comparator.reverseOrder()).toArray(Path[]::new)) Files.delete(path);
            }
        }
    }

    // The Experiments section (ExperimentSettings.java): the opt-ins default off, the two that
    // already defaulted on keep their defaults (pace borrowing on, set reuse Auto and omitted
    // from launcher.txt so the host's device rule decides).
    static void checkExperiments(boolean ko) {
        java.util.List<Launcher.Setting> rows = ExperimentSettings.define(true, "0");
        java.util.Map<String, Launcher.Setting> byKey = new java.util.HashMap<>();
        for (Launcher.Setting s : rows) {
            check(ExperimentSettings.SECTION.equals(s.section), "experiment section for " + s.key);
            check(s.label != null && !s.label.isEmpty() && s.note != null && s.note.length() > 40,
                "experiment label and risk note for " + s.key);
            check(byKey.put(s.key, s) == null, "one row per experiment key " + s.key);
        }
        // 1.9.19 cleanup: the NPU output copy (measured slower), dynamic shadow (no live effect
        // path), turbo (a device-wide duplicate of the floor) and the render floor (no measured
        // gain) rows are gone; env.txt can still set their keys for a retest.
        String[] expected = {"DM_NVN_LATCH_SPEC", "DM_VK_SET_REUSE", "DM_VK_PACE_BORROW",
            "DM_VK_GPU_FLOOR", "DM_VK_GPU_CLOCK_DYN", "DM_VK_UCLAMP_MIN", "DM_VK_FG_ODD_GRID", "DM_VK_FG_REBASE",
            "DM_VK_FG_QUALITY", "DM_VK_MIP_STREAM"};
        check(rows.size() == expected.length, "experiment rows offered handheld");
        for (int i = 0; i < expected.length; i++)
            check(expected[i].equals(rows.get(i).key), "experiment order " + expected[i]);
        for (String key : new String[] {"DM_NVN_LATCH_SPEC",
                "DM_VK_GPU_CLOCK_DYN", "DM_VK_UCLAMP_MIN", "DM_VK_FG_ODD_GRID",
                "DM_VK_FG_REBASE",
                "DM_VK_FG_QUALITY", "DM_VK_MIP_STREAM"})
            check("0".equals(byKey.get(key).def), key + " defaults off");
        check("1".equals(byKey.get("DM_VK_PACE_BORROW").def), "pace borrowing keeps its on default");
        Launcher.Setting reuse = byKey.get("DM_VK_SET_REUSE");
        check("auto".equals(reuse.def) && "auto".equals(reuse.omit)
            && java.util.Arrays.equals(reuse.values, new String[] {"auto", "1", "0"}),
            "set reuse defaults to Auto, omitted so the Adreno 830 rule stands");
        check("0".equals(byKey.get("DM_VK_GPU_FLOOR").def) && "100".equals(byKey.get("DM_VK_GPU_FLOOR").on),
            "GPU clock floor keeps the profile default and its 100 on value");
        check(byKey.get("DM_NVN_LATCH_SPEC").label.contains(ko ? "투기" : "speculative"),
            "mapped latch label localized");
        check(byKey.get("DM_NVN_LATCH_SPEC").note.contains(ko ? "다시 시도" : "retries"),
            "mapped latch note says a soft end cools down and retries");
        check(byKey.get("DM_VK_GPU_CLOCK_DYN").note.contains(ko ? "발열" : "heat")
                && byKey.get("DM_VK_GPU_CLOCK_DYN").note.contains(ko ? "재시작" : "Restart"),
            "dynamic GPU clock note names the heat risk and restart");
        check(byKey.get("DM_VK_GPU_CLOCK_DYN").note.contains(ko ? "함께 켜야" : "alone does nothing"),
            "dynamic GPU clock note says the floor must be on too");
        check(byKey.get("DM_VK_FG_ODD_GRID").note.contains("40")
                && byKey.get("DM_VK_FG_REBASE").note.contains("40")
                && byKey.get("DM_VK_FG_QUALITY").note.contains("30"),
            "FG experiment notes name the cap to test each at");
        check("4".equals(byKey.get("DM_NVN_LATCH_SPEC").on)
            && "3".equals(Launcher.nearest(byKey.get("DM_NVN_LATCH_SPEC"), "3"))
            && "8".equals(Launcher.nearest(byKey.get("DM_NVN_LATCH_SPEC"), "99"))
            && "0".equals(Launcher.nearest(byKey.get("DM_NVN_LATCH_SPEC"), "yes")),
            "mapped latch toggle writes a 4 ms slice, budgets clamp as the host reads them");
        // A saved choice is read as its host reads it, never written through as garbage.
        check("1".equals(Launcher.nearest(byKey.get("DM_VK_FG_QUALITY"), "1"))
            && "0".equals(Launcher.nearest(byKey.get("DM_VK_FG_QUALITY"), "yes")), "exact opt-in only");
        check("1".equals(Launcher.nearest(byKey.get("DM_VK_PACE_BORROW"), "yes"))
            && "0".equals(Launcher.nearest(byKey.get("DM_VK_PACE_BORROW"), "0")), "pace borrow on but for 0");
        check("auto".equals(Launcher.nearest(reuse, "auto")) && "1".equals(Launcher.nearest(reuse, "1"))
            && "0".equals(Launcher.nearest(reuse, "0")) && "auto".equals(Launcher.nearest(reuse, "2")),
            "set reuse choices round-trip, garbage to Auto");
        check("1024".equals(byKey.get("DM_VK_UCLAMP_MIN").on)
            && byKey.get("DM_VK_UCLAMP_MIN").note.contains(ko ? "발열" : "heat")
            && byKey.get("DM_VK_UCLAMP_MIN").note.contains(ko ? "재시작" : "Restart")
            && "512".equals(Launcher.nearest(byKey.get("DM_VK_UCLAMP_MIN"), "512"))
            && "1024".equals(Launcher.nearest(byKey.get("DM_VK_UCLAMP_MIN"), "9999"))
            && "0".equals(Launcher.nearest(byKey.get("DM_VK_UCLAMP_MIN"), "yes")),
            "uclamp toggle writes 1024, values clamp as the host reads them, heat named");
        check(byKey.get("DM_VK_FG_ODD_GRID").note.contains("30"),
            "odd-grid note names the even 30 cap as the uniform generation choice");
        check("50".equals(Launcher.nearest(byKey.get("DM_VK_GPU_FLOOR"), "50")),
            "a GPU floor percentage from env.txt or the menu is kept");
        // No row is mode-specific any more, so docked mode sees the same rows and its profile is
        // untouched; without KGSL the GPU clock rows are not offered at all.
        java.util.List<Launcher.Setting> plain = ExperimentSettings.define(false, null);
        for (Launcher.Setting s : plain)
            check(!"DM_VK_GPU_FLOOR".equals(s.key) && !"DM_VK_GPU_CLOCK_DYN".equals(s.key),
                "unavailable experiment not offered: " + s.key);
        check(plain.size() == expected.length - 2, "rows without KGSL");
        System.out.println("PASS: experiments default off or as before, removed rows stay removed");
    }

    static void checkNpuStatus(boolean ko) {
        String active = "pid=132\nstatus=active\nsuccess=1234\n";
        String waiting = NpuStatus.describe(null, 132, true);
        String previous = NpuStatus.describe(active, 0, true);
        String live = NpuStatus.describe(active, 132, true);
        check(previous.startsWith(ko ? "이전 실행" : "Previous run") && previous.contains("1,234"), "previous NPU activity");
        check(live.startsWith(ko ? "현재 실행" : "Current run") && live.contains("1,234"), "confirmed NPU activity");
        check(NpuStatus.describe(active, 133, true).equals(waiting), "do not reuse a previous process");
        check(NpuStatus.describe(active, 132, false).contains(ko ? "꺼짐" : "off"), "off overrides a pending read");
        for (String data : new String[] {"", active.replace("1234", "0"), active.replace("1234", "-1"),
                active.replace("1234", "x"), active.replace("active", "waiting"), active.replace("active", "off"),
                active.replace("active", "unknown"), "pid=132\nstatus=active\n"})
            check(NpuStatus.describe(data, 132, true).equals(waiting), "no false NPU activity");
        for (String code : new String[] {"device_denied", "device_missing", "watchdog", "failed", "fallback"}) {
            String fallback = NpuStatus.describe(active.replace("active", code), 132, true);
            check(fallback.contains("GPU") && !fallback.contains("1,234"), "fallback beats earlier success " + code);
        }
        System.out.println("PASS: current and prior NPU runtime feedback");
    }

    static void checkUpscaling(boolean ko) {
        java.util.Map<String, String> state = new java.util.HashMap<>(), env = new java.util.HashMap<>();
        String up = UpscaleChoice.UP, npu = UpscaleChoice.NPU;
        for (String mode : LiveSettings.UPS) {
            state.put(up, mode);
            state.put(npu, "0");
            check(UpscaleChoice.action(npu, "npu", state, env) == UpscaleChoice.Action.USE_GAME, "NPU from " + mode);
            check(UpscaleChoice.action(up, mode, state, env) == UpscaleChoice.Action.KEEP, "GPU choice " + mode);
            state.put(npu, "npu");
            check(UpscaleChoice.action(npu, "0", state, env) == UpscaleChoice.Action.KEEP, "manual off keeps game");
            check(UpscaleChoice.action(up, mode, state, env) == ("game".equals(mode)
                    ? UpscaleChoice.Action.KEEP : UpscaleChoice.Action.DISABLE_NPU), "NPU to " + mode);
        }
        env.put(up, "sgsr");
        check(UpscaleChoice.action(npu, "npu", state, env) == UpscaleChoice.Action.LOCKED, "forced GPU");
        check(UpscaleChoice.panelOverride(up, env) && UpscaleChoice.panelOverride(npu, env), "temporary GPU override");
        env.clear();
        env.put(npu, "npu");
        check(UpscaleChoice.action(up, "fsr", state, env) == UpscaleChoice.Action.LOCKED, "forced NPU");
        check(UpscaleChoice.panelOverride(up, env) && UpscaleChoice.panelOverride(npu, env), "temporary NPU override");
        check(!UpscaleChoice.panelOverride("DM_HUD", env), "unrelated menu settings still merge");
        check(UpscaleChoice.action("DM_ANTIALIAS", "fxaa", state, env) == UpscaleChoice.Action.KEEP, "independent AA");
        String[] before = GameMenu.UPS_NAME.clone();
        String[] labels = OptionHints.upscalers(LiveSettings.UPS, GameMenu.UPS_NAME, true);
        check(!OptionHints.upscalers(LiveSettings.UPS, GameMenu.UPS_NAME, false)[0].contains("NPU"), "no NPU hint if unavailable");
        check(java.util.Arrays.equals(before, GameMenu.UPS_NAME), "compact labels unchanged");
        check(labels.length == 4 && labels[0].contains("NPU") && labels[0].contains(ko ? "권장" : "Recommended") && labels[2].contains("FG 60"), "upscaler hints");
        String note = UpscaleChoice.note();
        check(note.contains(ko ? "게임 기본" : "Game") && !note.contains("Odin") && !note.contains("FPS"), "NPU pairing note");
        System.out.println("PASS: upscaler pairing, pinned values and localized recommendations");
    }
}
