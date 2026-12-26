// The Save rows of a game's settings screen (Launcher.java): Export save writes the game's save as a ZIP, Import save takes one from a ZIP or a folder, Earlier
// saves puts back a save kept before an import or by Back up saves. Through Android's file picker (the Storage Access Framework), so the player picks where a save
// goes or comes from (Downloads, a cloud drive, an SD card) and the app needs no storage permission. Saves.java finds the save and swaps it in; this file is the
// screens and the copying to and from the picker.
//   Import: a ZIP is copied to the cache first (ZipFile reads its central directory, which a stream can't), a folder walked through DocumentsContract; either is
//   staged in internal files/import-staging/, Saves.find looks for saves there, the player picks one when there are several and confirms what it is. The game's
//   save is then copied to <external files>/backups/<time>-<title ID>/ (a backup as Back up saves writes one, so the desktop app's backup copies it too) and the new
//   one swapped in. Never while the game runs: its host would commit its own save over the new one, so the player is asked to close it first.
package org.nxnative.android;

import android.app.AlertDialog;
import android.content.ContentResolver;
import android.content.DialogInterface;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.provider.OpenableColumns;
import android.system.Os;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.text.DateFormat;
import java.text.ParseException;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import static org.nxnative.android.UiLang.t;

final class LauncherSaves {
    static final int EXPORT = 21, IMPORT_FILE = 22, IMPORT_FOLDER = 23;
    static final int DIALOG = android.R.style.Theme_DeviceDefault_Dialog_Alert;
    static final String PREF = "save_for";   // the game a picker was opened for: the launcher may be recreated while the picker is up
    // the user namespace alone (the host's guest names, plat_android.c xname): a file's security.selinux names this app's own categories, which an import from
    // another phone or app must not carry
    static final Saves.Xattrs XA = new Saves.Xattrs() {
        public void read(File f, String rel, StringBuilder tsv) {
            try { for (String n : Os.listxattr(f.getPath())) if (n.startsWith("user.")) tsv.append(rel).append('\t').append(n).append('\t').append(Launcher.hex(Os.getxattr(f.getPath(), n))).append('\n'); }
            catch (Exception e) { /* a file system without xattrs */ }
        }
        public void apply(File root, String top, File tsv) { Launcher.applyXattrs(root, top, Launcher.readXattrs(tsv)); }
    };
    final Launcher l; volatile boolean busy; AlertDialog progress;
    File source; boolean computer;   // what the save on show came in (the staging folder, or an import/<title ID> folder), deleted when its dialogs end; whether a computer sent it
    LauncherSaves(Launcher l) { this.l = l; }

    File saves() { return new File(l.internal, "saves"); }
    File backups() { return new File(l.ext, "backups"); }
    File staging() { return new File(l.internal, "import-staging"); }
    ContentResolver cr() { return l.getContentResolver(); }
    boolean hasSave(String id) { return Saves.hasFiles(new File(saves(), id)) || Saves.hasFiles(new File(saves(), id + "_device")); }

    // ---------------- the rows ----------------
    View rows(final Launcher.Game g) {
        LinearLayout box = new LinearLayout(l); box.setOrientation(LinearLayout.VERTICAL);
        TextView h = l.caps(t("Save", "저장 데이터")); h.setPadding(0, l.px(18), 0, l.px(6)); box.addView(h);
        box.addView(row(t("Export save", "저장 데이터 내보내기"), t("A zip of the save, to keep, or to take to another phone or an emulator.", "다른 기기나 에뮬레이터로 옮길 수 있는 ZIP 파일을 만듭니다."), t("Export…", "내보내기"), new Runnable() { public void run() { export(g); } }));
        box.addView(row(t("Import save", "저장 데이터 가져오기"), t("From a zip or a folder: this app's export, Ryujinx's or a yuzu-family emulator's save folder, JKSV, EdiZon, Checkpoint, or a PC "
            + "port's. The save here is kept first.",
                "현재 데이터를 먼저 백업한 뒤 ZIP 파일이나 폴더에서 가져옵니다. 이 앱과 Ryujinx, yuzu 계열, JKSV, EdiZon, Checkpoint, PC 포트 형식을 지원합니다."), t("Import…", "가져오기"), new Runnable() { public void run() { importAsk(g); } }));
        box.addView(row(t("Earlier saves", "이전 백업"), t("The saves kept before an import, and Back up saves' copies.", "가져오기 전에 보관한 데이터나 직접 만든 백업을 복원합니다."), t("Restore…", "복원"), new Runnable() { public void run() { restoreAsk(g); } }));
        // the games list's Back up saves, here since the app opens on the game's screen (Launcher.showGames)
        box.addView(row(t("Back up saves", "저장 데이터 백업"), t("A copy of the save on this phone, kept under Earlier saves.", "현재 데이터를 이 기기에 보관합니다. ‘이전 백업’에서 다시 불러올 수 있습니다."), t("Back up", "백업"), new Runnable() { public void run() {
            String w = l.backup(); l.toast(w != null ? t("Saves backed up to ", "백업을 저장했습니다.\n") + w : t("Nothing to back up", "백업할 저장 데이터가 없습니다.")); } }));
        return box;
    }
    View row(String label, String note, String button, final Runnable go) {
        LinearLayout r = new LinearLayout(l); r.setGravity(Gravity.CENTER_VERTICAL); r.setMinimumHeight(l.px(48)); r.setPadding(0, l.px(6), 0, l.px(6));
        LinearLayout words = new LinearLayout(l); words.setOrientation(LinearLayout.VERTICAL);
        words.addView(l.text(label, 14, Launcher.TEXT, 400));
        TextView t = l.text(note, 11, Launcher.TEXT2, 400); t.setPadding(0, l.px(2), l.px(12), 0); t.setLineSpacing(0, 1.2f); words.addView(t);
        r.addView(words, new LinearLayout.LayoutParams(0, -2, 1));
        TextView b = l.pill(button, Launcher.LIFT, Launcher.TEXT);
        b.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { if (!busy) go.run(); } });
        r.addView(b, new LinearLayout.LayoutParams(-2, l.px(36)));
        return r;
    }

    // The game closed first when it is running, after asking, then go: its host commits its save at its own times and would put it back over the new one
    void whenClosed(final Launcher.Game g, String doing, final Runnable go) {
        String running = l.runningGame();
        if (running == null || !running.equalsIgnoreCase(g.id)) { go.run(); return; }
        new AlertDialog.Builder(l, DIALOG).setTitle(g.name + t(" is running", " 실행 중"))
            .setMessage(t("Close it to " + doing + "? Progress it has not saved is lost.", doing + " 위해 게임을 종료할까요? 저장하지 않은 진행 상황은 사라집니다."))
            .setPositiveButton(t("Close it", "게임 종료"), new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) { l.endGame(); l.ui.postDelayed(go, 600); } })
            .setNegativeButton(t("Cancel", "취소"), null).show();
    }
    void pick(Launcher.Game g, Intent i, int req) {
        l.app.edit().putString(PREF, g.id).apply();
        try { l.startActivityForResult(i, req); }
        catch (android.content.ActivityNotFoundException e) { info(t("No file picker", "파일 선택기 없음"), t("This phone has no app that picks files: " + e.getMessage(), "파일을 선택할 수 있는 앱이 없습니다. 기기의 파일 앱을 확인하세요.")); }
    }

    // ---------------- export ----------------
    void export(final Launcher.Game g) {
        if (!hasSave(g.id)) { info(t("No save yet", "저장 데이터 없음"), g.name + t(" has no save on this phone yet: play it until it saves, then export it.", " 저장 데이터가 없습니다. 게임에서 먼저 저장한 뒤 다시 시도하세요.")); return; }
        whenClosed(g, t("export its save", "저장 데이터를 내보내기"), new Runnable() { public void run() {
            Intent i = new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("application/zip")
                .putExtra(Intent.EXTRA_TITLE, fileName(g.name) + t(" save ", " 저장 데이터 ") + new SimpleDateFormat("yyyy-MM-dd HHmm", Locale.ROOT).format(new Date()) + ".zip");
            pick(g, i, EXPORT);
        } });
    }
    void exportTo(final Launcher.Game g, final Uri uri) {
        working(t("Exporting " + g.name + "'s save…", g.name + " 저장 데이터 내보내는 중…"), new Runnable() { public void run() {
            String readme = UiLang.ko()
                ? "Ocarina Native 저장 데이터 · " + g.name + " (" + g.id + ")" + (g.version != null ? " · 버전 " + g.version : "") + " · " + now() + "\n\n"
                + "saves/" + g.id + "/에 게임 저장 데이터가 있습니다. 기기별 데이터가 있으면 saves/" + g.id + "_device/에 보관합니다.\n"
                + "Ocarina Native에서는 ‘저장 데이터 가져오기’에서 이 ZIP 파일을 그대로 선택하세요. "
                + "에뮬레이터에서는 saves/" + g.id + "/ 안의 파일을 해당 게임의 저장 폴더로 복사하세요.\n"
                + "xattrs.tsv에는 앱에서 복원하는 파일 확장 속성이 담겨 있습니다.\n"
                : "Ocarina Native save export: " + g.name + " (" + g.id + ")" + (g.version != null ? ", version " + g.version : "") + ", " + now() + ".\n\n"
                + "saves/" + g.id + "/ holds the save as the game sees it, and saves/" + g.id + "_device/ its device save, for a game that has both. Ocarina Native imports this zip "
                + "as it is (the game's screen > Import save). For an emulator, copy the files inside saves/" + g.id + "/ into its save folder for this game.\n"
                + "xattrs.tsv: the files' extended attributes, which Ocarina Native puts back.\n";
            try (OutputStream o = cr().openOutputStream(uri, "w")) {
                if (o == null) throw new IOException("the place picked can't be written");
                int n = Saves.export(l.internal, g.id, o, readme, XA);
                Log.i(Launcher.TAG, "save of " + g.id + " exported: " + n + " files to " + uri);
                done(t("Save exported", "내보내기 완료"), String.format(Locale.ROOT, t("%s's save (%d files) is in %s.", "%s 저장 데이터의 파일 %d개를 내보냈습니다.\n%s"), g.name, n, name(uri)));
            } catch (Exception e) {
                Log.w(Launcher.TAG, "export: " + e);
                try { DocumentsContract.deleteDocument(cr(), uri); } catch (Exception gone) { /* the provider keeps it, or it is gone */ }
                done(t("Export failed", "내보내기 실패"), t("The save couldn't be written: " + e.getMessage(), "선택한 위치에 파일을 쓸 수 없습니다. 쓰기 권한과 남은 공간을 확인하세요."));
            }
        } });
    }

    // ---------------- import ----------------
    void importAsk(final Launcher.Game g) {
        whenClosed(g, t("import a save", "저장 데이터를 가져오기"), new Runnable() { public void run() {
            new AlertDialog.Builder(l, DIALOG).setTitle(t("Import a save for " + g.name, g.name + " 저장 데이터 가져오기"))
                .setItems(new String[] {t("From a zip file", "ZIP 파일에서 가져오기"), t("From a folder", "폴더에서 가져오기")}, new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) {
                    if (w == 0) pick(g, new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), IMPORT_FILE);
                    else pick(g, new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), IMPORT_FOLDER);
                } }).setNegativeButton(t("Cancel", "취소"), null).show();
        } });
    }
    void staged(final Launcher.Game g, final Uri uri, final boolean folder) {
        working(t("Reading what you picked…", "선택한 데이터 읽는 중…"), new Runnable() { public void run() {
            File st = staging(); Saves.deleteTree(st); st.mkdirs(); String why;
            long limit = Math.min(8L << 30, l.internal.getUsableSpace() / 3);   // the copy here, the copy beside the save, and room left
            try { why = folder ? stageFolder(uri, st, limit) : stageFile(uri, st, limit); }
            catch (Exception e) {
                Log.w(Launcher.TAG, "import: " + e);
                String detail = String.valueOf(e.getMessage());
                if (detail.startsWith("too big")) why = t("It's bigger than this phone has room for.", "저장 공간이 부족합니다. 공간을 확보한 뒤 다시 시도하세요.");
                else if (detail.startsWith("a file outside the folder")) why = t("The archive contains an invalid path.", "압축 파일에 허용되지 않는 경로가 포함되어 있습니다.");
                else why = t("It can't be read: " + detail, "선택한 데이터를 읽을 수 없습니다. 파일 상태와 읽기 권한을 확인하세요.");
            }
            if (why != null) { Saves.deleteTree(st); done(t("Nothing imported", "가져오지 못했습니다"), why); return; }
            final List<Saves.Found> fs = Saves.find(st, g.id, Saves.names(new File(saves(), g.id)), Saves.names(new File(saves(), g.id + "_device")));
            then(new Runnable() { public void run() { source = staging(); computer = false; choose(g, fs); } });
        } });
    }
    String stageFile(Uri uri, File st, long limit) throws IOException {
        File zip = new File(l.getCacheDir(), "import.zip"); String name = name(uri);
        try {
            try (InputStream in = cr().openInputStream(uri)) { if (in == null) throw new IOException("the file can't be opened"); copy(in, zip, limit); }
            String kind = Saves.kind(Saves.head(zip, 8));
            if (kind == null) return name + t(" isn't a zip. Pick a zip of the save, or the folder that holds its files (From a folder).", " 파일은 ZIP 형식이 아닙니다. 저장 데이터가 든 ZIP 파일을 선택하거나 ‘폴더에서 가져오기’를 이용하세요.");
            if (!kind.equals("zip")) return t(kind + " archives can't be opened on a phone: unpack " + name + " first (with a file manager app, or on a computer), then import its folder.", kind + " 형식은 바로 열 수 없습니다. 파일 앱이나 컴퓨터에서 " + name + "의 압축을 풀고 ‘폴더에서 가져오기’를 선택하세요.");
            try { Saves.unzip(zip, st, limit); }
            catch (IOException e) {
                String m = String.valueOf(e.getMessage());
                if (m.startsWith("method ")) return t(name + " is packed with a compression Android can't unpack (" + (m.equals("method 9") ? "Deflate64, which Windows uses for big zips" : m)
                    + "): unpack it with a file manager app or on a computer, then import its folder.",
                    name + " 파일의 압축 방식" + (m.startsWith("method 9 ") || m.equals("method 9") ? "(Deflate64)" : "") + "을 지원하지 않습니다. 압축을 풀고 ‘폴더에서 가져오기’를 선택하세요.");
                throw e;
            }
            return null;
        } finally { zip.delete(); }
    }
    // The folder picked → st/<its name>/, so that its name (a title ID, a Ryujinx save ID, a dated backup) is there for Saves.find
    String stageFolder(Uri tree, File st, long limit) throws IOException {
        String id = DocumentsContract.getTreeDocumentId(tree);
        String name = name(DocumentsContract.buildDocumentUriUsingTree(tree, id));
        if (name == null || name.isEmpty() || name.contains("/") || name.startsWith(".")) name = "picked";
        long[] left = {limit}; int[] n = {0};
        walk(tree, id, new File(st, name), left, n, 0);
        return n[0] == 0 ? t("The folder " + name + " holds no files.", name + " 폴더에 파일이 없습니다.") : null;
    }
    void walk(Uri tree, String id, File dst, long[] left, int[] n, int depth) throws IOException {
        if (depth > 16) return;
        if (!dst.isDirectory() && !dst.mkdirs()) throw new IOException("can't make " + dst);
        String[] cols = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE, Document.COLUMN_LAST_MODIFIED};
        try (Cursor c = cr().query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, id), cols, null, null, null)) {
            if (c == null) throw new IOException("the folder can't be listed");
            while (c.moveToNext()) {
                String kid = c.getString(0), name = c.getString(1), mime = c.getString(2);
                if (name == null || name.isEmpty() || name.equals(".") || name.equals("..") || name.contains("/") || Saves.junk(name)) continue;
                File out = new File(dst, name);
                if (Document.MIME_TYPE_DIR.equals(mime)) { walk(tree, kid, out, left, n, depth + 1); continue; }
                try (InputStream in = cr().openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, kid))) {
                    if (in == null) throw new IOException(name + " can't be opened");
                    left[0] -= copy(in, out, left[0]);
                }
                if (!c.isNull(3) && c.getLong(3) > 0) out.setLastModified(c.getLong(3));   // the save's own times, for the player to tell saves apart
                if (++n[0] % 50 == 0) say(String.format(Locale.ROOT, t("Reading what you picked… %d files", "선택한 데이터 읽는 중… 파일 %d개"), n[0]));
            }
        }
    }

    void choose(final Launcher.Game g, final List<Saves.Found> fs) {
        if (fs.isEmpty()) {
            cleanup();
            info(t("No save found", "저장 데이터를 찾지 못했습니다"), t("Nothing in " + (computer ? "what your computer sent" : "what you picked") + " looks like a save. Pick the folder that holds the save's files, or a zip of it: for an emulator, the folder its "
                + "\"Open save data location\" opens, or the one above it.",
                (computer ? "컴퓨터에서 보낸 데이터" : "선택한 항목") + "에 저장 데이터가 없습니다. "
                + "저장 파일이 든 폴더나 해당 폴더의 ZIP 파일을 선택하세요. 에뮬레이터에서는 ‘저장 데이터 위치 열기’로 표시되는 폴더나 그 상위 폴더를 선택하세요."));
            return;
        }
        if (fs.size() == 1) { confirm(g, fs.get(0)); return; }
        String[] items = new String[fs.size()];
        for (int i = 0; i < items.length; i++) items[i] = what(fs.get(i)) + "\n" + size(fs.get(i));
        new AlertDialog.Builder(l, DIALOG).setTitle(computer ? t("Which save from your computer, for " + g.name + "?", g.name + "에 가져올 컴퓨터 저장 데이터 선택") : t("Which save?", "가져올 저장 데이터 선택"))
            .setItems(items, new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) { confirm(g, fs.get(w)); } })
            .setNegativeButton(t("Cancel", "취소"), new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) { cleanup(); } })
            .setCancelable(false).show();
    }
    void confirm(final Launcher.Game g, final Saves.Found f) {
        boolean other = f.titleId != null && !f.titleId.equalsIgnoreCase(g.id);
        StringBuilder m = new StringBuilder(what(f)).append('\n').append(size(f)).append(t("\nIt holds: ", "\n포함된 파일 · ")).append(files(f.main(), 6)).append('\n');
        if (other) m.append(t("\nThis is the save of another game: ", "\n다른 게임의 저장 데이터입니다. ")).append(l.nameOf(f.titleId)).append(" (").append(f.titleId).append(t("). It won't load in ", ").\n")).append(g.name).append(t(" unless that is the same game from another region.\n", "의 다른 지역판이 아니라면 이 데이터를 불러올 수 없습니다.\n"));
        else if (f.titleId == null && !f.matched) m.append(t("\nThese files don't say which game they're from: check that they're ", "\n저장 데이터에 게임 정보가 없습니다. ")).append(g.name).append(t("'s.\n", "의 저장 데이터가 맞는지 확인하세요.\n"));
        if (f.matched) m.append(t("\nTheir names match ", "\n이 기기에 있는 ")).append(g.name).append(t("'s save on this phone.\n", " 저장 파일과 이름이 일치합니다.\n"));
        else if (f.unmatched) m.append(t("\nThey share no names with ", "\n이 기기에 있는 ")).append(g.name).append(t("'s save on this phone, which holds ", " 저장 파일과 이름이 하나도 일치하지 않습니다. 현재 파일 · ")).append(files(new File(saves(), g.id), 4)).append(".\n");
        if (g.version != null) m.append(t("\nThe game here is version ", "\n현재 게임 버전은 ")).append(g.version).append(t(": a save from a later update may not load.\n", "입니다. 더 높은 버전에서 만든 저장 데이터는 불러오지 못할 수 있습니다.\n"));
        m.append('\n').append(hasSave(g.id) ? t("The save " + g.name + " has now is kept first: Earlier saves > Restore puts it back.", "현재 " + g.name + " 저장 데이터를 먼저 백업합니다. ‘이전 백업 → 복원’에서 되돌릴 수 있습니다.") : g.name + t(" has no save on this phone yet.", " 저장 데이터가 이 기기에 아직 없습니다."));
        new AlertDialog.Builder(l, DIALOG).setTitle(computer ? t("Import this save from your computer?", "컴퓨터에서 보낸 데이터를 가져올까요?") : t("Import this save?", "이 저장 데이터를 가져올까요?")).setMessage((computer ? t("For " + g.name + ": ", "대상 게임 · " + g.name + "\n") : "") + m)
            .setPositiveButton(other ? t("Import anyway", "그래도 가져오기") : t("Import", "가져오기"), new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) { install(g, f, false); } })
            .setNegativeButton(t("Cancel", "취소"), new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) { cleanup(); } })
            .setCancelable(false).show();
    }

    // The game's save kept, then f swapped in. restoring: f is a kept save (Earlier saves), not the staged import
    void install(final Launcher.Game g, final Saves.Found f, final boolean restoring) {
        final String running = l.runningGame();
        if (running != null && running.equalsIgnoreCase(g.id)) {   // started from the desktop app while the picker was up
            if (!restoring) cleanup();
            info(restoring ? t("Restore failed", "복원 실패") : t("Nothing imported", "가져오기 실패"), g.name + t(" is running: close it, then try again.", " 실행 중입니다. 게임을 종료한 뒤 다시 시도하세요.")); return;
        }
        working(restoring ? t("Putting the save back…", "저장 데이터 복원 중…") : t("Importing the save…", "저장 데이터 가져오는 중…"), new Runnable() { public void run() {
            File keep = new File(backups(), new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).format(new Date()) + "-" + g.id);
            boolean kept;
            try {
                kept = Saves.keep(l.internal, g.id, keep, UiLang.ko()
                    ? "Ocarina Native 저장 데이터 백업 · " + g.name + " (" + g.id + ") · " + (restoring ? "복원 전" : "가져오기 전") + " · " + now()
                    + "\n‘이전 백업 → 복원’에서 되돌릴 수 있습니다. 이 폴더를 기기의 backups/restore/에 복사해도 됩니다.\n"
                    : "Ocarina Native save backup: " + g.name + " (" + g.id + ")'s save before " + (restoring ? "a restore" : "an import") + ", " + now()
                    + ".\nThe game's screen in Ocarina Native > Earlier saves > Restore puts it back; so does copying this folder to backups/restore/ on the phone.\n", XA);
            } catch (IOException e) {
                Saves.deleteTree(keep); if (!restoring) cleanup();
                done(restoring ? t("Restore failed", "복원 실패") : t("Nothing imported", "가져오기 실패"), t("The save " + g.name + " has now couldn't be kept first (" + e.getMessage() + "), so it was left as it is. Free some space and try again.", "백업을 만들 수 없어 " + g.name + "의 기존 저장 데이터를 그대로 두었습니다. 저장 공간을 확보한 뒤 다시 시도하세요."));
                return;
            }
            try {
                Saves.install(l.internal, g.id, f, XA);
                Log.i(Launcher.TAG, "save of " + g.id + (restoring ? " restored from " : " imported from ") + f.format + " " + f.label + " (" + f.files + " files)" + (kept ? "; the one before is in " + keep : ""));
                done(restoring ? t("Save restored", "복원 완료") : t("Save imported", "가져오기 완료"), g.name + t(" starts from it next time: pick Continue, or load it in the game.", " 실행 후 ‘이어하기’ 또는 ‘불러오기’를 선택하세요.") + (kept ? t("\n\nThe save it had is kept: Earlier saves > Restore puts it back.", "\n\n기존 데이터는 ‘이전 백업 → 복원’에서 되돌릴 수 있습니다.") : ""));
            } catch (IOException e) {
                Log.w(Launcher.TAG, "install: " + e);
                done(restoring ? t("Restore failed", "복원 실패") : t("Import failed", "가져오기 실패"), t("The save couldn't be swapped in (" + e.getMessage() + ").", "선택한 저장 데이터를 적용할 수 없습니다.") + (kept ? t(" The one " + g.name + " had is kept: Earlier saves > Restore puts it back.", " 기존 데이터는 ‘이전 백업 → 복원’에서 되돌릴 수 있습니다.") : ""));
            } finally { if (!restoring) cleanup(); }
        } });
    }

    // The save's folder gone once its dialogs end. An import/<title ID> folder the app can't delete (adb made it, and its chmod was cut short) is remembered by its
    // time, so it isn't offered at every start
    void cleanup() {
        File f = source; source = null; if (f == null) return;
        Saves.deleteTree(f);
        if (f.exists() && computer) l.app.edit().putLong(SEEN + f.getName(), f.lastModified()).apply();
    }

    // ---------------- from the computer ----------------
    // A save the desktop app or the command line sent (scripts/build_android_from_nsp.py --import-save / --restore-backup): adb can't write the app's internal storage,
    // so it pushes to <external files>/import/<title ID>/, and the launcher takes it at its start and whenever it comes back to the front, with the same dialogs as an
    // import from the picker. One at a time; a game that is running waits until it isn't
    static final String SEEN = "import_seen_";
    void incoming() {
        if (busy || source != null) return;
        File[] ds = new File(l.ext, "import").listFiles(); if (ds == null) return;
        java.util.Arrays.sort(ds);
        String running = l.runningGame();
        for (File d : ds) {
            if (!d.isDirectory() || !d.getName().matches("(?i)0[1-7][0-9a-f]{14}")) continue;
            if (l.app.getLong(SEEN + d.getName(), -1) == d.lastModified()) continue;
            final String id = d.getName().toUpperCase(Locale.ROOT);
            if (id.equalsIgnoreCase(running)) continue;
            Launcher.Game g = null; for (Launcher.Game x : l.scan()) if (x.id.equals(id)) g = x;
            if (g == null) continue;   // the game isn't on the phone (yet)
            Log.i(Launcher.TAG, "a save for " + id + " came from the computer: " + d);
            source = d; computer = true;
            choose(g, Saves.find(d, id, Saves.names(new File(saves(), id)), Saves.names(new File(saves(), id + "_device"))));
            return;
        }
    }

    // ---------------- earlier saves ----------------
    void restoreAsk(final Launcher.Game g) {
        final List<Saves.Found> ks = Saves.kept(backups(), g.id);
        if (ks.isEmpty()) { info(t("No earlier saves", "이전 백업 없음"), t("No saves of " + g.name + " are kept on this phone. An import keeps the save it replaces, and Back up saves keeps a copy.", g.name + "의 백업이 없습니다. 데이터를 가져오면 기존 데이터가 자동으로 백업됩니다. ‘백업’으로 직접 저장할 수도 있습니다.")); return; }
        whenClosed(g, t("put a save back", "저장 데이터를 복원하기"), new Runnable() { public void run() {
            String[] items = new String[ks.size()];
            for (int i = 0; i < items.length; i++) items[i] = what(ks.get(i)) + "\n" + size(ks.get(i));
            new AlertDialog.Builder(l, DIALOG).setTitle(t("Put back which save?", "복원할 백업 선택"))
                .setItems(items, new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) {
                    final Saves.Found f = ks.get(w);
                    new AlertDialog.Builder(l, DIALOG).setTitle(t("Put this save back?", "이 백업으로 복원할까요?"))
                        .setMessage(what(f) + "\n" + size(f) + t("\nIt holds: ", "\n포함된 파일 · ") + files(f.main(), 6) + "\n\n" + (hasSave(g.id) ? t("The save " + g.name + " has now is kept first.", "현재 " + g.name + " 저장 데이터를 먼저 백업합니다.") : ""))
                        .setPositiveButton(t("Put it back", "복원"), new DialogInterface.OnClickListener() { public void onClick(DialogInterface d2, int w2) { install(g, f, true); } })
                        .setNegativeButton(t("Cancel", "취소"), null).show();
                } }).setNegativeButton(t("Cancel", "취소"), null).show();
        } });
    }

    // ---------------- results from the pickers ----------------
    boolean result(int req, int res, Intent data) {
        if (req != EXPORT && req != IMPORT_FILE && req != IMPORT_FOLDER) return false;
        if (res != android.app.Activity.RESULT_OK || data == null || data.getData() == null) return true;
        Launcher.Game g = null; String id = l.app.getString(PREF, null);
        for (Launcher.Game x : l.scan()) if (x.id.equalsIgnoreCase(id)) g = x;
        if (g == null) { l.toast(t("The game " + id + " is no longer on this phone", "이 기기에서 게임을 찾을 수 없습니다. (" + id + ")")); return true; }
        if (req == EXPORT) exportTo(g, data.getData()); else staged(g, data.getData(), req == IMPORT_FOLDER);
        return true;
    }

    // ---------------- words ----------------
    // Translate only the presentation. Save folder names and the CLI interchange
    // format remain byte-for-byte independent of the language of the launcher.
    static String files(File folder, int limit) {
        String summary = Saves.top(folder, limit);
        return UiLang.ko() ? summary.replaceFirst(" and ([0-9]+) more$", " 외 $1개") : summary;
    }
    static String what(Saves.Found f) {
        String w;
        switch (f.format) {
            case "backup": w = t("An export or backup of this app", "이 앱에서 내보낸 데이터 또는 백업"); break;
            case "yuzu": w = t("A yuzu-family emulator's save (yuzu, Citron, Eden, Sudachi…), ", "yuzu 계열 저장 데이터 (yuzu, Citron, Eden, Sudachi 등) · ") + (UiLang.ko() ? f.label.replaceFirst("^user ([a-fA-F0-9]{32})$", "사용자 $1").replaceFirst("^device save$", "기기 저장 데이터") : f.label); break;
            case "Ryujinx": w = t("A Ryujinx save folder, ", "Ryujinx 저장 폴더 · ") + f.label; break;
            case "JKSV": w = t("A JKSV backup, ", "JKSV 백업 · ") + f.label; break;
            case "EdiZon": w = t("An EdiZon backup, ", "EdiZon 백업 · ") + f.label; break;
            case "Checkpoint": w = t("A Checkpoint backup, ", "Checkpoint 백업 · ") + f.label; break;
            case "kept": w = f.label.matches("\\d{8}-\\d{6}-.+") ? when(f.label) + t(", kept when another save was put in", " · 다른 데이터로 교체하기 전 자동 백업") : f.label.matches("\\d{8}-\\d{6}") ? when(f.label) + t(", from Back up saves", " · 직접 만든 백업") : f.label; break;
            case "title": w = t("A save folder named by its title ID", "타이틀 ID로 구분한 저장 폴더"); break;
            default: w = f.label.isEmpty() ? t("A save, the zip's files", "ZIP 파일에 포함된 저장 데이터") : t("A save folder, ", "저장 폴더 · ") + f.label;
        }
        return f.device != null && f.account == null && !f.format.equals("kept") ? w + t(" (device save)", " (기기 저장 데이터)") : w;
    }
    static String size(Saves.Found f) {
        String amount = f.bytes < (1 << 20) ? (f.bytes + 1023) / 1024 + " KB" : String.format(Locale.ROOT, "%.1f MB", f.bytes / 1048576.0);
        return t(f.files + (f.files == 1 ? " file, " : " files, ") + amount, "파일 " + f.files + "개 · " + amount)
            + (f.newest > 0 ? t(", last changed ", " · 마지막 수정 ") + DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT, UiLang.ko() ? Locale.KOREA : Locale.getDefault()).format(new Date(f.newest)) : "");
    }
    static String when(String folder) {   // a backup folder's name, yyyyMMdd-HHmmss[-<title ID>], as a date
        try { return DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT, UiLang.ko() ? Locale.KOREA : Locale.getDefault()).format(new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).parse(folder.substring(0, Math.min(15, folder.length())))); }
        catch (ParseException e) { return folder; }
    }
    static String now() { return new SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.ROOT).format(new Date()); }
    static String fileName(String s) { return s.replaceAll("[/\\\\:*?\"<>|]", "").trim(); }
    String name(Uri uri) {
        try (Cursor c = cr().query(uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) { if (c != null && c.moveToFirst()) return c.getString(0); }
        catch (Exception e) { /* a provider without names */ }
        return uri.getLastPathSegment();
    }
    // in → f, at most max bytes. → the bytes copied
    static long copy(InputStream in, File f, long max) throws IOException {
        long n = 0; byte[] b = new byte[1 << 16];
        f.getParentFile().mkdirs();
        try (OutputStream o = new FileOutputStream(f)) { for (int k; (k = in.read(b)) > 0; ) { if ((n += k) > max) throw new IOException("too big"); o.write(b, 0, k); } }
        return n;
    }

    // ---------------- the progress dialog ----------------
    void working(String what, final Runnable bg) {
        busy = true;
        progress = new AlertDialog.Builder(l, DIALOG).setMessage(what).setCancelable(false).show();
        new Thread(new Runnable() { public void run() {
            try { bg.run(); }
            catch (RuntimeException e) { Log.w(Launcher.TAG, "saves: " + e); done(t("Something went wrong", "저장 데이터 처리 오류"), t(String.valueOf(e), "파일을 처리하지 못했습니다. 저장 공간과 파일 접근 권한을 확인하세요.")); }   // the dialog never left up
        } }, "saves").start();
    }
    void say(final String s) { l.runOnUiThread(new Runnable() { public void run() { if (progress != null) progress.setMessage(s); } }); }
    void then(final Runnable r) {
        l.runOnUiThread(new Runnable() { public void run() {
            if (progress != null) { try { progress.dismiss(); } catch (Exception gone) { /* the window went with a recreated activity */ } progress = null; }
            busy = false; r.run();
        } });
    }
    void done(final String title, final String msg) { then(new Runnable() { public void run() { info(title, msg); } }); }
    void info(String title, String msg) { new AlertDialog.Builder(l, DIALOG).setTitle(title).setMessage(msg).setPositiveButton(t("OK", "확인"), null).show(); }
}
