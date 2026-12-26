// The Remove game row of a game's settings screen (Launcher.java), and the same from a game the installed app has no host for: deletes the game's files from the phone
// after saying what goes and how much space it frees, and keeps its save. Removal.java finds and deletes the files; this file is the row and the dialogs, with
// LauncherSaves' row, progress dialog and busy flag, so a removal and a save's copy never run at once (nor Play during either). Never while the game runs: its host
// reads those files and writes its pipeline cache back, so the player is asked to close it first, and the game is looked for again just before anything goes.
package org.nxnative.android;

import android.app.AlertDialog;
import android.content.DialogInterface;
import android.util.Log;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.TextView;

final class LauncherRemove {
    final Launcher l;
    LauncherRemove(Launcher l) { this.l = l; }
    LauncherSaves s() { return l.saves; }

    View rows(final Launcher.Game g) {
        LinearLayout box = new LinearLayout(l); box.setOrientation(LinearLayout.VERTICAL);
        TextView h = l.caps(UiLang.t("Remove", "삭제")); h.setPadding(0, l.px(18), 0, l.px(6)); box.addView(h);
        box.addView(s().row(UiLang.t("Remove game", "게임 삭제"), UiLang.t("Deletes the game from this phone to free its space. Its save stays, for when you install it again.", "기기에서 게임을 삭제해 공간을 확보합니다. 저장 데이터는 남아 있어 재설치 후 사용할 수 있습니다."), UiLang.t("Remove…", "삭제…"),
            new Runnable() { public void run() { ask(g); } }));
        return box;
    }

    // The game closed first when it runs (after asking), then its files added up off the UI thread (a game's shaders are tens of thousands of files), then the prompt
    void ask(final Launcher.Game g) {
        if (s().busy) return;
        s().whenClosed(g, UiLang.t("remove it", "게임 삭제"), new Runnable() { public void run() {
            s().working(UiLang.t("Adding up what ", "용량 계산 중 · ") + g.name + UiLang.t(" takes…", "…"), new Runnable() { public void run() {
                final Removal r = new Removal(g.dir, l.internal, g.id);
                s().then(new Runnable() { public void run() { confirm(g, r); } });
            } });
        } });
    }

    void confirm(final Launcher.Game g, final Removal r) {
        final boolean saved = s().hasSave(g.id);
        StringBuilder m = new StringBuilder(g.name).append(UiLang.t("'s code, shaders and game data are deleted from this phone, freeing ", "의 실행 코드와 셰이더, 게임 데이터를 삭제합니다. 확보할 용량은 ")).append(Removal.size(r.bytes())).append('.');
        if (r.romfs != null && r.romfsThere) m.append(UiLang.t(" That includes its game data ", " 게임 데이터 포함 · ")).append(Removal.where(r.romfs)).append('.');
        else if (r.romfs != null) m.append(UiLang.t("\n\nIts game data was copied to ", "\n\n다음 위치의 게임 데이터는 ")).append(r.romfs.getParent()).append(UiLang.t(", which can't be seen now (the SD card taken out?), so it stays there: delete it yourself.", "에 접근할 수 없어 남아 있습니다. 저장장치를 연결하고 직접 삭제하세요."));
        m.append("\n\n").append(saved ? UiLang.t("Its save stays on this phone, and is there again when you install the game again.", "저장 데이터는 이 기기에 남아 있으며 재설치하면 다시 사용할 수 있습니다.") : UiLang.t("It has no save on this phone to keep.", "이 기기에 유지할 저장 데이터가 없습니다."));
        m.append(UiLang.t("\n\nThis can't be undone: to play it again, install it again from your computer.", "\n\n이 작업은 되돌릴 수 없습니다. 다시 플레이하려면 게임을 설치해야 합니다."));
        AlertDialog.Builder b = new AlertDialog.Builder(l, LauncherSaves.DIALOG).setTitle(UiLang.t("Remove ", "게임을 삭제할까요? · ") + g.name + "?").setMessage(m)
            .setPositiveButton(UiLang.t("Remove", "삭제"), new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) { remove(g, r, saved); } })
            .setNegativeButton(UiLang.t("Cancel", "취소"), null);
        if (saved) b.setNeutralButton(UiLang.t("Export save first", "저장 데이터 먼저 내보내기"), new DialogInterface.OnClickListener() { public void onClick(DialogInterface d, int w) { s().export(g); } });
        b.show();
    }

    void remove(final Launcher.Game g, final Removal r, final boolean saved) {
        String running = l.runningGame();
        if (running != null && running.equalsIgnoreCase(g.id)) { s().info(UiLang.t("Nothing removed", "삭제되지 않음"), g.name + UiLang.t(" is running: close it, then try again.", " 실행 중입니다. 게임을 종료하고 다시 시도하세요.")); return; }   // started from the computer meanwhile
        s().working(UiLang.t("Removing ", "삭제 중 · ") + g.name + "…", new Runnable() { public void run() {
            final Removal.Tally t = r.remove();
            Log.i(Launcher.TAG, "launcher: removed " + g.id + " (" + g.dir + (r.romfs != null ? ", " + r.romfs : "") + ", cache/" + r.id + "): " + t.freed + " bytes freed"
                + (t.left > 0 ? ", " + t.left + " files or folders left, first " + t.leftAt : "") + "; the save stays");
            s().then(new Runnable() { public void run() {
                l.showGames();
                if (t.left == 0) l.toast(g.name + UiLang.t(" removed: ", " 삭제 완료 · ") + Removal.size(t.freed) + UiLang.t(" freed.", " 확보했습니다.") + (saved ? UiLang.t(" Its save stays.", " 저장 데이터는 유지했습니다.") : ""));
                else s().info(UiLang.t("Some files stayed", "일부 파일이 남았습니다"), g.name + UiLang.t(" is off the games list and ", " 게임을 목록에서 삭제해 ") + Removal.size(t.freed) + UiLang.t(" is freed, but some of its files couldn't be deleted, such as ", " 확보했습니다. 일부 파일은 삭제하지 못했습니다. ")
                    + t.leftAt + UiLang.t(". Delete them from a computer with adb shell rm -r.", ". 저장장치에서 해당 파일을 확인하세요."));
            } });
        } });
    }
}
