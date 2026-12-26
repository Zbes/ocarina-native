package org.nxnative.android;

import android.content.Context;
import android.util.AtomicFile;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.Locale;

/** The UI language belongs to the app, independent of the language the game reads.
 * Launcher writes it, the separate game process reloads it when coming to the front. */
final class UiLang {
    private static volatile int mode;
    private static volatile boolean korean = "ko".equals(Locale.getDefault().getLanguage());

    private UiLang() {}

    static void init(Context context) {
        int saved = 0;
        File file = new File(context.getFilesDir(), "ui-language");
        if (file.isFile()) {
            try {
                byte[] bytes = new AtomicFile(file).readFully();
                if (bytes.length == 1 && bytes[0] >= 0 && bytes[0] <= 2) saved = bytes[0];
            } catch (IOException e) {
                Log.w(Launcher.TAG, "[RED] Could not load UI language", e);
            }
        }
        mode = saved;
        korean = saved == 1 || saved == 0 && "ko".equals(
            context.getResources().getConfiguration().getLocales().get(0).getLanguage());
    }

    static int mode() { return mode; }
    static boolean ko() { return korean; }
    static String t(String en, String ko) { return korean ? ko : en; }

    static boolean set(Context context, int next) {
        if (next < 0 || next > 2) return false;
        AtomicFile dest = new AtomicFile(new File(context.getFilesDir(), "ui-language"));
        FileOutputStream out = null;
        try {
            out = dest.startWrite();
            out.write(next);
            dest.finishWrite(out);
        } catch (IOException e) {
            if (out != null) dest.failWrite(out);
            Log.w(Launcher.TAG, "[RED] Could not save UI language", e);
            return false;
        }
        init(context);
        return mode == next;
    }
}
