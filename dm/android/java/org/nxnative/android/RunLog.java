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
    private static final Pattern EVENT = Pattern.compile(
        "^(?:\\[ *[0-9]+\\.[0-9]+\\] )?(?:\\[RED\\] )?(?:"
        + "\\[(?:fg|perf|front|hud|npu|pace)\\] |"
        + "\\[vk\\] (?:DM_VK_(?:NPU|FG|UPSCALER)|upscaler|anti-aliasing|FXAA|GPU|swapchain|pipeline|frame)|"
        + "versions: |vulkan: |Vulkan: |start-up list: |gamepad: (?:menu|launcher's DM_)|"
        + "CRASH\\b|FATAL\\b)");
    // Omit lines that could identify input files, typed text, accounts, credentials
    // or key material. Shader identifiers on useful GPU lines are replaced, too.
    private static final Pattern PRIVATE = Pattern.compile(
        "(?i)://|[/\\\\]|@|\\.nup\\b|\\.keys\\b|\\.zip\\b|key|token|secret|credential|"
        + "pass(?:word|phrase)|cookie|authorization|serial=|account|username|uuid|keyboard|"
        + "[0-9a-f]{32}|[a-z0-9+_=\\-]{40}");
    private static final Pattern HASH = Pattern.compile("(?i)[0-9a-f]{16,}");

    static String event(String line) {
        if (line.length() > 4096 || !EVENT.matcher(line).find() || PRIVATE.matcher(line).find()) return null;
        for (int k = 0; k < line.length(); k++) {
            char c = line.charAt(k);
            if (c < 32 || c > 126) return null;
        }
        return HASH.matcher(line).replaceAll("<id>");
    }

    static void write(File dir, Writer out) throws IOException {
        File root = dir.getCanonicalFile();
        section(root, "log.txt", out);
        section(root, "log.prev.txt", out);
    }

    private static void section(File dir, String name, Writer out) throws IOException {
        out.write("\n--- " + name + " ---\n");
        File file = new File(dir, name);
        if (!file.isFile() || !file.getCanonicalFile().equals(file)) {
            out.write("Unavailable\n");
            return;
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
