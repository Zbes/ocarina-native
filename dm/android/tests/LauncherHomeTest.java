package org.nxnative.android;

import android.content.Intent;
import java.nio.charset.StandardCharsets;
import java.util.Locale;

/** JVM-only checks, using android.jar for constants. No app data or network needed. */
public class LauncherHomeTest {
    static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }
    public static void main(String[] args) {
        boolean ko = "ko".equals(Locale.getDefault().getLanguage());
        check(UiLang.ko() == ko && UiLang.t("en", "ko").equals(ko ? "ko" : "en"), "system locale");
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
            Launcher.renderSizes("1440x810:1,960x540:0.6667", 1080, 1), "810,720,540");
        check("810".equals(sizes[0][0]) && "dynamic".equals(sizes[0][2]), "preserve render choices");
        check(sizes[1][0].endsWith(ko ? "기본)" : "Original)"), "localized resolution");
        check(Launcher.fpsChoices(120)[1][0].equals(ko ? "제한 해제" : "Unlocked"), "localized frame rate");
        System.out.println("PASS: launcher skip, return, recovery and display settings in " + (ko ? "Korean" : "English"));
    }
}
