package org.nxnative.android;

import android.app.ActivityManager;
import android.app.AlertDialog;
import android.content.Context;
import android.os.Build;
import android.os.PowerManager;
import android.util.AtomicFile;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.HashMap;
import java.util.Locale;
import java.util.concurrent.atomic.AtomicBoolean;

import static org.nxnative.android.UiLang.t;

/** Launcher-only synthetic comparisons. No game, game settings or game log is read. */
final class TransitionBench {
    private static native String runCase(int which, int trial, int sequence);
    private static final AtomicBoolean running = new AtomicBoolean();
    private static final int MIXED = 4, CASES = MIXED + 1, ROUNDS = 4, LIMIT = 65536;
    private static final String[] IDS = {"vertex_sparse","vertex_overlap","texture","ahb","vulkan","mixed_cold","mixed_spare"};
    private final Launcher launcher;
    private AlertDialog dialog;
    private volatile boolean cancelled;

    TransitionBench(Launcher launcher) { this.launcher = launcher; }
    static String title() { return t("Transition benchmark", "전환 성능 테스트"); }
    // Both orders must be represented for each workload. The mixed
    // fixture supplies a matching spare only in sequences 2 and 3.
    static int groupIndex(int which, int seq) {
        if (which == 0) return seq & 1;
        if (which == MIXED) return seq < 2 ? 5 : 6;
        return which + 1;
    }
    static int trialIndex(int which, int seq, int step) {
        return (which == 0 ? seq >> 1 : seq & 1) ^ step;
    }
    private static String label(int group) {
        switch (group) {
        case 0: return t("Vertex · sparse", "정점 · 일부만 사용");
        case 1: return t("Vertex · heavy overlap", "정점 · 범위 중첩");
        case 2: return t("Texture · 1.4 vs trial", "텍스처 · 1.4와 실험 방식");
        case 3: return t("AHB · 18 → 34 ms lead", "AHB 할당 · 18 → 34ms 선행");
        case 4: return t("System Vulkan · 16 ms lead", "시스템 Vulkan · 16ms 선행");
        case 5: return t("Mixed · 2.5 GiB · cold", "복합 부하 · 여유 버퍼 없음");
        case 6: return t("Mixed · 2.5 GiB · spare", "복합 부하 · 여유 버퍼 있음");
        default: throw new IllegalArgumentException();
        }
    }
    boolean busy() {
        if (!running.get()) return false;
        launcher.toast(t("Wait for the current test to finish.", "현재 테스트가 끝날 때까지 기다려 주세요."));
        return true;
    }
    void cancel() {
        cancelled = true; // complete the current JNI call so it can release its own handles
        if (dialog != null) dialog.dismiss();
        dialog = null;
    }
    private boolean available() {
        if (busy()) return false;
        if (launcher.canBenchmark()) return true;
        launcher.toast(t("Close the game and finish file operations first.", "게임과 파일 작업을 마친 뒤 실행해 주세요."));
        return false;
    }
    void open() {
        if (!available()) return;
        AlertDialog.Builder intro = new AlertDialog.Builder(launcher, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle(title())
            .setMessage(t("Four rounds compare A and B using synthetic data and the system driver. The mixed test processes textures and vertices while preparing a 48 MiB Vulkan image. It models 2.5 GiB of free RAM without filling memory.\n\nTesting stops if the device overheats or you leave. Only the latest report is saved here. Tap Share results to send it.",
                "게임 파일 없이 기본 방식(A)과 실험 방식(B)을 4회 비교합니다. 복합 테스트는 시스템 드라이버로 48MiB 이미지를 준비하며 텍스처와 정점을 처리합니다. 여유 RAM 2.5GiB를 가정하며 기기 메모리를 억지로 채우지 않습니다.\n\n발열이 심하거나 화면을 벗어나면 중단합니다. 최근 결과만 기기에 저장합니다. 전송하려면 완료 후 ‘결과 공유’를 누르세요."))
            .setPositiveButton(t("Start", "테스트 시작"), (d, i) -> start())
            .setNegativeButton(android.R.string.cancel, null);
        if (hasReport(launcher)) intro.setNeutralButton(t("Share last result", "최근 결과 공유"), (d,i) -> GameLogs.benchmark(launcher));
        dialog = intro.show();
    }

    private void start() {
        if (!available() || !running.compareAndSet(false, true)) return;
        cancelled = false;
        LinearLayout box = new LinearLayout(launcher);
        box.setOrientation(LinearLayout.VERTICAL);
        int pad = launcher.px(24);
        box.setPadding(pad, pad, pad, pad);
        TextView line = launcher.text(t("Checking device…", "기기 상태 확인 중…"), 15, Launcher.TEXT, 500);
        ProgressBar progress = new ProgressBar(launcher, null, android.R.attr.progressBarStyleHorizontal);
        progress.setMax(CASES * ROUNDS * 2);
        box.addView(line);
        box.addView(progress, new LinearLayout.LayoutParams(-1, -2));
        AlertDialog active = new AlertDialog.Builder(launcher, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle(title()).setView(box)
            .setNegativeButton(t("Stop", "중단"), (d,i) -> cancel())
            .setOnCancelListener(d -> cancel()).show();
        active.setCanceledOnTouchOutside(false);
        dialog = active;
        Context app = launcher.getApplicationContext();
        Thread worker = new Thread(() -> {
            String result;
            boolean saved = false;
            try {
                System.loadLibrary("transitionbench");
                Report report = measure(app, active, line, progress);
                if (cancelled) return;
                result = report.summary;
                if (report.ran) {
                    saved = save(app, report.log);
                    if (!saved) result += t("\nCould not save this run.", "\n이번 결과를 저장하지 못했습니다.");
                }
            } catch (LinkageError | RuntimeException | OutOfMemoryError error) {
                result = t("Could not complete this test on the device.", "이 기기에서 테스트를 완료하지 못했습니다.");
            } finally {
                running.set(false);
            }
            final String message = result;
            final boolean canShare = saved;
            launcher.runOnUiThread(() -> {
                if (!valid(active)) return;
                active.dismiss();
                AlertDialog.Builder output = new AlertDialog.Builder(launcher, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                    .setTitle(title()).setMessage(message)
                    .setNegativeButton(t("Close", "닫기"), null);
                if (canShare) output.setPositiveButton(t("Share results", "결과 공유"), (d,i) -> GameLogs.benchmark(launcher));
                dialog = output.show();
            });
        }, "transition-benchmark");
        try { worker.start(); }
        catch (RuntimeException | OutOfMemoryError e) {
            running.set(false);
            cancel();
            launcher.toast(t("Could not start the test.", "테스트를 시작하지 못했습니다."));
        }
    }

    private boolean valid(AlertDialog active) {
        return !cancelled && dialog == active && active.isShowing() && !launcher.isFinishing() && !launcher.isDestroyed();
    }

    // Poll before each half of a pair. Never continue with stale memory
    // readings or include an unpaired sample in a median.
    private static String guard(Context c, int which, ActivityManager.MemoryInfo memory) {
        ActivityManager am = c.getSystemService(ActivityManager.class);
        PowerManager pm = c.getSystemService(PowerManager.class);
        if (am == null || pm == null || Build.VERSION.SDK_INT < 29) return "status_unavailable";
        if (!pm.isInteractive()) return "screen_off";
        if (pm.getCurrentThermalStatus() >= PowerManager.THERMAL_STATUS_SEVERE) return "thermal";
        am.getMemoryInfo(memory);
        if (memory.lowMemory || memory.availMem < (2L << 30)) return "memory";
        if (which == 2 && memory.availMem < (3584L << 20)) return "ahb_memory";
        return null;
    }

    private static String reasonText(String reason) {
        if ("thermal".equals(reason)) return t("Stopped due to heat.", "기기 발열로 중단했습니다.");
        if ("memory".equals(reason)) return t("Requires 2 GiB free RAM.", "사용 가능한 RAM이 2GiB 이상 필요합니다.");
        if ("ahb_memory".equals(reason)) return t("AHB requires 3.5 GiB free.", "AHB 테스트는 여유 RAM 3.5GiB가 필요합니다.");
        if ("screen_off".equals(reason)) return t("Screen off.", "화면이 꺼졌습니다.");
        return t("Device status unavailable.", "기기 상태를 확인할 수 없습니다.");
    }

    // Use an allow-list even for local native output. Never include paths,
    // device identifiers, guest data or logcat in a benchmark export.
    static final class Sample {
        private static final String[] CORE = {"setup_us","wait_us","total_us","bytes","prepared","hit","lead_us"};
        private static final String[] MIXED_FIELDS = {"model_mib","reuse","budget_kib","array_us","vertex_us","image_us"};
        final String status, digest, fields;
        final long waitUs, totalUs;
        Sample(String status, String digest, String fields, long waitUs, long totalUs) {
            this.status = status; this.digest = digest; this.fields = fields;
            this.waitUs = waitUs; this.totalUs = totalUs;
        }
        static Sample invalid() { return new Sample("fail", "", "status=fail reason=malformed", 0, 0); }
        static Sample parse(String raw) { return parse(raw, false); }
        static Sample parse(String raw, boolean mixed) {
            if (raw == null || raw.length() > 1024) return invalid();
            HashMap<String,String> fields = new HashMap<>();
            for (String token : raw.trim().split("\\s+")) {
                int split = token.indexOf('=');
                if (split <= 0 || fields.put(token.substring(0,split), token.substring(split+1)) != null) return invalid();
            }
            String status = fields.get("status"), digest = fields.get("digest"), reason = fields.get("reason");
            if (!"ok".equals(status) && !"skip".equals(status) && !"fail".equals(status)) return invalid();
            StringBuilder row = new StringBuilder("status=").append(status);
            if (reason != null && reason.matches("[A-Za-z0-9_.-]{1,64}")) row.append(" reason=").append(reason);
            if (!"ok".equals(status)) return new Sample(status, "", row.toString(), 0, 0);
            if (digest == null || !digest.matches("[0-9A-Fa-f]{1,64}")) return invalid();
            try {
                for (String name : CORE) {
                    String value = fields.get(name);
                    if (value == null || !value.matches("[0-9]{1,19}")) return invalid();
                    long n = Long.parseLong(value);
                    if ("hit".equals(name) && n > 1) return invalid();
                    row.append(' ').append(name).append('=').append(n);
                }
                long wait = Long.parseLong(fields.get("wait_us")), total = Long.parseLong(fields.get("total_us"));
                if (wait > total || Long.parseLong(fields.get("setup_us")) != total - wait) return invalid();
                // The CPU stages can overlap the GPU work. Their sum is
                // not a second measurement of elapsed time.
                for (String name : MIXED_FIELDS) {
                    String value = fields.get(name);
                    if (!mixed && value == null) continue;
                    if (value == null || !value.matches("[0-9]{1,19}")) return invalid();
                    long n = Long.parseLong(value);
                    if ("reuse".equals(name) && n > 1) return invalid();
                    if (mixed && "model_mib".equals(name) && n != 2560) return invalid();
                    row.append(' ').append(name).append('=').append(n);
                }
                return new Sample(status, digest, row.append(" digest=").append(digest).toString(), wait, total);
            } catch (NumberFormatException e) { return invalid(); }
        }
    }
    static final class Pairs {
        final long[][] wait = new long[2][ROUNDS], total = new long[2][ROUNDS];
        int count, failed, skipped, waitWins, totalWins, waitTies, totalTies;
        static String faster(long a, long b) { return a == b ? "tie" : b < a ? "B" : "A"; }
        static String result(Sample a, Sample b) {
            return " wait_faster=" + faster(a.waitUs,b.waitUs) + " total_faster=" + faster(a.totalUs,b.totalUs);
        }
        String add(Sample a, Sample b) {
            if ("fail".equals(a.status) || "fail".equals(b.status)) { ++failed; return "fail"; }
            if (!"ok".equals(a.status) || !"ok".equals(b.status)) { ++skipped; return "skip"; }
            if (!a.digest.equalsIgnoreCase(b.digest)) { ++failed; return "fail reason=digest_mismatch"; }
            wait[0][count] = a.waitUs; wait[1][count] = b.waitUs;
            total[0][count] = a.totalUs; total[1][count] = b.totalUs;
            if (b.waitUs < a.waitUs) ++waitWins;
            else if (b.waitUs == a.waitUs) ++waitTies;
            if (b.totalUs < a.totalUs) ++totalWins;
            else if (b.totalUs == a.totalUs) ++totalTies;
            ++count;
            return "ok";
        }
        double median(long[] values) {
            long[] sorted = Arrays.copyOf(values, count);
            Arrays.sort(sorted);
            return (sorted[(count-1)/2] * 0.5 + sorted[count/2] * 0.5) / 1000;
        }
        String summary(String name, String id, StringBuilder log) {
            StringBuilder text = new StringBuilder("\n\n").append(name);
            log.append("summary case=").append(id).append(" valid=").append(count)
               .append(" failed=").append(failed).append(" skipped=").append(skipped);
            if (count > 0) {
                String values = String.format(Locale.ROOT, "%.3f → %.3f", median(wait[0]), median(wait[1]));
                String full = String.format(Locale.ROOT, "%.3f → %.3f", median(total[0]), median(total[1]));
                text.append("  (").append(count).append(")\n").append(t("Wait   ", "대기   ")).append(values)
                    .append("    B ").append(waitWins).append('/').append(count)
                    .append("\n").append(t("Total   ", "전체   ")).append(full)
                    .append("    B ").append(totalWins).append('/').append(count);
                log.append(String.format(Locale.ROOT, " wait_a_ms=%.4f wait_b_ms=%.4f total_a_ms=%.4f total_b_ms=%.4f",
                    median(wait[0]),median(wait[1]),median(total[0]),median(total[1])));
                log.append(" wait_b_wins=").append(waitWins).append(" total_b_wins=").append(totalWins)
                    .append(" wait_ties=").append(waitTies).append(" total_ties=").append(totalTies);
            }
            if (failed > 0) text.append(t("  Failed ", "  실패 ")).append(failed);
            if (skipped > 0) text.append(t("  Skipped ", "  제외 ")).append(skipped);
            log.append('\n');
            return text.toString();
        }
    }

    private static final class Report {
        String summary, log;
        boolean ran;
    }

    private Report measure(Context c, AlertDialog active, TextView line, ProgressBar progress) {
        Report output = new Report();
        StringBuilder log = new StringBuilder("Ocarina Android transition benchmark\n")
            .append("version=").append(launcher.launcherVersion).append(" sdk=").append(Build.VERSION.SDK_INT)
            .append(" time_ms=").append(System.currentTimeMillis()).append('\n')
            .append("A=reference B=trial sequence=AB,BA,AB,BA vertex_order=AB,AB,BA,BA synthetic=1 driver=system\n")
            .append("AHB allocates 256+49 MiB. Tail lead 18/34 ms. Total includes the shared 34 ms window.\n")
            .append("Mixed models 2560 MiB free. avail_mib is the OS reading before each half. CPU and image times can overlap.\n")
            .append("AHB and Vulkan digests cover metadata only. No game frames or pixel test.\n");
        StringBuilder summary = new StringBuilder(t("A reference → B trial · medians in ms\nB shows how often the trial was faster. Lower times are better.",
            "기본(A) → 실험(B) · 중앙값(ms)\n시간이 짧을수록 좋습니다. B 옆 숫자는 실험 방식이 더 빨랐던 횟수입니다."));
        Pairs[] groups = new Pairs[IDS.length];
        for (int i=0; i<groups.length; ++i) groups[i]=new Pairs();
        boolean stop = false;
        for (int which=0; which<CASES && !stop; ++which) {
            for (int seq=0; seq<ROUNDS; ++seq) {
                int group = groupIndex(which, seq);
                Sample[] pair = new Sample[2];
                long[] avail = new long[2];
                String prefix = "case=" + IDS[group] + " seq=" + seq;
                for (int step=0; step<2; ++step) {
                    if (cancelled) return output;
                    int trial = trialIndex(which, seq, step);
                    ActivityManager.MemoryInfo memory = new ActivityManager.MemoryInfo();
                    String guard = guard(c, which, memory);
                    avail[trial] = memory.availMem >> 20;
                    if (guard != null) {
                        log.append(prefix).append(" pair=skip reason=").append(guard)
                           .append(" stopped_before=").append(trial==0 ? 'A' : 'B');
                        if (memory.availMem > 0) log.append(" avail_mib=").append(avail[trial]);
                        log.append('\n');
                        ++groups[group].skipped;
                        summary.append("\n").append(reasonText(guard));
                        stop = !"ahb_memory".equals(guard);
                        break;
                    }
                    final int index = (which * ROUNDS + seq) * 2 + step;
                    final String title = label(group) + "   " + (seq+1) + " / " + ROUNDS + (trial == 0 ? " · A" : " · B");
                    launcher.runOnUiThread(() -> {
                        if (valid(active)) { line.setText(title); progress.setProgress(index); }
                    });
                    if (cancelled) return output;
                    pair[trial] = Sample.parse(runCase(which, trial, seq), which == MIXED);
                }
                if (cancelled) return output;
                if (pair[0] == null || pair[1] == null) break;
                output.ran = true;
                String state = groups[group].add(pair[0],pair[1]);
                log.append(prefix).append(" trial=A ").append(pair[0].fields).append(" avail_mib=").append(avail[0]).append('\n');
                log.append(prefix).append(" trial=B ").append(pair[1].fields).append(" avail_mib=").append(avail[1]).append('\n');
                log.append(prefix).append(" pair=").append(state);
                if ("ok".equals(state)) log.append(Pairs.result(pair[0],pair[1]));
                log.append('\n');
            }
        }
        for (int i : new int[]{5,6,0,1,2,3,4}) {
            Pairs p = groups[i];
            if (p.count+p.failed+p.skipped != 0)
                summary.append(p.summary(label(i), IDS[i], log));
        }
        summary.append(t("\n\nSynthetic results do not measure game FPS or image quality. Use Share results to send this report only.",
            "\n\n실제 게임 FPS와 화질은 측정하지 않습니다. ‘결과 공유’를 누르면 이번 테스트 결과만 보낼 수 있습니다."));
        output.summary = summary.toString();
        output.log = log.toString();
        return output;
    }

    private static AtomicFile file(Context c) {
        return new AtomicFile(new File(c.getNoBackupFilesDir(), "transition-benchmark.txt"));
    }
    static synchronized boolean hasReport(Context c) { return file(c).getBaseFile().isFile(); }
    static synchronized byte[] report(Context c) throws IOException {
        AtomicFile f = file(c);
        long size = f.getBaseFile().length();
        if (size <= 0 || size > LIMIT) return null;
        byte[] data = f.readFully();
        return data.length <= LIMIT && data.length > 0 ? data : null;
    }
    private static synchronized boolean save(Context c, String text) {
        byte[] data = text.getBytes(StandardCharsets.UTF_8);
        if (data.length > LIMIT) return false;
        AtomicFile f = file(c);
        FileOutputStream out = null;
        try {
            out = f.startWrite();
            out.write(data);
            f.finishWrite(out);
            return true;
        } catch (IOException | RuntimeException e) {
            if (out != null) f.failWrite(out);
            return false;
        }
    }
}
