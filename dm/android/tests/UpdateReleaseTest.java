package org.nxnative.android;

import java.net.URL;
import java.io.IOException;

public final class UpdateReleaseTest {
    private static void reject(String tag, String url, String digest, long bytes) {
        try {
            new UpdateRelease(tag, url, digest, bytes);
            throw new AssertionError("Accepted invalid release");
        } catch (IOException expected) {}
    }
    public static void main(String[] args) throws Exception {
        assert UpdateRelease.newer("1.05", "1.0");
        assert !UpdateRelease.newer("1.05", "1.05");
        assert !UpdateRelease.newer("1.0", "1.05");
        assert UpdateRelease.newer("1.1", "1.05");
        assert UpdateRelease.newer("1.06", "1.05");
        assert !UpdateRelease.newer("1.05", "1.06");
        assert !UpdateRelease.newer("1.06", "1.06");
        assert !UpdateRelease.newer("1.06", "1.0.6");
        assert UpdateRelease.newer("1.07", "1.06");
        assert UpdateRelease.newer("1.08", "1.07");
        assert !UpdateRelease.newer("1.08", "1.08");
        assert !UpdateRelease.newer("1.07", "1.08");
        assert UpdateRelease.newer("1.09", "1.08");
        assert !UpdateRelease.newer("1.09", "1.09");
        assert !UpdateRelease.newer("1.08", "1.09");
        assert UpdateRelease.newer("1.1", "1.09");
        assert UpdateRelease.newer("1.1", "1.06");
        assert !UpdateRelease.newer("1.06", "1.1");
        assert UpdateRelease.newer("1.10", "1.9");
        assert UpdateRelease.newer("1.10", "1.09");
        assert !UpdateRelease.newer("1.09", "1.10");
        assert !UpdateRelease.newer("1.10", "1.10");
        assert UpdateRelease.newer("1.11", "1.10");
        assert !UpdateRelease.newer("1.10", "1.11");
        assert !UpdateRelease.newer("1.11", "1.11");
        assert UpdateRelease.newer("1.12", "1.11");
        assert !UpdateRelease.newer("1.11", "1.12");
        assert !UpdateRelease.newer("1.12", "1.12");
        assert UpdateRelease.newer("1.13", "1.12");
        assert !UpdateRelease.newer("1.12", "1.13");
        assert !UpdateRelease.newer("1.13", "1.13");
        assert UpdateRelease.newer("1.14", "1.13");
        assert !UpdateRelease.newer("1.13", "1.14");
        assert !UpdateRelease.newer("1.14", "1.14");
        assert UpdateRelease.newer("1.15", "1.14");
        assert !UpdateRelease.newer("1.14", "1.15");
        assert !UpdateRelease.newer("1.15", "1.15");
        assert UpdateRelease.newer("1.16", "1.15");
        assert !UpdateRelease.newer("1.15", "1.16");
        assert !UpdateRelease.newer("1.16", "1.16");
        assert UpdateRelease.newer("1.17", "1.16");
        assert !UpdateRelease.newer("1.16", "1.17");
        assert !UpdateRelease.newer("1.17", "1.17");
        assert UpdateRelease.newer("1.18", "1.17");
        assert !UpdateRelease.newer("1.17", "1.18");
        assert !UpdateRelease.newer("1.18", "1.18");
        assert UpdateRelease.newer("1.19", "1.18");
        assert !UpdateRelease.newer("1.18", "1.19");
        assert !UpdateRelease.newer("1.19", "1.19");
        assert UpdateRelease.newer("1.20", "1.19");
        assert UpdateRelease.newer("1.191", "1.19");
        assert !UpdateRelease.newer("1.19", "1.191");
        assert !UpdateRelease.newer("1.191", "1.191");
        assert UpdateRelease.newer("1.192", "1.191");
        assert UpdateRelease.newer("1.2", "1.191");
        assert !UpdateRelease.newer("1.191", "1.2");
        assert UpdateRelease.newer("1.2.1", "1.2");
        assert !UpdateRelease.newer("1.2", "1.20");
        assert UpdateRelease.newer("1.21", "1.2");
        assert UpdateRelease.newer("1.0", "0.9");
        assert !UpdateRelease.newer("0.9", "1.0");
        assert !UpdateRelease.newer("1.0", "1.0.0");
        assert UpdateRelease.newer("0.10", "0.9");
        assert UpdateRelease.newer("1.0.1", "1.0");
        assert !UpdateRelease.newer("0.2", "0.2.0");
        assert !UpdateRelease.newer("0.1", "0.2");
        String link = "https://github.com/Zbes/ocarina-native/releases/download/0.3/ocarina-native-z-0.3.apk";
        String digest = "sha256:abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789";
        assert new UpdateRelease("1.11", link.replace("0.3", "1.11"), digest, 100).bytes == 100;
        assert new UpdateRelease("1.12", link.replace("0.3", "1.12"), digest, 100).bytes == 100;
        assert new UpdateRelease("1.13", link.replace("0.3", "1.13"), digest, 100).bytes == 100;
        assert new UpdateRelease("1.14", link.replace("0.3", "1.14"), digest, 100).bytes == 100;
        assert new UpdateRelease("1.15", link.replace("0.3", "1.15"), digest, 100).bytes == 100;
        assert new UpdateRelease("1.16", link.replace("0.3", "1.16"), digest, 100).bytes == 100;
        assert new UpdateRelease("1.18", link.replace("0.3", "1.18"), digest, 100).bytes == 100;
        assert new UpdateRelease("1.19", link.replace("0.3", "1.19"), digest, 100).bytes == 100;
        assert new UpdateRelease("1.17", link.replace("0.3", "1.17"), digest, 100).bytes == 100;
        assert new UpdateRelease("1.05", link.replace("0.3", "1.05"), digest, 100).bytes == 100;
        assert new UpdateRelease("0.3", link, digest, 100).bytes == 100;
        assert new UpdateRelease("1.0", link.replace("0.3", "1.0"), digest, 100).bytes == 100;
        assert new UpdateRelease("1.191", link.replace("0.3", "1.191"), digest, 100).bytes == 100;
        reject("0.3", link, digest, 0);
        reject("0.3", link, digest, Long.MAX_VALUE);
        reject("0.3", link, "sha256:bad", 1);
        reject("0.3", link.replace("Zbes", "other"), digest, 1);
        reject("0.3", link + "?file=other", digest, 1);
        reject("0.3-rc", link, digest, 1);
        assert UpdateRelease.allowed(new URL(link));
        assert UpdateRelease.allowed(new URL("https://release-assets.githubusercontent.com/path?signature=abc"));
        assert !UpdateRelease.allowed(new URL("http://github.com/"));
        assert !UpdateRelease.allowed(new URL("https://github.com.example.org/"));
        assert !UpdateRelease.allowed(new URL("https://other@github.com/"));
        System.out.println("PASS: stable numeric versions, exact APK, digest, size and redirect policy");
    }
}
