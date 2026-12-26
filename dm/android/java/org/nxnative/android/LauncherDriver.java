// The GPU driver section of a game's settings screen (Launcher.java), on a phone with an Adreno GPU: a Vulkan driver the player brings (DM_VK_DRIVER, dm/android/vk_driver.c).
//   This app carries no driver of its own. Qualcomm's drivers, repacked from other phones' firmware, are Qualcomm's code, which this app may not pass on; Mesa's Turnip
//   could be, but is not needed. The player downloads a package and adds it here: an AdrenoTools package, a .zip with meta.json and the driver's libraries, as
//   StevenMXZ/Adreno-Tools-Drivers on GitHub publishes them. What makes such a driver run is this app's own code: libadrenotools and its hooks, and libbinder36_hook.so,
//   which lets a Qualcomm driver built for Android 16 link on an older Android (dm/third_party/libadrenotools/src/hook/hook_impl.cpp).
//   Add: from the zip only meta.json and the .so files are taken, by their names alone, into <external files>/drivers/<vendor>-<name>/, where the setting's
//   DM_VK_DRIVER names the package's driver (libraryName). The host copies them into the app's internal files at the next start, opens the driver through
//   libadrenotools and falls back to the phone's own driver when it fails, once after a start that crashed or lost the GPU (its record: the game folder's
//   vk_driver_result.txt, which the package's row shows). Remove deletes the folder, the host's internal copy and the pipeline caches named for it.
package org.nxnative.android;

import android.app.AlertDialog;
import android.content.DialogInterface;
import android.content.Intent;
import android.net.Uri;
import android.util.Log;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import org.json.JSONObject;

final class LauncherDriver {
    static final String KEY = "DM_VK_DRIVER", SECTION = "GPU driver", SOURCE = "github.com/StevenMXZ/Adreno-Tools-Drivers";
    static final int ADD = 31;   // the file picker's request (LauncherSaves takes 21-23)
    static final long MAX_BYTES = 512L << 20;   // a package's files together: Qualcomm's are 30-80 MB unpacked
    final Launcher l;
    volatile boolean busy;
    LauncherDriver(Launcher l) { this.l = l; }

    // A package added here: its folder under drivers/, what meta.json says, and the value the setting writes (DM_VK_DRIVER, relative to the external files)
    static final class Pkg { File dir; String name, vendor, version, lib, value; }

    static boolean forPhone() { return Launcher.kgsl(); }
    File root() { return new File(l.ext, "drivers"); }
    List<Pkg> packages() {
        List<Pkg> out = new ArrayList<>(); File[] ds = root().listFiles(); if (ds == null) return out;
        java.util.Arrays.sort(ds);
        for (File d : ds) { Pkg p = d.getName().startsWith(".") ? null : read(d); if (p != null) out.add(p); }   // not .add, a package being added
        return out;
    }
    static Pkg read(File d) {
        File m = new File(d, "meta.json"); if (!d.isDirectory() || !m.isFile()) return null;   // any folder: add reads its .add before the rename
        try {
            JSONObject j = new JSONObject(new String(Launcher.readAll(m), StandardCharsets.UTF_8));
            Pkg p = new Pkg(); p.dir = d; p.name = j.optString("name", d.getName()); p.vendor = j.optString("vendor", ""); p.version = j.optString("driverVersion", "");
            p.lib = j.optString("libraryName", ""); if (p.lib.isEmpty() || p.lib.contains("/") || !new File(d, p.lib).isFile()) return null;
            p.value = "drivers/" + d.getName() + "/" + p.lib; return p;
        } catch (Exception e) { Log.w(Launcher.TAG, "launcher: driver package " + d + ": " + e); return null; }
    }
    static String label(Pkg p) { return p.vendor.equalsIgnoreCase("Qualcomm") && !p.name.toLowerCase(Locale.ROOT).contains("qualcomm") ? "Qualcomm " + p.name : p.name; }

    // The choice (Launcher.define, the GPU driver section): only once a package is added
    Launcher.Setting setting() {
        List<Pkg> ps = packages(); if (ps.isEmpty()) return null;
        Launcher.Setting s = new Launcher.Setting(KEY, "choice", SECTION, UiLang.t("GPU driver", "GPU 드라이버"),
            UiLang.t("The phone's own: the driver it came with. Another: a driver package you added below. A driver that fails to start, or crashed the last start, ", "기본 드라이버는 기기에 내장되어 있습니다. 아래에서 다른 드라이버를 추가할 수 있습니다. ")
            + UiLang.t("is left out once and the game runs on the phone's own; the first start with a driver builds the game's shaders for it again, which takes a few minutes.", "드라이버 초기화에 실패했거나 직전 실행이 비정상 종료되면 한 번만 기본 드라이버로 실행합니다. 드라이버를 처음 사용하면 셰이더를 다시 만드느라 몇 분이 걸릴 수 있습니다."));
        s.values = new String[ps.size() + 1]; s.labels = new String[ps.size() + 1]; s.values[0] = ""; s.labels[0] = UiLang.t("Phone's own", "기기 기본값");
        for (int i = 0; i < ps.size(); i++) { s.values[i + 1] = ps.get(i).value; s.labels[i + 1] = label(ps.get(i)); }
        s.def = ""; return s;
    }
    // A kept choice whose package is gone reads as the phone's own (Launcher.nearest takes a value not among the choices as it is)
    static String kept(Launcher.Setting s, String v) { return s.key.equals(KEY) && Launcher.indexOf(s.values, v) < 0 ? "" : v; }

    // The section's rows below the choice: each package with its last start and Remove, then Add; header: the section's label first (no choice above it)
    View rows(Launcher.Game g, boolean header) {
        LinearLayout box = new LinearLayout(l); box.setOrientation(LinearLayout.VERTICAL);
        if (header) { TextView h = l.caps(SECTION); h.setPadding(0, l.px(18), 0, l.px(6)); box.addView(h); }
        Map<String, String> last = Launcher.readKeys(new File(g.dir, "vk_driver_result.txt"));
        for (final Pkg p : packages()) {
            String note = (p.vendor.isEmpty() ? "" : p.vendor + " · ") + (p.version.isEmpty() ? "" : p.version + " · ") + LauncherNpu.mb(LauncherNpu.bytesOf(p.dir));
            String drv = last.get("driver");
            if (drv != null && drv.equals(p.dir.getName() + "." + p.lib)) note += UiLang.t(". Last start: ", " · 최근 실행 ") + said(last);
            box.addView(l.saves.row(label(p), note, UiLang.t("Remove…", "삭제…"), new Runnable() { public void run() { remove(p); } }));
        }
        box.addView(l.saves.row(UiLang.t("Add a driver package", "드라이버 패키지 추가"), busy ? UiLang.t("Adding…", "추가 중…") : UiLang.t("A driver this app doesn't include, as an AdrenoTools package (.zip): Qualcomm's own, repacked from ", "AdrenoTools 형식의 드라이버 ZIP 파일을 직접 선택하세요. 다른 기기의 Qualcomm 드라이버나 ")
            + UiLang.t("other phones, or Mesa's Turnip, for example from ", "Mesa Turnip 등을 사용할 수 있습니다. 배포처 예시 · ") + SOURCE + UiLang.t(". They are not made or checked by this app: use them at your own risk.", ". 이 앱은 외부 드라이버를 제작하거나 검증하지 않습니다. 사용에 유의하세요."),
            UiLang.t("Add…", "추가…"), new Runnable() { public void run() { pick(); } }));
        return box;
    }
    static String said(Map<String, String> r) {
        String s = r.get("result"), why = r.get("reason");
        if (s == null) return "unknown";
        switch (s) {
            case "ok": return UiLang.t("it ran", "정상 실행");
            case UiLang.t("fell back", "기본값으로 전환"): return UiLang.t("it failed, the phone's own ran", "실패 후 기기 기본 드라이버로 실행") + (why == null || why.isEmpty() ? "" : " (" + why + ")");
            case "skipped": return UiLang.t("left out after a start that went wrong, the phone's own ran", "이전 오류로 기본 드라이버 사용");
            case "trying": return UiLang.t("it did not finish starting", "초기화 미완료");
            default: return s + (why == null || why.isEmpty() ? "" : " (" + why + ")");
        }
    }

    void pick() {
        if (busy) return;
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*")
            .putExtra(Intent.EXTRA_MIME_TYPES, new String[] {"application/zip", "application/x-zip-compressed", "application/octet-stream"});
        try { l.startActivityForResult(i, ADD); }
        catch (android.content.ActivityNotFoundException e) { l.saves.info(UiLang.t("No file picker", "파일 선택 앱 없음"), UiLang.t("This phone has no app that picks files: ", "파일 선택 앱을 찾지 못했습니다. ") + e.getMessage()); }
    }
    boolean result(int req, int res, Intent data) {
        if (req != ADD) return false;
        if (res == android.app.Activity.RESULT_OK && data != null && data.getData() != null) add(data.getData());
        return true;
    }

    void add(final Uri u) {
        busy = true; redraw();
        new Thread(new Runnable() { public void run() {
            File tmp = new File(root(), ".add"); Launcher.deleteTree(tmp); String err = null; Pkg p = null;
            try {
                if (!tmp.mkdirs()) throw new IOException(tmp + UiLang.t(": not made", " · 만들지 못함"));
                unzip(u, tmp);
                p = read(tmp);
                if (p == null) throw new IOException(UiLang.t("This is not a driver package: it has no meta.json naming a library it holds.", "드라이버 패키지가 아닙니다. 포함된 라이브러리를 지정하는 meta.json이 필요합니다."));
                if (!elf64(new File(tmp, p.lib))) throw new IOException(p.lib + UiLang.t(" is not a 64-bit ARM library.", " 파일은 64비트 ARM 라이브러리가 아닙니다."));
                File to = new File(root(), folder(p));
                if (to.exists()) { forget(to); Launcher.deleteTree(to); }
                if (!tmp.renameTo(to)) throw new IOException(to + UiLang.t(": not written", " · 저장 실패"));
                p = read(to); if (p == null) throw new IOException(to + UiLang.t(": not readable", " · 읽기 실패"));
            } catch (Exception e) { err = e.getMessage() != null ? e.getMessage() : e.toString(); }
            Launcher.deleteTree(tmp);
            final String why = err; final Pkg added = p;
            l.ui.post(new Runnable() { public void run() {
                busy = false;
                if (why != null) { Log.w(Launcher.TAG, "launcher: driver package not added: " + why); redraw(); l.saves.info(UiLang.t("Driver package not added", "드라이버를 추가할 수 없습니다"), why); return; }
                Log.i(Launcher.TAG, "launcher: driver package added: " + added.dir + " (" + LauncherNpu.bytesOf(added.dir) + " bytes)");
                l.prefs.edit().putString(KEY, added.value).apply();   // chosen at once: adding one says the player wants to try it
                redraw(); l.toast(label(added) + UiLang.t(" added and chosen: Play starts the game with it", " 드라이버를 선택했습니다. 다음 실행부터 적용됩니다."));
            } });
        } }, "driver-add").start();
    }
    void unzip(Uri u, File to) throws IOException {
        try (InputStream in = l.getContentResolver().openInputStream(u)) {
            if (in == null) throw new IOException(UiLang.t("The file could not be opened.", "파일을 열 수 없습니다."));
            unzip(in, to, MAX_BYTES);
        }
    }
    // meta.json and the .so files of the zip, by their names alone (no folders: nothing lands outside to), at most max bytes together → how many files it wrote
    static int unzip(InputStream in, File to, long max) throws IOException {
        long total = 0; int files = 0; byte[] buf = new byte[1 << 16];
        try (ZipInputStream z = new ZipInputStream(new BufferedInputStream(in))) {
            ZipEntry e;
            while ((e = z.getNextEntry()) != null) {
                String n = e.getName().replace('\\', '/'); n = n.substring(n.lastIndexOf('/') + 1);
                if (e.isDirectory() || n.startsWith(".") || !(n.equals("meta.json") || n.endsWith(".so"))) continue;
                File f = new File(to, n); if (f.exists()) throw new IOException(UiLang.t("The zip holds two files named ", "이름이 같은 파일이 두 개 있습니다. ") + n + ".");
                try (OutputStream out = new FileOutputStream(f)) {
                    for (int k; (k = z.read(buf)) > 0; ) { if ((total += k) > max) throw new IOException(UiLang.t("The package is larger than ", "패키지 크기 제한 초과 · ") + LauncherNpu.mb(max) + "."); out.write(buf, 0, k); }
                }
                files++;
            }
        }
        return files;
    }
    static boolean elf64(File f) {   // ELF, 64-bit, little-endian, e_machine AArch64 (183)
        byte[] h = new byte[20];
        try (InputStream in = new FileInputStream(f)) { if (in.read(h) != h.length) return false; } catch (IOException e) { return false; }
        return h[0] == 0x7f && h[1] == 'E' && h[2] == 'L' && h[3] == 'F' && h[4] == 2 && h[5] == 1 && (h[18] & 0xFF) == 183 && h[19] == 0;
    }
    static String folder(Pkg p) {
        String s = (p.vendor.isEmpty() ? "" : p.vendor + "-") + p.name; s = s.replaceAll("[^A-Za-z0-9._-]+", "_").replaceAll("^[._]+", "");
        return s.isEmpty() ? "driver" : s.length() > 60 ? s.substring(0, 60) : s;
    }

    void remove(final Pkg p) {
        l.saves.whenClosed(l.game, UiLang.t("remove ", "드라이버 삭제 · ") + label(p), new Runnable() { public void run() {
            new AlertDialog.Builder(l, LauncherSaves.DIALOG).setTitle(UiLang.t("Remove ", "드라이버 삭제 · ") + label(p) + "?")
                .setMessage(UiLang.t("Deletes the driver package (", "다음 드라이버 패키지와 관련 셰이더를 삭제합니다. (") + LauncherNpu.mb(LauncherNpu.bytesOf(p.dir)) + UiLang.t(") and the game's shaders built for it. A game set to it runs on the phone's own driver again.", ") 이 드라이버를 사용하는 게임은 기기 기본 드라이버로 돌아갑니다."))
                .setPositiveButton(UiLang.t("Remove", "삭제"), new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) {
                    forget(p.dir); Launcher.deleteTree(p.dir);
                    if (p.value.equals(l.prefs.getString(KEY, ""))) l.prefs.edit().putString(KEY, "").apply();
                    Log.i(Launcher.TAG, "launcher: driver package removed: " + p.dir); redraw(); } })
                .setNegativeButton(UiLang.t("Cancel", "취소"), null).show();
        } });
    }
    // What the host made from a package (vk_driver.c open_custom, the pipeline caches gfx_vk_draw.inc names for its driver): its copy in vk_driver/<folder>/, in each
    // game's cache folder the files named .<folder>., and its start record (vk_driver_state/<folder>.<file>.json: a crash it records would leave out the same
    // package added again, once)
    void forget(File pkgDir) {
        String n = pkgDir.getName(); Launcher.deleteTree(new File(l.internal, "vk_driver/" + n));
        File[] st = new File(l.ext, "vk_driver_state").listFiles(); if (st != null) for (File f : st) if (f.isFile() && f.getName().startsWith(n + ".")) f.delete();
        File[] gs = new File(l.internal, "cache").listFiles(); if (gs == null) return;
        for (File g : gs) { File[] fs = g.listFiles(); if (fs != null) for (File f : fs) if (f.isFile() && f.getName().contains("." + n + ".")) f.delete(); }
    }

    void redraw() {   // the settings screen anew, where the player was kept (as LauncherNpu.redraw)
        if (l.game == null) return;
        final int y = l.settingsScroll != null ? l.settingsScroll.getScrollY() : 0;
        l.showSettings(l.game);
        final android.widget.ScrollView sv = l.settingsScroll; if (sv != null) sv.post(new Runnable() { public void run() { sv.scrollTo(0, y); } });
    }
}
