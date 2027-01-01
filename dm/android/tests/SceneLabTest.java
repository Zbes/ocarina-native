package org.nxnative.android;

import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.HashMap;
import java.util.Map;

public final class SceneLabTest {
    static void check(boolean condition, String problem) {
        if (!condition) throw new AssertionError(problem);
    }

    static String summary(String mode, int frames) {
        return "mode=" + mode + " ms=5000 frames=" + frames + " over50=3 peak_ms=90.250 "
             + "display_over50=4 display_peak_ms=83.3 windows=1 profile=a1295abc display_valid=1 input=1280x720 output=1920x1080";
    }

    static void save(File dir, String name, String text) throws Exception {
        Files.write(new File(dir, name).toPath(), text.getBytes(StandardCharsets.UTF_8));
    }

    public static void main(String[] args) throws Exception {
        for (int i = 0; i < 5; i++) check(SceneLab.index("ABCDE".substring(i, i + 1)) == i, "mode");
        check(SceneLab.index(null) == -1 && SceneLab.index("AB") == -1, "bad selection");
        Map<String,String> settings = new HashMap<>(), overrides = new HashMap<>();
        settings.put("DM_RENDER_ROWS", "720");
        String base = SceneLab.profile(settings, overrides, "1.80.8");
        check(base.matches("[a-f0-9]{8}"), "tag");
        settings.put(SceneLab.KEY, "C");
        check(base.equals(SceneLab.profile(settings, overrides, "1.80.8")), "ignore mode");
        overrides.put("DM_RENDER_ROWS", "630");
        check(!base.equals(SceneLab.profile(settings, overrides, "1.80.8")), "env override");
        check(SceneLab.parse(summary("X", 150)) == null, "bad mode");
        check(SceneLab.parse(summary("D", 0)) == null, "empty run");
        check(SceneLab.parse(summary("D", 150).replace("90.250", "NaN")) == null, "bad metric");
        check(SceneLab.parse(summary("E", 150).replace("a1295abc", "external")) == null, "bad tag");

        File dir = Files.createTempDirectory("lab-results").toFile();
        String prefix = "[  64.244] [dm] [perf] lab_summary ";
        try {
            save(dir, "log.prev.txt", prefix + summary("B", 100) + "\n");
            save(dir, "log.txt", prefix + summary("A", 123) + "\n" + prefix + summary("A", 150)
                         + "\n" + prefix + summary("C", 12) + " secret=value\n" + prefix + summary("D", 10));
            SceneLab.Run[] runs = SceneLab.collect(dir, dir, true);
            check(runs[0].fps() == 30 && runs[0].perMinute() == 36 && runs[0].display, "last complete summary");
            check(runs[1].fps() == 20 && runs[2] == null && runs[3] == null, "filter private and truncated records");
            save(dir, "log.prev.txt", prefix + summary("C", 101) + "\n");
            save(dir, "log.txt", prefix + summary("D", 123).replace("display_valid=1","display_valid=0") + "\n");
            runs = SceneLab.collect(dir, dir, true);
            check(runs[0].frames == 150 && runs[1].frames == 100 && runs[2].frames == 101 && !runs[3].display,
                  "rotation retains older modes");
            save(dir, "log.txt", prefix + summary("E", 137) + "\n");
            runs = SceneLab.collect(dir, dir, false);
            check(runs[4].frames == 137 && runs[4].peak == 90.25 && "1280x720".equals(runs[4].input), "read-only game export");
            String stored = new String(Files.readAllBytes(new File(dir, "lab2-results.txt").toPath()), StandardCharsets.UTF_8);
            String measured = summary("B", 900).replace("ms=5000", "ms=30000").replace("windows=1","windows=6")
                + " sample_ms=30000 sample_frames=900 sample_late=3 sample_peak=90.250";
            check(SceneLab.parse(SceneLab.parse(measured).record()).sampleFrames==900, "sample survives export");
            check(SceneLab.parse(measured.replace("sample_frames=900", "sample_frames=901"))==null, "invalid subset");
            check(!stored.contains("mode=E") && !stored.contains("secret"), "only launcher updates history");
            for (SceneLab.Run r : runs)
                check(RunLog.event("[perf] lab_result " + r.record()) != null, "summary accepted by filter");
        } finally {
            for (File f : dir.listFiles()) Files.delete(f.toPath());
            Files.delete(dir.toPath());
        }
    }
}
