package org.nxnative.android;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;
import java.util.regex.Pattern;

/** Lab comparisons use the mode the host actually ran, even when the launcher
 * already has a different choice for next time. Keep only numeric measurements. */
final class SceneLab {
    static final String KEY = "DM_SCENE_LAB";
    static final String[] MODES = {"A", "B", "C", "D", "E"};
    private static final String[] GRAPHICS = {
        "DM_RENDER_ROWS", "DM_RENDER_SCALE", "DM_OPMODE", "DM_WINDOW_ROWS", "DM_FPS_CAP",
        "DM_VK_MIP_STREAM", "DM_VK_FG", "DM_VK_FG_ADAPTIVE", "DM_SHADOW_TIER", "DM_VK_UPSCALER",
        "DM_VK_UPSCALER_SGSR_SHARP", "DM_VK_SGSR_DIRECT", "DM_ANTIALIAS", "DM_VK_GPU_FLOOR",
        "DM_VK_RAM_SAVER", "DM_FAST_CORES", "DM_VK_TEXTURE_CACHE_GB", "DM_VK_NPU", "DM_VK_DRIVER"
    };

    static int index(String mode) {
        for (int i = 0; i < MODES.length; i++) if (MODES[i].equals(mode)) return i;
        return -1;
    }

    // A short comparison tag for launch settings only. Exclude the mode itself.
    static String profile(Map<String,String> chosen, Map<String,String> env, String version) {
        StringBuilder result = new StringBuilder(version);
        for (String k : GRAPHICS) {
            String value = env.containsKey(k) ? env.get(k) : chosen.get(k);
            if (k.equals("DM_RENDER_ROWS") && env.containsKey("DM_RENDER_SCALE") && !env.containsKey(k))
                value = null;
            result.append('\n').append(k).append('=').append(value == null ? "" : value);
        }
        return String.format(Locale.ROOT, "%08x", result.toString().hashCode());
    }

    static final class Run {
        final String mode, profile, input, output;
        final int ms, frames, late, windows, displayLate;
        final double peak, displayPeak;
        final int sampleMs, sampleFrames, sampleLate;
        final double samplePeak;
        final boolean display;
        Run(Map<String,String> fields) {
            mode = fields.get("mode");
            profile = fields.get("profile");
            input = fields.getOrDefault("input", "0x0");
            output = fields.getOrDefault("output", "0x0");
            ms = Integer.parseInt(fields.get("ms"));
            frames = Integer.parseInt(fields.get("frames"));
            late = Integer.parseInt(fields.get("over50"));
            windows = Integer.parseInt(fields.get("windows"));
            displayLate = Integer.parseInt(fields.get("display_over50"));
            peak = Double.parseDouble(fields.get("peak_ms"));
            displayPeak = Double.parseDouble(fields.get("display_peak_ms"));
            display = "1".equals(fields.get("display_valid"));
            sampleMs = Integer.parseInt(fields.getOrDefault("sample_ms","0"));
            sampleFrames = Integer.parseInt(fields.getOrDefault("sample_frames","0"));
            sampleLate = Integer.parseInt(fields.getOrDefault("sample_late","0"));
            samplePeak = Double.parseDouble(fields.getOrDefault("sample_peak","0"));
        }
        double fps() { return frames * 1000.0 / ms; }
        double perMinute() { return late * 60000.0 / ms; }
        String record() {
            return String.format(Locale.ROOT, "mode=%s profile=%s ms=%d frames=%d over50=%d peak_ms=%.3f "
                + "display_valid=%d display_over50=%d display_peak_ms=%.3f windows=%d input=%s output=%s",
                mode, profile, ms, frames, late, peak, display ? 1 : 0, displayLate, displayPeak, windows, input, output)
                + String.format(Locale.ROOT, " sample_ms=%d sample_frames=%d sample_late=%d sample_peak=%.3f",
                                sampleMs, sampleFrames, sampleLate, samplePeak);
        }
    }

    private static final Pattern TAG = Pattern.compile("0|[0-9a-fA-F]{8}");
    private static final Pattern SIZE = Pattern.compile("[0-9]{1,5}x[0-9]{1,5}");
    static Run parse(String text) {
        if (text == null || text.length() > 1024) return null;
        Map<String,String> fields = new HashMap<>();
        for (String item : text.split(" ")) {
            int eq = item.indexOf('=');
            if (eq <= 0 || fields.put(item.substring(0, eq), item.substring(eq + 1)) != null) return null;
        }
        if (index(fields.get("mode")) < 0 || !TAG.matcher(fields.getOrDefault("profile","")).matches()) return null;
        try {
            Run r = new Run(fields);
            if (r.sampleMs < 0 || r.sampleMs > r.ms || r.sampleFrames < 0 || r.sampleFrames > r.frames ||
                r.sampleLate < 0 || r.sampleLate > r.late || !(r.samplePeak >= 0 && r.samplePeak <= r.peak) ||
                (r.sampleMs > 0 && (r.windows < 6 || r.sampleFrames == 0))) return null;
            if (!SIZE.matcher(r.input).matches() || !SIZE.matcher(r.output).matches() ||
                    r.ms < 1 || r.frames < 1 || r.windows < 1 || r.late < 0 || r.displayLate < 0 ||
                    !(r.peak >= 0 && r.peak <= r.ms + 1) || !(r.displayPeak >= 0 && r.displayPeak <= r.ms + 1))
                return null;
            return r;
        } catch (NumberFormatException | NullPointerException invalid) { return null; }
    }

    // Repeated lab_summary records are cumulative. Read the last complete one
    // from the bounded tail instead of adding overlapping windows together.
    private static final String START = "[perf] lab_summary ";
    private static Run latest(File root, String name) throws IOException {
        File file = new File(root, name);
        if (!file.isFile() || !file.getCanonicalFile().equals(file)) return null;
        try (RandomAccessFile f = new RandomAccessFile(file, "r")) {
            long len = f.length();
            byte[] data = new byte[(int)Math.min(len, 256 * 1024)];
            f.seek(len - data.length);
            f.readFully(data);
            String tail = new String(data, StandardCharsets.UTF_8);
            int end = tail.lastIndexOf('\n');
            while (end > 0) {
                int pos = tail.lastIndexOf('\n', end - 1) + 1;
                if (pos == 0 && len > data.length) break;
                if (end - pos <= 1400) {
                    String line = tail.substring(pos, end).trim();
                    int marker = line.indexOf(START);
                    if (marker >= 0 && RunLog.event(line) != null) {
                        Run run = parse(line.substring(marker + START.length()));
                        if (run != null) return run;
                    }
                }
                end = pos - 1;
            }
        }
        return null;
    }

    // One writer (launcher process), atomic snapshots for the game process
    // exporting diagnostics. No game data or raw log lines enter this file.
    static synchronized Run[] collect(File storage, File logs, boolean save) throws IOException {
        File file = new File(storage, "lab2-results.txt");
        Run[] runs = new Run[MODES.length];
        String prior = "";
        if (file.isFile() && file.length() < 8192) {
            prior = new String(Files.readAllBytes(file.toPath()), StandardCharsets.UTF_8);
            for (String line : prior.split("\n")) {
                Run r = parse(line);
                if (r != null) runs[index(r.mode)] = r;
            }
        }
        File root = logs.getCanonicalFile();
        for (String name : new String[] {"log.prev.txt", "log.txt"}) {
            Run r = latest(root, name);
            if (r != null) runs[index(r.mode)] = r;
        }
        if (save) {
            StringBuilder next = new StringBuilder();
            for (Run r : runs) if (r != null) next.append(r.record()).append('\n');
            if (!next.toString().equals(prior)) {
                File tmp = new File(storage, "lab2-results.tmp");
                Files.write(tmp.toPath(), next.toString().getBytes(StandardCharsets.UTF_8));
                Files.move(tmp.toPath(), file.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
            }
        }
        return runs;
    }
}
