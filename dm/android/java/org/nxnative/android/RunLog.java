package org.nxnative.android;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.io.Writer;
import java.nio.charset.StandardCharsets;
import java.util.regex.Pattern;

// Only diagnostics from two fixed files. Never traverse the app directory or copy
// arbitrary settings, dumps, game archives, save files or system-wide logcat.
final class RunLog {
    static final int HEAD = 128 * 1024, TAIL = 1024 * 1024;
    // front_android.c adds an optional timestamp before dm.h's LOG prefix.
    // Also accept direct writes and older logs that have no [dm] marker.
    private static final Pattern EVENT = Pattern.compile(
        "^(?:\\[ *[0-9]+\\.[0-9]+\\] )?(?:\\[dm\\] )?(?:\\[RED\\] )?(?:"
        + "\\[(?:fg|perf|front|hud|npu|pace)\\] |"
        + "\\[vk\\] (?:DM_VK_(?:NPU|FG|UPSCALER)|upscaler|anti-aliasing|FXAA|GPU|swapchain|pipeline|frame|"
        + "start-up list: |fragment shader [0-9a-fA-F]{16}: inputs at locations |driver ID [0-9]+: |the GPU |nn::vi's vsync event )|"
        + "\\[nvn\\] (?:frame rate: |unlocked frame rate: |3D resolution |thermal state |"
        + "present (?:cap|tick) |WindowAcquireTexture waited |SyncWait blocked |"
        + "(?:on-screen|timing|frame interval|pipelines) up to frame [0-9]+: )|"
        + "versions: |vulkan: |Vulkan: |start-up list: |gamepad: (?:menu|launcher's DM_)|"
        + "CRASH\\b|FATAL\\b)");
    // Omit lines that could identify input files, typed text, accounts, credentials
    // or key material. Shader identifiers on useful GPU lines are replaced, too.
    private static final Pattern PRIVATE = Pattern.compile(
        "(?i)://|[/\\\\]|@|\\.nup\\b|\\.keys\\b|\\.zip\\b|key|token|secret|credential|"
        + "pass(?:word|phrase)|cookie|authorization|serial=|account|username|uuid|keyboard|"
        + "[0-9a-f]{32}|[a-z0-9+_=\\-]{40}");
    private static final Pattern HASH = Pattern.compile("(?i)[0-9a-f]{16,}");

    // These native counters use " / " as punctuation. Only rewrite their
    // known separators. Ordinary slashes (including paths) still fail PRIVATE.
    private static final Pattern INTERVAL = Pattern.compile("([0-9]) / ([0-9]+ frames, p99 )");

    static String event(String line) {
        if (line.length() > 4096 || !EVENT.matcher(line).find()) return null;
        if (line.indexOf(" / ") >= 0) {
            if (line.contains("[nvn] timing up to frame "))
                line = line.replace(" / p95 ", ", p95 ").replace(" / max ", ", max ");
            else if (line.contains("[nvn] frame interval up to frame "))
                line = INTERVAL.matcher(line).replaceFirst("$1 of $2");
            else if (line.contains("[vk] frame "))
                line = line.replace(" / changed bytes only ", ", changed bytes only ")
                           .replace(" / nothing changed ", ", nothing changed ");
        }
        if (PRIVATE.matcher(line).find()) return null;
        for (int k = 0; k < line.length(); k++) {
            char c = line.charAt(k);
            if (c < 32 || c > 126) return null;
        }
        return HASH.matcher(line).replaceAll("<id>");
    }

    // Only sum complete, disjoint five-second windows, before live changes.
    // Use game frame counts / elapsed time rather than averaging FPS.
    private static final class Comparison {
        static final Pattern SAMPLE = Pattern.compile(
            "\\[perf\\] compare mode=(new|base) (rows=([0-9]{1,4}) cap=[0-9]{1,3} fg=[01] hz=[0-9]{1,3} driver=(system|custom) config=[a-f0-9]{8})"
            + " ms=([0-9]{1,8}\\.[0-9]{3}) frames=([0-9]{1,7}) intervals=([0-9]{1,7}) over37=([0-9]{1,7}) over50=([0-9]{1,7}) peak_ms=([0-9]{1,8}\\.[0-9]{3})$");
        String mode, profile;
        boolean mixed, fixedSystem;
        int windows;
        long frames, intervals, late, slow;
        double elapsed, peak;
        void add(String line) {
            if (!line.contains("[perf] compare mode=")) return;
            java.util.regex.Matcher m = SAMPLE.matcher(line);
            if (!m.find()) return;
            double ms = Double.parseDouble(m.group(5)), max = Double.parseDouble(m.group(10));
            int n = Integer.parseInt(m.group(6)), count = Integer.parseInt(m.group(7));
            int l = Integer.parseInt(m.group(8)), b = Integer.parseInt(m.group(9));
            if (ms < 4500 || count < 1 || n > ms || count > ms || b > l || l > count || max > ms) return;
            if (windows == 0) {
                mode = m.group(1);
                profile = m.group(2);
                fixedSystem = !"0".equals(m.group(3)) && "system".equals(m.group(4));
            }
            if (!mode.equals(m.group(1)) || !profile.equals(m.group(2))) mixed = true;
            windows++;
            frames += n;
            intervals += count;
            late += l;
            slow += b;
            elapsed += ms;
            peak = Math.max(max, peak);
        }
        double fps() { return 1000.0 * frames / elapsed; }
        double latePct() { return 100.0 * late / intervals; }
        void summary(Writer out) throws IOException {
            if (windows == 0) return;
            if (mixed) { out.write("[compare] mixed profiles, see individual windows\n"); return; }
            out.write(String.format(java.util.Locale.ROOT,
                "[compare] mode=%s %s windows=%d seconds=%.2f game_fps=%.2f gap_over37_5_pct=%.2f gap_over50_pct=%.2f peak_ms=%.2f\n",
                mode, profile, windows, elapsed / 1000, fps(), latePct(), 100.0 * slow / intervals, peak));
        }
        void compare(Comparison previous, Writer out) throws IOException {
            if (windows == 0 || previous.windows == 0 || mode.equals(previous.mode)) return;
            if (mixed || previous.mixed || !fixedSystem || !profile.equals(previous.profile)
                    || windows < 6 || previous.windows < 6) {
                out.write("[compare] no delta: need matching fixed resolution, system driver, settings and 6 windows per mode\n");
                return;
            }
            Comparison b = mode.equals("base") ? this : previous, a = b == this ? previous : this;
            out.write(String.format(java.util.Locale.ROOT,
                "[compare] new_minus_base game_fps=%+.2f gap_over37_5_pp=%+.2f gap_over50_pp=%+.2f (sampled, scene and temperature unverified)\n",
                a.fps() - b.fps(), a.latePct() - b.latePct(),
                100.0 * a.slow / a.intervals - 100.0 * b.slow / b.intervals));
        }
    }

    static int write(File dir, Writer out) throws IOException {
        File root = dir.getCanonicalFile();
        Comparison now = new Comparison(), prev = new Comparison();
        int n = section(root, "log.txt", out, now) + section(root, "log.prev.txt", out, prev);
        now.compare(prev, out);
        return n;
    }

    private static int section(File dir, String name, Writer out, Comparison stats) throws IOException {
        out.write("\n--- " + name + " ---\n");
        File file = new File(dir, name);
        if (!file.isFile() || !file.getCanonicalFile().equals(file)) {
            out.write("Unavailable\n");
            return 0;
        }
        try (RandomAccessFile input = new RandomAccessFile(file, "r")) {
            long size = input.length();  // Snapshot the length even if gameplay continues.
            int count;
            if (size > HEAD + TAIL) {
                count = window(input, 0, HEAD, out, stats);
                out.write("[... middle of long run omitted ...]\n");
                count += window(input, size - TAIL, TAIL, out, stats);
            } else {
                count = window(input, 0, (int)size, out, stats);
            }
            out.write("Selected records: " + count + "\n");
            if (count == 0) {
                out.write(size == 0 ? "Source file is empty.\n"
                        : "No complete matching diagnostics in sampled windows (source bytes: "
                        + size + "). Raw lines omitted.\n");
            }
            stats.summary(out);
            return count;
        }
    }

    private static int window(RandomAccessFile input, long start, int size, Writer out, Comparison stats) throws IOException {
        input.seek(start);
        byte[] buf = new byte[size];
        input.readFully(buf);
        int count = 0, begin = 0;
        // Discard a partial first line from a tail and an in-flight final line.
        boolean complete = start == 0;
        for (int i = 0; i < size; i++) if (buf[i] == '\n') {
            int end = i > begin && buf[i - 1] == '\r' ? i - 1 : i;
            if (complete && end - begin <= 4096) {
                String record = event(new String(buf, begin, end - begin, StandardCharsets.UTF_8));
                if (record != null) {
                    stats.add(record);
                    out.write(record);
                    out.write('\n');
                    count++;
                }
            }
            complete = true;
            begin = i + 1;
        }
        return count;
    }
}
