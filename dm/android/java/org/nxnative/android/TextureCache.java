package org.nxnative.android;

import java.io.File;
import java.io.IOException;
import java.io.InterruptedIOException;
import java.nio.channels.FileChannel;
import java.nio.channels.FileLock;
import java.nio.channels.OverlappingFileLockException;
import java.nio.file.FileVisitResult;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.NoSuchFileException;
import java.nio.file.Path;
import java.nio.file.SimpleFileVisitor;
import java.nio.file.StandardOpenOption;
import java.nio.file.attribute.BasicFileAttributes;
import java.util.Locale;

/** Only the native texture store inside getFilesDir(). Never follow a link into other app data. */
final class TextureCache {
    static final String KEY = "DM_VK_TEXTURE_CACHE_GB";
    static final String DEFAULT_GB = "4";
    private static final String DIR = "textures-v1";

    static String format(long bytes) {
        if (bytes >= (1L << 30)) return String.format(Locale.ROOT, "%.2f GB", bytes / (double)(1L << 30));
        if (bytes >= (1L << 20)) return String.format(Locale.ROOT, "%.1f MB", bytes / (double)(1L << 20));
        if (bytes >= 1024) return String.format(Locale.ROOT, "%.1f KB", bytes / 1024.0);
        return bytes + " B";
    }

    private static boolean directory(Path path) throws IOException {
        try {
            if (!Files.readAttributes(path, BasicFileAttributes.class, LinkOption.NOFOLLOW_LINKS).isDirectory())
                throw new IOException("Unexpected texture cache path");
            return true;
        } catch (NoSuchFileException missing) { return false; }
    }

    static long size(File files) throws IOException {
        Path parent = files.toPath().resolve("cache");
        Path dir = parent.resolve(DIR);
        if (!directory(parent) || !directory(dir)) return 0;
        return walk(dir, false);
    }

    // Linux FileChannel uses the same fcntl record lock as the renderer. Keep
    // its inode outside the tree. A directory scan alone never blocks game start.
    static synchronized boolean clear(File files) throws IOException {
        Path parent = files.toPath().resolve("cache");
        if (!directory(parent)) return true;
        try (FileChannel ch = FileChannel.open(parent.resolve(DIR + ".lock"),
                     StandardOpenOption.CREATE, StandardOpenOption.WRITE, LinkOption.NOFOLLOW_LINKS);
             FileLock lock = ch.tryLock()) {
            if (lock == null) return false;
            Path dir = parent.resolve(DIR);
            if (directory(dir)) walk(dir, true);
            return true;
        } catch (OverlappingFileLockException busy) { return false; }
    }

    private static long walk(Path dir, boolean clear) throws IOException {
        final long[] bytes = {0};
        // No FOLLOW_LINKS. A link inside the store can only be unlinked itself.
        Files.walkFileTree(dir, new SimpleFileVisitor<Path>() {
            @Override public FileVisitResult visitFile(Path file, BasicFileAttributes attr) throws IOException {
                if (clear) Files.deleteIfExists(file);
                else {
                    if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException();
                    if (attr.isRegularFile()) bytes[0] += attr.size();
                }
                return FileVisitResult.CONTINUE;
            }
            @Override public FileVisitResult visitFileFailed(Path file, IOException ex) throws IOException {
                if (ex instanceof NoSuchFileException) return FileVisitResult.CONTINUE; // evicted during a scan
                throw ex;
            }
            @Override public FileVisitResult postVisitDirectory(Path path, IOException ex) throws IOException {
                if (ex != null) throw ex;
                if (clear && !path.equals(dir)) Files.delete(path);
                return FileVisitResult.CONTINUE;
            }
        });
        return bytes[0];
    }
}
