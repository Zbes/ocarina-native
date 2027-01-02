// The launcher: the app's entry activity. First the games on the phone, then a game's settings screen (docs/android.md lists the settings), then the game.
//   Games: <external files>/games/<title ID>/, copied by scripts/build_android_from_nsp.py (icon.jpg and control.nacp give the icon, name and version; game.json the name without them). The APK carries a
//   host per game packed on the computer, lib/arm64-v8a/libdmhost_<title ID>.so: a folder whose host this APK lacks is listed as needing an app update.
//   Settings: the host's settings for that game, grouped into Game, Controls and Experiments (ExperimentSettings.java). Play writes the choices to the game's launcher.txt (KEY=VALUE per line) and starts the
//   GameActivity with the game's title ID (intent extra "game", read by loader.c), which reads that file after env.txt without overriding it (front_android.c
//   env_file): a key env.txt sets is shown greyed out with its value. The choices are kept in SharedPreferences, per game. Defaults: the setting's own, or the game's
//   defaults.txt (KEY=VALUE, written by the packing script: the game language picked with --language).
//   The game runs in a process of its own (":game", AndroidManifest.xml): a start ends what is left of an earlier one first.
//   Saves: internal storage, saves/<title ID> (front_android.c). Back up saves backs every save up to <external files>/backups/<time>/; a folder copied to backups/restore/
//   is copied back into internal storage at the next start (after a backup of what is there), a game at a time. A game's settings screen also exports, imports and puts back
//   that game's save (its Save rows: LauncherSaves.java), and removes the game from the phone, keeping its save (Remove game: LauncherRemove.java, Removal.java).
package org.nxnative.android;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.AlertDialog;
import android.content.ComponentName;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.system.Os;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.HorizontalScrollView;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Spinner;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Date;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

import static org.nxnative.android.UiLang.t;

public class Launcher extends Activity {
    public static final String ACTION_RETURN = "org.nxnative.android.RETURN_TO_LAUNCHER";
    static final String TAG = "OcarinaNative";   // logcat's tag, as the host's (front_android.c); DroidPlay before 2026-12-15, nxnative before 0.5.0

    // nacp.py LANGUAGES: one bit of SupportedLanguageFlag (0x302C) per language, in this order
    static final String[][] LANGUAGES = {{"en-US", "American English"}, {"en-GB", "British English"}, {"ja", "Japanese"}, {"fr", "French"}, {"de", "German"},
        {"es-419", "Latin American Spanish"}, {"es", "Spanish"}, {"it", "Italian"}, {"nl", "Dutch"}, {"fr-CA", "Canadian French"}, {"pt", "Portuguese"}, {"ru", "Russian"},
        {"ko", "Korean"}, {"zh-Hant", "Traditional Chinese"}, {"zh-Hans", "Simplified Chinese"}, {"pt-BR", "Brazilian Portuguese"}};
    static final String[] KOREAN_NAMES = {"영어 (미국)", "영어 (영국)", "일본어", "프랑스어", "독일어",
        "스페인어 (중남미)", "스페인어", "이탈리아어", "네덜란드어", "프랑스어 (캐나다)", "포르투갈어", "러시아어",
        "한국어", "중국어 (번체)", "중국어 (간체)", "포르투갈어 (브라질)"};

    // A setting: an environment variable the host reads, one row of the settings screen
    static final class Setting {
        final String key, kind, section, label, note; String[] values, labels; float lo, hi, step; String def; String on = "1", off = "0";
        String alias;   // an earlier variable for the same thing (DM_RENDER_SCALE beside the 3D resolution's DM_RENDER_ROWS): env.txt naming it fixes the row too, and Play leaves the key out so the host takes env.txt's
        String omit;   // a choice Play leaves out of launcher.txt (descriptor-set reuse's "auto", ExperimentSettings.java): the host's own default decides, device by device
        Setting(String key, String kind, String section, String label, String note) { this.key = key; this.kind = kind; this.section = section; this.label = label; this.note = note; }
    }
    // A game folder on the phone
    static final class Game {
        String id, name, version; File dir; byte[] nacp; boolean hosted; long bytes;
    }

    File ext, games, internal; SharedPreferences app, prefs; Map<String, String> envFile, defaults;
    Game game;   // the one whose settings are shown
    final List<Setting> settings = new ArrayList<>();
    LauncherSaves saves; LauncherRemove remove; LauncherNpu npu; LauncherDriver driver; LauncherPrepare prepare;
    ScrollView settingsScroll;   // the settings panel's, for a redraw that keeps its place (LauncherNpu.redraw)
    // Rows kept in the code but not offered (since 2026-12-16): CPU/GPU AutoTDP for AYN devices (DM_AUTOTDP: the clock handling it competed with has
    // changed a lot and works well; to be measured afresh before it comes back), and the touch controls' size, inset and height (DM_PAD_SCALE / INSET / RAISE: the app
    // is for handhelds with controls of their own; for phones without, later). The game sees their defaults: AutoTDP off, the touch layout as standard
    static final boolean AUTOTDP_ROW = false, TOUCH_ROWS = false;
    final Map<String, String> chosen = new HashMap<>();
    private TextView upscalerValue;
    private Switch npuSwitch;
    private boolean updatingPair;
    LinearLayout list; float dp;
    final Handler ui = new Handler(Looper.getMainLooper());

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        UiLang.init(this);
        ext = getExternalFilesDir(null); if (ext == null) ext = getFilesDir();
        games = new File(ext, "games"); internal = getFilesDir(); saves = new LauncherSaves(this); remove = new LauncherRemove(this); npu = new LauncherNpu(this); driver = new LauncherDriver(this); prepare = new LauncherPrepare(this);
        new Thread(new Runnable() { public void run() { Removal.sweep(games); } }, "sweep").start();   // a game folder a removal cut short left (Removal.java)
        final String files = getFilesDir().getPath();   // the clocks AutoTDP held in a game session that ended without putting them back (a forced stop, a crash): back now
        final File tdpNote = new File(ext, "autotdp_check.txt");
        new Thread(new Runnable() { public void run() { String r = AutoTdp.leftover(files); if (r != null) { AutoTdp.checkOut = tdpNote; AutoTdp.note("launcher: " + r); } } }, "autotdp-leftover").start();
        AutoTdp.checkOut = tdpNote;
        if (AUTOTDP_ROW) AutoTdp.lookup(new Runnable() { public void run() { ui.post(new Runnable() { public void run() {   // AYN's root helper answers: the toggle into a settings screen already up
            boolean shown = false; for (Setting t : settings) shown |= t.key.equals("DM_AUTOTDP");
            if (AUTOTDP_ROW && game != null && list != null && !shown) showSettings(game); } }); } });
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN | WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        dp = getResources().getDisplayMetrics().density;
        app = getSharedPreferences("app", MODE_PRIVATE);
        envFile = readKeys(new File(ext, "env.txt"));
        String note = restore();
        if (note != null) toast(note);
        showGames();
        Intent intent = getIntent();
        if (intent == null || !ACTION_RETURN.equals(intent.getAction())) opened(intent);
        // Only an explicit fresh app launch can skip. Recents, restored activities, the
        // in-game menu, desktop requests and incoming save operations stay interactive.
        quickPending = b == null && note == null && game != null && isAppLaunch(intent);
    }

    private final AppUpdate updates = new AppUpdate(this);
    String launcherVersion = "";
    private TextView updateAction;
    private boolean compactUpdate;

    boolean updatingNotVisible() {
        return launchQueued || updateAction == null || !updateAction.isShown();
    }

    void refreshUpdateBadge() {
        if (updateAction == null) return;
        String latest = updates.available(launcherVersion);
        boolean show = latest != null;
        String hint = show ? t("Update available", "업데이트 있음") + "  v" + UpdateRelease.label(latest)
                           : t("Check for updates", "업데이트 확인");
        updateAction.setText(show ? (compactUpdate ? "NEW" : t("Update available", "업데이트 있음"))
                                  : (compactUpdate ? "↑" : t("Update", "업데이트")));
        updateAction.setContentDescription(hint);
        updateAction.setTooltipText(hint);
        updateAction.setTextSize(compactUpdate && !show ? 20 : (compactUpdate ? 11 : 13));
        updateAction.setTextColor(show ? Parchment.INK : READY);
        updateAction.setBackground(show ? new Parchment(dp, Parchment.GOLD) : round(PANEL, 5, LINE));
    }


    @Override protected void onDestroy() {
        updates.cancel();
        super.onDestroy();
    }

    private boolean quickPending;
    private boolean launchQueued;
    static boolean isAppLaunch(Intent intent) {
        return intent != null && isAppLaunch(intent.getAction(), intent.hasCategory(Intent.CATEGORY_LAUNCHER),
            intent.getFlags(), intent.hasExtra("game") || intent.hasExtra("play")
            || intent.hasExtra("show_when_locked") || intent.hasExtra("autotdp_check"));
    }

    static boolean isAppLaunch(String action, boolean launcher, int flags, boolean explicit) {
        return Intent.ACTION_MAIN.equals(action) && launcher && !explicit
            && (flags & Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY) == 0;
    }

    private void quickPlay() {
        if (!quickPending) return;
        quickPending = false;
        if (game == null || !game.hosted || !prefs.getBoolean("quick_play", false)
                || saves.busy || saves.source != null || driver.busy || npu.busy
                || prepare.active() || prepare.stale() || isFinishing() || isDestroyed()) return;
        if (game.id.equals(runningGame())) {
            // Leave the running session's choices untouched.
            resume();
            return;
        }
        if (gameLeftover()) return;  // cleaning up a leftover task requires a manual Play
        long now = System.currentTimeMillis();
        long last = prefs.getLong("quick_attempt", 0L);
        if (recentAttempt(now, last)) {
            // If the process died during launch, give the user a way back to settings.
            prefs.edit().remove("quick_attempt").apply();
            toast(t("Quick play paused after a recent launch. Press Play to try again.",
                    "방금 게임을 실행했어요. 다시 시작하려면 게임 시작을 누르세요."));
            return;
        }
        // Keep the same .nup, shader, NPU consent and restart checks as a manual Play.
        // Store the guard before launching so that even a very early crash is recoverable.
        if (prefs.edit().putLong("quick_attempt", now).commit()) play();
    }

    static boolean recentAttempt(long now, long last) {
        return last > 0 && now >= last && now - last < 90000L;
    }

    // The desktop app's Play (scripts/nxnative_android.py: am start ... --es game <title ID> [--ez play true]): that game's settings, or the game itself
    @Override protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        setIntent(i);
        quickPending = false;
        if (ACTION_RETURN.equals(i.getAction())) {
            // The game writes its live choices to panel.txt in its own process.
            // Rebuild even when this activity was already underneath the game.
            onLock = false;
            showGames();
        } else {
            opened(i);
            quickPending = game != null && isAppLaunch(i);
        }
        saves.incoming();
    }
    // --ez show_when_locked true (a test run over adb, as peanuts-native's control commands): the launcher and the game it starts show over the lock
    // screen and turn the screen on, so a run needs nobody at the device. Only that extra asks for it: a player's own start keeps the lock screen in front
    boolean onLock;
    void opened(Intent i) {
        onLock = i != null && i.getBooleanExtra("show_when_locked", false);
        if (onLock) { setShowWhenLocked(true); setTurnScreenOn(true); }
        final String tdp = i != null ? i.getStringExtra("autotdp_check") : null;   // a test over adb: AYN's root helper tried from this app (AutoTdp.check), results in logcat
        if (tdp != null) { i.removeExtra("autotdp_check"); new Thread(new Runnable() { public void run() { AutoTdp.check(tdp, new File(ext, "autotdp_check.txt")); } }, "autotdp-check").start(); }
        String id = i != null ? i.getStringExtra("game") : null; if (id == null) return;
        for (Game g : scan()) if (g.id.equalsIgnoreCase(id) && g.hosted) { showSettings(g); if (i.getBooleanExtra("play", false)) play(true); return; }
        toast(t("The game " + id + " is not installed or is unsupported.", id + " 게임이 설치되지 않았거나 이 앱에서 지원하지 않습니다."));
    }

    @Override protected void onResume() {
        super.onResume();
        if (npu.lastRun != null) npu.lastRun.refresh();
        saves.incoming();
        quickPlay();
        if (!launchQueued) measureTextures();
        updates.foreground();
    }
    @Override protected void onPause() {
        stopUsbTest();
        if (textureScan != null) { textureScan.interrupt(); textureScan = null; }
        updates.stopProbe();
        super.onPause();
    }
    @Override public void onBackPressed() { super.onBackPressed(); }   // the game's screen is the first: Back leaves the app (there is no games list behind it)
    @Override protected void onActivityResult(int req, int res, Intent data) {
        if (updates.result(req)) return;
        if (GameLogs.result(this, req, res, data)) return;
        if (!saves.result(req, res, data) && !driver.result(req, res, data) && !prepare.result(req, res, data))
            super.onActivityResult(req, res, data);
    }

    // ---------------- The games ----------------
    List<Game> scan() {
        List<Game> out = new ArrayList<>();
        String libs = getApplicationInfo().nativeLibraryDir;
        File[] ds = games.listFiles(); if (ds == null) return out;
        Arrays.sort(ds);
        for (File d : ds) {
            if (!d.isDirectory() || !d.getName().matches("[0-9A-Fa-f]{16}")) continue;
            if (!new File(d, "code/main.fixups.tsv").exists()) continue;
            Game g = new Game(); g.id = d.getName().toUpperCase(Locale.ROOT); g.dir = d; g.nacp = readAll(new File(d, "control.nacp"));
            g.name = title(g.nacp, packedName(d, g.id)); g.version = displayVersion(g.nacp); g.hosted = new File(libs, "libdmhost_" + g.id + ".so").exists();
            File img = new File(d, "RomFS.img"); g.bytes = img.exists() ? img.length() : romfsBytes(d);
            out.add(g);
        }
        return out;
    }

    // ---------------- The look ----------------
    // Aged paper, brass and a high-contrast focus ring. The shared constants also style
    // the Prepare, driver, NPU and save panels.
    static final int INK = 0xFF18120E, PANEL = 0xFF302217, LIFT = 0xFF56391E, SEG = 0xFF6D5337, LINE = 0x68D5A464;
    static final int TEXT = Parchment.IVORY, TEXT2 = 0xFFE0CDB0, CREAM = 0xFFF5BB56, READY = Parchment.BRASS, BUILD = 0xFFFFAD84;
    static final int FOCUS = 0xFFF0FAFF, WHITE = 0xFFFFFFFF;

    private int widthDp() { return Math.round(getResources().getDisplayMetrics().widthPixels / dp); }
    private int heightDp() { return Math.round(getResources().getDisplayMetrics().heightPixels / dp); }
    private int margin() { return widthDp() < 720 ? 15 : Math.min(48, widthDp() / 30); }

    // The launcher follows the device. The running game keeps its landscape surface.
    // Reflow the existing preferences without repeating quick play or file import.
    @Override public void onConfigurationChanged(android.content.res.Configuration c) {
        super.onConfigurationChanged(c);
        dp = getResources().getDisplayMetrics().density;
        if (prepare == null || isFinishing() || isDestroyed()) return;
        if (prepare.shown) { prepare.show(); return; }
        if (game == null || list == null || settingsScroll == null) { showGames(); return; }
        int index = 0, y = settingsScroll.getScrollY();
        while (index + 1 < list.getChildCount() && list.getChildAt(index).getBottom() <= y) index++;
        int offset = list.getChildCount() == 0 ? 0 : Math.max(0, y - list.getChildAt(index).getTop());
        setContentView(build(game));
        final ScrollView scroller = settingsScroll;
        final View anchor = list.getChildAt(Math.min(index, list.getChildCount() - 1));
        if (anchor != null && y > 0) scroller.post(() -> scroller.scrollTo(0,
            anchor.getTop() + Math.min(offset, anchor.getHeight())));
    }

    private void chooseLanguage() {
        final CharSequence[] choices = {t("System default", "기기 설정 따르기"), "한국어", "English"};
        new AlertDialog.Builder(this, android.R.style.Theme_Material_Light_Dialog_Alert)
            .setTitle(t("Launcher language", "런처 언어"))
            .setSingleChoiceItems(choices, UiLang.mode(), new DialogInterface.OnClickListener() { public void onClick(DialogInterface dialog, int which) {
                dialog.dismiss();
                if (which == UiLang.mode()) return;
                if (!UiLang.set(Launcher.this, which)) {
                    toast(t("Could not save the launcher language.", "런처 언어를 저장하지 못했습니다."));
                    return;
                }
                // No recreate or restart intent. The user's game language stays untouched.
                quickPending = false;
                if (game == null) showGames(); else showSettings(game);
            } }).show();
    }

    private TextView barAction(String title, View.OnClickListener action) {
        TextView b = pill(title, PANEL, TEXT);
        b.setPadding(px(widthDp() < 700 ? 10 : 16), 0, px(widthDp() < 700 ? 10 : 16), 0);
        b.setMinHeight(px(44)); b.setOnClickListener(action);
        return b;
    }

    private LinearLayout home() {
        boolean small = heightDp() < 380;
        LinearLayout root = new LinearLayout(this); root.setOrientation(LinearLayout.VERTICAL);
        root.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR,
            new int[] {0xFF352416, INK, 0xFF0F0E0A}));
        root.setPadding(px(margin()), px(small ? 8 : 16), px(margin()), px(small ? 10 : 18));
        LinearLayout bar = new LinearLayout(this); bar.setGravity(Gravity.CENTER_VERTICAL);
        ImageView mark = new ImageView(this);
        // Use the artwork itself. The system may put the app icon in a mask.
        Bitmap instrument = ocarina();
        if (instrument != null) mark.setImageBitmap(instrument);
        else mark.setImageDrawable(getApplicationInfo().loadIcon(getPackageManager()));
        mark.setScaleType(ImageView.ScaleType.FIT_CENTER);
        bar.addView(mark, new LinearLayout.LayoutParams(px(widthDp() >= 620 ? 46 : 34), px(34)));
        TextView word = text(getApplicationInfo().loadLabel(getPackageManager()).toString(), 18, TEXT, 700);
        word.setLetterSpacing(-0.02f); word.setPadding(px(10), 0, px(8), 0);
        word.setSingleLine(); word.setEllipsize(android.text.TextUtils.TruncateAt.END);
        // Keep the package's version visible, even when there is no game installed.
        String version = "";
        try { version = getPackageManager().getPackageInfo(getPackageName(), 0).versionName; }
        catch (android.content.pm.PackageManager.NameNotFoundException ignored) {}
        launcherVersion = version;
        LinearLayout.LayoutParams label = new LinearLayout.LayoutParams(-2, -2);
        word.setTypeface(Typeface.create("serif", Typeface.BOLD));
        word.setMaxWidth(px(Math.max(110, widthDp() - 532)));
        if (widthDp() >= 620) bar.addView(word, label);
        if (version != null && !version.isEmpty()) {
            TextView badge = text("v" + UpdateRelease.label(version), 11, READY, 700);
            badge.setBackground(round(INK, 4, LINE));
            badge.setPadding(px(5), px(4), px(5), px(4));
            LinearLayout.LayoutParams vp = new LinearLayout.LayoutParams(-2, -2); vp.leftMargin = px(6); bar.addView(badge, vp);
        }
        bar.addView(new View(this), new LinearLayout.LayoutParams(0, 1, 1));
        if (UpdateRelease.ID.equals(getPackageName())) {
            compactUpdate = widthDp() < 700 || getResources().getConfiguration().fontScale > 1.25f;
            TextView update = barAction("", v -> updates.check());
            update.setMinWidth(px(42));
            // setSingleLine() would replace barAction's 44dp minimum with a one-line height.
            update.setMaxLines(1);
            update.setEllipsize(android.text.TextUtils.TruncateAt.END);
            if (compactUpdate) update.setPadding(px(5), 0, px(5), 0);
            updateAction = update;
            refreshUpdateBadge();
            LinearLayout.LayoutParams up = new LinearLayout.LayoutParams(-2, -2);
            up.rightMargin = px(8);
            bar.addView(update, up);
        }
        TextView logs = barAction(t("Export logs", "로그 내보내기"), new View.OnClickListener() { public void onClick(View v) { GameLogs.export(Launcher.this); } });
        if (widthDp() >= 680) {
            logs.setCompoundDrawablesRelative(glyph(new float[]{8,2,8,11,4,7,8,11,12,7,8,11,8,13,3,13,13,13}, READY, false), null, null, null);
            logs.setCompoundDrawablePadding(px(7));
        }
        bar.addView(logs);
        TextView lang = barAction(t("English", "한국어"), new View.OnClickListener() { public void onClick(View v) { chooseLanguage(); } });
        lang.setContentDescription(t("Launcher language, English", "런처 언어, 한국어"));
        lang.setCompoundDrawablesRelative(null, null, glyph(new float[]{4, 6, 8, 10, 12, 6}, READY, false), null);
        lang.setCompoundDrawablePadding(px(6));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-2, -2); lp.leftMargin = px(8);
        bar.addView(lang, lp);
        bar.setPadding(px(8), px(4), px(8), px(4));
        bar.setBackground(new Parchment(dp, Parchment.BANNER));
        LinearLayout.LayoutParams header = new LinearLayout.LayoutParams(-1, -2);
        header.bottomMargin = px(small ? 6 : 12);
        root.addView(bar, header);
        return root;
    }

    // Start with an actual action, regardless of whether the player has installed a game yet.
    void showGames() {
        game = null;
        textureUsage = textureClear = null;
        if (prepare.active()) { prepare.show(); return; }
        if (prepare.stale()) { prepare.again(); return; }
        prepare.hide();
        List<Game> gs = scan();
        for (Game g : gs) if (g.hosted) { showSettings(g); return; }
        LinearLayout root = home();
        boolean small = heightDp() < 380;
        ScrollView body = new ScrollView(this);
        body.setFillViewport(true); body.setVerticalScrollBarEnabled(false);
        body.setBackground(new Parchment(dp, Parchment.PAGE)); body.setClipToOutline(true);
        LinearLayout col = new LinearLayout(this); col.setOrientation(LinearLayout.VERTICAL);
        col.setGravity(Gravity.CENTER_VERTICAL);
        int side = widthDp() < 740 ? 20 : 36;
        col.setPadding(px(side), px(small ? 12 : 24), px(side), px(small ? 12 : 24));
        body.addView(col);
        if (gs.isEmpty()) {
            LinearLayout layout = new LinearLayout(this); layout.setGravity(Gravity.CENTER_VERTICAL);
            LinearLayout intro = new LinearLayout(this); intro.setOrientation(LinearLayout.VERTICAL);
            TextView label = caps(t("Welcome", "처음 오셨군요"));
            label.setCompoundDrawablesRelative(dot(CREAM), null, null, null); label.setCompoundDrawablePadding(px(7));
            intro.addView(label);
            TextView h = text(t("Add your game", "게임을 추가해 주세요"), small ? 25 : 31, TEXT, 700);
            h.setLetterSpacing(-0.035f); h.setPadding(0, px(8), 0, 0); intro.addView(h);
            TextView sub = text(t("Choose your own .nup file. Keep it on this device so the game can read it while you play.",
                "이 기기에서 .nup 파일을 선택해 주세요. 게임을 할 때도 원본 파일이 필요해요."), 14, TEXT2, 400);
            sub.setPadding(0, px(8), 0, px(small ? 12 : 22)); sub.setLineSpacing(0, 1.27f); sub.setMaxWidth(px(400));
            intro.addView(sub);
            TextView add = pill(t("Choose game file", "게임 파일 선택"), CREAM, WHITE);
            add.setTypeface(Typeface.create("sans-serif", Typeface.BOLD)); add.setElevation(px(2));
            add.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15);
            add.setCompoundDrawablesRelative(null, null, glyph(new float[] {6, 3, 11, 8, 6, 13}, Parchment.INK, false), null);
            add.setCompoundDrawablePadding(px(9)); add.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { prepare.pick(); } });
            add.setMinWidth(px(180)); add.setMinHeight(px(48)); intro.addView(add, new LinearLayout.LayoutParams(-2, -2));
            layout.addView(intro, new LinearLayout.LayoutParams(0, -2, 1));
            if (heightDp() > widthDp()) {
                int size = Math.min(widthDp() - 100, Math.min(255, heightDp()/3));
                if (size > 90) col.addView(new ConsoleArt(this), 0, new LinearLayout.LayoutParams(-1, px(size)));
            } else if (widthDp() >= 540) {
                int artHeight = Math.min(340, Math.min(widthDp() / 3, Math.max(145, heightDp() - 188)));
                layout.addView(new ConsoleArt(this), new LinearLayout.LayoutParams(0, px(artHeight), 1.05f));
            }
            col.addView(layout);
        } else {
            TextView label = caps(t("On this device", "설치된 게임") + "  ·  " + gs.size());
            label.setPadding(0, 0, 0, px(14)); col.addView(label);
            int cover = Math.max(112, Math.min(220, heightDp() - 252));
            HorizontalScrollView hs = new HorizontalScrollView(this); hs.setHorizontalScrollBarEnabled(false);
            LinearLayout row = new LinearLayout(this);
            for (int i = 0; i < gs.size(); i++) {
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(px(cover), -2);
                if (i > 0) lp.leftMargin = px(24);
                row.addView(tile(gs.get(i), cover), lp);
            }
            hs.addView(row); col.addView(hs);
        }
        HorizontalScrollView actions = new HorizontalScrollView(this); actions.setHorizontalScrollBarEnabled(false);
        LinearLayout row = new LinearLayout(this);
        row.setPadding(0, px(small ? 12 : 24), 0, 0);
        final String running = returningFromGame() ? null : runningGame();
        if (running != null) {
            TextView resumeButton = pill(t("Resume game", "게임 재개"), LIFT, READY);
            resumeButton.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { resume(); } }); row.addView(resumeButton);
        }
        if (gs.isEmpty()) {
            TextView test = pill(t("Run self-test", "자체 테스트"), LIFT, READY);
            test.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { selftest(); } }); row.addView(test);
        }
        TextView backupButton = pill(t("Back up saves", "저장 데이터 백업"), 0, TEXT2);
        backupButton.setOnClickListener(new View.OnClickListener() { public void onClick(View v) {
            String path = backup();
            toast(path == null ? t("Nothing to back up", "백업할 저장 데이터가 없습니다.")
                    : t("Saves backed up to ", "저장 데이터 백업 위치  ") + path);
        } });
        row.addView(backupButton);
        // A cache can outlive a removed game. Keep it accessible without a game file.
        TextView textures = pill(t("Texture cache", "텍스처 캐시"), 0, TEXT2);
        textures.setOnClickListener(v -> {
            View usage = textureUsageRow();
            usage.setBackgroundColor(PANEL);
            usage.setPadding(px(16), px(14), px(16), px(14));
            new AlertDialog.Builder(this, android.R.style.Theme_Material_Light_Dialog_Alert)
                .setTitle(textures.getText()).setView(usage)
                .setNegativeButton(t("Close", "닫기"), null).show();
        });
        row.addView(textures); actions.addView(row); col.addView(actions);
        root.addView(body, new LinearLayout.LayoutParams(-1, 0, 1));
        setContentView(root);
    }

    View tile(final Game g, int cover) {
        LinearLayout t = new LinearLayout(this); t.setOrientation(LinearLayout.VERTICAL);
        t.addView(art(g, 22), new LinearLayout.LayoutParams(px(cover), px(cover)));
        if (!g.hosted) t.getChildAt(0).setAlpha(0.45f);
        TextView n = text(g.name, 15, g.hosted ? TEXT : TEXT2, 500); n.setMaxLines(2); n.setEllipsize(android.text.TextUtils.TruncateAt.END); n.setPadding(0, px(12), 0, px(3));
        t.addView(n);
        String sub = g.hosted ? (g.version != null ? g.version + " · " : "") + String.format(Locale.ROOT, "%.1f GB", g.bytes / 1073741824.0) : t("Update the app from your computer", "컴퓨터에서 앱을 업데이트하세요");
        TextView s = text(sub, 12, g.hosted ? TEXT2 : BUILD, 400); s.setFontFeatureSettings("tnum"); t.addView(s);
        press(t);
        t.setOnClickListener(new View.OnClickListener() { public void onClick(View v) {
            if (!g.hosted) {   // no settings screen to remove it from, so here
                new AlertDialog.Builder(Launcher.this, LauncherSaves.DIALOG).setTitle(g.name)
                    .setMessage(t("Update the app to play this game, or remove its files from this device.",
                        "이 게임을 플레이하려면 앱을 업데이트하세요. 기기에서 게임 파일을 삭제할 수도 있습니다."))
                    .setPositiveButton(t("OK", "확인"), null)
                    .setNeutralButton(t("Remove…", "삭제…"), new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) { remove.ask(g); } }).show();
                return;
            }
            showSettings(g); } });
        return t;
    }
    String nameOf(String id) { for (Game g : scan()) if (g.id.equalsIgnoreCase(id)) return g.name; return id; }

    // ---------------- A game's settings ----------------
    boolean dockedProfile() {
        String override = envFile.get("DM_OPMODE");
        return "1".equals(override != null ? override : prefs.getString("DM_OPMODE", "0"));
    }
    String preferenceKey(String key) {
        return "DM_RENDER_ROWS".equals(key) && dockedProfile() ? "dock_render_rows" : key;
    }
    // Requests below the native level go through the game's own discrete
    // picker. Show targets, not a fabricated ratio based on handheld output.
    static String[][] dockSizes() {
        return new String[][] {{"864","720","630"},
            {t("864p (Original)", "864p (기본)"),t("720p target", "720p 목표"),t("630p target", "630p 목표")},
            {"1.0","0.83333","0.72917"},{"864"}};
    }
    void showSettings(Game g) {
        game = g;
        prefs = getSharedPreferences("launcher_" + g.id, MODE_PRIVATE);
        defaults = readKeys(new File(g.dir, "defaults.txt")); defaults.putAll(profileKeys(g.id));   // this app's own profile over the copy from when the files were pushed
        settings.clear(); chosen.clear();
        define(g.nacp);
        mergePanel(g);
        // The 3D resolution's Dynamic is gone as a choice (1.9.7): a saved "dynamic" -- the preference, or an old panel.txt mergePanel just took in --
        // becomes the largest level as ceiling with the variable resolution on, the same walk it always was. After mergePanel, so both sources land
        // here; the docked rows keep their own default if an old panel's dynamic reached them
        String[] mig = legacyDynamic(prefs.getString("DM_RENDER_ROWS", null), defaults.get("DM_RENDER_LEVELS"));
        if (mig != null) {
            prefs.edit().putString("DM_RENDER_ROWS", mig[0]).putString("DM_RENDER_FALLBACK", mig[1]).apply();
            Log.i(TAG, "3D resolution Dynamic taken as " + mig[0] + " rows with the variable resolution on");
        } else if ("dynamic".equals(prefs.getString("DM_RENDER_ROWS", null)) && !dockedProfile()) {
            for (Setting s : settings) if ("DM_RENDER_ROWS".equals(s.key)) prefs.edit().putString(s.key, s.def).apply();
        }
        if ("dynamic".equals(prefs.getString("dock_render_rows", null)))
            prefs.edit().putString("dock_render_rows", dockSizes()[3][0]).apply();
        for (Setting s : settings) {
            String saved = prefs.getString(preferenceKey(s.key), s.def);
            String kept = LauncherDriver.kept(s, nearest(s, saved));
            // Resolve old fixed rows after merging the side menu and before quick play. Keep higher
            // choices saved if this game's current rewrite only supports downscaling.
            if ("DM_RENDER_ROWS".equals(s.key) && !dockedProfile() && ("540".equals(saved) || "648".equals(saved)) && !saved.equals(kept))
                prefs.edit().putString(s.key, kept).apply();
            if (TextureCache.KEY.equals(s.key) && !kept.equals(saved))
                prefs.edit().putString(s.key, kept).apply();
            chosen.put(s.key, kept);
        }
        // The preset's generation default reaches anyone with no saved
        // choice for it, an existing player included; keep it off
        // where the cap and refresh cannot split evenly (fgPresetFits).
        if (!prefs.contains("DM_VK_FG") && "1".equals(chosen.get("DM_VK_FG"))
                && !fgPresetFits(fpsValue(chosen.get("DM_FPS_CAP")), screenHz()))
            chosen.put("DM_VK_FG", "0");
        reconcileUpscaler();
        setContentView(build(g));
    }

    void reconcileUpscaler() {
        // A pre-link setting or a panel saved by an older host can contain both.
        // A temporary env.txt override must not rewrite either preference.
        if (UpscaleChoice.ON.equals(chosen.get(UpscaleChoice.NPU)) && UpscaleChoice.otherFixed(envFile))
            chosen.put(UpscaleChoice.NPU, UpscaleChoice.OFF);
        if (UpscaleChoice.ON.equals(envFile.get(UpscaleChoice.NPU)) && !envFile.containsKey(UpscaleChoice.UP))
            chosen.put(UpscaleChoice.UP, UpscaleChoice.GAME);
        if (!envFile.containsKey(UpscaleChoice.UP) && !envFile.containsKey(UpscaleChoice.NPU)
                && UpscaleChoice.ON.equals(chosen.get(UpscaleChoice.NPU)) && !UpscaleChoice.GAME.equals(chosen.get(UpscaleChoice.UP)))
            set(npu.setting(), UpscaleChoice.ON);
    }

    // What the game's in-game menu chose last (GameMenu.java, written by front_android.c panel_write into the game folder's panel.txt) becomes this screen's choice, and the
    // file goes: from here on the screen's choice is the one the next start takes (Play writes launcher.txt). Only keys this screen has are taken
    // A choice of numbers whose kept value is not one of them (a render scale from the earlier slider, 0.75) reads as the nearest one
    static String nearest(Setting s, String v) {
        if ("DM_SCENE_LAB".equals(s.key)) return s.on.equals(v) ? s.on : s.off;
        String experiment = ExperimentSettings.normalize(s, v);   // an experiment row's saved choice, as its host reads it (ExperimentSettings.java)
        if (experiment != null) return experiment;
        if ("DM_FPS_CAP".equals(s.key)) return Integer.toString(fpsValue(v));
        if (!s.kind.equals("choice") || v == null || indexOf(s.values, v) >= 0) return v;
        if (s.key.equals(TextureCache.KEY)) {
            if ("16".equals(v) || "32".equals(v)) return "8";
            return "2".equals(v) ? "4" : s.def;
        }
        if (s.key.equals("DM_LANG") || s.key.equals("DM_VK_RAM_SAVER")) return s.def;
        float x; try { x = Float.parseFloat(v); } catch (NumberFormatException e) { return v; }
        String best = null; float bd = Float.MAX_VALUE;
        for (String c : s.values) {   // (a choice that is not a number is never the nearest)
            float d; try { d = Math.abs(Float.parseFloat(c) - x); } catch (NumberFormatException e) { continue; }
            if (d < bd) { bd = d; best = c; } }
        return best != null ? best : v;
    }
    void mergePanel(Game g) {
        File f = new File(g.dir, "panel.txt"); Map<String, String> p = readKeys(f); if (p.isEmpty()) return;
        SharedPreferences.Editor e = prefs.edit();
        // When the NPU device is unavailable the host omits its toggle. A new GPU
        // selection must still survive the next start, even with an old NPU preference.
        if (!p.containsKey(UpscaleChoice.NPU) && p.containsKey(UpscaleChoice.UP)
                && !UpscaleChoice.GAME.equals(p.get(UpscaleChoice.UP))
                && !envFile.containsKey(UpscaleChoice.UP) && !envFile.containsKey(UpscaleChoice.NPU)
                && UpscaleChoice.ON.equals(prefs.getString(UpscaleChoice.NPU, null)))
            e.putString(UpscaleChoice.NPU, UpscaleChoice.OFF);
        for (Setting s : settings) if (p.containsKey(s.key)) {
            // A HUD change also snapshots the current upscaler and NPU values.
            // Do not turn a diagnostic override or its forced companion into a preference.
            if (UpscaleChoice.panelOverride(s.key, envFile)) continue;
            e.putString(preferenceKey(s.key), p.get(s.key));
            Log.i(TAG, "in-game menu's " + s.key + "=" + p.get(s.key) + " taken into the settings");
        }
        e.apply(); if (!f.delete()) Log.w(TAG, "panel.txt not removed");
    }

    // Some .nup files have no control.nacp. With no usable language bits, offer the standard
    // choices and let the game handle unavailable translations. Respect an explicit single language.
    static Setting gameLanguage(byte[] nacp, String preset) {
        int flags = nacp != null && nacp.length >= 0x3030 ? (nacp[0x302C] & 0xFF) | (nacp[0x302D] & 0xFF) << 8 | (nacp[0x302E] & 0xFF) << 16 | (nacp[0x302F] & 0xFF) << 24 : 0;
        flags &= (1 << LANGUAGES.length) - 1;
        boolean unknown = flags == 0;
        if (Integer.bitCount(flags) == 1) return null;
        Setting s = new Setting("DM_LANG", "choice", "Game", t("Game language", "게임 언어"),
            unknown ? t("This game file lists no languages. Some choices may be unavailable. Restart the game to apply.",
                        "지원 언어 정보가 없어 일부 언어는 선택해도 적용되지 않을 수 있습니다. 게임을 다시 시작하면 반영됩니다.")
                    : t("Restart the game to apply.", "게임을 다시 시작하면 적용됩니다."));
        int count = unknown ? LANGUAGES.length : Integer.bitCount(flags);
        s.values = new String[count]; s.labels = new String[count];
        for (int i = 0, j = 0; i < LANGUAGES.length; i++) if (unknown || (flags >> i & 1) != 0) {
            s.values[j] = LANGUAGES[i][0]; s.labels[j++] = UiLang.ko() ? KOREAN_NAMES[i] : LANGUAGES[i][1];
        }
        // Accept the older codes like phone_pack.language_code.
        if ("zh-CN".equals(preset)) preset = "zh-Hans";
        if ("zh-TW".equals(preset)) preset = "zh-Hant";
        s.def = indexOf(s.values, preset) >= 0 ? preset : s.values[0];
        return s;
    }

    static final String[] GSR_SHARP_VALUES = {"1.6", "2.0", "2.2", "2.4"};
    static final int[] GSR_LEVELS = {16, 20, 22, 24};
    static String[] gsrLabels() {
        return new String[] {t("Soft (1.6)", "부드럽게 (1.6)"), t("Default (2.0)", "기본 (2.0)"), "2.2", "2.4"};
    }

    void define(byte[] nacp) {
        boolean dock = dockedProfile();
        Setting s = gameLanguage(nacp, defaults.get("DM_LANG"));
        if (s != null) settings.add(s);
        // Decode the profile table once for all three capability checks.
        byte[] fx = readAll(new File(game.dir, "code/main.fixups.tsv"));
        String capabilities = fx == null ? "" : new String(fx, StandardCharsets.UTF_8);
        int scaleMax = scaleFromText(capabilities);
        int out = (int) parse(defaults.get("DM_OUTPUT_HEIGHT"), 1080);
        String[][] sz = scaleMax >= 1 && defaults.containsKey("DM_RENDER_SIZES") ? renderSizes(defaults.get("DM_RENDER_SIZES"), out, scaleMax) : null;
        if (dock && sz != null) sz = dockSizes();
        int[] levels = dock ? null : renderLevels(defaults.get("DM_RENDER_LEVELS"));
        if (sz != null) {
            // The game's 3D sizes at its output, from its android_defaults.txt (renderSizes): each in pixels and as a share of the output's rows, the game's own marked
            // Original and the default. The choice is the size's rows (DM_RENDER_ROWS; loader.c takes it over the game's own rows), a ceiling while the
            // variable resolution below is on.
            // Ocarina of Time on the Odin 3: 1707 x 960 (89 %), 1440 x 810 (75 %) the Original, 1280 x 720 and 1120 x 630 (not 1920 x 1080: its android_defaults.txt says why)
            s = new Setting("DM_RENDER_ROWS", "choice", "Game", t("3D resolution", "3D 해상도"),
                UiLang.ko() ? "게임 화면을 " + out + "p로 확대하기 전의 해상도입니다. 낮추면 성능이 좋아지지만 화면이 흐려질 수 있습니다. HUD 해상도는 유지됩니다."
                + (levels != null ? " 가변 해상도를 켜면 이 크기가 상한이 됩니다." : "") :
                "The size the 3D scene is drawn at before the upscaler takes it to the " + out + "-row output (the HUD is always drawn at the output's own size). Smaller is faster and softer"
                + (scaleMax >= 2 ? "; above the Original the game draws more than it was made to: sharper, slower." : ".")
                + (levels != null ? " With variable resolution on, this size is a ceiling." : ""));
            if (dock) s = new Setting("DM_RENDER_ROWS", "choice", "Game", t("3D resolution", "3D 해상도"),
                t("Docked mode uses its own levels. The game selects the closest supported size. Check the log for the actual size.",
                  "독 모드에서 요청할 크기입니다. 게임이 지원하는 단계로 조정되며 실제 해상도는 로그에서 확인할 수 있습니다."));
            s.values = sz[0]; s.labels = sz[1]; s.def = sz[3][0]; s.alias = "DM_RENDER_SCALE"; settings.add(s);
            String was = prefs.getString("DM_RENDER_SCALE", null);   // a choice kept under the earlier key, the size's scale: the same size's rows
            if (was != null && !dock) {
                SharedPreferences.Editor ed = prefs.edit().remove("DM_RENDER_SCALE");
                if (!prefs.contains("DM_RENDER_ROWS")) ed.putString("DM_RENDER_ROWS", rowsOfScale(sz, was));
                ed.apply();
            }
            // The variable resolution (DM_RENDER_FALLBACK, dyn_rows.h): its own toggle since 1.9.7, where Dynamic was a resolution choice of its own
            // and the fallback an env.txt switch. Handheld with the profile's levels only: docked mode's levels are its own, so no toggle there and a
            // value carried over is quietly ignored (loader.c). On by default, the smoothness preset's; the chosen size is the ceiling it steps below
            if (levels != null) settings.add(variableSetting(levels, defaults.get("DM_RENDER_GAME_FLOOR")));
        }
        s = new Setting("DM_OPMODE", "choice", "Game", t("Console mode", "구동 모드"),
            t("Handheld is recommended. Docked uses the game's own graphics profile and shadows and may increase load. Restart to apply.",
              "휴대 모드를 권장합니다. 독 모드는 게임의 독 전용 그래픽과 그림자를 사용해 부하가 늘 수 있습니다. 재시작하면 적용됩니다."));
        s.values = new String[]{"0","1"}; s.labels = new String[]{t("Handheld","휴대"),t("Docked (test)","독 (실험)")};
        s.def = "0"; settings.add(s);
        s = new Setting("DM_WINDOW_ROWS", "choice", "Game", t("Android window resolution", "Android 창 해상도"),
            t("Caps the final 16:9 picture before Android scales it to the screen. Internal 3D and game upscaling stay unchanged. Restart to apply.",
              "Android가 화면에 맞춰 확대하기 전 최종 영상의 높이를 제한합니다. 게임 내부 3D와 업스케일러 해상도는 그대로입니다. 재시작하면 적용됩니다."));
        s.values = new String[]{"0","720","900","1080","1440"};
        s.labels = new String[]{t("Native","기기 기본"),"720p","900p","1080p","1440p"};
        s.def = "0"; settings.add(s);
        settings.add(sceneSetting());   // progressive textures (DM_VK_MIP_STREAM) is in the Experiments section below (ExperimentSettings.java)
        if (capabilities.contains("# FPS_UNLOCK\t1")) {   // a build whose frame step stub takes it (patch_nso.py capability FPS_UNLOCK; loader.c DM_FPS_UNLOCK)
            settings.add(frameRateSetting(screenHz(), defaults.get("DM_FPS_CAP")));
        }
        s = new Setting("DM_VK_FG", "toggle", "Game", t("Frame generation 2× (experimental)", "프레임 생성 2배 (실험)"),
            t("Generates a frame between two game frames. Try a 30 fps limit and a 60 Hz or faster display. May add latency, artifacts and power use. Also available in the side menu.",
              "게임 프레임 사이에 중간 화면을 한 장 생성합니다. 30 FPS 제한과 60Hz 이상을 권장합니다. 입력 지연, 잔상과 전력 소모가 늘 수 있습니다. 사이드 메뉴에서도 바로 바꿀 수 있습니다."));
        s.def = "0"; settings.add(s);
        s = new Setting("DM_VK_FG_ADAPTIVE", "toggle", "Game", t("Prioritize 30 game FPS", "원본 30 FPS 우선"),
            t("When 2× is on and the display allows a 30 FPS limit, pause interpolation under sustained GPU load. Keep it paused only while game FPS improves enough. Applies at game start.",
              "현재 주사율에서 30 FPS 제한이 적용되고 프레임 생성 2배를 켰을 때 GPU 부하가 높으면 프레임 생성을 잠깐 멈춥니다. 원본 프레임이 충분히 개선될 때만 중단을 유지합니다. 게임 시작 시 적용됩니다."));
        s.def = "0"; settings.add(s);
        if (!dock && capabilities.contains("# SHADOW_TIER\t1")) {
            // Ocarina of Time's sun cascades, 1000 px a side in handheld mode (the game's own), 1600 px as docked (its android_defaults.txt: no cost measured on the Odin 3), 3072 px its largest
            // named Low / Medium (Default) / High (2026-12-16), the sizes in the note
            s = new Setting("DM_SHADOW_TIER", "choice", "Game", t("Shadow quality", "그림자 품질"),
                UiLang.ko() ? "그림자 해상도를 낮음 1000px, 보통 1600px, 높음 3072px 중에서 선택합니다. 해상도를 높이면 얇은 그림자의 흔들림이 줄어듭니다." :
                "Low uses 1000 px shadow maps, Medium 1600 px, and High 3072 px. Higher settings reduce shimmer on thin shadows.");
            s.values = new String[] {"0", "1", "2"}; s.labels = new String[] {t("Low (Default)", "낮음 (기본)"), t("Medium", "보통"), t("High", "높음")};
            s.def = defaults.containsKey("DM_SHADOW_TIER") ? defaults.get("DM_SHADOW_TIER") : "0"; settings.add(s);
        }
        if (defaults.containsKey("DM_VK_UPSCALER")) {   // a game whose upscaler network the host can replace (its android_defaults.txt carries the key; gfx_vk_upsq.inc)
            s = new Setting("DM_VK_UPSCALER", "choice", "Game", t("Upscaler", "업스케일러"),
                t("Game’s own uses the built-in network. ", "게임 기본은 내장 신경망을 사용합니다. ")
                + (LauncherNpu.device() ? t("Choosing another upscaler turns NPU off.", "다른 업스케일러를 선택하면 NPU가 꺼집니다.")
                    : t("You can switch upscalers in the side menu.", "게임 중에도 사이드 메뉴에서 변경할 수 있습니다.")));
            s.values = new String[] {"game", "bicubic", "sgsr", "fsr"}; s.labels = new String[] {t("Game's own", "게임 기본"), t("Bicubic", "바이큐빅"), "Snapdragon GSR", "AMD FSR 1"};
            s.def = defaults.get("DM_VK_UPSCALER"); settings.add(s);
            s = new Setting("DM_VK_UPSCALER_SGSR_SHARP", "choice", "Game", t("GSR sharpness", "GSR 선명도"),
                t("Only applies to Snapdragon GSR. Lower this if edges shimmer.", "Snapdragon GSR에만 적용돼요. 윤곽이 반짝이면 값을 낮춰 보세요."));
            s.values = GSR_SHARP_VALUES; s.labels = gsrLabels(); s.def = "2.0"; settings.add(s);
            s = new Setting("DM_VK_SGSR_DIRECT", "toggle", "Game", t("GSR direct output", "GSR 직접 출력"),
                t("Enables direct GSR output with original AA and a smaller intermediate with light FXAA on supported GPUs. Turn off and restart if needed.",
                  "지원 GPU에서 기본 모드는 화면 복사를 줄이고 약한 FXAA는 더 작은 중간 버퍼를 써요. 이상이 있으면 끄고 다시 시작하세요."));
            s.def = "1"; settings.add(s);
            s = new Setting("DM_ANTIALIAS", "choice", "Game", t("Anti-aliasing", "안티앨리어싱"),
                t("FXAA smooths edges before the HUD is drawn. Light FXAA preserves more detail. Change it in the side menu while playing.",
                  "화면을 확대한 뒤 HUD를 그리기 전에 계단 현상을 줄입니다. 약한 FXAA는 가는 선을 더 또렷하게 유지합니다. 사이드 메뉴에서도 바꿀 수 있습니다."));
            s.values = new String[] {"game", "fxaa", "fxaa_light"}; s.labels = new String[] {t("Original", "기본"), t("Original + FXAA", "기본 + FXAA"), t("Light FXAA", "약한 FXAA")}; s.def = "game"; settings.add(s);
        }
        // No Game timing row (DM_AUDIO_PACE, hle_audren.c; env.txt still takes it): it held the music to the game's frames for games whose music-timed scenes ran ahead
        // of a slow picture (Super Mario Bros. Wonder). Ocarina of Time steps its time by the clock (1.001 of real time measured), so it only added silent gaps (not
        // offered since 2026-12-16)
        // The performance overlay (DM_HUD; Gamepad.hudSet, Hud.java): off, the frame rate alone, or all of it. It took the Frame-rate counter's place (DM_SHOW_FPS, drawn
        // by Gamepad in its own view) on 2026-12-13: a counter kept on becomes the frame rate alone, unless the whole overlay was on
        s = new Setting("DM_HUD", "choice", "Game", t("Performance overlay", "성능 HUD"),
                UiLang.ko() ? "FPS만 표시하거나 자세한 성능 정보를 표시합니다. 가로형은 화면 위쪽에 핵심 정보를 한 줄로 표시합니다." :
            "Horizontal shows key readings in one row. Frame rate: the frame rate alone. Full: with a frame-time graph, the 1% low, the GPU's time a frame and its clock, the CPU, the temperature, the battery and the memory (as peanuts-native's overlay). "
            + "Top left, beside the in-game menu (Back in the game), which changes it as the game runs.");
        s.values = new String[] {"0", "fps", "1", "wide"}; s.labels = new String[] {t("Off", "끄기"), t("Frame rate", "FPS"), t("Full", "상세"), t("Horizontal", "가로형")}; s.def = "0"; settings.add(s);
        // its background's transparency (DM_HUD_TRANSPARENCY, Hud.bg; the host blends the block over the picture: front_android.c hud_draw), since 2026-12-16
        s = new Setting("DM_HUD_TRANSPARENCY", "range", "Game", t("Overlay transparency", "HUD 배경 투명도"),
                UiLang.ko() ? "0%는 단색 배경, 100%는 숫자만 표시합니다. 게임 중에도 변경할 수 있습니다." :
            "How much of the game shows through the performance overlay's background: 0% a solid block, 100% the numbers alone. Also in the in-game menu.");
        s.lo = 0; s.hi = 1; s.step = 0.05f; s.def = "0"; settings.add(s);
        if (prefs.contains("DM_SHOW_FPS")) {
            SharedPreferences.Editor ed = prefs.edit().remove("DM_SHOW_FPS");
            if ("1".equals(prefs.getString("DM_SHOW_FPS", null)) && !"1".equals(prefs.getString("DM_HUD", null)) && !"wide".equals(prefs.getString("DM_HUD", null))) ed.putString("DM_HUD", "fps");
            ed.apply();
        }
        // Keep the GPU clock up (DM_VK_GPU_FLOOR, gfx_vk_floor.inc) is in the Experiments section below, with its
        // key, values and default rule unchanged: the profile's android_defaults.txt decides, else on, as Switch
        // emulators hold the Adreno's clock up (the governor sizes the clock to a busy share the replay never
        // shows; Ocarina of Time's profile starts it off since 2026-12-16, with its 30 fps cap)
        if (fastCores()) {
            // Use the saved rendering setting, including panel.txt overrides, as the single master.
            s = new Setting("DM_FAST_CORES", "toggle", "Game", t("Use fast CPU cores", "고성능 CPU 코어 활용"),
                t("Runs two render threads on faster cores. At 30 FPS one game worker can join when frames run late. Its boost stops under heat or if it does not help. Power use may rise.",
                  "렌더링 스레드 두 개에 빠른 코어를 사용합니다. 30 FPS에서 지연이 반복되면 게임 작업 하나에도 허용하고, 발열이 높거나 효과가 없으면 추가 배정을 해제합니다. 전력 소모가 늘 수 있습니다."));
            s.def = defaults.containsKey("DM_FAST_CORES") ? defaults.get("DM_FAST_CORES") : "0"; settings.add(s);
        }
        settings.add(ramSaverSetting(deviceMemory()));
        settings.add(textureCacheSetting());
        if (AUTOTDP_ROW && AutoTdp.seen == 1) {   // an AYN handheld: its root helper, PServerBinder (AutoTdp.java), lets the game set the CPU and GPU clocks itself while it is in front (autotdp.c);
                                   // looked up at the launcher's start on a thread of its own, the list drawn again when it answers (AutoTdp.lookup)
            s = new Setting("DM_AUTOTDP", "toggle", "Game", t("CPU/GPU AutoTDP for AYN devices", "AYN 기기 CPU·GPU 자동 전력 조절"),
                UiLang.ko() ? "프레임 목표와 기기 온도에 따라 CPU와 GPU 클럭을 자동으로 조절합니다. 게임을 벗어나면 기기 설정으로 복원합니다." :
                "The game sets the GPU's clock range and the CPU's clock caps as it runs: the least clock that holds its frame rate, and a higher frame rate where the phone is cool enough for it. Whenever the game is not in front, the phone's own clocks come back. While on, it takes the place of Keep the GPU clock up.");
            s.def = "0"; settings.add(s);
        }
        s = new Setting("DM_PAD_ABXY", "choice", "Controls", t("Controller face buttons", "게임패드 버튼 배치"),
                UiLang.ko() ? "Xbox식 패드는 버튼 위치 기준을, 이미 닌텐도식으로 설정한 패드는 버튼 문자 기준을 선택하세요." :
            "By label for a controller that already gives its buttons Nintendo's letters (a Retroid in its Retro layout); by position for an Xbox-style controller.");
        s.values = new String[] {"position", "label"}; s.labels = new String[] {t("By position", "위치 기준"), t("By label", "문자 기준")}; s.def = "position"; settings.add(s);   // front_android.c face_button
        s = new Setting("DM_RUMBLE", "toggle", "Controls", t("Game rumble", "게임패드 진동"), null); s.def = "1"; settings.add(s);
        s = new Setting("DM_USB_XINPUT", "toggle", "Controls", t("USB Xbox rumble (experimental)", "USB Xbox 진동 (실험)"),
                t("For a wired controller such as Kishi in Xbox mode. Allow USB access, then test rumble. The game handles both input and vibration. Turn off for HID or Bluetooth.",
                  "키시 등 유선 Xbox 모드용입니다. USB 접근을 허용한 뒤 진동 테스트를 눌러 주세요. 게임이 버튼과 진동을 함께 처리합니다. HID나 블루투스에서는 꺼 주세요."));
        s.def = "0"; settings.add(s);
        s = new Setting("DM_RUMBLE_GAIN", "range", "Controls", t("Rumble strength", "진동 강도"), null); s.lo = 0; s.hi = 3; s.step = 0.1f; s.def = "1.0"; settings.add(s);
        // the touch controls' size and how far in from the sides they sit (Gamepad.java padScale, insetPx, raisePx): not offered while the app is for handhelds with
        // controls of their own (TOUCH_ROWS)
        if (TOUCH_ROWS) {
        s = new Setting("DM_PAD_SCALE", "range", "Controls", t("Touch control size", "터치 버튼 크기"), t("Stops growing where the controls would meet.", "버튼이 겹치기 전까지만 커집니다.")); s.lo = 0.6f; s.hi = 1.4f; s.step = 0.05f; s.def = "1.0"; settings.add(s);
        s = new Setting("DM_PAD_INSET", "range", "Controls", t("Touch control inset", "터치 버튼 안쪽 여백"),
                UiLang.ko() ? "스틱과 방향키, 버튼을 화면 가장자리에서 중앙으로 이동합니다." :
            "Moves the stick, the D-pad and the buttons in from the sides. 0% is the standard layout, 100% brings them together in the middle.");
        s.lo = 0; s.hi = 1; s.step = 0.05f; s.def = "0"; settings.add(s);
        s = new Setting("DM_PAD_RAISE", "range", "Controls", t("Touch control height", "터치 버튼 높이"),
                UiLang.ko() ? "값을 높이면 스틱과 방향키, 버튼이 위쪽으로 이동합니다." :
            "Moves the stick, the D-pad and the buttons up from the bottom. 0% is the standard layout; 100% stops just below the shoulder buttons.");
        s.lo = 0; s.hi = 1; s.step = 0.05f; s.def = "0"; settings.add(s);
        }
        // The Experiments section (ExperimentSettings.java): the risky attempts, off by default except the ones
        // that already defaulted on, each note naming its expected gain and its risk. After Controls, before the
        // GPU driver and NPU sections, whose rows fill() inserts by section as before
        settings.addAll(ExperimentSettings.define(kgsl(), defaults.get("DM_VK_GPU_FLOOR")));
        if (LauncherDriver.forPhone()) { Setting d = driver.setting(); if (d != null) settings.add(d); }   // a driver package the player added (LauncherDriver.java)
        if (npu.forGame(game, defaults) && npu.installed()) settings.add(npu.setting());   // the NPU section's toggle, once its runtime is downloaded (LauncherNpu.java)
        for (Setting t : settings) if (defaults.containsKey(t.key) && defaultApplies(t.key, dock)) t.def = defaults.get(t.key);
    }

    // The profile's defaults are handheld mode's. Docked mode's 3D
    // resolution has its own sizes and default (dockSizes: 864p, the
    // game's own docked rows); the blanket overwrite above took the
    // handheld preset's 630p over it, so a docked start with no saved
    // dock choice asked for 630 rows the docked picker never offered
    // as its default.
    static boolean defaultApplies(String key, boolean dock) {
        return !(dock && "DM_RENDER_ROWS".equals(key));
    }

    // Whether the preset's frame generation fits this screen and cap:
    // a 30 fps cap on a refresh 30 divides an even number of times
    // (60, 120, 240 Hz), so a generated midpoint lands on the display
    // grid. At 90 Hz the three-refresh hold cannot split evenly, at
    // 144/165 Hz 30 does not divide the refresh, and at any other cap
    // the preset was not measured: the default stays off there. A
    // saved choice still wins either way (showSettings).
    static boolean fgPresetFits(int cap, float hz) {
        if (cap != 30 || !knownHz(hz)) return false;
        int slots = Math.round(hz / 30f);
        return slots >= 2 && slots % 2 == 0 && Math.abs(hz - 30f * slots) <= hz * 0.01f;
    }

    static Setting sceneSetting() {
        Setting s = new Setting("DM_SCENE_LAB", "toggle", "Game", t("Scene transition optimization", "장면 전환 최적화"),
            t("Prepare pipelines and large textures ahead of time and group compatible rendering work. Turn off if a scene stutters more or looks wrong. Restart the game to apply.",
              "파이프라인과 대형 텍스처를 미리 준비하고 함께 처리할 수 있는 렌더링 작업을 묶습니다. 끊김이 심해지거나 화면에 이상이 생기면 꺼 보세요. 게임을 다시 시작하면 적용됩니다."));
        s.on = "E";
        s.off = "A";
        s.def = s.on;
        return s;
    }

    static Setting textureCacheSetting() {
        Setting s = new Setting(TextureCache.KEY, "choice", "Game", t("Texture cache limit", "텍스처 캐시 한도"),
            t("Reuses textures across launches. The default 4 GB limit applies on the next start. Turning it off keeps existing files.",
              "저장한 텍스처를 다시 사용합니다. 기본 한도는 4GB이며, 변경한 한도는 다음 실행부터 적용됩니다. 꺼도 기존 파일은 남습니다."));
        s.values = new String[] {"0", "4", "8"};
        s.labels = new String[] {t("Off", "끄기"), "4 GB", "8 GB"};
        s.def = TextureCache.DEFAULT_GB;
        return s;
    }

    // Preview Auto using total physical RAM, not the free RAM of this launch.
    // Keep "auto" in preferences. The separate game process resolves it on start.
    private long deviceMemory() {
        ActivityManager am = (ActivityManager)getSystemService(ACTIVITY_SERVICE);
        if (am == null) return 0;
        ActivityManager.MemoryInfo info = new ActivityManager.MemoryInfo();
        am.getMemoryInfo(info);
        return info.totalMem;
    }
    static Setting ramSaverSetting(long bytes) {
        Setting s = new Setting("DM_VK_RAM_SAVER", "choice", "Game", t("RAM saver", "RAM 절약 모드"),
            t("Auto uses Saver up to 12 GB and Strong up to 8 GB. Smaller caches keep the same resolution but may cause pauses when revisiting areas. Applies on the next game start.",
              "자동은 12GB 이하에서 절약, 8GB 이하에서 강력 절약을 적용합니다. 해상도는 유지되지만 캐시가 줄어 재방문 시 잠시 끊길 수 있습니다. 다음 게임 시작부터 적용됩니다."));
        s.values = new String[] {"auto", "0", "1", "2"};
        s.labels = new String[] {t("Auto", "자동"), t("Off", "끄기"), t("Saver", "절약"), t("Strong", "강력 절약")};
        if (bytes > 0) {
            int index = bytes > (12L << 30) ? 1 : bytes > (8L << 30) ? 2 : 3;
            s.labels[0] += " (" + s.labels[index] + ")";
        }
        s.def = "auto";
        return s;
    }

    // Qualcomm's kernel GPU driver (KGSL), the one whose clock floor the host can ask for: its device node, as vk_driver.c adreno() tests it (there, or there but not
    // readable). A Mali, Xclipse or PowerVR GPU has none, and the setting would do nothing there
    static boolean kgsl() {
        try { Os.stat("/dev/kgsl-3d0"); return true; } catch (android.system.ErrnoException e) { return e.errno != android.system.OsConstants.ENOENT; }
    }

    // CPUs of more than one speed (their scheduler capacity, as plat_android.c cpus_caps reads it; cpuinfo_max_freq where there is none): a fastest cluster to move to
    static boolean fastCores() {
        long lo = Long.MAX_VALUE, hi = 0;
        for (int c = 0; c < 64; c++) {
            long v = readLong("/sys/devices/system/cpu/cpu" + c + "/cpu_capacity");
            if (v <= 0) v = readLong("/sys/devices/system/cpu/cpu" + c + "/cpufreq/cpuinfo_max_freq");
            if (v <= 0) { if (c > 0 && !new File("/sys/devices/system/cpu/cpu" + c).exists()) break; continue; }
            lo = Math.min(lo, v); hi = Math.max(hi, v);
        }
        return hi > 0 && lo < hi;
    }
    static long readLong(String path) {
        try (java.io.BufferedReader r = new java.io.BufferedReader(new java.io.FileReader(path))) { String l = r.readLine(); return l == null ? -1 : Long.parseLong(l.trim()); }
        catch (IOException | NumberFormatException e) { return -1; }
    }

    View build(Game g) {
        LinearLayout root = home();
        boolean small = heightDp() < 400;
        int w = widthDp(), h = heightDp();
        boolean portrait = h > w;
        int leftWidth = Math.max(150, Math.min(320, Math.round(w * 0.32f)));
        LinearLayout body = new LinearLayout(this);
        if (portrait) body.setOrientation(LinearLayout.VERTICAL);
        ScrollView titlePanel = new ScrollView(this);
        titlePanel.setFillViewport(true); titlePanel.setVerticalScrollBarEnabled(false);
        LinearLayout left = new LinearLayout(this);
        left.setOrientation(LinearLayout.VERTICAL); left.setGravity(Gravity.CENTER);
        titlePanel.setBackground(new Parchment(dp, Parchment.COVER)); titlePanel.setClipToOutline(true);
        int pad = w < 720 ? 10 : 18;
        left.setPadding(px(pad), px(small ? 8 : 16), px(pad), px(small ? 8 : 16));
        int artSize = Math.min(leftWidth - 2*pad, Math.max(72, Math.min(242, h - 258)));
        if (small) artSize = Math.min(110, Math.max(60, h - 246));
        LinearLayout detail = left;
        if (portrait) {
            left.setOrientation(LinearLayout.HORIZONTAL);
            left.setPadding(px(18), px(15), px(18), px(15));
            artSize = Math.min(168, Math.min(w / 4, h / 6));
            detail = new LinearLayout(this);
            detail.setOrientation(LinearLayout.VERTICAL);
            detail.setGravity(Gravity.CENTER_VERTICAL);
            detail.setPadding(px(16), 0, 0, 0);
        }
        ImageView image = art(g, 8);
        if (!image.getAdjustViewBounds()) image.setElevation(px(4));
        left.addView(image, new LinearLayout.LayoutParams(px(artSize), image.getAdjustViewBounds() ? -2 : px(artSize)));

        if (portrait) left.addView(detail, new LinearLayout.LayoutParams(0,-2,1));
        TextView name = text(g.name, small || w < 480 ? 16 : 21, TEXT, 700);
        name.setTypeface(Typeface.create("serif", Typeface.BOLD));
        name.setGravity(portrait ? Gravity.START : Gravity.CENTER); name.setMaxLines(small || portrait ? 2 : 3);
        name.setEllipsize(android.text.TextUtils.TruncateAt.END);
        name.setLetterSpacing(-0.025f); name.setLineSpacing(0, 1.05f);
        name.setPadding(0, px(portrait ? 0 : small ? 8 : 16), 0, px(5)); detail.addView(name);
        String version = g.version == null || g.version.isEmpty() ? "" : g.version + "  ·  ";
        TextView meta = text(version + String.format(Locale.ROOT, "%.1f GB", g.bytes / 1073741824.0), 12, TEXT2, 500);
        meta.setFontFeatureSettings("tnum"); meta.setGravity(portrait ? Gravity.START : Gravity.CENTER); detail.addView(meta);

        boolean running = !returningFromGame() && g.id.equals(runningGame());
        TextView play = pill(running ? t("Resume", "게임 재개") : t("Play", "게임 시작"), CREAM, WHITE);
        play.setElevation(px(2));
        play.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        play.setTypeface(Typeface.create("sans-serif", Typeface.BOLD));
        play.setCompoundDrawablesRelative(glyph(new float[] {4.5f, 2.5f, 13, 8, 4.5f, 13.5f}, Parchment.INK, true), null, null, null);
        play.setCompoundDrawablePadding(px(9));
        play.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { play(); } });
        LinearLayout.LayoutParams plp = new LinearLayout.LayoutParams(-1, -2);
        plp.topMargin = px(portrait || small ? 10 : 18);
        play.setMinHeight(px(small ? 46 : 52));
        detail.addView(play, plp);
        titlePanel.addView(left);
        body.addView(titlePanel, portrait ? new LinearLayout.LayoutParams(-1, -2)
                                         : new LinearLayout.LayoutParams(px(leftWidth), -1));

        ScrollView sv = new ScrollView(this); settingsScroll = sv;
        sv.setBackground(new Parchment(dp, Parchment.PAGE)); sv.setClipToOutline(true);
        list = new LinearLayout(this); list.setOrientation(LinearLayout.VERTICAL);
        int inset = w < 760 ? 15 : 24;
        list.setPadding(px(inset), px(14), px(inset), px(18));
        sv.addView(list); fill();
        LinearLayout.LayoutParams slp = portrait ? new LinearLayout.LayoutParams(-1, 0, 1)
                                                 : new LinearLayout.LayoutParams(0, -1, 1);
        if (portrait) slp.topMargin = px(12); else slp.leftMargin = px(w < 760 ? 12 : 18);
        body.addView(sv, slp);
        root.addView(body, new LinearLayout.LayoutParams(-1, 0, 1));
        // The first D-pad action starts from Play rather than an unrelated toolbar item.
        play.setFocusedByDefault(true);
        return root;
    }

    private TextView textureUsage, textureClear;
    private Thread textureScan;
    private boolean clearingTextures;

    private View textureUsageRow() {
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(0, 0, 0, px(8));
        textureUsage = text("", 13, READY, 500);
        textureUsage.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        textureUsage.setPadding(0, px(6), px(12), px(6));
        textureClear = pill(t("Clear cache…", "캐시 삭제…"), LIFT, READY);
        textureClear.setMinHeight(px(48));
        textureClear.setEnabled(false);
        textureClear.setOnClickListener(v -> new AlertDialog.Builder(this, android.R.style.Theme_Material_Light_Dialog_Alert)
            .setTitle(t("Clear the texture cache?", "텍스처 캐시를 삭제할까요?"))
            .setMessage(t("Only cached textures will be removed. Saves, game files and shaders will stay. Rebuilding textures may cause brief pauses.",
                          "저장 데이터, 게임 파일, 셰이더는 그대로 두고 텍스처 캐시만 삭제합니다. 캐시를 다시 만드는 동안 잠시 끊길 수 있습니다."))
            .setNegativeButton(t("Cancel", "취소"), null)
            .setPositiveButton(t("Clear", "삭제"), (dialog, which) -> clearTextures()).show());
        row.addView(textureUsage, new LinearLayout.LayoutParams(0, -2, 1));
        row.addView(textureClear);
        if (clearingTextures) textureUsage.setText(t("Clearing…", "삭제 중…"));
        else row.post(() -> { if (row.isAttachedToWindow() && !launchQueued) measureTextures(); });
        return row;
    }

    private void measureTextures() {
        // First show is posted by the row when attached. Also refresh an
        // open cache dialog on resume after a scan cancelled in onPause.
        if (textureUsage == null || !textureUsage.isAttachedToWindow() || clearingTextures
                || isFinishing() || isDestroyed()) return;
        textureUsage.setText(t("Checking storage…", "사용량 확인 중…"));
        textureClear.setEnabled(false);
        if (textureScan != null) return; // a redraw can use the in-flight result
        textureScan = new Thread(() -> {
            Thread scan = Thread.currentThread();
            long bytes = -1;
            try { bytes = TextureCache.size(internal); }
            catch (IOException | RuntimeException ex) {
                if (!scan.isInterrupted()) Log.w(TAG, "Texture cache scan", ex);
            }
            final long used = bytes;
            ui.post(() -> {
                if (scan != textureScan) return;
                textureScan = null;
                if (textureUsage == null || isFinishing() || isDestroyed()) return;
                textureUsage.setText(used < 0 ? t("Storage unavailable", "사용량 확인 불가")
                    : t("Compressed size  ", "압축 후 사용량  ") + TextureCache.format(used));
                textureClear.setEnabled(used > 0);
                textureClear.setAlpha(used > 0 ? 1f : .55f);
            });
        }, "texture-cache-size");
        textureScan.start();
    }

    private void clearTextures() {
        if (clearingTextures || textureScan != null || textureUsage == null) return;
        final String busy = t("Close the game before clearing the cache.", "게임을 종료한 후 캐시를 삭제하세요.");
        if (launchQueued || runningGame() != null) { toast(busy); return; }
        clearingTextures = true;
        textureUsage.setText(t("Clearing…", "삭제 중…"));
        textureClear.setEnabled(false);
        new Thread(() -> {
            String message;
            try {
                message = TextureCache.clear(internal) ? t("Texture cache cleared.", "텍스처 캐시를 삭제했습니다.") : busy;
            } catch (IOException | RuntimeException ex) {
                Log.w(TAG, "Texture cache clear", ex);
                message = t("Could not clear the texture cache.", "텍스처 캐시를 모두 삭제하지 못했습니다.");
            }
            final String result = message;
            ui.post(() -> {
                clearingTextures = false;
                if (isFinishing() || isDestroyed()) return;
                toast(result);
                measureTextures();
            });
        }, "texture-cache-clear").start();
    }

    private View rumbleTestRow() {
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(px(4), px(4), px(4), px(8));
        TextView button = pill(t("Test rumble", "진동 테스트"), LIFT, READY);
        button.setMinHeight(px(48));
        final TextView status = text(t("Checks the controller only.", "연결한 패드에서만 짧게 울려요."), 12, TEXT2, 400);
        status.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        status.setPadding(px(12), 0, 0, 0);
        status.setLineSpacing(0, 1.15f);
        button.setOnClickListener(new View.OnClickListener() {
            private long next;
            public void onClick(View v) {
                long now = android.os.SystemClock.elapsedRealtime();
                if (now < next) return;
                next = now + 500;
                status.setText(testController(status));
            }
        });
        row.addView(button);
        row.addView(status, new LinearLayout.LayoutParams(0, -2, 1));
        return row;
    }

    private UsbXbox usbTest;
    private void stopUsbTest() {
        UsbXbox session = usbTest;
        usbTest = null;
        if (session != null) { session.play(0); session.close(); }
    }

    private String requestUsb() {
        switch (UsbXbox.request(this)) {
            case UsbXbox.READY: return null;
            case UsbXbox.ASKED: return t("Allow USB access, then tap Test rumble again.", "USB 접근을 허용한 뒤 진동 테스트를 눌러 주세요.");
            case UsbXbox.NONE: return t("Connect one controller in USB Xbox mode.", "유선 Xbox 모드 패드 한 대를 연결하세요.");
            default: return t("USB access unavailable. Reconnect the pad.", "USB를 사용할 수 없어요. 패드를 다시 연결하세요.");
        }
    }

    private String testUsb(final TextView status, final float level) {
        if (launchQueued || runningGame() != null || usbTest != null)
            return t("Wait for the game or test to finish.", "게임이나 진동 테스트가 끝난 뒤 다시 시도하세요.");
        String message = requestUsb();
        if (message != null) return message;
        final String failed = t("USB test failed. Check the controller mode.", "USB 진동 테스트에 실패했어요. 패드 모드를 확인하세요.");
        final Handler handler = new Handler(getMainLooper());
        class TestListener implements UsbXbox.Listener {
            UsbXbox mine;
            public void onInput(int[] state) {}
            public void onGuide() {}
            public void onReady(String label) {
                if (usbTest != mine) return;
                if (!mine.play(level)) { stopUsbTest(); status.setText(failed); return; }
                status.setText(label + t(" · Check the controller for a pulse.", " · 패드가 울렸는지 확인하세요."));
                handler.postDelayed(() -> { if (usbTest == mine) stopUsbTest(); }, 300);
            }
            public void onClosed(String reason) {
                if (usbTest == mine) { usbTest = null; status.setText(failed); }
            }
        }
        TestListener listener = new TestListener();
        UsbXbox session = UsbXbox.start(this, listener);
        if (session == null) return failed;
        listener.mine = session;
        usbTest = session;
        handler.postDelayed(() -> {
            if (usbTest == session) { stopUsbTest(); status.setText(failed); }
        }, 3500);
        return t("Checking USB…", "USB 연결 확인 중…");
    }

    private String testController(TextView status) {
        float level = ControllerRumble.testLevel(
                envFile.getOrDefault("DM_RUMBLE", chosen.get("DM_RUMBLE")),
                envFile.getOrDefault("DM_RUMBLE_GAIN", chosen.get("DM_RUMBLE_GAIN")));
        if (level < 0) return t("Turn on game rumble first.", "게임패드 진동을 먼저 켜세요.");
        if (level == 0) return t("Increase rumble strength above zero.", "진동 강도를 0보다 높여 주세요.");
        if ("1".equals(envFile.getOrDefault("DM_USB_XINPUT", chosen.get("DM_USB_XINPUT"))))
            return testUsb(status, level);
        try {
            ControllerRumble pad = ControllerRumble.find();
            if (pad == null) return t("Connect a controller and try again.", "게임패드를 연결한 뒤 다시 시도하세요.");
            if (pad.motor == null) return t("Android found no controller motor.", "Android에서 패드 진동 장치를 찾지 못했어요.");
            ControllerRumble.pulse(pad.motor, 300, level);
            return pad.name + t(" · Signal sent. Check the controller.", " · 신호를 보냈어요. 패드가 울렸는지 확인하세요.");
        } catch (RuntimeException unavailable) {
            return t("Could not send rumble. Reconnect the controller.", "진동 요청에 실패했어요. 패드를 다시 연결하세요.");
        }
    }


    private View quickRow() {
        LinearLayout r = new LinearLayout(this); r.setGravity(Gravity.CENTER_VERTICAL);
        r.setPadding(px(14), px(12), px(12), px(12)); r.setBackground(new Parchment(dp, Parchment.FIELD));
        LinearLayout words = new LinearLayout(this); words.setOrientation(LinearLayout.VERTICAL);
        String label = t("Quick play", "바로 실행");
        TextView quick = text(label, 15, READY, 700);
        quick.setCompoundDrawablesRelative(glyph(new float[]{2,3,8,8,2,13,2,3,8,8,8,3,14,8,8,13,8,8}, READY, true), null, null, null);
        quick.setCompoundDrawablePadding(px(6));
        words.addView(quick);
        TextView hint = text(t("Start the game when the app opens. Save before selecting Launcher in the game menu.",
                 "앱을 열면 바로 게임을 시작해요. 돌아올 땐 저장 후 게임 메뉴에서 ‘런처’를 선택하세요."), 12, TEXT2, 400);
        hint.setPadding(0, px(3), px(12), 0); hint.setLineSpacing(0, 1.17f);
        words.addView(hint); r.addView(words, new LinearLayout.LayoutParams(0, -2, 1));
        Switch sw = toggle(label, prefs.getBoolean("quick_play", false));
        sw.setOnCheckedChangeListener(new android.widget.CompoundButton.OnCheckedChangeListener() { public void onCheckedChanged(android.widget.CompoundButton v, boolean on) { prefs.edit().putBoolean("quick_play", on).apply(); } });
        words.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { sw.toggle(); } }); words.setFocusable(false);
        r.addView(sw);
        return r;
    }

    private Switch toggle(String label, boolean enabled) {
        Switch sw = new Switch(this); sw.setChecked(enabled);
        sw.setContentDescription(label); sw.setMinimumHeight(px(44));
        int[][] st = {{android.R.attr.state_checked}, {}};
        sw.setThumbTintList(new android.content.res.ColorStateList(st, new int[] {READY, 0xFFD2BE9C}));
        sw.setTrackTintList(new android.content.res.ColorStateList(st, new int[] {0xFFAC742B, SEG}));
        sw.setTrackTintMode(android.graphics.PorterDuff.Mode.SRC);
        focus(sw, 14);
        return sw;
    }

    // ---------------- Performance presets (PerfPreset.java) ----------------
    // One tap sets the recommended handheld settings together. Applying asks first, listing every
    // change and every key it cannot change (env.txt fixes it, or this phone has no such setting), and backs up
    // the settings it overwrites so Restore brings them back. Docked mode's own profile is never written: the
    // row is disabled there, and the handheld rows key (DM_RENDER_ROWS, not dock_render_rows) is the only
    // resolution a preset names.
    static String presetName(String id) {
        return PerfPreset.FG60.equals(id) ? "FG 60" : PerfPreset.QUALITY.equals(id) ? t("Quality", "화질") : t("Smooth", "부드러움");
    }
    static String presetSummary(String id) {
        if (PerfPreset.FG60.equals(id)) return t("30 FPS cap · 2× frame generation with Prioritize 30 · Snapdragon GSR · 630p ceiling · the even split at 120 Hz (a 40 cap alternates 1/2-refresh gaps) · needs the source to hold 30; heavy scenes can push it under",
            "30 FPS 제한 · 프레임 생성 2배+원본 30 FPS 우선 · Snapdragon GSR · 630p 상한 · 120Hz에서 균일하게 나뉘는 조합(cap40은 1·2 리프레시 교대) · 원본 30 유지가 전제, 무거운 장면에서는 밀릴 수 있음");
        if (PerfPreset.QUALITY.equals(id)) return t("40 FPS cap · frame generation off · game's own upscaler with NPU on · 810p ceiling",
            "40 FPS 제한 · 프레임 생성 끄기 · 게임 기본 업스케일러+NPU 켜기 · 810p 상한");
        return t("40 FPS cap · frame generation off · game's own upscaler with NPU on · 720p ceiling",
            "40 FPS 제한 · 프레임 생성 끄기 · 게임 기본 업스케일러+NPU 켜기 · 720p 상한");
    }
    private Set<String> presetAvailable() {
        Set<String> available = new HashSet<>();
        for (Setting s : settings) available.add(s.key);
        return available;
    }
    private Setting settingOf(String key) {
        for (Setting s : settings) if (s.key.equals(key)) return s;
        return null;
    }
    private String presetKeyLabel(String key) {
        Setting s = settingOf(key);
        if (s != null) return s.label;
        switch (key) {
            case "DM_FPS_CAP": return t("Frame rate", "프레임 제한");
            case "DM_VK_FG": return t("Frame generation 2×", "프레임 생성 2배");
            case "DM_VK_FG_ADAPTIVE": return t("Prioritize 30 game FPS", "원본 30 FPS 우선");
            case "DM_RENDER_ROWS": return t("3D resolution", "3D 해상도");
            case "DM_RENDER_FALLBACK": return t("Variable resolution", "가변 해상도");
            case "DM_VK_UPSCALER": return t("Upscaler", "업스케일러");
            case "DM_VK_NPU": return t("Game's upscaler on the NPU", "게임 업스케일러에 NPU 사용");
            case "DM_SHADOW_TIER": return t("Shadow quality", "그림자 품질");
            case "DM_FAST_CORES": return t("Use fast CPU cores", "고성능 CPU 코어 활용");
            case "DM_ANTIALIAS": return t("Anti-aliasing", "안티앨리어싱");
            default: return key;
        }
    }
    private String presetValueLabel(String key, String value) {
        if (value == null) return t("default (no saved choice)", "기본값 (저장된 선택 없음)");
        if ("DM_FPS_CAP".equals(key)) return "0".equals(value) ? t("Unlocked", "제한 해제") : value + " FPS";
        if ("DM_RENDER_ROWS".equals(key)) return value + "p";
        Setting s = settingOf(key);
        if (s != null && s.values != null && s.labels != null) {
            int at = indexOf(s.values, value);
            if (at >= 0) return s.labels[at];
        }
        switch (value) {
            case "sgsr": return "Snapdragon GSR";
            case "game": return "DM_ANTIALIAS".equals(key) ? t("Original", "기본") : t("Game's own", "게임 기본");
            case "npu": return "NPU";
            case "1": return t("On", "켜기");
            case "0": return "DM_SHADOW_TIER".equals(key) ? t("Low", "낮음") : t("Off", "끄기");
            default: return value;
        }
    }
    private View presetRow() {
        Set<String> available = presetAvailable();
        boolean any = false;
        for (String key : PerfPreset.KEYS) any |= available.contains(key);
        if (!any) return null;
        boolean dock = dockedProfile();
        LinearLayout box = new LinearLayout(this); box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(px(14), px(12), px(12), px(12)); box.setBackground(new Parchment(dp, Parchment.FIELD));
        LinearLayout.LayoutParams top = new LinearLayout.LayoutParams(-1, -2); top.topMargin = px(10);
        box.setLayoutParams(top);
        box.addView(text(t("Performance preset", "성능 프리셋"), 15, READY, 700));
        TextView note = text(dock ? t("Presets are for handheld mode. Docked mode keeps its own resolution and settings; switch to Handheld to apply one.",
                "프리셋은 휴대 모드용입니다. 독 모드의 해상도와 설정은 그대로 유지되며, 적용하려면 휴대 모드로 바꾸세요.")
            : t("Sets the frame rate, frame generation, resolution ceiling and upscaler together, with variable resolution on, low shadows, fast CPU cores on and Original anti-aliasing. You confirm the changes first, and your current settings are backed up.",
                "프레임 제한, 프레임 생성, 해상도 상한과 업스케일러를 한 번에 설정합니다. 가변 해상도 켜기, 그림자 낮음, 고성능 코어 켜기, 안티앨리어싱 기본이 함께 적용됩니다. 적용 전에 변경 내용을 확인하고, 기존 설정은 백업됩니다."),
            12, TEXT2, 400);
        note.setPadding(0, px(3), px(4), px(8)); note.setLineSpacing(0, 1.17f);
        box.addView(note);
        LinearLayout buttons = new LinearLayout(this); buttons.setGravity(Gravity.CENTER_VERTICAL);
        for (String id : PerfPreset.IDS) {
            boolean active = !dock && PerfPreset.matches(id, available, envFile, chosen);
            TextView b = pill(presetName(id), active ? CREAM : LIFT, active ? WHITE : READY);
            b.setContentDescription(presetName(id) + ": " + presetSummary(id));
            if (dock) { b.setEnabled(false); b.setAlpha(0.55f); b.setClickable(false); b.setFocusable(false); }
            else b.setOnClickListener(v -> confirmPreset(id));
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, -2, 1);
            if (buttons.getChildCount() > 0) lp.leftMargin = px(8);
            buttons.addView(b, lp);
        }
        box.addView(buttons);
        if (prefs.contains(PerfPreset.BACKUP)) {
            TextView restore = pill(t("Restore previous settings", "이전 설정으로 복원"), LIFT, READY);
            if (dock) { restore.setEnabled(false); restore.setAlpha(0.55f); restore.setClickable(false); restore.setFocusable(false); }
            else restore.setOnClickListener(v -> confirmRestorePreset());
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-2, -2); lp.topMargin = px(8);
            box.addView(restore, lp);
        }
        return box;
    }
    private void confirmPreset(final String id) {
        final PerfPreset.Plan plan = PerfPreset.plan(id, presetAvailable(), envFile, chosen);
        StringBuilder msg = new StringBuilder(presetSummary(id));
        msg.append(t("\n\nCommon: variable resolution on, low shadows, fast CPU cores on, Original anti-aliasing.",
                     "\n\n공통: 가변 해상도 켜기, 그림자 낮음, 고성능 CPU 코어 켜기, 안티앨리어싱 기본."));
        if (PerfPreset.FG60.equals(id) && !fgPresetFits(30, screenHz()))
            msg.append(t("\n\nAt this screen's refresh rate, 30 FPS frame generation may not split evenly; it was measured at 120 Hz.",
                         "\n\n현재 주사율에서는 30 FPS 프레임 생성이 균등하게 나뉘지 않을 수 있습니다. 측정은 120Hz 기준입니다."));
        if (!plan.changed.isEmpty()) {
            msg.append(t("\n\nChanges:", "\n\n변경:"));
            for (Map.Entry<String, String> e : plan.changed.entrySet())
                msg.append("\n• ").append(presetKeyLabel(e.getKey())).append(": ")
                   .append(presetValueLabel(e.getKey(), chosen.get(e.getKey()))).append(" → ")
                   .append(presetValueLabel(e.getKey(), e.getValue()));
        }
        for (Map.Entry<String, String> e : plan.skipped.entrySet()) {
            msg.append("\n• ").append(presetKeyLabel(e.getKey())).append(": ");
            if (PerfPreset.ENV.equals(e.getValue()))
                msg.append(t("not changed (fixed in env.txt)", "변경하지 않음 (env.txt에서 지정됨)"));
            else if (UpscaleChoice.NPU.equals(e.getKey()))
                msg.append(t("not changed (NPU runtime not downloaded or not available here; the game's own upscaler runs on the GPU until it is installed below, then apply again)",
                             "변경하지 않음 (NPU 런타임이 없거나 이 기기에서 사용할 수 없음. 설치 전까지 게임 기본 업스케일러가 GPU에서 동작하며, 설치 후 다시 적용하세요)"));
            else
                msg.append(t("not changed (not available on this phone)", "변경하지 않음 (이 기기에서 사용할 수 없음)"));
        }
        msg.append(prefs.contains(PerfPreset.BACKUP)
            ? t("\n\nYour earlier backup is kept: Restore previous settings returns to the settings before the first preset. Docked mode's own resolution is not changed.",
                "\n\n기존 백업은 유지됩니다. ‘이전 설정으로 복원’은 첫 프리셋 적용 전 설정으로 돌아갑니다. 독 모드의 해상도는 바뀌지 않습니다.")
            : t("\n\nYour current settings are backed up first; Restore previous settings brings them back. Docked mode's own resolution is not changed.",
                "\n\n기존 설정을 먼저 백업합니다. ‘이전 설정으로 복원’으로 되돌릴 수 있습니다. 독 모드의 해상도는 바뀌지 않습니다."));
        AlertDialog.Builder dialog = new AlertDialog.Builder(this, android.R.style.Theme_Material_Light_Dialog_Alert)
            .setTitle(presetName(id)).setMessage(msg.toString());
        if (plan.changed.isEmpty())
            dialog.setMessage(msg + t("\n\nNothing to change.", "\n\n변경할 내용이 없습니다."))
                  .setPositiveButton(t("OK", "확인"), null);
        else
            dialog.setPositiveButton(t("Apply", "적용"), (d, w) -> applyPreset(id, plan))
                  .setNegativeButton(t("Cancel", "취소"), null);
        dialog.show();
    }
    private void applyPreset(String id, PerfPreset.Plan plan) {
        SharedPreferences.Editor edit = prefs.edit();
        {   // the first preset's backup stands until it is restored; a key an earlier plan skipped (env.txt
            // fixed it, the NPU toggle was missing) joins it now, at the value it still has before this apply
            Map<String, String> saved = PerfPreset.decodeBackup(prefs.getString(PerfPreset.BACKUP, null));
            for (String key : plan.apply.keySet()) if (!saved.containsKey(key)) {
                String pref = preferenceKey(key);
                saved.put(key, prefs.contains(pref) ? prefs.getString(pref, null) : null);
            }
            edit.putString(PerfPreset.BACKUP, PerfPreset.encodeBackup(saved));
        }
        for (Map.Entry<String, String> e : plan.apply.entrySet()) {
            edit.putString(preferenceKey(e.getKey()), e.getValue());
            chosen.put(e.getKey(), e.getValue());
        }
        edit.putString(PerfPreset.LAST, id).apply();
        Log.i(TAG, "launcher: performance preset " + id + " applied (" + plan.changed.size() + " changed, "
            + plan.skipped.size() + " skipped)");
        toast(t("Preset applied: ", "프리셋 적용: ") + presetName(id));
        showSettings(game);
    }
    private void confirmRestorePreset() {
        final Map<String, String> backup = PerfPreset.decodeBackup(prefs.getString(PerfPreset.BACKUP, null));
        if (backup.isEmpty()) { prefs.edit().remove(PerfPreset.BACKUP).remove(PerfPreset.LAST).apply(); showSettings(game); return; }
        StringBuilder msg = new StringBuilder(t("Back to the settings before the first preset:", "첫 프리셋 적용 전 설정으로 돌아갑니다:"));
        for (Map.Entry<String, String> e : backup.entrySet())
            msg.append("\n• ").append(presetKeyLabel(e.getKey())).append(": ")
               .append(presetValueLabel(e.getKey(), chosen.get(e.getKey()))).append(" → ")
               .append(presetValueLabel(e.getKey(), e.getValue()));
        new AlertDialog.Builder(this, android.R.style.Theme_Material_Light_Dialog_Alert)
            .setTitle(t("Restore previous settings", "이전 설정으로 복원")).setMessage(msg.toString())
            .setPositiveButton(t("Restore", "복원"), (d, w) -> {
                SharedPreferences.Editor edit = prefs.edit();
                for (Map.Entry<String, String> e : backup.entrySet())
                    if (e.getValue() == null) edit.remove(preferenceKey(e.getKey()));
                    else edit.putString(preferenceKey(e.getKey()), e.getValue());
                edit.remove(PerfPreset.BACKUP).remove(PerfPreset.LAST).apply();
                Log.i(TAG, "launcher: performance preset backup restored (" + backup.size() + " settings)");
                toast(t("Previous settings restored.", "이전 설정을 복원했습니다."));
                showSettings(game);
            })
            .setNegativeButton(t("Cancel", "취소"), null).show();
    }

    void fill() {
        upscalerValue = null;
        npuSwitch = null;
        npu.lastRun = null;
        list.removeAllViews();
        list.addView(quickRow());
        View preset = presetRow();
        if (preset != null) list.addView(preset);
        String section = null;
        boolean drv = LauncherDriver.forPhone(), drvDone = false;   // the GPU driver section's rows go after its choice, or alone with their label before the NPU's
        for (Setting s : settings) {
            if (!s.section.equals(section)) {
                if (LauncherDriver.SECTION.equals(section) || (drv && !drvDone && s.section.equals("NPU"))) { list.addView(driver.rows(game, !LauncherDriver.SECTION.equals(section))); drvDone = true; }
                section = s.section; TextView h = caps(section); h.setPadding(0, list.getChildCount() == 0 ? px(4) : px(18), 0, px(6)); list.addView(h);
            }
            View line = new View(this);
            line.setBackgroundColor(LINE);
            list.addView(line, new LinearLayout.LayoutParams(-1, Math.max(1, px(.6f))));
            list.addView(row(s));
            if (TextureCache.KEY.equals(s.key)) list.addView(textureUsageRow());
            if ("DM_RUMBLE_GAIN".equals(s.key)) list.addView(rumbleTestRow());
        }
        if (drv && !drvDone) list.addView(driver.rows(game, !LauncherDriver.SECTION.equals(section)));   // the GPU driver's packages: add, state, remove (LauncherDriver.java)
        if (npu.forGame(game, defaults)) list.addView(npu.rows(game, !"NPU".equals(section)));   // the NPU runtime: download, state, remove (LauncherNpu.java)
        TextView reset = text(t("Restore default settings", "설정 초기화"), 14, READY, 500); reset.setGravity(Gravity.CENTER_VERTICAL); focus(reset, 12);
        reset.setOnClickListener(v -> {
            prefs.edit().clear().apply();
            showSettings(game);
        });
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-2, px(44)); lp.topMargin = px(12);
        list.addView(reset, lp);
        list.addView(saves.rows(game));
        list.addView(remove.rows(game));
    }

    View row(final Setting setting) {
        final String fk = fixedBy(setting); final boolean fixed = fk != null;
        final String cur = setting.key.equals(fk) ? envFile.get(fk) : chosen.get(setting.key);
        final boolean fps = "DM_FPS_CAP".equals(setting.key);
        final Setting s = fps ? frameRateSetting(screenHz(), cur) : setting;
        LinearLayout r = new LinearLayout(this); r.setGravity(Gravity.CENTER_VERTICAL);
        r.setMinimumHeight(px(52)); r.setPadding(0, px(9), 0, px(9));
        LinearLayout words = new LinearLayout(this); words.setOrientation(LinearLayout.VERTICAL);
        words.addView(text(s.label, 15, TEXT, 500));
        if (UpscaleChoice.NPU.equals(s.key)) words.addView(npu.previousResult());
        String hint = fixed || UpscaleChoice.NPU.equals(s.key) ? null : OptionHints.summary(s.key);
        if (hint != null) words.addView(text(hint, 12, READY, 500));
        String note = fixed ? t("Set in env.txt  ", "env.txt에서 지정됨  ") + fk + "=" + envFile.get(fk) : s.note;
        final TextView detail = note == null ? null : text(note, 12, TEXT2, 400);
        if (detail != null) {
            detail.setPadding(0, px(4), px(10), 0); detail.setLineSpacing(0, 1.19f); words.addView(detail);
        }
        // A narrow phone or enlarged text can leave the note only a word wide.
        boolean stack = !s.kind.equals("toggle") &&
            (widthDp() < (heightDp() > widthDp() ? 490 : 780) || getResources().getConfiguration().fontScale > 1.17f);
        if (stack) r.setOrientation(LinearLayout.VERTICAL);
        r.addView(words, stack ? new LinearLayout.LayoutParams(-1, -2) : new LinearLayout.LayoutParams(0, -2, 1));
        View ctl;
        int chars = 0;
        if (s.labels != null) for (String x : s.labels) chars += x.length();
        if (s.kind.equals("choice") && s.values.length <= 3 && chars <= 22
                && getResources().getConfiguration().fontScale <= 1.17f && widthDp() >= 600) {
            final LinearLayout seg = new LinearLayout(this);
            seg.setPadding(px(3), px(3), px(3), px(3)); seg.setBackground(round(INK, 5, LINE));
            for (int i = 0; i < s.values.length; i++) {
                final int k = i;
                TextView b = text(s.labels[i], 13, TEXT2, 500);
                b.setGravity(Gravity.CENTER); b.setPadding(px(12), 0, px(12), 0);
                b.setMinWidth(px(46)); b.setMinHeight(px(40)); focus(b, 5);
                b.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { set(s, s.values[k]); highlight(seg, k); } });
                seg.addView(b, new LinearLayout.LayoutParams(-2, -2));
            }
            highlight(seg, Math.max(indexOf(s.values, cur), 0));
            ctl = seg;
        } else if (s.kind.equals("choice")) {
            final TextView v = text(s.labels[Math.max(indexOf(s.values, cur), 0)], 14, Parchment.INK, 500);
            if (UpscaleChoice.UP.equals(s.key)) upscalerValue = v;
            v.setGravity(Gravity.CENTER_VERTICAL); v.setPadding(px(12), px(6), px(10), px(6));
            v.setBackground(new Parchment(dp, Parchment.GOLD)); v.setMinHeight(px(44)); focus(v, 5);
            v.setMaxWidth(px(Math.max(155, Math.min(285, widthDp() / 3))));
            v.setCompoundDrawablesRelative(null, null, glyph(new float[] {6, 3, 11, 8, 6, 13}, Parchment.INK, false), null);
            v.setCompoundDrawablePadding(px(6));
            v.setOnClickListener(new View.OnClickListener() { public void onClick(View x) {
                // Recheck on every open. Keep this dialog's indices paired
                // with the labels even if Android switches modes mid-pick.
                final Setting menu = fps ? frameRateSetting(screenHz(), chosen.get(s.key)) : s;
                int at = Math.max(indexOf(menu.values, chosen.get(s.key)), 0);
                if (fps) { v.setText(menu.labels[at]); if (detail != null) detail.setText(menu.note); }
                new AlertDialog.Builder(Launcher.this, android.R.style.Theme_Material_Light_Dialog_Alert)
                .setTitle(menu.label)
                .setSingleChoiceItems(OptionHints.picker(menu.key, menu.values, menu.labels), at, new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int i) {
                    if (set(s, menu.values[i])) v.setText(menu.labels[i]);
                    d.dismiss();
                } }).show();
            } });
            ctl = v;
        } else if (s.kind.equals("toggle")) {
            Switch sw = toggle(s.label, !s.off.equals(cur));
            if (UpscaleChoice.NPU.equals(s.key)) npuSwitch = sw;
            sw.setOnCheckedChangeListener((button, on) -> {
                if (!updatingPair && !set(s, on ? s.on : s.off)) button.setChecked(!on);
            });
            ctl = sw;
        } else {
            LinearLayout box = new LinearLayout(this); box.setGravity(Gravity.CENTER_VERTICAL);
            final TextView val = text("", 13, READY, 500);
            val.setMinWidth(px(46)); val.setGravity(Gravity.END); val.setFontFeatureSettings("tnum");
            SeekBar sb = new SeekBar(this); final int n = Math.round((s.hi - s.lo) / s.step); sb.setMax(n);
            sb.setMinimumHeight(px(42)); sb.setContentDescription(s.label); focus(sb, 14);
            sb.setProgressTintList(android.content.res.ColorStateList.valueOf(READY));
            sb.setThumbTintList(android.content.res.ColorStateList.valueOf(READY));
            sb.setProgressBackgroundTintList(android.content.res.ColorStateList.valueOf(SEG));
            sb.setProgressBackgroundTintMode(android.graphics.PorterDuff.Mode.SRC);
            float f = parse(cur, Float.parseFloat(s.def)); sb.setProgress(Math.round((f - s.lo) / s.step)); val.setText(pct(f));
            sb.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
                public void onProgressChanged(SeekBar b, int p, boolean user) {
                    float v = s.lo + p * s.step;
                    val.setText(pct(v));
                    if (user) set(s, String.format(Locale.ROOT, "%.2f", v));
                }
                public void onStartTrackingTouch(SeekBar b) {}
                public void onStopTrackingTouch(SeekBar b) {}
            });
            box.addView(sb, new LinearLayout.LayoutParams(px(144), -2)); box.addView(val);
            ctl = box;
        }
        if (fixed) {
            ctl.setEnabled(false); ctl.setAlpha(0.55f);
            if (ctl instanceof LinearLayout) for (int i = 0; i < ((LinearLayout) ctl).getChildCount(); i++) {
                View c = ((LinearLayout) ctl).getChildAt(i);
                c.setEnabled(false); c.setClickable(false); c.setFocusable(false);
            }
            ctl.setClickable(false); ctl.setFocusable(false);
        }
        LinearLayout.LayoutParams slot = new LinearLayout.LayoutParams(-2, -2);
        if (stack) { slot.topMargin = px(7); slot.gravity = Gravity.START; }
        r.addView(ctl, slot);
        return r;
    }

    private void highlight(LinearLayout group, int at) {
        for (int i = 0; i < group.getChildCount(); i++) {
            TextView b = (TextView) group.getChildAt(i);
            b.setSelected(i == at); b.setTextColor(i == at ? Parchment.INK : TEXT2);
            b.setBackground(i == at ? new Parchment(dp, Parchment.GOLD) : null);
        }
    }

    boolean set(Setting s, String v) {
        UpscaleChoice.Action action = UpscaleChoice.action(s.key, v, chosen, envFile);
        if (action == UpscaleChoice.Action.LOCKED) { toast(UpscaleChoice.locked()); return false; }
        SharedPreferences.Editor edit = prefs.edit().putString(preferenceKey(s.key), v);
        chosen.put(s.key, v);
        if (action == UpscaleChoice.Action.USE_GAME && !envFile.containsKey(UpscaleChoice.UP)) {
            chosen.put(UpscaleChoice.UP, UpscaleChoice.GAME);
            edit.putString(UpscaleChoice.UP, UpscaleChoice.GAME);
            if (upscalerValue != null) upscalerValue.setText(t("Game's own", "게임 기본"));
        } else if (action == UpscaleChoice.Action.DISABLE_NPU) {
            chosen.put(UpscaleChoice.NPU, UpscaleChoice.OFF);
            edit.putString(UpscaleChoice.NPU, UpscaleChoice.OFF);
            updatingPair = true;
            try { if (npuSwitch != null) npuSwitch.setChecked(false); }
            finally { updatingPair = false; }
        }
        edit.apply();
        if ("DM_OPMODE".equals(s.key)) showSettings(game);
        if ("DM_USB_XINPUT".equals(s.key)) {
            stopUsbTest();
            if ("1".equals(v)) {
                String message = requestUsb();
                if (message != null) toast(message);
            }
        }
        if (action == UpscaleChoice.Action.USE_GAME) toast(UpscaleChoice.enabled());
        if (action == UpscaleChoice.Action.DISABLE_NPU) toast(UpscaleChoice.disabled());
        return true;
    }

    // ---------------- Starting a game ----------------
    // While the host is processing its final pause the task may still be listed.
    // This hint only affects presentation. Save and update checks use the real process.
    boolean returningFromGame() {
        return getIntent() != null && ACTION_RETURN.equals(getIntent().getAction());
    }
    void play() { play(false); }
    // desktop: the desktop app's Play started it (it said the first start takes a while before it did), so a first start gets a toast here, not a dialog to tap
    void play(final boolean desktop) {
        stopUsbTest();
        final Game g = game;
        if (launchQueued) return;
        if (clearingTextures) { toast(t("Wait for the cache to clear.", "캐시 삭제가 끝날 때까지 기다려 주세요.")); return; }
        if (returningFromGame() && runningGame() != null) {
            toast(t("Closing the previous game. Try again shortly.", "이전 게임을 종료하는 중입니다. 잠시 후 다시 시도하세요."));
            return;
        }
        if (saves.busy) { toast(t("Wait for the save to finish copying, then press Play",
                "저장 데이터 복사가 끝난 뒤 게임 시작을 누르세요.")); return; }
        StringBuilder sb = new StringBuilder("# written by the settings screen (Launcher.java); env.txt wins over these\n");
        for (Setting s : settings) if (fixedBy(s) == null && (s.omit == null || !s.omit.equals(chosen.get(s.key))))   // an omitted choice (Setting.omit) leaves the host's own default in charge
            sb.append(s.key).append('=').append(chosen.get(s.key)).append('\n');
        for (Setting s : settings) if (s.key.equals("DM_FPS_CAP")) sb.append("DM_FPS_UNLOCK=1\n");   // the frame rate's choices all run on the unlocked frame step (hle_nvn.c ul_fixed_hold)
        try (FileOutputStream o = new FileOutputStream(new File(g.dir, "launcher.txt"))) { o.write(sb.toString().getBytes(StandardCharsets.UTF_8)); } catch (IOException e) { Log.w(TAG, "launcher.txt: " + e); }
        final String running = runningGame();
        if (running != null && running.equals(g.id)) { resumeOrRestart(g); return; }
        String gone = prepare.playable(g);   // a game read from its .nup: that file still opens (LauncherPrepare)
        if (gone != null) {
            new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert).setTitle(t("Where is the game's file?", "게임 파일을 찾을 수 없습니다")).setMessage(gone)
                .setPositiveButton(t("Choose file", "파일 선택"), new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) { prepare.pick(); } })
                .setNegativeButton(t("Cancel", "취소"), null).show();
            return;
        }
        // (running is this game or none: the app carries one game's host, which the self test runs too)
        Runnable go = new Runnable() { public void run() { if (gameLeftover()) { endGame(); later(g.id, false); } else start(g.id, false); } };
        final Runnable npuFirst = npu.withSwitch(g, go);   // the NPU switched on first where the player agreed to it (LauncherNpu, NpuSwitch.java)
        Runnable begin = npuFirst;
        if (firstStart(g.id)) {
            // A first start compiles the profile's seed of pipelines into the driver's cache before the game starts, on the game's own start screen (front_android.c
            // ST_PREP, gfx_vk_draw.inc vk_prewarm_first): on the Odin 3 about 14 minutes, the CPU at its limit. Until 2026-12-16 it ran beside play, for
            // about 18 minutes with the game stopping at places it reached first. Later starts find the pipelines in the cache. A player who isn't told what the wait is
            // takes it for a hang
            Log.i(TAG, "launcher: first start of " + g.id + " (no pipeline cache)");
            if (desktop) toast(t(g.name + " prepares its shaders for this graphics driver before its first start, for about 15 minutes", "이 드라이버로 처음 실행할 때 셰이더 준비에 약 15분이 걸립니다."));
            else begin = new Runnable() { public void run() { firstStartNotice(g, npuFirst); } };
        }
        if (!desktop && npu.offer(g, begin)) return;   // the NPU offered at the first Play where it can run (LauncherNpu.offer): Not now goes on from here
        begin.run();
    }
    void firstStartNotice(Game g, final Runnable then) {
        new AlertDialog.Builder(this, android.R.style.Theme_Material_Light_Dialog_Alert)
            .setTitle(t("Preparing shaders on first launch", "이 드라이버로 처음 시작해요"))
            .setMessage(t(g.name + " needs to prepare shaders for this driver. Allow about 15 minutes, or longer on a slower device. "
                    + "You can leave and return without losing progress. The device may get warm.\n\n"
                    + "Choose Play now to compile while playing. You may see short pauses in new areas.",
                "이 그래픽 드라이버에 맞춰 게임 셰이더를 준비합니다. 약 15분이 걸리며 기기에 따라 더 오래 걸릴 수 있습니다. "
                    + "준비 중에는 기기가 뜨거워질 수 있습니다. 앱에서 나가도 진행 상황이 저장됩니다.\n\n"
                    + "끊김을 줄이려면 준비가 끝날 때까지 기다려 주세요. ‘바로 플레이’를 누르면 게임 중에도 셰이더를 준비해요."))
            .setPositiveButton(t("Start", "시작"), new DialogInterface.OnClickListener() { public void onClick(DialogInterface dialog, int which) { then.run(); } })
            .setNegativeButton(t("Cancel", "취소"), null).show();
    }
    // Only suppress the reminder for this driver's complete cache. Companion
    // files (keys, seed lists, metadata) aren't a compiled cache. Vulkan still
    // validates the generation and the cache contents on every launch.
    boolean firstStart(String id) {
        String path = envFile.containsKey(LauncherDriver.KEY) ? envFile.get(LauncherDriver.KEY) : chosen.get(LauncherDriver.KEY);
        String fp = envFile.get("DM_VK_FP_HOST");
        String prefix = "pipeline.cache" + (fp != null && fp.startsWith("0") ? "" : ".fp0");
        if (path != null && !path.isEmpty()) {
            File lib = new File(path);
            if (!lib.isAbsolute()) lib = new File(ext, path);
            File folder = lib.getParentFile();
            if (folder != null && new File(folder, "meta.json").isFile()) prefix += "." + folder.getName();
            prefix += "." + lib.getName();
        }
        return !hasDriverCache(new File(internal, "cache/" + id.toUpperCase(Locale.ROOT)), prefix);
    }
    static boolean hasDriverCache(File dir, String prefix) {
        File[] fs = dir.listFiles();
        if (fs == null) return false;
        java.util.regex.Pattern cache = java.util.regex.Pattern.compile(
                java.util.regex.Pattern.quote(prefix) + "\\.g[0-9a-f]{8}(?:\\.s0)?");
        for (File f : fs) {
            String n = f.getName();
            if (!cache.matcher(n).matches() || !f.isFile() || f.length() == 0) continue;
            if (!n.endsWith(".s0")) return true;
            File other = new File(dir, n.substring(0, n.length()-1) + "1");
            if (other.isFile() && other.length() > 0) return true;
        }
        return false;
    }
    void selftest() {
        List<String> hosts = hosts(); if (hosts.isEmpty()) { toast(t("This app carries no game host", "게임을 실행할 모듈이 없습니다.")); return; }
        if (gameLeftover()) endGame();
        later(hosts.get(0), true);
    }
    void later(final String id, final boolean selftest) {
        if (launchQueued) return;
        launchQueued = true;
        ui.postDelayed(new Runnable() { public void run() {
            launchQueued = false;
            if (!isFinishing() && !isDestroyed()) start(id, selftest);
        } }, 600);   // after the old process is gone
    }
    void start(String id, boolean selftest) {
        if (clearingTextures) { toast(t("Wait for the cache to clear.", "캐시 삭제가 끝날 때까지 기다려 주세요.")); return; }
        app.edit().putString("running", id).apply();
        File dir = PackService.gameDir(this, id), lt = new File(dir, "launcher.txt");   // what this start takes: resumeOrRestart compares later choices with it
        try { if (lt.isFile()) writeText(new File(dir, "launcher.started.txt"), new String(readAll(lt), StandardCharsets.UTF_8)); else new File(dir, "launcher.started.txt").delete(); }
        catch (IOException e) { Log.w(TAG, "launcher.started.txt: " + e); }
        Intent i = new Intent(this, GameActivity.class); i.putExtra("game", id); i.putExtra("selftest", selftest);
        if (onLock) i.putExtra("show_when_locked", true);
        handOffToGame(i);
    }
    // Play on the game that runs: the choices it can take as it runs reach it as it comes to the front (LiveSettings.java). Those it reads only at its start (the shadow
    // resolution, the language, the GPU driver, the rumble: every key not in LiveSettings.LIVE) and that changed since (launcher.started.txt, start) need a restart:
    // the player chooses between restarting it and going back without them, which the next Play asks again
    void resumeOrRestart(final Game g) {
        Map<String, String> was = readKeys(new File(g.dir, "launcher.started.txt")), now = readKeys(new File(g.dir, "launcher.txt"));
        List<String> names = new ArrayList<>();
        if (!was.isEmpty()) for (Setting s : settings) {
            if (indexOf(LiveSettings.LIVE, s.key) >= 0 || envFile.containsKey(s.key)) continue;
            // Both ways: a choice Play now omits (Setting.omit, set reuse back to Auto) leaves no line
            // in launcher.txt, and that change needs a restart as much as writing one does. A key the
            // start never wrote (a row this build added) at its default is not a change: the start
            // already ran with that default
            String a = was.get(s.key), b = now.get(s.key);
            if ((a == null ? b != null : !a.equals(b)) && (was.containsKey(s.key) || !s.def.equals(b))) names.add(s.label);
        }
        if (names.isEmpty()) { resume(); return; }
        StringBuilder list = new StringBuilder();
        for (int i = 0; i < names.size(); i++) list.append(i == 0 ? "" : !UiLang.ko() && i == names.size() - 1 ? " and " : ", ").append(names.get(i));
        Log.i(TAG, "launcher: " + g.id + " runs; changed since its start and taken only at a start: " + list);
        new AlertDialog.Builder(this, android.R.style.Theme_Material_Light_Dialog_Alert)
            .setTitle(t("Restart the game?", "게임을 다시 시작할까요?"))
            .setMessage(t(list + (names.size() == 1 ? " changes" : " change")
                    + " only when the game starts. Restarting loses unsaved progress. Other changes apply immediately.",
                    "다시 시작해야 적용되는 설정\n" + list
                    + "\n\n재시작하면 마지막 저장 이후의 진행 상황을 잃습니다. 다른 변경 사항은 바로 적용됩니다."))
            .setPositiveButton(t("Restart", "다시 시작"), new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) {
                Log.i(TAG, "launcher: restarting " + g.id + " for its new settings"); endGame(); later(g.id, false); } })
            .setNegativeButton(t("Resume", "그대로 재개"), new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) { resume(); } })
            .show();
    }
    void resume() {
        Intent i = new Intent(this, GameActivity.class); i.addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT);
        handOffToGame(i);
    }
    // GameActivity is singleTask with its own task affinity and process.
    // Keep that task (including a suspended game) and retire only our entry.
    // Back to launcher creates a fresh ACTION_RETURN without triggering quick play.
    private void handOffToGame(Intent intent) {
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        try {
            startActivity(intent);
        } catch (android.content.ActivityNotFoundException | SecurityException failure) {
            Log.w(TAG, "Could not open the game activity", failure);
            toast(t("Could not open the game. Try again.", "게임 화면을 열지 못했습니다. 다시 시도하세요."));
            return;
        }
        // Removing a whole task can also stop the package's stopWithTask
        // service in :game. Finish only this activity. Explicit game close
        // still removes the game task in endGame().
        finish();
        overridePendingTransition(0, 0);
    }
    ActivityManager.RunningAppProcessInfo gameProcess() {
        ActivityManager am = (ActivityManager) getSystemService(ACTIVITY_SERVICE); if (am == null) return null;
        List<ActivityManager.RunningAppProcessInfo> ps = am.getRunningAppProcesses(); if (ps == null) return null;
        for (ActivityManager.RunningAppProcessInfo p : ps) if ((getPackageName() + ":game").equals(p.processName)) return p;
        return null;
    }
    // The game's tasks: those with GameActivity at their base (the base intent's when no activity is left in it)
    List<ActivityManager.AppTask> gameTasks() {
        List<ActivityManager.AppTask> out = new ArrayList<>();
        ActivityManager am = (ActivityManager) getSystemService(ACTIVITY_SERVICE); if (am == null) return out;
        for (ActivityManager.AppTask t : am.getAppTasks()) {
            try {
                ActivityManager.RecentTaskInfo ti = t.getTaskInfo();
                ComponentName b = ti.baseActivity != null ? ti.baseActivity : ti.baseIntent != null ? ti.baseIntent.getComponent() : null;
                if (b != null && GameActivity.class.getName().equals(b.getClassName())) out.add(t);
            } catch (IllegalArgumentException e) { /* the task went meanwhile */ }
        }
        return out;
    }
    // A game runs where its process does and its task is still there. A :game process without the task has no game in it: Android brought the keep-alive service
    // back there after the game was swiped out of Recents (GameKeepAlive.java), and Play then sent GameActivity to the front with no game to run, which closed at once
    String runningGame() { return gameProcess() != null && !gameTasks().isEmpty() ? app.getString("running", null) : null; }
    // Whatever is left of a game that no longer runs: a :game process without its task, or a task whose process is gone. A start then ends it first (endGame, later)
    boolean gameLeftover() { return gameProcess() != null || !gameTasks().isEmpty(); }
    // The game's task goes too: a singleTask activity whose process was killed is otherwise recreated from its first intent on the next start (the closed game's
    // "game" extra; the new one only reaches onNewIntent, which the game activity ignores), and the game that was closed opened again
    void endGame() {
        for (ActivityManager.AppTask t : gameTasks()) try { t.finishAndRemoveTask(); } catch (IllegalArgumentException e) { /* gone meanwhile */ }
        ActivityManager.RunningAppProcessInfo p = gameProcess(); if (p != null) android.os.Process.killProcess(p.pid);
    }
    List<String> hosts() {   // the games this APK has a host for
        List<String> out = new ArrayList<>(); File[] fs = new File(getApplicationInfo().nativeLibraryDir).listFiles(); if (fs == null) return out;
        for (File f : fs) { String n = f.getName(); if (n.startsWith("libdmhost_") && n.endsWith(".so")) out.add(n.substring(10, n.length() - 3)); }
        return out;
    }

    // ---------------- Saves: backup, restore ----------------
    // Every save of the app's internal storage (saves/, and any other folder whose name starts with save) to <external files>/backups/<time>/, which adb
    // can pull. Files keep their xattrs (hle_fs.c's guest names of case collisions) in xattrs.tsv there: external storage does not keep them. → the folder, or null
    String backup() {
        File[] fs = internal.listFiles(); if (fs == null) return null;
        List<File> src = new ArrayList<>();
        for (File f : fs) if (f.getName().startsWith("save")) src.add(f);   // save, save_device, save.work, saves
        if (src.isEmpty()) return null;
        File to = new File(ext, "backups/" + new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).format(new Date()));
        StringBuilder xa = new StringBuilder();
        try {
            for (File f : src) copyTree(f, new File(to, f.getName()), xa, f.getName());
            writeText(new File(to, "xattrs.tsv"), xa.toString());
            writeText(new File(to, "README.txt"), t("Ocarina Android save backup. Copy this folder to backups/restore/ on the phone to restore your saves.\n", "Ocarina Android 저장 데이터 백업입니다. 이 폴더를 기기의 backups/restore/에 복사하면 저장 데이터를 복원할 수 있습니다.\n"));
        } catch (IOException e) { Log.w(TAG, "backup: " + e); toast(t("Backup failed: ", "백업 실패  ") + e.getMessage()); return null; }
        Log.i(TAG, "saves backed up to " + to);
        return to.getPath();
    }
    // A folder pushed to <external files>/backups/restore/ (a backup) goes back into internal storage, over the folders of the same names, after a backup of those.
    // saves/ goes back a game at a time, so a game the backup has no save of keeps its own (a one-game backup from an import or an export holds saves/<title ID> alone)
    String restore() {
        File r = new File(ext, "backups/restore"); if (!r.isDirectory()) return null;
        if (runningGame() != null) return t("The game is running. Saves will be restored at the next start.", "게임이 실행 중입니다. 다음 실행 시 백업을 복원합니다.");
        String before = backup();
        Map<String, String[]> xa = readXattrs(new File(r, "xattrs.tsv"));
        File[] fs = r.listFiles(); if (fs == null) return null;
        try {
            for (File f : fs) {
                if (!f.isDirectory() || !f.getName().startsWith("save")) continue;
                if (!f.getName().equals("saves")) { restoreTree(f, new File(internal, f.getName()), f.getName(), xa); continue; }
                File[] gs = f.listFiles(); if (gs != null) for (File g : gs)
                    if (g.isDirectory() && Saves.TITLE.matcher(g.getName()).matches()) restoreTree(g, new File(internal, "saves/" + g.getName()), "saves/" + g.getName(), xa);
            }
        } catch (IOException e) { Log.w(TAG, "restore: " + e); return t("Restore failed: ", "복원 실패  ") + e.getMessage(); }
        r.renameTo(new File(ext, "backups/restored-" + new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).format(new Date())));
        return t("Saves restored" + (before != null ? " (earlier saves in " + before + ")" : ""),
                "저장 데이터를 복원했습니다." + (before != null ? " 기존 데이터 위치  " + before : ""));
    }
    static void restoreTree(File src, File dst, String top, Map<String, String[]> xa) throws IOException {
        File tmp = new File(dst.getPath() + ".restoring");
        deleteTree(tmp); dst.getParentFile().mkdirs(); copyTree(src, tmp, null, null); applyXattrs(tmp, top, xa);
        deleteTree(dst); if (!tmp.renameTo(dst)) throw new IOException("rename " + tmp + " failed");
    }

    // ---- file helpers ----
    static void copyTree(File s, File d, StringBuilder xa, String rel) throws IOException {
        if (s.isDirectory()) {
            if (!d.isDirectory() && !d.mkdirs()) throw new IOException("mkdir " + d);
            if (xa != null) xattrsOf(s, rel, xa);
            String[] ns = s.list(); if (ns == null) throw new IOException("list " + s);
            for (String n : ns) copyTree(new File(s, n), new File(d, n), xa, rel + "/" + n);
        } else { copyFile(s, d); if (xa != null) xattrsOf(s, rel, xa); }
    }
    static void copyFile(File s, File d) throws IOException {
        try (FileInputStream in = new FileInputStream(s); FileOutputStream out = new FileOutputStream(d)) {
            byte[] b = new byte[1 << 16]; int k; while ((k = in.read(b)) > 0) out.write(b, 0, k); out.getFD().sync();
        }
        d.setLastModified(s.lastModified());
    }
    static boolean hasFiles(File f) { if (f.isFile()) return true; File[] ks = f.listFiles(); if (ks != null) for (File k : ks) if (hasFiles(k)) return true; return false; }
    static void deleteTree(File f) { File[] ks = f.listFiles(); if (ks != null) for (File k : ks) deleteTree(k); f.delete(); }
    static void xattrsOf(File f, String rel, StringBuilder out) {
        try { for (String n : Os.listxattr(f.getPath())) { byte[] v = Os.getxattr(f.getPath(), n); out.append(rel).append('\t').append(n).append('\t').append(hex(v)).append('\n'); } }
        catch (Exception e) { }   // a file system without xattrs
    }
    static Map<String, String[]> readXattrs(File f) {   // path relative to the backup → {name, hex value} rows
        Map<String, String[]> m = new LinkedHashMap<>(); byte[] b = readAll(f); if (b == null) return m; int i = 0;
        for (String line : new String(b, StandardCharsets.UTF_8).split("\n")) { String[] c = line.split("\t"); if (c.length == 3) m.put(c[0] + "\u0000" + (i++), c); }
        return m;
    }
    static void applyXattrs(File root, String top, Map<String, String[]> xa) {   // the user namespace alone: a backup's security.selinux rows are its phone's labels
        for (String[] c : xa.values()) {
            if (!c[1].startsWith("user.") || !c[0].equals(top) && !c[0].startsWith(top + "/")) continue;
            File f = new File(root, c[0].substring(top.length()));
            try { Os.setxattr(f.getPath(), c[1], unhex(c[2]), 0); } catch (Exception e) { Log.w(TAG, "xattr " + f + ": " + e); }
        }
    }
    static String hex(byte[] v) { StringBuilder s = new StringBuilder(); for (byte x : v) s.append(String.format("%02x", x & 0xFF)); return s.toString(); }
    static byte[] unhex(String s) { byte[] b = new byte[s.length() / 2]; for (int i = 0; i < b.length; i++) b[i] = (byte) Integer.parseInt(s.substring(2 * i, 2 * i + 2), 16); return b; }
    static void writeText(File f, String s) throws IOException { f.getParentFile().mkdirs(); try (FileOutputStream o = new FileOutputStream(f)) { o.write(s.getBytes(StandardCharsets.UTF_8)); } }

    // ---- helpers ----
    void toast(String s) { Toast.makeText(this, s, Toast.LENGTH_LONG).show(); Log.i(TAG, "launcher: " + s); }
    int px(float v) { return Math.round(v * dp); }
    TextView text(String s, float sp, int color, int weight) {   // weight 400, 500 (medium) or 700
        TextView t = new TextView(this); t.setText(s); t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp); t.setTextColor(color); t.setIncludeFontPadding(false);
        t.setTypeface(weight >= 700 ? Typeface.create("sans-serif", Typeface.BOLD) : weight >= 500 ? Typeface.create("sans-serif-medium", Typeface.NORMAL) : Typeface.create("sans-serif", Typeface.NORMAL));
        return t;
    }
    TextView caps(String s) {
        if ("Game".equals(s)) s = t("Game", "게임 설정");
        if ("Controls".equals(s)) s = t("Controls", "조작");
        if (ExperimentSettings.SECTION.equals(s)) s = t("Experiments", "실험 옵션");
        if ("GPU driver".equals(s)) s = t("GPU driver", "GPU 드라이버");
        if ("Save".equals(s)) s = t("Save", "저장 데이터");
        if ("Remove".equals(s)) s = t("Remove", "게임 관리");
        TextView heading = text(s.toUpperCase(Locale.ROOT), 13, READY, 700);
        heading.setLetterSpacing(UiLang.ko() ? 0.01f : 0.06f);
        heading.setGravity(Gravity.CENTER);
        heading.setCompoundDrawablesRelative(Parchment.motif(dp,false), null, Parchment.motif(dp,true), null);
        heading.setCompoundDrawablePadding(px(7));
        heading.setAccessibilityHeading(true);
        return heading;
    }
    TextView pill(String s, int bg, int fg) {
        TextView button = text(s, 13, bg == CREAM ? Parchment.INK : fg, 500);
        button.setGravity(Gravity.CENTER); button.setPadding(px(15), 0, px(15), 0);
        button.setMinHeight(px(40));
        if (bg != 0) button.setBackground(bg == CREAM ? new Parchment(dp, Parchment.GOLD) : round(bg, 5, LINE));
        press(button);
        return button;
    }
    private void focus(View v, float radius) {
        v.setFocusable(true);
        android.graphics.drawable.StateListDrawable states = new android.graphics.drawable.StateListDrawable();
        GradientDrawable ring = round(0x14000000, radius, 0);
        ring.setStroke(px(3), FOCUS);
        states.addState(new int[]{android.R.attr.state_focused}, ring);
        states.addState(new int[]{android.R.attr.state_pressed}, round(0x33FFE9B0, radius, 0));
        states.addState(new int[]{}, round(0, radius, 0));
        v.setForeground(states);
    }
    GradientDrawable round(int color, float radiusDp, int stroke) {
        GradientDrawable d = new GradientDrawable(); d.setColor(color); d.setCornerRadius(px(radiusDp)); if (stroke != 0) d.setStroke(Math.max(1, px(1)), stroke); return d;
    }
    GradientDrawable dot(int color) { GradientDrawable d = new GradientDrawable(); d.setShape(GradientDrawable.OVAL); d.setColor(color); d.setBounds(0, 0, px(8), px(8)); return d; }
    android.graphics.drawable.Drawable glyph(float[] pts, int color, boolean fill) {   // a 16 dp glyph from points on a 16-unit grid: a filled triangle (Play) or a chevron
        android.graphics.Path p = new android.graphics.Path(); p.moveTo(pts[0], pts[1]); for (int i = 2; i < pts.length; i += 2) p.lineTo(pts[i], pts[i + 1]); if (fill) p.close();
        android.graphics.drawable.ShapeDrawable d = new android.graphics.drawable.ShapeDrawable(new android.graphics.drawable.shapes.PathShape(p, 16, 16));
        d.getPaint().setColor(color); d.getPaint().setAntiAlias(true);
        if (!fill) { d.getPaint().setStyle(android.graphics.Paint.Style.STROKE); d.getPaint().setStrokeWidth(1.6f); d.getPaint().setStrokeCap(android.graphics.Paint.Cap.ROUND); d.getPaint().setStrokeJoin(android.graphics.Paint.Join.ROUND); }
        d.setBounds(0, 0, px(16), px(16)); return d;
    }
    // Preserve actual game covers. Float the fallback artwork directly on
    // the parchment, without a second panel, outline or elevation shadow.
    ImageView art(Game g, float radiusDp) {
        Bitmap bm = BitmapFactory.decodeFile(new File(g.dir, "icon.jpg").getPath());
        if (bm == null && ocarina() != null) {
            ImageView i = new ImageView(this);
            i.setImageBitmap(ocarina());
            i.setAdjustViewBounds(true);
            i.setScaleType(ImageView.ScaleType.FIT_CENTER);
            return i;
        }
        if (bm == null) {
            ImageView icon = new ImageView(this);
            icon.setImageDrawable(getApplicationInfo().loadIcon(getPackageManager()));
            icon.setScaleType(ImageView.ScaleType.CENTER_CROP);
            icon.setBackground(round(LIFT, radiusDp, LINE)); icon.setClipToOutline(true);
            return icon;
        }
        ImageView i = new ImageView(this); i.setImageBitmap(bm); i.setScaleType(ImageView.ScaleType.CENTER_CROP);
        i.setBackground(round(LIFT, radiusDp, 0)); i.setClipToOutline(true); i.setForeground(round(0, radiusDp, LINE));
        return i;
    }
    void press(View v) {
        focus(v, v instanceof TextView ? 5 : 12);   // the tactile answer to a touch: a slight shrink while held
        v.setOnTouchListener(new View.OnTouchListener() { public boolean onTouch(View x, android.view.MotionEvent e) {
            int a = e.getActionMasked();
            if (a == android.view.MotionEvent.ACTION_DOWN) x.animate().scaleX(0.97f).scaleY(0.97f).setDuration(110).start();
            else if (a == android.view.MotionEvent.ACTION_UP || a == android.view.MotionEvent.ACTION_CANCEL) x.animate().scaleX(1).scaleY(1).setDuration(160).start();
            return false; } });
    }
    // Custom builds have the original transparent bitmap in drawable/icon.
    // The default icon's padded foreground is cropped once per activity.
    private Bitmap ocarinaBm; private boolean ocarinaRead;
    Bitmap ocarina() {
        if (ocarinaRead) return ocarinaBm;
        ocarinaRead = true;
        int id = getResources().getIdentifier("ic_launcher_fg", "mipmap", getPackageName());
        if (id == 0) {
            id = getResources().getIdentifier("icon", "drawable", getPackageName());
            if (id == 0) return null;
            BitmapFactory.Options opt = new BitmapFactory.Options();
            opt.inScaled = false;
            ocarinaBm = BitmapFactory.decodeResource(getResources(), id, opt);
            return ocarinaBm;
        }
        android.graphics.drawable.Drawable d = getResources().getDrawableForDensity(id, android.util.DisplayMetrics.DENSITY_XXXHIGH, null);
        if (!(d instanceof android.graphics.drawable.BitmapDrawable)) return null;
        Bitmap b = ((android.graphics.drawable.BitmapDrawable) d).getBitmap();
        int w = b.getWidth(), h = b.getHeight(), x0 = w, y0 = h, x1 = -1, y1 = -1; int[] row = new int[w];
        for (int y = 0; y < h; y++) {
            b.getPixels(row, 0, w, 0, y, w, 1);
            for (int x = 0; x < w; x++) if ((row[x] >>> 24) > 8) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; y1 = y; }
        }
        ocarinaBm = x1 < 0 ? b : Bitmap.createBitmap(b, x0, y0, x1 - x0 + 1, y1 - y0 + 1);
        return ocarinaBm;
    }
    static String pct(float v) { return Math.round(v * 100) + "%"; }
    static float parse(String s, float d) { try { return Float.parseFloat(s); } catch (Exception e) { return d; } }
    static int indexOf(String[] a, String v) { for (int i = 0; i < a.length; i++) if (a[i].equals(v)) return i; return -1; }
    // Match nvn_fstep_cap_refreshes in nvn_fstep.h, including the tolerance for
    // panels which run fractionally fast. The game's upper limit is 60 FPS.
    static boolean knownHz(float hz) { return hz >= 58.8f && hz <= 240.5f; }
    static int fpsHold(float hz, int cap) {
        if (!knownHz(hz) || cap <= 0) return 0;
        return Math.min(Math.round(hz) / 10, (int)Math.ceil(hz / (Math.min(cap, 60) * 1.01)));
    }
    static int fpsValue(String value) {
        if (value != null) try {
            int n = Integer.parseInt(value);
            if (n >= 0 && n <= 240) return n;
        } catch (NumberFormatException ignored) {}
        return 30;
    }
    static String fpsLabel(float hz, int cap) {
        if (cap == 0) return t("Unlocked", "제한 해제");
        int hold = fpsHold(hz, cap);
        if (hold > 0) {
            double rate = (double)hz / hold;
            if (Math.abs(rate - cap) > cap * .01) {
                String actual = Math.abs(rate - Math.round(rate)) < .05 ? Long.toString(Math.round(rate))
                    : String.format(Locale.ROOT, "%.1f", rate);
                return cap + " → " + actual + " FPS";
            }
        }
        return cap + " FPS";
    }
    static String[][] fpsChoices(float hz, int kept) {
        // Offer one request per whole display interval count, from 60 down
        // to about 20 FPS. Keep the 30 choice used by adaptive interpolation
        // even when its interval is fractional in FPS (e.g. 144 / 5 = 28.8).
        java.util.SortedSet<Integer> rates = new java.util.TreeSet<>(java.util.Collections.reverseOrder());
        if (knownHz(hz)) {
            for (int k = fpsHold(hz, 60); hz / k >= 19.8f; k++) {
                int cap = Math.min(60, Math.max(20, Math.round(hz / k)));
                if (fpsHold(hz, cap) > k) cap++;   // rounding down can add a refresh
                if (k == fpsHold(hz, 30)) cap = 30;
                if (cap <= 60 && fpsHold(hz, cap) == k) rates.add(cap);
            }
        } else {
            rates.addAll(Arrays.asList(60, 40, 30, 24, 20));
        }
        // The game and launcher may have different refresh rates. Never
        // rewrite the stored request just because the active mode changed.
        rates.add(30);
        if (kept > 0 && kept <= 240) rates.add(kept);
        String[] values = new String[rates.size() + 1], labels = new String[values.length];
        values[0] = "0"; labels[0] = fpsLabel(hz, 0);
        int i = 1;
        for (int cap : rates) {
            values[i] = Integer.toString(cap);
            labels[i++] = fpsLabel(hz, cap);
        }
        return new String[][] {values, labels};
    }
    static String fpsAutoNote() {
        return t("Unlocked adjusts frame timing automatically.", "제한 해제 시 화면 간격을 자동으로 조절합니다.");
    }
    static Setting frameRateSetting(float hz, String preset) {
        String note = t("Game FPS before frame generation. ", "프레임 생성 전의 목표값입니다. ") + fpsAutoNote();
        if (knownHz(hz)) {
            note += String.format(Locale.ROOT, t(" At %.0f Hz, → shows the effective limit. Game refresh may differ.",
                " 현재 %.0fHz에서 화살표 뒤가 적용 한도입니다. 게임에서는 주사율이 달라질 수 있습니다."), hz);
        }
        Setting s = new Setting("DM_FPS_CAP", "choice", "Game", t("Frame rate", "프레임 제한"), note);
        int request = fpsValue(preset);
        String[][] choices = fpsChoices(hz, request);
        s.values = choices[0]; s.labels = choices[1];
        s.def = Integer.toString(request);
        return s;
    }
    float screenHz() {
        try {
            return getWindowManager().getDefaultDisplay().getRefreshRate();
        } catch (RuntimeException e) { return 0; }
    }
    String fixedBy(Setting s) { return envFile.containsKey(s.key) ? s.key : s.alias != null && envFile.containsKey(s.alias) ? s.alias : null; }   // the env.txt variable that fixes the setting, if any
    // The 3D resolution's choices from a game's DM_RENDER_SIZES ("WxH:scale,..." largest first; the scale is the DM_RENDER_SCALE that picks the size, 1.0 the game's own):
    // {the rows of each, its label ("1440 × 810 (75 %, Original)": pixels and the share of the output's rows), its scale, {the default's rows: the game's own, else the first}}.
    // Sizes above the game's own are left out for a build whose stubs only lower the size (scaleMax, the fixups table's RENDER_SCALE, below 2). null: an entry that is not
    // WxH:scale, or no size left
    static String[][] renderSizes(String sizes, int out, int scaleMax) {
        List<String> rows = new ArrayList<>(), labels = new ArrayList<>(), scales = new ArrayList<>(); String own = null;
        try {
            for (String e : sizes.split(",")) {
                String[] kv = e.trim().split(":"), wh = kv[0].trim().split("x"); int w = Integer.parseInt(wh[0].trim()), h = Integer.parseInt(wh[1].trim()); float f = Float.parseFloat(kv[1].trim());
                boolean original = Math.abs(f - 1f) < 1e-4f;
                if (f > 1f && !original && scaleMax < 2) continue;
                rows.add(Integer.toString(h)); scales.add(kv[1].trim()); if (original && own == null) own = Integer.toString(h);
                labels.add(w + " × " + h + " (" + Math.round(100f * h / out) + " %" + (original ? t(", Original)", ", 기본)") : ")"));
            }
        } catch (RuntimeException e) { return null; }   // (a number that does not parse, a part that is missing)
        if (rows.isEmpty()) return null;
        return new String[][] {rows.toArray(new String[0]), labels.toArray(new String[0]), scales.toArray(new String[0]), {own != null ? own : rows.get(0)}};
    }
    // The variable resolution's levels (DM_RENDER_LEVELS, rows largest first: Ocarina of Time's eight handheld levels, 810 to 480, and the host's 420 and 360 under them since 1.9.10, opt-in under the game's floor since 1.9.11; the toggle note below names the default floor), or null without
    // two of them or with one that is not a number: then there is no toggle to offer
    static int[] renderLevels(String levels) {
        if (levels == null) return null;
        String[] parts = levels.split(","); int[] out = new int[parts.length];
        for (int i = 0; i < parts.length; i++) {
            try { out[i] = Integer.parseInt(parts[i].trim()); } catch (NumberFormatException x) { return null; }
            if (out[i] <= 0 || i > 0 && out[i] >= out[i - 1]) return null;
        }
        return out.length >= 2 ? out : null;
    }
    // A saved Dynamic choice as the pair that replaced it (1.9.7): {the largest level's rows, the variable resolution on}; null for anything else
    static String[] legacyDynamic(String saved, String levels) {
        int[] lv = "dynamic".equals(saved) ? renderLevels(levels) : null;
        return lv == null ? null : new String[] {Integer.toString(lv[0]), "1"};
    }
    // The floor the toggle note names: the game's own floor where the profile names one (DM_RENDER_GAME_FLOOR, 480 here; under it is
    // opt-in since 1.9.11, loader.c), else the smallest level listed
    static int variableFloor(int[] levels, String gameFloor) {
        int floor = levels[levels.length - 1];
        try { floor = Math.max(floor, Integer.parseInt(gameFloor.trim())); } catch (RuntimeException e) { /* no game floor named */ }
        return floor;
    }
    static Setting variableSetting(int[] levels, String gameFloor) {
        int floor = variableFloor(levels, gameFloor);
        Setting s = new Setting("DM_RENDER_FALLBACK", "toggle", "Game", t("Variable resolution", "가변 해상도"),
            t("The 3D resolution above is a ceiling: under sustained load the scene steps down towards " + floor
                + "p to hold the frame rate, and back up when it fits. Also in the side menu.",
              "위 3D 해상도가 상한이 됩니다. 부하가 계속 높으면 목표 프레임에 맞춰 최소 " + floor
                + "p까지 낮추고, 여유가 생기면 다시 올립니다. 사이드 메뉴에서도 바꿀 수 있습니다."));
        s.def = "1";
        return s;
    }
    static String rowsOfScale(String[][] sz, String scale) {   // the rows of the listed size whose scale is nearest (a choice kept as a DM_RENDER_SCALE); the default's for no number
        float x; try { x = Float.parseFloat(scale); } catch (NumberFormatException e) { return sz[3][0]; }
        int best = -1; float bd = Float.MAX_VALUE;
        for (int i = 0; i < sz[2].length; i++) { float d; try { d = Math.abs(Float.parseFloat(sz[2][i]) - x); } catch (NumberFormatException e) { continue; } if (d < bd) { bd = d; best = i; } }   // (a choice that is not a number has no scale)
        return best >= 0 ? sz[0][best] : sz[3][0];
    }
    // The largest scale a build's render-scale stub takes: the number of "# RENDER_SCALE<tab>n" in its main's fixups table (1: it only lowers the size); 0 without the line
    static int renderScaleMax(byte[] fixups) {
        return fixups == null ? 0 : scaleFromText(new String(fixups, StandardCharsets.UTF_8));
    }
    static int scaleFromText(String table) {
        // This table can contain thousands of offsets. Parse just the matching metadata.
        final String tag = "# RENDER_SCALE\t";
        for (int i = table.indexOf(tag); i >= 0; i = table.indexOf(tag, i + tag.length())) {
            int start = table.lastIndexOf('\n', i) + 1;
            if (!table.substring(start, i).trim().isEmpty()) continue;
            int end = table.indexOf('\n', i);
            String number = table.substring(i + tag.length(), end < 0 ? table.length() : end).trim();
            if (number.indexOf('\t') >= 0) continue;
            try { return Integer.decode(number); } catch (NumberFormatException e) { return 0; }
        }
        return 0;
    }
    static byte[] titles(byte[] nacp) {   // the title area: newer SDKs compress it (a u16 size + raw deflate, 32 languages x 0x300: nacp.py name)
        if (nacp != null && nacp.length > 2) try {
            java.util.zip.Inflater z = new java.util.zip.Inflater(true); z.setInput(nacp, 2, Math.min((nacp[0] & 0xFF) | (nacp[1] & 0xFF) << 8, nacp.length - 2));
            byte[] t = new byte[0x6000]; int n = 0; while (n < t.length && !z.finished()) { int k = z.inflate(t, n, t.length - n); if (k == 0 && (z.needsInput() || z.needsDictionary())) break; n += k; }
            z.end(); if (n == 0x6000) return t;
        } catch (java.util.zip.DataFormatException e) { }   // not compressed
        return nacp;
    }
    static String title(byte[] nacp, String fallback) {   // the first language entry with a name (0x300 bytes each: name 0x200, publisher 0x100)
        byte[] t = titles(nacp);
        if (t != null) for (int i = 0; i < 16 && (i + 1) * 0x300 <= t.length; i++) {
            int o = i * 0x300, e = o; while (e < o + 0x200 && t[e] != 0) e++;
            if (e > o) return new String(t, o, e - o, StandardCharsets.UTF_8);
        }
        return fallback;
    }
    static String displayVersion(byte[] nacp) {   // DisplayVersion, 16 bytes at 0x3060 (nacp.py version)
        if (nacp == null || nacp.length < 0x3070) return null;
        int e = 0x3060; while (e < 0x3070 && nacp[e] != 0) e++;
        return e > 0x3060 ? new String(nacp, 0x3060, e - 0x3060, StandardCharsets.UTF_8) : null;
    }
    // game.json's name (build_android_from_nsp.py: the control data's, else the game profile's), for a game without control.nacp: a Switch 2 .nup may carry none, and its
    // card showed the title ID alone (a fresh pack of Ocarina of Time, 2026-12-15); fallback when it has none either
    static String packedName(File d, String fallback) {
        try { String n = new org.json.JSONObject(new String(readAll(new File(d, "game.json")), StandardCharsets.UTF_8)).optString("name", ""); return n.isEmpty() ? fallback : n; }
        catch (Exception e) { return fallback; }
    }
    // game.json's size of the RomFS, whose image is in another folder (build_android_from_nsp.py --romfs-dir), or of the .nup the game's files are read from
    // (nup_bytes: the phone's own Prepare, LauncherPrepare): 0 when it can't be read
    static long romfsBytes(File d) {
        try { org.json.JSONObject j = new org.json.JSONObject(new String(readAll(new File(d, "game.json")), StandardCharsets.UTF_8)); return j.optLong("romfs_bytes", 0) > 0 ? j.optLong("romfs_bytes") : j.optLong("nup_bytes", 0); }
        catch (Exception e) { return 0; }
    }
    static byte[] readAll(File f) {
        try (FileInputStream in = new FileInputStream(f)) { byte[] b = new byte[(int) f.length()]; int n = 0; while (n < b.length) { int k = in.read(b, n, b.length - n); if (k < 0) break; n += k; } return b; }
        catch (IOException e) { return null; }
    }
    static Map<String, String> readKeys(File f) { return keys(readAll(f)); }
    static Map<String, String> keys(byte[] b) {   // KEY=VALUE per line, # comments (as front_android.c env_file)
        Map<String, String> m = new LinkedHashMap<>(); if (b == null) return m;
        for (String line : new String(b, StandardCharsets.UTF_8).split("\r?\n")) { int eq = line.indexOf('='); if (line.startsWith("#") || eq <= 0) continue; m.put(line.substring(0, eq), line.substring(eq + 1)); }
        return m;
    }
    // The game profile's Android switches this app's host was built with (front_android.c g_android_profile; build_apk.py profile_text packs them as
    // assets/profile/<title ID>.txt), which the host takes over the game folder's defaults.txt (env_profile): that file is the packing script's copy from the day the
    // game's files were pushed, and an app updated since lists what that day's profile did. The 3D sizes trimmed on 2026-12-14 reached the in-game menu but not this
    // screen. Empty for a host packed before the marker, or without the asset
    Map<String, String> profileKeys(String id) {
        try (java.io.InputStream in = getAssets().open("profile/" + id.toUpperCase(Locale.ROOT) + ".txt")) {
            java.io.ByteArrayOutputStream o = new java.io.ByteArrayOutputStream(); byte[] buf = new byte[4096]; for (int k; (k = in.read(buf)) > 0; ) o.write(buf, 0, k); return keys(o.toByteArray());
        } catch (IOException e) { return new LinkedHashMap<>(); }
    }
}
