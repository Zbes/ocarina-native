package org.nxnative.android;

import java.util.Random;
import java.util.Arrays;
import org.nxnative.android.hud.FrameStats;

public final class HudStatsTest {
    private static void require(boolean ok) { if (!ok) throw new AssertionError(); }

    public static void main(String[] args) {
        HudScale scale = new HudScale();
        require(!scale.update(0) && scale.pixels(95) == 95);
        // Y700: 3040 x 1904 surface, 900p game picture, 1600 x 1002 swapchain.
        require(scale.update((3040L << 32) | 1600));
        require(scale.pixels(3040) == 1600 && scale.pixels(1904) == 1002);
        require(scale.pixels(95) == 50 && scale.pixels(1) == 1);
        require(scale.layoutWidth(3200) == 3040 && scale.layoutWidth(2000) == 2000);
        require(!scale.update((3040L << 32) | 1600));
        for (int swap : new int[]{1280, 1600, 1920, 2560}) {
            require(scale.update((3040L << 32) | swap));
            for (int n = 1; n <= 3040; n++) {
                int px = scale.pixels(n);
                require(px >= 1 && px <= swap && Math.abs(px - n * swap / 3040.0) <= 0.6);
            }
        }
        require(scale.update((3040L << 32) | 3040) && scale.pixels(95) == 95);
        require(!scale.update((1920L << 32) | 2560) && scale.pixels(1920) == 1920);
        require(!scale.update((3040L << 32)) && scale.pixels(115) == 115);
        System.out.println("PASS: HUD display proportions across Android window caps, resume and fallback");
        require(FrameStats.rate(2, 17, 500) == 30f);
        require(FrameStats.rate(4, 34, 500) == 60f);
        require(FrameStats.rate(5, 5, 500) == 0f);
        require(Float.isNaN(FrameStats.rate(-1, 10, 500)));
        require(Float.isNaN(FrameStats.rate(20, 10, 500)));
        require(Float.isNaN(FrameStats.rate(20, 25, 0)));
        // EVEN row: permille from the host, rounded, -1 stays hidden.
        require(FrameStats.evenPct(-1) == -1 && FrameStats.evenPct(0) == 0);
        require(FrameStats.evenPct(754) == 75 && FrameStats.evenPct(755) == 76);
        require(FrameStats.evenPct(1000) == 100 && FrameStats.evenPct(1200) == 100);
        // The generation summary (1.9.8): one line for source, shown and even.
        require(FrameStats.fgSummary(30.2f, 59.8f, 92, true).equals("30→60 · 균일 92%"));
        require(FrameStats.fgSummary(30.2f, 59.8f, 92, false).equals("30→60 · EVEN 92%"));
        require(FrameStats.fgSummary(29.6f, 29.6f, -1, true).equals("30→30"));
        require(FrameStats.fgSummary(Float.NaN, 60f, 100, false).equals("--→60 · EVEN 100%"));

        // The FG status row (1.9.20): generation rate, even share, late share; holds name themselves.
        require(FrameStats.fgStatus(1, 34.4f, 39, 58, true).equals("생성 34/s · 균일 39% · 늦음 58%"));
        require(FrameStats.fgStatus(1, 34.4f, 39, 58, false).equals("GEN 34/s · EVEN 39% · LATE 58%"));
        require(FrameStats.fgStatus(2, 0f, -1, -1, true).equals("홀드(원본 우선) · 균일 -- · 늦음 --"));
        require(FrameStats.fgStatus(3, 0f, 40, -1, false).equals("HOLD (uneven) · EVEN 40% · LATE --"));
        require(FrameStats.fgStatus(1, Float.NaN, -1, -1, false).equals("GEN --/s · EVEN -- · LATE --"));
        require(FrameStats.fgLevel(1, 49) == 0 && FrameStats.fgLevel(1, 50) == 1
            && FrameStats.fgLevel(1, 75) == 2 && FrameStats.fgLevel(2, -1) == 1
            && FrameStats.fgLevel(3, -1) == 1);
        float[] frames = new float[512];
        Random cases = new Random(320);
        FrameStats.Window stats = new FrameStats.Window(frames.length);
        for (int n = frames.length; n >= 0; n--) {
            for (int j = 0; j < n; j++) frames[j] = j % 31 == 1 ? 85 : 8.3f + cases.nextFloat() * 33;
            float[] before = frames.clone();
            stats.update(frames, n);
            require(Arrays.equals(frames, before));
            Arrays.sort(before, 0, n);
            if (n == 0) require(Float.isNaN(stats.medianMs));
            else require(stats.medianMs == (before[(n - 1) / 2] + before[n / 2]) * 0.5f);
            if (n < 10) require(Float.isNaN(stats.lowFps));
            else require(stats.lowFps == 1000f / before[(int)Math.ceil(0.99 * n) - 1]);
        }
        System.out.println("PASS: measured source and output rates, counter resets, 513 HUD windows and sample order");
    }
}
