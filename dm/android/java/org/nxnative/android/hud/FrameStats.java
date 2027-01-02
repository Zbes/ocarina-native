// From peanuts-native (github.com/igawa6/peanuts-native, MIT): dev.peanuts.overlay, for the performance overlay (org.nxnative.android.Hud)
package org.nxnative.android.hud;

import java.util.Arrays;

/**
 * PEANUTS: the overlay table's frame-time maths (pure Java): the median, the 1% low, a frame's level against the target, and the histogram's placeholder text.
 * The target is the median of the window, so a 30 fps game aims at 33.3 ms and a 60 fps one at 16.7 ms.
 */
public final class FrameStats {
    private FrameStats() {}

    /** Levels, as Overlay's throttle dot: 0 green, 1 yellow, 2 red */
    public static final int BUCKETS = 8;

    /** Counted frames per second. Ignore a new counter, its reset and a missing time base. */
    public static float rate(long initial, long current, long elapsedMs) {
        if (initial < 0 || current < initial || elapsedMs <= 0) return Float.NaN;
        return (current - initial) * 1000f / elapsedMs;
    }

    /** Even scanout gaps as a whole percent, from the host's permille; -1 when the host has no reading yet */
    public static int evenPct(int permille) {
        return permille < 0 ? -1 : Math.min(100, (permille + 5) / 10);
    }

    /**
     * The frame-generation summary (1.9.8): source fps, the fps actually shown and the even share on one line ("30→60 · EVEN 92%", Korean
     * "30→60 · 균일 92%"), where SENT, OUT and EVEN were three rows a player had to tell apart. A held generation reads "30→30", which is the
     * point. shown is the scanout rate where the compositor reports it, else the submitted rate (Hud); a missing reading is "--" and a
     * missing even share is left off.
     */
    public static String fgSummary(float source, float shown, int evenPct, boolean ko) {
        String s = (Float.isNaN(source) ? "--" : Integer.toString(Math.round(source))) + "→"
                + (Float.isNaN(shown) ? "--" : Integer.toString(Math.round(shown)));
        return evenPct < 0 ? s : s + " · " + (ko ? "균일 " : "EVEN ") + evenPct + "%";
    }

    /**
     * The FG status row (1.9.20): whether generation is running, how many generated frames a
     * second it adds, the even share and how many generated frames land late ("생성 34/s · 균일
     * 39% · 늦음 58%", English "GEN 34/s · EVEN 39% · LATE 58%"). A hold names itself instead of
     * reading as a silent 0. state: 1 generating, 2 adaptive hold, 3 quality hold (front_android.c);
     * a missing rate or share is "--".
     */
    public static String fgStatus(int state, float genRate, int evenPct, int latePct, boolean ko) {
        String head = state == 2 ? (ko ? "홀드(원본 우선)" : "HOLD (source first)")
                : state == 3 ? (ko ? "홀드(불균일)" : "HOLD (uneven)")
                : (ko ? "생성 " : "GEN ") + (Float.isNaN(genRate) ? "--" : Math.round(genRate)) + "/s";
        return head + " · " + (ko ? "균일 " : "EVEN ") + (evenPct < 0 ? "--" : evenPct + "%")
                + " · " + (ko ? "늦음 " : "LATE ") + (latePct < 0 ? "--" : latePct + "%");
    }

    /** The FG row's level: 0 generating cleanly, 1 held or half the generated frames late, 2 most of them late */
    public static int fgLevel(int state, int latePct) {
        if (state == 2 || state == 3) return 1;
        return latePct >= 75 ? 2 : latePct >= 50 ? 1 : 0;
    }

    /** Reuse the HUD's sorting buffer without changing the graph's time order. */
    public static final class Window {
        private final float[] sorted;
        public float medianMs, lowFps;
        public Window(int capacity) { sorted = new float[capacity]; }
        public void update(float[] samples, int n) {
            if (n <= 0) { medianMs = lowFps = Float.NaN; return; }
            System.arraycopy(samples, 0, sorted, 0, n);
            Arrays.sort(sorted, 0, n);
            medianMs = sortedMedian(sorted, n);
            lowFps = n < 10 ? Float.NaN : sortedLow(sorted, n);
        }
    }

    /** Median of ms[0..n) in ms; NaN for no frame */
    public static float median(float[] ms, int n) {
        if (n <= 0) return Float.NaN;
        float[] c = Arrays.copyOf(ms, n);
        Arrays.sort(c);
        return sortedMedian(c, n);
    }
    private static float sortedMedian(float[] c, int n) {
        return n % 2 == 1 ? c[n / 2] : (c[n / 2 - 1] + c[n / 2]) / 2f;
    }

    /**
     * 1000 / the 99th-percentile frame time of ms[0..n) in fps: the value at index ceil(0.99 * n) - 1 of the sorted copy.
     * A percentile, not the mean of the worst 1%, so one long hitch in a 512-frame window does not drag the low down. NaN below 10 frames.
     * ceil(0.99 * n) is computed as the integer (99n + 99) / 100 to avoid floating-point rounding.
     */
    public static float onePercentLowFps(float[] ms, int n) {
        if (n < 10) return Float.NaN;
        float[] c = Arrays.copyOf(ms, n);
        Arrays.sort(c);
        return sortedLow(c, n);
    }
    private static float sortedLow(float[] c, int n) {
        int idx = (99 * n + 99) / 100 - 1;
        float p99 = c[idx];
        return p99 > 0 ? 1000f / p99 : Float.NaN;
    }

    /** The longest DRV value the overlay shows, in chars (the last one is the ellipsis) */
    public static final int MAX_DRIVER = 18;

    /**
     * The short form of a GPU driver's label for the DRV row: every parenthesised group is removed, except that the inner text of the first one is kept when the text
     * before it has no digit ("Turnip (27.0.0)" becomes "Turnip 27.0.0"); then the whole words Adreno, Driver and Vulkan (any case) and any word starting with "@" are
     * dropped, spaces collapsed, and the result trimmed and capped at MAX_DRIVER chars, ending with an ellipsis
     * ("Turnip Adreno Driver T30 (@Mr_Purple_666) (26.3.0-T30-1.4.359)" becomes "Turnip T30").
     */
    public static String shortDriver(String label) {
        if (label == null) return "";
        String s = label.trim();
        int open = s.indexOf('(');
        if (open >= 0) {
            int close = s.indexOf(')', open);
            String head = s.substring(0, open);
            String inner = (close > open ? s.substring(open + 1, close) : s.substring(open + 1)).trim();
            String rest = close > open ? s.substring(close + 1) : "";
            rest = rest.replaceAll("\\([^)]*\\)?", " ");
            s = head.matches(".*\\d.*") || inner.isEmpty() ? head + " " + rest : head + " " + inner + " " + rest;
        }
        s = s.replaceAll("(?i)(^|\\s)(adreno|driver|vulkan|@\\S*)(?=\\s|$)", " ");
        s = s.replaceAll("\\s+", " ").trim();
        return s.length() > MAX_DRIVER ? s.substring(0, MAX_DRIVER - 1) + '\u2026' : s;
    }

    /** 0 when the frame took up to 115 % of the target, 2 from twice the target, else 1 */
    public static int level(float ms, float target) {
        if (ms <= target * 1.15f) return 0;
        if (ms >= target * 2f) return 2;
        return 1;
    }

    /** The label colours by group: FPS (and THR, FT, 1%L), GPU, CPU, NPU, TEMP (the SoC) and BAT, GAME and RAM, DRV; any other label is grey */
    public static final int LABEL_FPS = 0xFF7FD4FF, LABEL_GPU = 0xFFA5E37A, LABEL_CPU = 0xFF5FA8FF, LABEL_NPU = 0xFFF2D35B, LABEL_SOC = 0xFFFF9E5E, LABEL_MEM = 0xFFE58CFF,
            LABEL_DEFAULT = 0xFFB0B0B0;

    /** The colour of a row's label, by its text (Hud) */
    public static int labelColor(String label) {
        switch (label) {
            case "FPS": case "FG": case "THR": case "FT": case "1%L": return LABEL_FPS;
            case "GPU": return LABEL_GPU;
            case "CPU": return LABEL_CPU;
            case "NPU": return LABEL_NPU;
            case "TEMP": case "BAT": return LABEL_SOC;
            case "GAME": case "RAM": return LABEL_MEM;
            default: return LABEL_DEFAULT;
        }
    }

    /** BAT's status from the battery temperature: 0 up to 42 °C, 1 (yellow) above 42, 2 (red) above 45; no reading (NaN) is 0 */
    public static int batteryLevel(float tempC) {
        return tempC > 45f ? 2 : tempC > 42f ? 1 : 0;
    }

    /** RAM's status: 2 when the system reports low memory, 1 (yellow) when more than 85 % of the total is in use, else 0 */
    public static int ramLevel(long used, long total, boolean low) {
        if (low) return 2;
        return total > 0 && (double) used / total > 0.85 ? 1 : 0;
    }

    /** The bar's height class, 0..7: 0 for a frame of no time, 7 from twice the target */
    public static int bucket(float ms, float target) {
        if (!(target > 0) || !(ms > 0)) return 0;
        return Math.min(BUCKETS - 1, (int) (ms / (target * 2f) * BUCKETS));
    }

    /** One char a bar, level * 8 + bucket counted from 'A': what the histogram span draws, and what makes Overlay.key see a change of the data */
    public static String placeholder(float[] ms, int from, int count, float target) {
        StringBuilder b = new StringBuilder(count);
        for (int i = from; i < from + count; i++) b.append((char) ('A' + level(ms[i], target) * BUCKETS + bucket(ms[i], target)));
        return b.toString();
    }

    public static int bucketOf(char c) { return Math.max(0, c - 'A') % BUCKETS; }

    public static int levelOf(char c) { return Math.min(2, Math.max(0, c - 'A') / BUCKETS); }
}
