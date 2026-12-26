package org.nxnative.android;

import java.util.Random;
import java.util.Arrays;
import org.nxnative.android.hud.FrameStats;

public final class HudStatsTest {
    private static void require(boolean ok) { if (!ok) throw new AssertionError(); }

    public static void main(String[] args) {
        require(FrameStats.rate(2, 17, 500) == 30f);
        require(FrameStats.rate(4, 34, 500) == 60f);
        require(FrameStats.rate(5, 5, 500) == 0f);
        require(Float.isNaN(FrameStats.rate(-1, 10, 500)));
        require(Float.isNaN(FrameStats.rate(20, 10, 500)));
        require(Float.isNaN(FrameStats.rate(20, 25, 0)));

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
