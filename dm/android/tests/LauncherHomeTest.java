package org.nxnative.android;

import android.content.Intent;
import java.nio.charset.StandardCharsets;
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
        check(Launcher.gsrLabels().length == 4, "GSR sharpness presets");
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
        String[][] sizes = Launcher.withDynamic(
            Launcher.renderSizes("1440x810:1,1280x720:0.88889,1120x630:0.77778", 1080, 1), "810,768,720,672,630,576,540,480");
        check("810".equals(sizes[0][0]) && "dynamic".equals(sizes[0][3]), "preserve render choices");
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
        check("dynamic".equals(Launcher.nearest(rows, "dynamic")), "keep dynamic");
        check(sizes[1][0].endsWith(ko ? "기본)" : "Original)"), "localized resolution");
        String[] limits = {"0", "60", "40", "30", "24", "20"};
        check(Launcher.fpsChoices()[1][0].equals(ko ? "제한 해제" : "Unlocked"), "localized frame rate");
        for (float hz : new float[] {0, 60, 90, 119.88f, 120, 144, 165}) {
            Launcher.Setting cap = Launcher.frameRateSetting(hz, "30");
            check(java.util.Arrays.equals(cap.values, limits), "all frame limits at " + hz);
            check("30".equals(cap.def) && "30".equals(Launcher.nearest(cap, cap.def)), "keep 30 at " + hz);
            check("30".equals(Launcher.frameRateSetting(hz, null).def), "missing cap defaults to 30");
            check("0".equals(Launcher.frameRateSetting(hz, "0").def), "keep unlocked");
            for (String kept : limits) check(kept.equals(Launcher.nearest(cap, kept)), "preserve " + kept);
            check(cap.note.contains("Hz") == (hz > 0), "display mode is informational");
        }
        System.out.println("PASS: all limits including 24 and 30 persisted independently of display mode");
        System.out.println("PASS: launcher skip, return, recovery and display settings in " + (ko ? "Korean" : "English"));
    }
}
