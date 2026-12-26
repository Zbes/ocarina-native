// The Prepare screen (Launcher.java): the player picks their own copy of the game, a .nup file, with Android's file picker, and the phone makes everything the game
// needs from it (PackService.java, dm/android/tools/phone_pack.py prepare): no computer. The .nup stays where the player put it and stays the game's files: the host reads
// them from it in place (dm/host/romfs_image.h, DMROMFS2), so the app keeps a persistable grant to it, and its URI in <files>/prepare/nup.uri.
//   The screen shows the seven steps, the one running with its own count (bytes, modules, shaders), the time so far, and Pause or Go on. It reads
//   <external files>/prepare/<title ID>/status.json, which phone_pack.py replaces whole twice a second; a run that ended without saying (the app's process ended) shows as paused.
//   Before Play, a game read from its .nup has that file opened once (playable): a .nup moved or deleted since asks to be picked again, not a host that stops.
//   After an app update whose packing tools differ (stale), the launcher prepares the game again before it lists it: phone_pack.py makes again what the new tools make.
package org.nxnative.android;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.net.Uri;
import android.content.res.ColorStateList;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.LayerDrawable;
import android.graphics.drawable.ScaleDrawable;
import android.os.ParcelFileDescriptor;
import android.os.SystemClock;
import android.text.TextUtils;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.List;
import java.util.Locale;

final class LauncherPrepare {
    static final int PICK = 0x5043;   // the file picker's request
    static final String[] STEPS_KO = {"게임 파일 확인", "게임 코드 준비", "셰이더 검색", "셰이더 변환", "NPU용 업스케일러 준비", "셰이더 패키징", "마무리"};
    static final String[] STEPS = {"Checking the game's files", "Rewriting the game's code", "Finding the shaders", "Translating the shaders",
                                   "Preparing the upscaler for the NPU", "Packing the shaders", "Finishing"};   // phone_pack.py STEP_NAMES, in order
    final Launcher l;
    boolean shown;
    int shows;   // each show() starts its own refresh, and stops the one before
    LauncherPrepare(Launcher l) { this.l = l; }

    // status.json (phone_pack.py Status)
    static final class Status {
        String state = "", name = "", unit = "", error = "", phase = ""; int index, steps; long done, total; double started;
        static Status read(File f) {
            byte[] b = Launcher.readAll(f); if (b == null) return null;
            try {
                org.json.JSONObject j = new org.json.JSONObject(new String(b, StandardCharsets.UTF_8)); Status s = new Status();
                s.state = j.optString("state"); s.name = j.optString("name"); s.unit = j.optString("unit"); s.error = j.optString("error"); s.phase = j.optString("phase");
                s.index = j.optInt("index"); s.steps = j.optInt("steps", STEPS.length); s.done = j.optLong("done"); s.total = j.optLong("total"); s.started = j.optDouble("started", 0);
                return s;
            } catch (Exception e) { return null; }
        }
        // a run that could not start Python, or that Python left without saying why: the screen shows the reason
        static void fail(File f, String why) {
            try {
                byte[] b = Launcher.readAll(f); org.json.JSONObject j;
                try { j = b == null ? new org.json.JSONObject() : new org.json.JSONObject(new String(b, StandardCharsets.UTF_8)); } catch (org.json.JSONException e) { j = new org.json.JSONObject(); }
                j.put("state", "failed"); j.put("error", why); Launcher.writeText(f, j.toString());
            } catch (Exception e) { Log.w(Launcher.TAG, "prepare: status: " + e); }
        }
        String amount() {   // the count, and the part of the step it is of (the shaders are counted again in each part)
            String detail = phaseLabel();
            String p = detail.isEmpty() ? "" : "  ·  " + detail;
            if (total <= 0) return detail;
            if (unit.equals("bytes")) return String.format(Locale.ROOT, UiLang.t("%.1f of %.1f GB", "%.1f / %.1f GB"), done / 1e9, total / 1e9) + p;
            if (unit.equals("%")) return (done * 100 / total) + " %" + p;   // the code step: its modules' rewrites, weighted by size (phone_pack.py rewrite)
            if ("shaders".equals(unit))
                return String.format(Locale.ROOT, UiLang.t("%,d of %,d shaders", "셰이더 %,d / %,d개"), done, total) + p;
            return String.format(Locale.ROOT, UiLang.t("%,d of %,d %s", "%,d / %,d %s"), done, total, unit) + p;
        }
        String phaseLabel() {
            if (!UiLang.ko() || phase.isEmpty()) return phase;
            switch (phase) {
                case "checking vertex shaders": return "버텍스 셰이더 확인";
                case "translating vertex shaders again": return "버텍스 셰이더 재변환";
                case "optimize": return "최적화";
                case "final pass": return "최종 처리";
                default: return phase.replaceFirst("^([0-9]+) of ([0-9]+) parts done$", "모듈 $1 / $2개 완료");
            }
        }
    }

    // The game this app plays: the host it carries (libdmhost_<title ID>.so); null for none
    String game() { List<String> h = l.hosts(); return h.isEmpty() ? null : h.get(0); }
    File statusFile() { String id = game(); return id == null ? null : new File(PackService.report(l, id), "status.json"); }
    // A Prepare begun and not finished: the screen to show instead of the games
    boolean active() { File f = statusFile(); Status s = f == null ? null : Status.read(f); return s != null && !"done".equals(s.state); }

    // After an app update: a ready game this phone prepared, by other packing tools than the app now carries (assets/pack/version.txt, against the copy
    // PackService.unpack keeps in <files>/pack when a Prepare starts). A new app's host may read other code or shaders than the old tools made, so the game is
    // prepared again before it is played. phone_pack.py makes again only the steps whose tools changed, and takes the shaders made before back out of the game's
    // pack first (seed_spv): about 4 minutes on an Odin 3, and seconds when the tools' changes make nothing new. A game pushed from a computer has no status.json
    boolean stale() {
        File sf = statusFile(); Status s = sf == null ? null : Status.read(sf);
        if (s == null || !"done".equals(s.state) || PackService.readText(PackService.uriFile(l)) == null) return false;
        String want = PackService.readAsset(l.getAssets(), "pack/version.txt");
        return want != null && !want.equals(PackService.readText(new File(PackService.packDir(l), "version.txt")));
    }
    // The Prepare again: its status says running from now on (phone_pack.py keeps this start), so the games stay hidden until it is done, paused or not
    void again() {
        File sf = statusFile();
        try {
            org.json.JSONObject j = new org.json.JSONObject();
            j.put("state", "running"); j.put("steps", STEPS.length); j.put("index", 0); j.put("started", System.currentTimeMillis() / 1000.0);
            Launcher.writeText(sf, j.toString());
        } catch (Exception e) { Log.w(Launcher.TAG, "prepare: status: " + e); }
        Log.i(Launcher.TAG, "prepare: the app's packing tools changed: preparing the game again");
        go();
    }

    void pick() {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
        try { l.startActivityForResult(i, PICK); } catch (Exception e) { l.toast(UiLang.t("This phone has no file picker: ", "이 기기에 파일 선택 앱이 없습니다. ") + e.getMessage()); }
    }

    boolean result(int req, int res, Intent data) {
        if (req != PICK) return false;
        if (res != Activity.RESULT_OK || data == null || data.getData() == null) return true;
        Uri uri = data.getData(); String id = game();
        if (id == null) { l.toast(UiLang.t("This app carries no game host", "게임을 실행할 모듈이 없습니다")); return true; }
        try { l.getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION); }
        catch (SecurityException e) { l.toast(UiLang.t("Android gave this app no lasting access to that file: pick it again from the file picker's own folders", "파일 접근 권한을 유지할 수 없습니다. 파일 선택 앱에서 원본 폴더를 열어 다시 선택하세요.")); return true; }
        String why = nup(uri);
        if (why != null) {
            release(uri);
            new AlertDialog.Builder(l, LauncherSaves.DIALOG).setTitle(UiLang.t("Not a game file", "게임 파일을 확인하세요")).setMessage(why).setPositiveButton("OK", null).show(); return true;
        }
        String before = PackService.readText(PackService.uriFile(l));
        try { Launcher.writeText(PackService.uriFile(l), uri.toString()); } catch (IOException e) { l.toast(UiLang.t("Can't keep the file's name: ", "파일 이름을 저장하지 못했습니다. ") + e.getMessage()); return true; }
        if (before != null && !before.equals(uri.toString())) release(Uri.parse(before));   // Android keeps a limited number of an app's lasting grants
        new File(PackService.report(l, id), "status.json").delete();   // a fresh screen; the steps' stamps stay (phone_pack.py takes them only for this same .nup)
        go();
        return true;
    }

    void release(Uri u) {
        try { l.getContentResolver().releasePersistableUriPermission(u, Intent.FLAG_GRANT_READ_URI_PERMISSION); } catch (RuntimeException e) { Log.w(Launcher.TAG, "prepare: " + e); }
    }

    // A .nup's mark: "NUP" and format version 1 (pack_nup.py SUPER); null when it is one
    String nup(Uri uri) {
        try (ParcelFileDescriptor p = l.getContentResolver().openFileDescriptor(uri, "r")) {
            if (p == null) return UiLang.t("The file can't be opened.", "파일을 열 수 없습니다.");
            byte[] h = new byte[4];
            try (FileInputStream in = new FileInputStream(p.getFileDescriptor())) { if (in.read(h) != 4) return UiLang.t("The file is empty.", "파일이 비어 있습니다."); }
            if (h[0] != 'N' || h[1] != 'U' || h[2] != 'P' || h[3] != 1) return UiLang.t("That is not a .nup file: pick your copy of the game, packed as one .nup.", ".nup 파일이 아닙니다. 보유한 게임을 하나로 묶은 .nup 파일을 선택하세요.");
            return null;
        } catch (Exception e) { return UiLang.t("The file can't be opened: ", "파일을 열 수 없습니다. ") + e.getMessage(); }
    }

    // Before Play: a game made from a .nup (RomFS.nup.img in its folder) has that file opened once. null when it opens; else why not
    String playable(Launcher.Game g) {
        if (!new File(g.dir, "RomFS.nup.img").isFile()) return null;
        String u = PackService.readText(PackService.uriFile(l));
        if (u == null) return UiLang.t("The app no longer knows which file holds the game: pick your .nup again.", "게임 파일을 다시 연결해야 합니다. .nup 파일을 선택하세요.");
        try (ParcelFileDescriptor p = l.getContentResolver().openFileDescriptor(Uri.parse(u), "r")) { return p == null ? UiLang.t("The game's file can't be opened.", "게임 파일을 열 수 없습니다.") : null; }
        catch (Exception e) { return UiLang.t("The game's file can't be opened (moved, deleted, or its card taken out): pick it again. ", "파일 위치가 바뀌었거나 SD 카드가 분리되었습니다. 게임 파일을 다시 선택하세요. ") + e.getMessage(); }
    }

    private long startingUntil;
    void go() {
        String id = game();
        if (id == null) return;
        PackService.start(l, id);
        // The separate service may take a moment to appear in the process list.
        startingUntil = SystemClock.elapsedRealtime() + 1800;
        if (!shown) show();
    }

    // Keep the actions attached through both progress and phase transitions. A 500 ms
    // refresh must never replace the view between button down and button up.
    private Screen current;

    void show() {
        shown = true;
        final int mine = ++shows;
        final File sf = statusFile();
        final String id = game();
        final boolean update = id != null && new File(PackService.gameDir(l, id), "spv.pack").isFile();
        current = new Screen(update);
        l.setContentView(current.page);
        final Runnable tick = new Runnable() {
            public void run() {
                if (!shown || mine != shows) return;
                if (l.isFinishing() || l.isDestroyed()) { hide(); return; }
                if (current.lastIndex < 0 || current.page.getWindowVisibility() == View.VISIBLE) {
                    Status s = sf == null ? null : Status.read(sf);
                    if (s != null && "done".equals(s.state)) { hide(); l.showGames(); return; }
                    boolean running = PackService.running(l);
                    if (running) startingUntil = 0;
                    current.render(s, running, !running && SystemClock.elapsedRealtime() < startingUntil);
                }
                l.ui.postDelayed(this, 500);
            }
        };
        tick.run();
    }

    void hide() { shown = false; current = null; startingUntil = 0; }

    private static void set(TextView view, String value) {
        if (!TextUtils.equals(view.getText(), value)) view.setText(value);
    }

    private final class Screen {
        final ScrollView page = new ScrollView(l);
        final boolean update;
        boolean pauseAction;
        final int width = l.getResources().getConfiguration().screenWidthDp;
        final int height = l.getResources().getConfiguration().screenHeightDp;
        final boolean wide = width >= 620 && width > height;
        final boolean shortScreen = wide && height < 420;
        final boolean roomy = wide && height >= 540 && width >= 860;
        final TextView stage, time, heading, work, percent, amount, message, action, choose;
        final ProgressBar bar;
        final LinearLayout[] rows = new LinearLayout[STEPS.length];
        final TextView[] order = new TextView[STEPS.length], labels = new TextView[STEPS.length];
        int lastIndex = -1, lastTone;

        private LinearLayout column() {
            LinearLayout box = new LinearLayout(l);
            box.setOrientation(LinearLayout.VERTICAL);
            return box;
        }

        private LinearLayout row() {
            LinearLayout box = new LinearLayout(l);
            box.setGravity(Gravity.CENTER_VERTICAL);
            return box;
        }

        private void space(LinearLayout box, int dp) { box.addView(new View(l), 1, l.px(dp)); }

        Screen(boolean update) {
            this.update = update;
            page.setBackgroundColor(Launcher.INK);
            page.setFillViewport(true);
            LinearLayout root = column();
            root.setGravity(Gravity.CENTER);
            int x = l.px(shortScreen ? 16 : wide ? Math.min(width / 22, 56) : 22);
            int y = l.px(shortScreen ? 10 : 24);
            root.setPadding(x, y, x, y);
            page.addView(root);

            LinearLayout content = wide ? row() : column();
            int available = Math.max(1, l.px(width) - x * 2);
            int maxWidth = l.px(wide ? 1100 : 520);
            root.addView(content, available > maxWidth ? maxWidth : -1, -2);
            LinearLayout intro = column(), rail = column();
            if (wide) {
                content.addView(intro, new LinearLayout.LayoutParams(0, -2, 1.06f));
                content.addView(new View(l), l.px(Math.min(width / 18, 68)), 1);
                content.addView(rail, new LinearLayout.LayoutParams(0, -2, 1f));
            } else {
                content.addView(intro, -1, -2);
                space(content, 24);
                content.addView(rail, -1, -2);
            }

            LinearLayout meta = row();
            stage = l.text("", 13, Launcher.READY, 700);
            stage.setFontFeatureSettings("tnum");
            stage.setLetterSpacing(UiLang.ko() ? .01f : .06f);
            stage.setCompoundDrawablePadding(l.px(7));
            meta.addView(stage);
            time = l.text("", 13, Launcher.TEXT2, 500);
            time.setGravity(Gravity.END);
            time.setFontFeatureSettings("tnum");
            meta.addView(time, new LinearLayout.LayoutParams(0, -2, 1));
            intro.addView(meta, -1, -2);
            space(intro, shortScreen ? 8 : 15);

            heading = l.text("", roomy ? 45 : shortScreen ? 29 : 35, Launcher.TEXT, 700);
            heading.setLetterSpacing(-.04f);
            heading.setAccessibilityHeading(true);
            intro.addView(heading);
            space(intro, shortScreen ? 14 : roomy ? 34 : 24);

            LinearLayout progress = row();
            work = l.text("", shortScreen ? 16 : 19, Launcher.TEXT, 700);
            work.setPadding(0, 0, l.px(8), 0);
            progress.addView(work, new LinearLayout.LayoutParams(0, -2, 1));
            percent = l.text("", shortScreen ? 20 : 26, Launcher.READY, 700);
            percent.setFontFeatureSettings("tnum");
            progress.addView(percent);
            intro.addView(progress, -1, -2);
            space(intro, 8);
            bar = new ProgressBar(l, null, android.R.attr.progressBarStyleHorizontal);
            bar.setPadding(0, 0, 0, 0);
            bar.setMax(1000);
            bar.setIndeterminateTintList(ColorStateList.valueOf(Launcher.READY));
            intro.addView(bar, -1, l.px(shortScreen ? 8 : 11));
            amount = l.text("", 13, Launcher.TEXT2, 500);
            amount.setFontFeatureSettings("tnum");
            amount.setPadding(0, l.px(7), 0, 0);
            intro.addView(amount);

            message = l.text("", shortScreen ? 13 : 14, Launcher.TEXT2, 400);
            message.setLineSpacing(0, 1.2f);
            space(intro, shortScreen ? 10 : 18);
            intro.addView(message);
            space(intro, shortScreen ? 12 : 22);
            LinearLayout buttons = row();
            action = l.pill("", Launcher.CREAM, Launcher.WHITE);
            action.setMinWidth(l.px(shortScreen ? 108 : 128));
            action.setMinHeight(l.px(48));
            action.setTextSize(15);
            action.setOnClickListener(new View.OnClickListener() {
                public void onClick(View v) {
                    if (!shown || current != Screen.this) return;
                    if (PackService.running(l) != pauseAction) return;
                    if (pauseAction) PackService.pause(l);
                    else go();
                    v.setEnabled(false);
                }
            });
            buttons.addView(action);
            choose = l.pill(UiLang.t("Pick another file", "다른 파일 선택"), Launcher.PANEL, Launcher.TEXT);
            choose.setMinHeight(l.px(48));
            choose.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { pick(); } });
            LinearLayout.LayoutParams second = new LinearLayout.LayoutParams(-2, -2);
            second.leftMargin = l.px(10);
            buttons.addView(choose, second);
            intro.addView(buttons, -1, -2);

            // A single paper inset, with one mint highlight that follows the current step.
            rail.setBackground(l.round(Launcher.PANEL, shortScreen ? 22 : 30, Launcher.LINE));
            int edge = l.px(shortScreen ? 8 : roomy ? 20 : 14);
            rail.setPadding(edge, edge, edge, edge);
            int size = l.px(shortScreen ? 23 : roomy ? 32 : 28);
            for (int i = 0; i < rows.length; i++) {
                LinearLayout r = rows[i] = row();
                r.setMinimumHeight(l.px(shortScreen ? 38 : roomy ? 58 : 48));
                int inset = l.px(shortScreen ? 9 : 14);
                r.setPadding(inset, l.px(4), inset, l.px(4));
                TextView n = order[i] = l.text("", shortScreen ? 11 : 13, Launcher.TEXT2, 700);
                n.setGravity(Gravity.CENTER);
                n.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
                r.addView(n, size, size);
                TextView name = labels[i] = l.text(UiLang.t(STEPS[i], STEPS_KO[i]),
                        shortScreen ? 13 : roomy ? 16 : 15, Launcher.TEXT2, 500);
                name.setPadding(l.px(shortScreen ? 9 : 13), 0, 0, 0);
                r.addView(name, new LinearLayout.LayoutParams(0, -2, 1));
                rail.addView(r, -1, -2);
            }
        }


        private void highlight(int at, int tone) {
            if (at == lastIndex && tone == lastTone) return;
            lastIndex = at;
            lastTone = tone;
            stage.setCompoundDrawablesRelative(l.dot(tone), null, null, null);
            stage.setTextColor(tone);
            percent.setTextColor(tone);
            LayerDrawable track = new LayerDrawable(new Drawable[]{
                    l.round(Launcher.SEG, 20, 0),
                    new ScaleDrawable(l.round(tone, 20, 0), Gravity.LEFT, 1f, -1f)
            });
            track.setId(1, android.R.id.progress);
            bar.setProgressDrawable(track);
            for (int i = 0; i < rows.length; i++) {
                boolean active = i + 1 == at, done = i + 1 < at;
                int fill = tone == Launcher.BUILD ? 0xFFFFE8DE : Launcher.LIFT;
                rows[i].setBackground(active ? l.round(fill, 16, 0) : null);
                set(order[i], done ? "✓" : Integer.toString(i + 1));
                order[i].setBackground(l.round(active ? tone : done ? Launcher.LIFT : Launcher.INK, 99, 0));
                order[i].setTextColor(active ? Launcher.WHITE : done ? Launcher.READY : Launcher.TEXT2);
                labels[i].setTextColor(active ? Launcher.TEXT : done ? Launcher.READY : Launcher.TEXT2);
                String state = active ? UiLang.t("Current step", "현재 단계") : done ? UiLang.t("Complete", "완료") : UiLang.t("Pending", "대기");
                labels[i].setContentDescription((i + 1) + ". " + labels[i].getText() + ", " + state);
            }
        }

        void render(Status s, boolean running, boolean starting) {
            boolean failed = !starting && !running && s != null && "failed".equals(s.state);
            boolean paused = !running && !starting && !failed;
            int at = s == null ? 0 : Math.max(0, Math.min(STEPS.length, s.index));
            highlight(at, failed ? Launcher.BUILD : paused ? Launcher.TEXT2 : Launcher.READY);
            set(stage, at == 0 ? UiLang.t("SETUP", "게임 설정") :
                    UiLang.t("STEP " + at + " / " + STEPS.length, at + " / " + STEPS.length + " 단계"));
            long sec = s == null || s.started <= 0 ? 0 : Math.max(0, (long) (System.currentTimeMillis() / 1000.0 - s.started));
            set(time, String.format(Locale.ROOT, UiLang.t("%02d:%02d elapsed", "%02d:%02d 경과"), sec / 60, sec % 60));
            set(heading, failed ? UiLang.t("Setup stopped", "준비 중 오류 발생") :
                    paused ? UiLang.t("Setup paused", "일시 정지됨") :
                    UiLang.t(shortScreen ? "Game setup" : "Preparing your game", "게임 준비 중"));
            set(work, at > 0 ? UiLang.t(STEPS[at - 1], STEPS_KO[at - 1]) :
                    UiLang.t("Getting started", "준비 시작"));
            // phone_pack resets the counter for each phase. A fraction of the whole
            // game would jump backwards when vertex shader checks begin.
            boolean known = s != null && s.total > 0;
            int progress = known ? (int) Math.min(1000, Math.max(0, s.done * 1000.0 / s.total)) : 0;
            bar.setIndeterminate(!known && (running || starting));
            if (!bar.isIndeterminate()) bar.setProgress(progress);
            set(percent, known ? progress / 10 + "%" : "");
            set(amount, s == null ? "" : "%".equals(s.unit) ? s.phaseLabel() : s.amount());
            message.setTextColor(failed ? Launcher.BUILD : Launcher.TEXT2);
            if (failed) {
                set(message, s.error.isEmpty() ? UiLang.t("Check the original file and try again.", "원본 파일을 확인하고 다시 시도하세요.") : s.error);
            } else if (paused) {
                set(message, UiLang.t("Keep the .nup file in place. Resume to continue from the last checkpoint.",
                        "원본 .nup 파일은 그대로 두세요. 재개하면 저장된 지점부터 이어서 준비합니다."));
            } else {
                String note = update ? UiLang.t("Reusing files from your previous setup.", "기존 파일 중 다시 쓸 수 있는 파일은 유지합니다.") :
                        UiLang.t("Your device may get warm. Keep the .nup file in place for play.", "기기가 뜨거워질 수 있어요. 플레이할 때도 원본 .nup 파일이 필요하니 옮기거나 삭제하지 마세요.");
                set(message, note + UiLang.t(" You can follow progress in notifications while using other apps.",
                        " 다른 앱을 사용하는 동안에도 알림에서 진행 상황을 볼 수 있어요."));
            }
            pauseAction = running;
            set(action, starting ? UiLang.t("Starting…", "시작 중…") : running ? UiLang.t("Pause", "일시 정지") :
                    failed ? UiLang.t("Try again", "다시 시도") : UiLang.t("Resume", "재개"));
            action.setEnabled(!starting);
            action.setAlpha(starting ? .64f : 1f);
            choose.setVisibility(running || starting ? View.GONE : View.VISIBLE);
        }
    }
}
