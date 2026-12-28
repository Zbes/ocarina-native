package org.nxnative.android;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;

/** Only a temporary, already-filtered snapshot can be granted to a sharing target. */
public final class LogShareProvider extends ContentProvider {
    static final String TYPE = "text/plain";
    static File folder(Context c) { return new File(c.getCacheDir(), "shared-diagnostics"); }
    static Uri uri(Context c, String name) {
        return new Uri.Builder().scheme("content").authority(c.getPackageName() + ".diagnostics")
                .appendPath(name).build();
    }

    private File resolve(Uri u) {
        String name = u.getLastPathSegment();
        if (name == null || !name.matches("Ocarina-Android-[0-9]{8}-[0-9]{6}-[0-9a-f]{32}\\.txt")
                || !uri(getContext(), name).equals(u))
            throw new IllegalArgumentException("Invalid diagnostics URI");
        return new File(folder(getContext()), name);
    }

    @Override public boolean onCreate() { return true; }
    @Override public String getType(Uri u) { resolve(u); return TYPE; }
    @Override public ParcelFileDescriptor openFile(Uri u, String mode) throws FileNotFoundException {
        if (!"r".equals(mode)) throw new FileNotFoundException();
        File f = resolve(u);
        try {
            if (!f.isFile() || !f.getCanonicalFile().equals(new File(folder(getContext()).getCanonicalFile(), f.getName()))) throw new FileNotFoundException();
        } catch (IOException e) { throw new FileNotFoundException(); }
        return ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY);
    }
    @Override public Cursor query(Uri u, String[] columns, String selection, String[] args, String order) {
        File f = resolve(u);
        if (columns == null) columns = new String[]{OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE};
        MatrixCursor result = new MatrixCursor(columns);
        if (f.isFile()) {
            MatrixCursor.RowBuilder row = result.newRow();
            for (String column : columns) {
                if (OpenableColumns.DISPLAY_NAME.equals(column)) row.add(f.getName().substring(0, f.getName().lastIndexOf('-')) + ".txt");
                else if (OpenableColumns.SIZE.equals(column)) row.add(f.length());
                else row.add(null);
            }
        }
        return result;
    }
    @Override public Uri insert(Uri u, ContentValues values) { throw new UnsupportedOperationException(); }
    @Override public int update(Uri u, ContentValues values, String s, String[] args) { throw new UnsupportedOperationException(); }
    @Override public int delete(Uri u, String s, String[] args) { throw new UnsupportedOperationException(); }
}
