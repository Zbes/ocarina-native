package org.nxnative.android;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.UriPermission;
import android.net.Uri;
import android.util.AtomicFile;
import android.widget.Toast;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.Locale;
import java.util.UUID;
import java.util.concurrent.atomic.AtomicBoolean;
import static org.nxnative.android.UiLang.t;

/** Shared by the launcher and game. Transfers only happen in response to a tap.
 * Use a single SAF document rather than asking for access to a folder or account. */
final class GameLogs {
    private static final int SAVE = 0x4752, LINK = 0x4753, BENCH = 0x4754;
    private static final int READ = Intent.FLAG_GRANT_READ_URI_PERMISSION;
    private static final int WRITE = Intent.FLAG_GRANT_WRITE_URI_PERMISSION;
    private static final AtomicBoolean busy = new AtomicBoolean();

    private static String name() {
        return "Ocarina-Android-" + new java.text.SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).format(new java.util.Date());
    }
    private static void toast(Context c, String msg) { Toast.makeText(c, msg, Toast.LENGTH_LONG).show(); }

    // The game runs in another process. Read the link afresh for each menu and
    // keep it out of device backups. A provider may decline persistent access.
    private static AtomicFile link(Context c) {
        return new AtomicFile(new File(c.getNoBackupFilesDir(), "log-document"));
    }
    private static Uri saved(Context c) {
        try {
            Uri u = Uri.parse(new String(link(c).readFully(), StandardCharsets.UTF_8));
            return "content".equals(u.getScheme()) ? u : null;
        } catch (IOException | RuntimeException e) { return null; }
    }
    private static void remember(Context c, Uri u) throws IOException {
        AtomicFile target = link(c);
        FileOutputStream out = target.startWrite();
        try {
            out.write(u.toString().getBytes(StandardCharsets.UTF_8));
            target.finishWrite(out);
        } catch (IOException | RuntimeException e) { target.failWrite(out); throw e; }
    }
    private static boolean retained(ContentResolver r, Uri u) {
        for (UriPermission p : r.getPersistedUriPermissions())
            if (u.equals(p.getUri()) && p.isWritePermission()) return true;
        return false;
    }
    private static void release(ContentResolver r, Uri u) {
        if (u != null) try { r.releasePersistableUriPermission(u, WRITE); } catch (RuntimeException ignored) {}
    }

    static void export(Activity a) {
        if (busy.get()) { toast(a, t("Saving diagnostics…", "로그 저장 중입니다.")); return; }
        Uri old = saved(a);
        String drive = t("Share to Google Drive", "Google Drive로 공유");
        String once = t("Save a text file…", "텍스트 파일로 저장…");
        String setup = old == null ? t("Link a file for updates…", "갱신할 로그 파일 연결…")
                                   : t("Change linked file…", "연결 파일 변경…");
        String[] logs = old == null ? new String[]{drive, once, setup}
                : new String[]{drive, once, setup, t("Update linked file", "연결한 로그 파일 갱신"), t("Unlink file", "파일 연결 해제")};
        // Never load benchmark JNI in the game's process. Keep its report
        // independent of session logs and the user's linked document.
        int extra = a instanceof Launcher ? (TransitionBench.hasReport(a) ? 2 : 1) : 0;
        String[] choices = java.util.Arrays.copyOf(logs, logs.length + extra);
        if (extra > 0) choices[logs.length] = TransitionBench.title();
        if (extra > 1) choices[logs.length + 1] = t("Share last benchmark only", "최근 테스트 결과만 공유");
        new AlertDialog.Builder(a, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle(t("Export logs", "로그 내보내기"))
            .setItems(choices, (d, i) -> {
                if (i == logs.length) { ((Launcher)a).benchmark.open(); return; }
                if (i > logs.length) { benchmark(a); return; }
                if (i == 0) transfer(a, null, 0, 0);
                if (i == 1) pick(a, SAVE);
                if (i == 2) new AlertDialog.Builder(a)
                    .setTitle(t("Link a log file", "로그 파일 연결"))
                    .setMessage(t("Choose Google Drive or another location. A new file will be saved now. Later, Update linked file replaces its contents only when you tap it.",
                            "Google Drive 또는 원하는 위치를 선택하면 새 파일을 저장합니다. 이후 ‘연결한 로그 파일 갱신’을 누를 때만 해당 파일의 내용을 덮어씁니다."))
                    .setPositiveButton(t("Choose location", "위치 선택"), (dialog, button) -> pick(a, LINK))
                    .setNegativeButton(android.R.string.cancel, null).show();
                if (i == 3) transfer(a, old, 0, 0);
                if (i == 4) {
                    link(a).delete(); release(a.getContentResolver(), old);
                    toast(a, t("Unlinked. The file is unchanged.", "연결을 해제했습니다. 파일은 그대로 남습니다."));
                }
            }).setNegativeButton(t("Cancel", "취소"), null).show();
    }

    static void benchmark(Activity a) {
        if (busy.get()) { toast(a, t("Saving diagnostics…", "로그 저장 중입니다.")); return; }
        new AlertDialog.Builder(a, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle(t("Benchmark results only", "테스트 결과만 공유"))
            .setItems(new String[]{t("Share to Google Drive", "Google Drive로 공유"),
                                  t("Save a text file…", "텍스트 파일로 저장…")}, (d, i) -> {
                if (i == 0) transfer(a, null, BENCH, 0);
                else pick(a, BENCH);
            }).setNegativeButton(android.R.string.cancel, null).show();
    }

    private static void pick(Activity a, int request) {
        Intent i = new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
            .setType(LogShareProvider.TYPE).putExtra(Intent.EXTRA_TITLE,
                    request == LINK ? "Ocarina-Android-latest.txt" : name() + (request == BENCH ? "-benchmark.txt" : ".txt"));
        if (request == LINK) i.addFlags(WRITE | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        try { a.startActivityForResult(i, request); }
        catch (RuntimeException e) { toast(a, t("Could not open the file picker.", "파일 선택기를 열 수 없습니다.")); }
    }
    static boolean result(Activity a, int request, int result, Intent data) {
        if (request != SAVE && request != LINK && request != BENCH) return false;
        if (result != Activity.RESULT_OK) return true;
        Uri u = data == null ? null : data.getData();
        if (u == null || !"content".equals(u.getScheme())) {
            toast(a, t("Choose a document location.", "저장할 위치를 선택하세요."));
        } else transfer(a, u, request, data.getFlags());
        return true;
    }

    private static OutputStream open(ContentResolver resolver, Uri u) throws IOException {
        OutputStream output;
        try { output = resolver.openOutputStream(u, "wt"); }
        catch (FileNotFoundException | IllegalArgumentException | UnsupportedOperationException e) {
            output = resolver.openOutputStream(u, "rwt");
        }
        if (output == null) throw new IOException("Unavailable output");
        return output;
    }

    // Take the bounded filtered snapshot before opening any existing destination
    // for truncation. Never overwrite a useful previous report with an empty one.
    private static byte[] snapshot(Context c) throws Exception {
        File dir = c.getExternalFilesDir(null);
        if (dir == null) dir = c.getFilesDir();
        String version = c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName;
        ByteArrayOutputStream buffer = new ByteArrayOutputStream();
        try (BufferedWriter out = new BufferedWriter(new OutputStreamWriter(buffer, StandardCharsets.UTF_8))) {
            out.write("Ocarina Android " + UpdateRelease.label(version) + "\n");
            out.write("Android SDK " + android.os.Build.VERSION.SDK_INT + " | " + android.os.Build.MODEL + "\n");
            out.write("Filtered diagnostics for the current and previous game sessions.\n");
            out.write("source_fps counts game frames. A negative GPU time means no reading.\n");
            out.write("present_fps counts accepted Vulkan presents, including generated frames. It does not measure scanout.\n");
            out.write("upscaler_id 0 game, 1 bicubic, 2 SGSR, 3 FSR1, 4 bilinear. npu_setting reports the switch only.\n");
            if (RunLog.write(dir, out) == 0) return null;
        }
        return buffer.toByteArray();
    }
    private static Uri stage(Context c, byte[] bytes) throws IOException {
        File dir = LogShareProvider.folder(c);
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("Cannot create share directory");
        File[] old = dir.listFiles();
        long cutoff = System.currentTimeMillis() - 86400000L;
        if (old != null) for (File f : old) if (f.lastModified() < cutoff && f.isFile()) f.delete();
        File f = new File(dir, name() + "-" + UUID.randomUUID().toString().replace("-", "") + ".txt");
        try (FileOutputStream out = new FileOutputStream(f)) { out.write(bytes); }
        catch (IOException e) { f.delete(); throw e; }
        return LogShareProvider.uri(c, f.getName());
    }
    private static void share(Activity a, Uri u, int request) {
        Intent send = new Intent(Intent.ACTION_SEND).setType(LogShareProvider.TYPE)
                .setPackage("com.google.android.apps.docs").putExtra(Intent.EXTRA_STREAM, u).addFlags(READ);
        send.setClipData(ClipData.newRawUri("Ocarina Android", u));
        try { a.startActivity(send); }
        catch (RuntimeException unavailable) {
            // The document picker also works without a Drive app or account.
            toast(a, t("Drive unavailable. Choose a save location.", "Drive를 열 수 없어 파일 저장 위치를 선택합니다."));
            pick(a, request == BENCH ? BENCH : SAVE);
        }
    }

    private static void transfer(Activity a, Uri u, int request, int flags) {
        if (!busy.compareAndSet(false, true)) return;
        Context c = a.getApplicationContext();
        new Thread(() -> {
            ContentResolver r = c.getContentResolver();
            Uri old = request == BENCH ? null : saved(c), staged = null;
            String message = null;
            boolean granted = false;
            try {
                byte[] bytes = request == BENCH ? TransitionBench.report(c) : snapshot(c);
                if (bytes == null) message = request == BENCH
                        ? t("Run the benchmark first.", "먼저 전환 성능 테스트를 실행해 주세요.")
                        : t("No diagnostics yet. Run the game first.", "내보낼 기록이 없습니다. 게임 실행 후 다시 시도하세요.");
                else if (u == null) staged = stage(c, bytes);
                else {
                    if (request == 0 && (!u.equals(old) || !retained(r, u))) throw new IOException("Access expired");
                    if (request == LINK && (flags & WRITE) != 0) {
                        try {
                            r.takePersistableUriPermission(u, WRITE);
                            granted = retained(r, u);
                        } catch (SecurityException | IllegalArgumentException ignored) {}
                    }
                    try (OutputStream out = open(r, u)) { out.write(bytes); }
                    if (granted) {
                        remember(c, u);
                        if (!u.equals(old)) release(r, old);
                    }
                    if (request == LINK && !granted)
                        message = t("Saved once. This provider did not allow linking.", "한 번 저장했습니다. 이 위치에서는 파일 연결을 지원하지 않습니다.");
                    else message = t("Saved. For Drive, check sync in the Drive app.", "로그를 저장했습니다. Drive 동기화는 Drive 앱에서 확인하세요.");
                }
            } catch (Exception e) {
                if (granted && !u.equals(old)) release(r, u);
                message = t("Could not save. Check access or choose a new location.", "저장하지 못했습니다. 접근 권한을 확인하거나 위치를 다시 선택하세요.");
            } finally { busy.set(false); }
            final Uri ready = staged;
            final String status = message;
            a.runOnUiThread(() -> {
                if (a.isDestroyed() || a.isFinishing()) return;
                if (ready != null) share(a, ready, request);
                else toast(c, status);
            });
        }, "game-log-export").start();
    }
}
