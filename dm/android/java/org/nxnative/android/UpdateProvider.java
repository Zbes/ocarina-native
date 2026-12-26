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

/** Read-only installer grant. No directory, arbitrary path, or temporary download is served. */
public final class UpdateProvider extends ContentProvider {
    static final String APK = "application/vnd.android.package-archive";
    static File folder(Context c) { return new File(c.getCacheDir(), "app-updates"); }
    static Uri uri(Context c, String name) {
        return new Uri.Builder().scheme("content").authority(c.getPackageName() + ".update").appendPath(name).build();
    }

    private File resolve(Uri u) {
        String name = u.getLastPathSegment();
        if (name == null || !name.matches("[a-f0-9]{64}\\.apk") || !uri(getContext(), name).equals(u))
            throw new IllegalArgumentException("Invalid update URI");
        return new File(folder(getContext()), name);
    }
    @Override public boolean onCreate() { return true; }
    @Override public String getType(Uri u) { resolve(u); return APK; }
    @Override public ParcelFileDescriptor openFile(Uri u, String mode) throws FileNotFoundException {
        if (!"r".equals(mode)) throw new FileNotFoundException();
        return ParcelFileDescriptor.open(resolve(u), ParcelFileDescriptor.MODE_READ_ONLY);
    }
    @Override public Cursor query(Uri u, String[] columns, String selection, String[] args, String order) {
        File file = resolve(u);
        if (columns == null) columns = new String[]{OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE};
        MatrixCursor result = new MatrixCursor(columns);
        if (file.isFile()) {
            MatrixCursor.RowBuilder row = result.newRow();
            for (String column : columns) {
                if (OpenableColumns.DISPLAY_NAME.equals(column)) row.add("Ocarina-Native-Z.apk");
                else if (OpenableColumns.SIZE.equals(column)) row.add(file.length());
                else row.add(null);
            }
        }
        return result;
    }
    @Override public Uri insert(Uri u, ContentValues v) { throw new UnsupportedOperationException(); }
    @Override public int delete(Uri u, String s, String[] args) { throw new UnsupportedOperationException(); }
    @Override public int update(Uri u, ContentValues v, String s, String[] args) { throw new UnsupportedOperationException(); }
}
