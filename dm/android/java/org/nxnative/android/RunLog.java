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
        if (line.contains("[perf] compare mode=") || line.contains("[perf] compare_start ")) return null;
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

    static int write(File dir, Writer out) throws IOException {
        File root = dir.getCanonicalFile();
        return section(root, "log.txt", out) + section(root, "log.prev.txt", out);
    }

    private static int section(File dir, String name, Writer out) throws IOException {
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
                count = window(input, 0, HEAD, out);
                out.write("[... middle of long run omitted ...]\n");
                count += window(input, size - TAIL, TAIL, out);
            } else {
                count = window(input, 0, (int)size, out);
            }
            out.write("Selected records: " + count + "\n");
            if (count == 0) {
                out.write(size == 0 ? "Source file is empty.\n"
                        : "No complete matching diagnostics in sampled windows (source bytes: "
                        + size + "). Raw lines omitted.\n");
            }
            return count;
        }
    }

    private static int window(RandomAccessFile input, long start, int size, Writer out) throws IOException {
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
