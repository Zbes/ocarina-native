package org.nxnative.android;

import java.util.Arrays;

// Run on the JVM with the launcher's classes and android.jar. No game data needed.
public class GameLanguageTest {
    static byte[] flags(int bits) {
        byte[] data = new byte[0x3030];
        for (int i = 0; i < 4; i++) data[0x302C + i] = (byte) (bits >>> (8 * i));
        return data;
    }

    static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        for (byte[] data : new byte[][] {null, new byte[0x302F], flags(0), flags(1 << 24)}) {
            Launcher.Setting s = Launcher.gameLanguage(data, "ko");
            check("DM_LANG".equals(s.key) && "ko".equals(s.def), "preserve Korean default");
            check(s.values.length == Launcher.LANGUAGES.length && Launcher.indexOf(s.values, "ko") >= 0, "fallback options");
            check("en-US".equals(Launcher.gameLanguage(data, null).def), "default to English");
        }
        check("zh-Hans".equals(Launcher.gameLanguage(null, "zh-CN").def), "legacy Chinese preset");
        check("zh-Hant".equals(Launcher.gameLanguage(null, "zh-TW").def), "legacy Chinese preset");
        check(Launcher.gameLanguage(flags(1), "ko") == null, "only one declared language");
        Launcher.Setting s = Launcher.gameLanguage(flags(1 << 2 | 1 << 12), "en-US");
        check(Arrays.equals(s.values, new String[] {"ja", "ko"}), "honor declared languages");
        check("ja".equals(s.def), "use first available default");
        check("ko".equals(Launcher.nearest(s, "ko")), "retain valid preference");
        check("ja".equals(Launcher.nearest(s, "fr")), "replace stale preference");
    }
}
