package org.nxnative.android;

import java.io.File;
import java.io.RandomAccessFile;
import java.io.StringWriter;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;

public final class RunLogTest {
    private static void require(boolean value) {
        if (!value) throw new AssertionError();
    }
    private static String capture(File root) throws Exception {
        StringWriter w = new StringWriter();
        RunLog.write(root, w);
        return w.toString();
    }

    public static void main(String[] args) throws Exception {
        String frame = "[  34.567] [fg] source_fps=30 present_fps=60 generated=30 skipped=0 size=1280x720";
        require(frame.equals(RunLog.event(frame)));
        require(RunLog.event("[RED] [fg] no compatible format") != null);
        require(RunLog.event("[  2.000] [RED] [npu] slow run") != null);
        require(RunLog.event("[vk] upscaler network 1234abcd1234abcd replaced by GSR").contains("<id>"));
        require(RunLog.event("[vk] upscaler: AMD FSR 1 (DM_VK_UPSCALER=fsr)") != null);
        for (String privateText : new String[] {"content://picked", "/storage/emulated/0", "D:\\Game",
                "email@example.org", "game.nup", "archive.zip", "ACCESS_TOKEN=hidden", "prod.keys",
                "0123456789abcdef0123456789abcdef", "keyboard input", "password", "\rforged", "name\u0000end"}) {
            require(RunLog.event("[RED] [npu] " + privateText) == null);
        }
        require(RunLog.event("random guest supplied [fg] line") == null);
        Path dir = Files.createTempDirectory("run-log");
        Path current = dir.resolve("log.txt"), previous = dir.resolve("log.prev.txt"), other = dir.resolve("env.txt");
        try {
            require(capture(dir.toFile()).contains("Unavailable"));
            Files.write(other, "[perf] never export settings\n".getBytes(StandardCharsets.UTF_8));
            Files.write(previous, "[perf] previous\r\n[npu] ignored partial".getBytes(StandardCharsets.UTF_8));
            try (RandomAccessFile f = new RandomAccessFile(current.toFile(), "rw")) {
                f.writeBytes("[front] beginning\n");
                f.seek(RunLog.HEAD + 32);
                f.writeBytes("\n[perf] ignored middle\n");
                f.seek(RunLog.HEAD + RunLog.TAIL + 64);
                f.writeBytes("\n" + frame + "\n");
            }
            String body = capture(dir.toFile());
            require(body.contains("beginning") && body.contains("previous") && body.contains(frame));
            require(!body.contains("ignored") && !body.contains("never export"));
            require(body.contains("Selected records: 2") && body.contains("Selected records: 1"));
        } finally {
            Files.deleteIfExists(current);
            Files.deleteIfExists(previous);
            Files.deleteIfExists(other);
            Files.deleteIfExists(dir);
        }
        System.out.println("PASS: two bounded, filtered log windows with no settings or partial lines");
    }
}
