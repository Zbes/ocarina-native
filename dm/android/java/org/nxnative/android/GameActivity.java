package org.nxnative.android;

import android.app.NativeActivity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.View;
import java.util.Locale;

// The game's activity: android.app.NativeActivity (the manifest's android.app.lib_name loads nxloader) that also takes the
// system bars off the screen. Theme.NoTitleBar.Fullscreen hides the status bar only, so on a phone with three-button navigation
// (or the gesture bar) Menu, Home and Back sat over the game's own picture and touch controls. Immersive-sticky hides both; the
// bars come back for a swipe from the edge and slide away again, and the touch controls' insets (Gamepad.onApplyWindowInsets)
// then see the whole screen.
public class GameActivity extends NativeActivity {
    private final float[] prepButton = new float[4];
    // front_android.c prep_draw. The Canvas belongs to the native looper.
    public float[] drawPreparation(android.graphics.Canvas canvas, int done, int total,
                                   int seconds, int minutes, boolean custom) {
        ConsoleArt.preparation(canvas, UiLang.ko(), done, total, seconds, minutes, custom, prepButton);
        return prepButton;
    }

    @Override protected void onCreate(Bundle b) {
        UiLang.init(this);
        base();   // before super.onCreate loads the host, which reads its environment as it starts
        super.onCreate(b);
        // A test run's start over adb (Launcher onLock: --ez show_when_locked true): over the lock screen, the screen turned and kept on
        if (getIntent() != null && getIntent().getBooleanExtra("show_when_locked", false)) {
            setShowWhenLocked(true); setTurnScreenOn(true); getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        }
        immersive();
    }
    @Override protected void onResume() {
        super.onResume();
        UiLang.init(this);
        GameKeepAlive.start(this);   // from the foreground only (Android 12 and later refuse it from the background)
        LiveSettings.resumed(this, getIntent() != null ? getIntent().getStringExtra("game") : null);   // the launcher's changes since, where the game takes them as it runs
        Gamepad.foreground(this, true);
        clock.post(sample);
    }
    @Override protected void onPause() {
        clock.removeCallbacks(sample);
        Gamepad.foreground(this, false);
        if (lastTime != 0) {
            Gamepad.nativeLog("[perf] paused");
            lastTime = 0;
        }
        super.onPause();  // APP_CMD_PAUSE holds the host and flushes pending work.
    }
    @Override protected void onActivityResult(int request, int result, Intent data) {
        if (!GameLogs.result(this, request, result, data)) super.onActivityResult(request, result, data);
    }

    // The host registers Gamepad's natives at its first window. Poll its counters
    // only while foregrounded, including when the on-screen HUD is hidden. The NPU
    // counter is consumed on read, so leave it to the HUD and use the host's [npu] log.
    // Android's game mode can differ from the tablet vendor's own profile.
    // Read only alongside the five-second foreground sample. No device settings
    // are written, and absent or restricted services yield -1.
    private void logDeviceState() {
        int mode = -1, thermal = -1, saver = -1;
        if (android.os.Build.VERSION.SDK_INT >= 31) {
            try {
                android.app.GameManager manager = getSystemService(android.app.GameManager.class);
                if (manager != null) mode = manager.getGameMode();
            } catch (RuntimeException ignored) {}
        }
        try {
            android.os.PowerManager power = getSystemService(android.os.PowerManager.class);
            if (power != null) {
                saver = power.isPowerSaveMode() ? 1 : 0;
                if (android.os.Build.VERSION.SDK_INT >= 29) thermal = power.getCurrentThermalStatus();
            }
        } catch (RuntimeException ignored) {}
        Gamepad.nativeLog("[perf] android_game_mode=" + mode + " thermal_status=" + thermal + " power_save=" + saver);
    }

    private static String envOr(String name) {
        String v = Gamepad.nativeEnv(name);
        return v != null && !v.isEmpty() ? v : "-";
    }

    private final Handler clock = new Handler(Looper.getMainLooper());
    private long lastTime, lastFrame, lastOutput = -1;
    private final int[] dimensions = new int[4];
    private final Runnable sample = new Runnable() {
        @Override public void run() {
            if (Gamepad.view == null) { clock.postDelayed(this, 1000); return; }
            long now = SystemClock.elapsedRealtime(), frames = Gamepad.nativeFrames(), output = Gamepad.nativeSubmissions();
            if (lastTime != 0 && now > lastTime && frames >= lastFrame) {
                Gamepad.nativeUpscalerInfo(dimensions);
                float gpu = frames > lastFrame ? Gamepad.nativeGpuMs() : -1f;
                float shown = org.nxnative.android.hud.FrameStats.rate(lastOutput, output, now - lastTime);
                // Only read live settings once the game has started. A read
                // never applies a preference or consumes an NPU HUD sample.
                if (frames > 0) {
                    logDeviceState();
                    long prewarm = Gamepad.nativePrewarm();
                    // The settings a frame-time reading is judged by, beside the cap: the shadow tier and
                    // Prioritize 30 as the host's environment has them (nativeEnv), the live fast-cores
                    // and GPU clock floor switches, the 3D ceiling and the variable-resolution toggle from the menu's
                    // own reads. "-" / -1 where a value is not known, never a guessed default.
                    Gamepad.nativeLog("[perf] fps_cap=" + Gamepad.nativeFrameRate(-1)
                        + " upscaler_id=" + Gamepad.nativeUpscaler(-1)
                        + " gsr_tenths=" + Gamepad.nativeLive(GameMenu.LV_GSR_SHARP, -1)
                        + " npu_setting=" + Gamepad.nativeLive(GameMenu.LV_NPU, -1)
                        + " shadow_tier=" + envOr("DM_SHADOW_TIER")
                        + " fg_adaptive=" + envOr("DM_VK_FG_ADAPTIVE")
                        + " fast_cores=" + Gamepad.nativeLive(GameMenu.LV_FAST_CORES, -1)
                        + " gpu_floor=" + Gamepad.nativeLive(GameMenu.LV_GPU_FLOOR, -1)
                        + " render_rows=" + Gamepad.nativeLive(GameMenu.LV_ROWS, -1)
                        + " render_fallback=" + Gamepad.nativeLive(GameMenu.LV_FALLBACK, -1)
                        + " fg_enabled=" + (Gamepad.outputCount() >= 0 ? 1 : 0)
                        + " warm_done=" + (prewarm < 0 ? prewarm : prewarm >>> 32)
                        + " warm_total=" + (prewarm < 0 ? 0 : prewarm & 0xffffffffL));
                }
                Gamepad.nativeLog(String.format(Locale.ROOT,
                    "[perf] window_ms=%d source_fps=%.2f present_fps=%.2f gpu_ms=%.2f refresh_hz=%.2f input=%dx%d output=%dx%d",
                    now - lastTime, (frames - lastFrame) * 1000.0 / (now - lastTime), shown, gpu,
                    Gamepad.nativeRefreshHz(), dimensions[0], dimensions[1], dimensions[2], dimensions[3]));
            } else {
                Gamepad.nativeLog("[perf] foreground");
            }
            lastFrame = frames;
            lastOutput = output;
            lastTime = now;
            clock.postDelayed(this, 5000);
        }
    };

    @Override public void onWindowFocusChanged(boolean has) {
        super.onWindowFocusChanged(has);
        if (has) immersive();   // the bars return when the app loses focus (the keyboard, a dialog); take them back on return
    }
    // A game the phone prepared from the player's .nup (LauncherPrepare, PackService) reads its files from that .nup in place: RomFS.nup.img in its folder is the
    // index (dm/host/romfs_image.h, DMROMFS2), and the .nup is DM_ROMFS_BASE, a descriptor of the file the player picked (the app holds a persistable grant to it;
    // Android gives no path). Open for the process's life, as the host keeps it; the host refuses another file than the one the index was made from
    void base() {
        String id = getIntent() != null ? getIntent().getStringExtra("game") : null;
        if (id == null || getIntent().getBooleanExtra("selftest", false) || !new java.io.File(PackService.gameDir(this, id), "RomFS.nup.img").isFile()) return;
        String u = PackService.readText(PackService.uriFile(this));
        try {
            android.os.ParcelFileDescriptor p = u == null ? null : getContentResolver().openFileDescriptor(android.net.Uri.parse(u), "r");
            if (p == null) { android.util.Log.w(Launcher.TAG, "game: no .nup to read the game from (pick it again in the launcher)"); return; }
            long len = p.getStatSize(); int fd = p.detachFd();
            android.system.Os.setenv("DM_ROMFS_BASE", "fd:" + fd + ":0:" + len, true);
        } catch (Exception e) { android.util.Log.w(Launcher.TAG, "game: the .nup can't be opened: " + e); }
    }
    void immersive() {
        int f = View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
              | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION;
        getWindow().getDecorView().setSystemUiVisibility(f);
    }
}
