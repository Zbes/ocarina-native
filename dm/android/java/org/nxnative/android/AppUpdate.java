package org.nxnative.android;

import android.app.AlertDialog;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.provider.Settings;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.URL;
import java.security.MessageDigest;
import java.util.Arrays;
import java.util.Locale;
import javax.net.ssl.HttpsURLConnection;

import static org.nxnative.android.UiLang.t;

/** Only the release metadata is polled. Download and install both require user actions. */
final class AppUpdate {
    private static final int PERMISSION = 6042;
    private final Launcher a;
    private AlertDialog dialog;
    private File awaitingPermission;
    private Thread worker;
    private volatile int generation;

    AppUpdate(Launcher a) { this.a = a; }

    private Thread probe;
    private final Runnable deferred = this::probeLatest;
    private static final String FOR = "update_installed", WHEN = "update_checked", TAG = "update_version";

    String available(String installed) {
        String tag = a.app.getString(TAG, "");
        return UpdateRelease.showBadge(installed, a.app.getString(FOR, ""), tag,
                a.app.getLong(WHEN, 0), System.currentTimeMillis()) ? tag : null;
    }

    private void remember(String installed, UpdateRelease latest) {
        a.app.edit().putString(FOR, installed).putLong(WHEN, System.currentTimeMillis())
            .putString(TAG, latest == null ? "" : latest.version).apply();
        a.refreshUpdateBadge();
    }

    void foreground() {
        a.ui.removeCallbacks(deferred);
        a.refreshUpdateBadge();
        if (UpdateRelease.ID.equals(a.getPackageName())) a.ui.postDelayed(deferred, 750);
    }

    void stopProbe() {
        a.ui.removeCallbacks(deferred);
        if (probe != null) probe.interrupt();
        probe = null;
    }

    private void probeLatest() {
        if (probe != null || a.isFinishing() || a.isDestroyed() || a.updatingNotVisible()
                || (worker != null && worker.isAlive())) return;
        final String installed = a.launcherVersion;
        if (installed == null || installed.isEmpty() || !UpdateRelease.due(installed,
                a.app.getString(FOR, ""), a.app.getLong(WHEN, 0), System.currentTimeMillis())) return;
        probe = new Thread(() -> {
            Thread self = Thread.currentThread();
            try {
                UpdateRelease latest = UpdateRelease.parse(metadata(), installed);
                a.ui.post(() -> {
                    if (self != probe) return;
                    probe = null;
                    if (!a.isFinishing() && !a.isDestroyed()) remember(installed, latest);
                });
            } catch (Exception offline) {
                // Leave the last known result intact. Manual checks always hit the network.
                a.ui.post(() -> { if (self == probe) probe = null; });
            }
        }, "update-notice");
        probe.start();
    }

    private boolean active(int id) {
        return generation == id && !a.isFinishing() && !a.isDestroyed();
    }

    void cancel() {
        stopProbe();
        ++generation;
        if (worker != null) worker.interrupt();
        worker = null;
        if (dialog != null) dialog.dismiss();
        dialog = null;
    }

    private void message(String body) {
        dialog = new AlertDialog.Builder(a).setTitle(t("App update", "앱 업데이트")).setMessage(body)
            .setPositiveButton(t("OK", "확인"), null).show();
    }

    private boolean busy() {
        if (a.gameLeftover()) {
            message(t("Save the game, then select Launcher in the side menu before updating.",
                "게임을 저장하고 사이드 메뉴에서 런처를 선택한 뒤 업데이트해 주세요."));
            return true;
        }
        if (a.prepare.active() || a.npu.busy || a.driver.busy || a.saves.busy || a.saves.source != null) {
            message(t("Please finish the current operation first.", "진행 중인 작업을 마친 다음 시도해 주세요."));
            return true;
        }
        return false;
    }

    void check() { run(null); }

    private void run(final UpdateRelease release) {
        if (release != null && busy()) return;
        cancel();
        final int id = generation;
        final boolean checking = release == null;
        dialog = new AlertDialog.Builder(a).setTitle(t("App update", "앱 업데이트"))
            .setMessage(checking ? t("Checking GitHub for updates…", "GitHub에서 새 버전 확인 중…") : t("Downloading…", "다운로드 중…"))
            .setNegativeButton(t("Cancel", "취소"), (d, which) -> cancel())
            .setOnCancelListener(d -> cancel()).show();
        worker = new Thread(() -> {
            try {
                PackageInfo installed = a.getPackageManager().getPackageInfo(a.getPackageName(), PackageManager.GET_SIGNING_CERTIFICATES);
                if (checking) {
                    UpdateRelease latest = UpdateRelease.parse(metadata(), installed.versionName);
                    a.ui.post(() -> {
                        if (!active(id)) return;
                        dialog.dismiss();
                        remember(installed.versionName, latest);
                        if (latest == null) {
                            message(t("You're up to date.", "최신 버전입니다.") + "  v" + UpdateRelease.label(installed.versionName));
                            return;
                        }
                        dialog = new AlertDialog.Builder(a).setTitle(t("Update available", "새 버전이 있습니다"))
                            .setMessage("Ocarina Android\nv" + UpdateRelease.label(installed.versionName) + "  →  v" + UpdateRelease.label(latest.version)
                                + String.format(Locale.ROOT, "   (%.1f MB)", latest.bytes / 1000000.0)
                                + "\n\n" + t("Android will ask you to confirm installation.", "다운로드 후 Android 설치 화면에서 업데이트를 확인해 주세요."))
                            .setPositiveButton(t("Download", "다운로드"), (d, w) -> run(latest))
                            .setNegativeButton(t("Cancel", "취소"), null).show();
                    });
                } else {
                    File apk = download(release, installed, id);
                    a.ui.post(() -> {
                        if (!active(id)) return;
                        dialog.dismiss();
                        dialog = new AlertDialog.Builder(a).setTitle(t("Ready to install", "설치 준비 완료"))
                            .setMessage("Ocarina Android  v" + UpdateRelease.label(release.version) + "\n\n" +
                                t("If asked, allow installs from this app and come back.",
                                  "권한을 요청하면 ‘이 출처 허용’을 켜고 돌아와 주세요."))
                            .setPositiveButton(t("Install", "설치"), (d, w) -> install(apk, true))
                            .setNegativeButton(t("Later", "나중에"), null).show();
                    });
                }
            } catch (Exception problem) {
                a.ui.post(() -> {
                    if (!active(id)) return;
                    dialog.dismiss();
                    message(checking ? t("Could not check GitHub. Check your connection or try again later.",
                                         "새 버전을 확인하지 못했어요. 인터넷 연결을 확인하거나 잠시 후 다시 시도해 주세요.")
                        : t("Could not download or verify the update. Your installed app is unchanged.",
                            "다운로드 또는 파일 검증에 실패했어요. 기존 앱은 그대로 유지됩니다."));
                });
            }
        }, "app-update");
        worker.start();
    }

    private void install(File file, boolean mayAsk) {
        if (busy()) return;
        try {
            if (!file.isFile()) throw new IOException("Cache cleared");
            if (!a.getPackageManager().canRequestPackageInstalls()) {
                if (!mayAsk) {
                    message(t("Installation was not allowed.", "이 앱의 설치 권한이 허용되지 않았어요."));
                    return;
                }
                awaitingPermission = file;
                a.startActivityForResult(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                    Uri.parse("package:" + a.getPackageName())), PERMISSION);
                return;
            }
            a.startActivity(new Intent(Intent.ACTION_VIEW)
                .setDataAndType(UpdateProvider.uri(a, file.getName()), UpdateProvider.APK)
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION));
        } catch (Exception failure) {
            awaitingPermission = null;
            message(t("Could not open the installer. Check your permissions and try again.",
                      "설치 화면을 열 수 없어요. 설치 권한을 확인한 뒤 다시 시도해 주세요."));
        }
    }

    boolean result(int request) {
        if (request != PERMISSION) return false;
        File apk = awaitingPermission;
        awaitingPermission = null;
        if (apk != null) install(apk, false);
        return true;
    }

    private static HttpsURLConnection open(String address) throws IOException {
        URL url = new URL(address);
        for (int i = 0; i < 5 && UpdateRelease.allowed(url); ++i) {
            HttpsURLConnection c = (HttpsURLConnection) url.openConnection();
            c.setRequestProperty("User-Agent", "Ocarina-Native-Z");
            c.setRequestProperty("Accept-Encoding", "identity");
            c.setUseCaches(false);
            c.setInstanceFollowRedirects(false);
            c.setConnectTimeout(12000);
            c.setReadTimeout(20000);
            boolean ok = false;
            try {
                int status = c.getResponseCode();
                if (status == 200) { ok = true; return c; }
                String next = c.getHeaderField("Location");
                if (status < 300 || status >= 400 || next == null) throw new IOException("HTTP " + status);
                url = new URL(url, next);
            } finally { if (!ok) c.disconnect(); }
        }
        throw new IOException("Invalid redirect");
    }

    private static String metadata() throws IOException {
        HttpsURLConnection c = open(UpdateRelease.LATEST);
        try (InputStream in = c.getInputStream()) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            for (int n; (n = in.read(buf)) != -1;) {
                if (out.size() + n > 1024 * 1024 || Thread.currentThread().isInterrupted()) throw new IOException();
                out.write(buf, 0, n);
            }
            return out.toString("UTF-8");
        } finally { c.disconnect(); }
    }

    private File download(UpdateRelease release, PackageInfo installed, int id) throws Exception {
        File dir = UpdateProvider.folder(a);
        if (!dir.isDirectory() && !dir.mkdirs() && !dir.isDirectory()) throw new IOException();
        File[] cached = dir.listFiles();
        if (cached != null) for (File f : cached)
            if (System.currentTimeMillis() - f.lastModified() > 86400000L) f.delete();
        File temp = File.createTempFile("pending-", ".apk", dir);
        try {
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            long total = 0;
            int previous = -1;
            HttpsURLConnection c = open(release.url);
            try (InputStream in = c.getInputStream(); FileOutputStream out = new FileOutputStream(temp)) {
                byte[] buf = new byte[65536];
                for (int n; (n = in.read(buf)) != -1;) {
                    total += n;
                    if (generation != id || total > release.bytes) throw new IOException();
                    out.write(buf, 0, n);
                    digest.update(buf, 0, n);
                    final int percent = (int) (100 * total / release.bytes);
                    if (percent != previous) {
                        previous = percent;
                        a.ui.post(() -> { if (active(id)) dialog.setMessage(t("Downloading  ", "다운로드 중  ") + percent + "%"); });
                    }
                }
            } finally { c.disconnect(); }
            StringBuilder hex = new StringBuilder(64);
            for (byte b : digest.digest()) hex.append(String.format(Locale.ROOT, "%02x", b & 255));
            if (total != release.bytes || !release.sha.contentEquals(hex)) throw new IOException();
            PackageInfo apk = a.getPackageManager().getPackageArchiveInfo(temp.getPath(), PackageManager.GET_SIGNING_CERTIFICATES);
            if (apk == null || !UpdateRelease.ID.equals(apk.packageName) || !installed.packageName.equals(apk.packageName)
                    || !release.version.equals(apk.versionName) || apk.getLongVersionCode() <= installed.getLongVersionCode()
                    || installed.signingInfo == null || apk.signingInfo == null
                    || installed.signingInfo.getApkContentsSigners().length != 1
                    || !Arrays.equals(installed.signingInfo.getApkContentsSigners(), apk.signingInfo.getApkContentsSigners()))
                throw new IOException("Invalid update");
            File ready = new File(dir, release.sha + ".apk");
            if (generation != id || !temp.renameTo(ready)) throw new IOException();
            return ready;
        } finally { temp.delete(); }
    }
}
