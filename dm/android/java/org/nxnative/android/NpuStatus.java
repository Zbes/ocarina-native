package org.nxnative.android;

import android.os.Handler;
import android.widget.TextView;
import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Locale;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.ThreadPoolExecutor;
import java.util.concurrent.TimeUnit;

import static org.nxnative.android.UiLang.t;

// The switch requests NPU work. Only a successful runtime return proves it ran.
// Read the small private snapshot off the UI thread. No timer runs outside the menu.
final class NpuStatus {
    private static final ThreadPoolExecutor READER = new ThreadPoolExecutor(0, 1, 5, TimeUnit.SECONDS,
            new LinkedBlockingQueue<>(), r -> new Thread(r, "npu-status"));
    private final Handler ui;
    private final TextView line;
    private final File file;
    private final int currentPid;  // zero in the launcher, the game process ID in the side menu
    private boolean enabled, reading;
    private int generation;

    NpuStatus(TextView line, Handler ui, File dir, int currentPid, boolean enabled) {
        this.line = line;
        this.ui = ui;
        this.file = new File(dir, "npu-status.txt");
        this.currentPid = currentPid;
        requested(enabled);
    }

    void requested(boolean on) {
        enabled = on;
        generation++;
        line.setText(describe(null, currentPid, on));
        refresh();
    }

    void refresh() {
        if (reading || !enabled) return;
        reading = true;
        final int request = generation;
        READER.execute(() -> {
            String data = null;
            try {
                if (file.isFile() && file.length() <= 512)
                    data = new String(Files.readAllBytes(file.toPath()), StandardCharsets.US_ASCII);
            } catch (IOException | SecurityException ignored) {}
            final String snapshot = data;
            ui.post(() -> {
                reading = false;
                if (generation != request) return;  // the player switched during the read
                String text = describe(snapshot, currentPid, true);
                if (!text.contentEquals(line.getText())) line.setText(text);
            });
        });
    }

    static String describe(String data, int currentPid, boolean enabled) {
        boolean live = currentPid > 0;
        String prefix = live ? t("Current run · ", "현재 실행 · ") : t("Previous run · ", "이전 실행 · ");
        String waiting = prefix + (live ? t("Waiting for NPU work", "NPU 처리 대기 중") : t("No result yet", "기록 없음"));
        String off = prefix + t("NPU off", "NPU 꺼짐");
        if (live && !enabled) return off;
        if (data == null || data.length() > 512) return waiting;
        int pid = 0;
        long success = -1;
        String status = "";
        try {
            for (String field : data.split("\n")) {
                if (field.startsWith("pid=")) pid = Integer.parseInt(field.substring(4));
                else if (field.startsWith("status=")) status = field.substring(7);
                else if (field.startsWith("success=")) success = Long.parseLong(field.substring(8));
            }
        } catch (NumberFormatException invalid) { return waiting; }
        if (pid <= 0 || (live && pid != currentPid) || success < 0) return waiting;
        switch (status) {
            case "off": return live ? waiting : off;
            case "active":
                if (success == 0) return waiting;
                return prefix + (live ? t("NPU active", "NPU 작동 중") : t("NPU confirmed", "NPU 작동 확인"))
                        + String.format(Locale.ROOT, t(" · Successes %,d", " · 성공 %,d회"), success);
            case "device_denied": return prefix + t("GPU fallback · NPU access denied", "GPU 처리 · NPU 접근 거부");
            case "device_missing": return prefix + t("GPU fallback · NPU unavailable", "GPU 처리 · NPU 장치 없음");
            case "failed": return prefix + t("GPU fallback · NPU failed", "GPU 처리 · NPU 오류");
            case "watchdog": return prefix + t("GPU fallback · NPU timed out", "GPU 처리 · NPU 시간 초과");
            case "fallback": return prefix + t("GPU fallback", "GPU 대체 처리");
            case "waiting": return live ? waiting : prefix + t("NPU unconfirmed", "NPU 작동 미확인");
            default: return waiting;
        }
    }
}
