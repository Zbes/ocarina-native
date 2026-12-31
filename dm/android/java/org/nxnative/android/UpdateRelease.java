package org.nxnative.android;

import java.io.IOException;
import java.net.URL;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/** One stable, numeric tag and its single matching APK from this fork. */
final class UpdateRelease {
    static final String ID = "dev.ocarinanative.zbes";
    static final String PROJECT = "Zbes/ocarina-native";
    static final String LATEST = "https://api.github.com/repos/" + PROJECT + "/releases/latest";
    final String version, url, sha;
    final long bytes;

    // Display milestone aliases only. The release URL, APK name and
    // installed package check all keep the exact versionName from the tag.
    static String label(String tag) {
        if (tag == null) return null;
        if (tag.equals("1.30") || tag.startsWith("1.30.")) return "1.3" + tag.substring(4);
        if (tag.equals("1.40") || tag.startsWith("1.40.")) return "1.4" + tag.substring(4);
        if (tag.equals("1.50") || tag.startsWith("1.50.")) return "1.5" + tag.substring(4);
        if (tag.equals("1.60") || tag.startsWith("1.60.")) return "1.6" + tag.substring(4);
        if (tag.equals("1.70") || tag.startsWith("1.70.")) return "1.7" + tag.substring(4);
        if (tag.equals("1.80") || tag.startsWith("1.80.")) return "1.8" + tag.substring(4);
        if (tag.equals("1.90") || tag.startsWith("1.90.")) return "1.9" + tag.substring(4);
        return tag;
    }

    private static int[] numbers(String version) throws IOException {
        if (version == null || !version.matches("[0-9]{1,8}(\\.[0-9]{1,8}){1,2}"))
            throw new IOException("Unsupported release version");
        // The 1.0x maintenance tags (1.05, 1.06, ...) sort between 1.0 and 1.1.
        // Preserve the public tag for URLs. Only normalize the comparison key.
        if (version.matches("1\\.0[1-9]")) version = "1.0." + version.charAt(3);
        // Keep tags and APK names literal. In the 1.19 series the final
        // digit is the patch level, and the next milestone is labelled 1.2.
        if (version.matches("1\\.19[1-9]")) version = "1.19." + version.charAt(4);
        // 1.7 reads the short 1.8 as 8, below 70. Publish 1.80 so it can
        // update. Normalize future 1.8.x maintenance tags as well.
        // Use 1.90 for the next milestone (1.9 has legacy ordering).
        if (version.startsWith("1.") && version.charAt(2) >= '2' && version.charAt(2) <= '8'
                && (version.length() == 3 || version.charAt(3) == '.'))
            version = version.substring(0, 3) + "0" + version.substring(3);
        String[] parts = version.split("\\.");
        int[] n = new int[3];
        for (int i = 0; i < parts.length; ++i) n[i] = Integer.parseInt(parts[i]);
        return n;
    }

    static boolean newer(String candidate, String installed) throws IOException {
        int[] a = numbers(candidate), b = numbers(installed);
        for (int i = 0; i < a.length; ++i) if (a[i] != b[i]) return a[i] > b[i];
        return false;
    }

    static boolean due(String installed, String checkedFor, long checked, long now) {
        return installed == null || !installed.equals(checkedFor) || checked <= 0 || now < checked
            || now - checked >= 10 * 60_000L;
    }

    static boolean showBadge(String installed, String checkedFor, String latest, long checked, long now) {
        if (installed == null || !installed.equals(checkedFor) || checked <= 0 || now < checked
                || now - checked >= 24 * 60 * 60_000L) return false;
        try { return newer(latest, installed); }
        catch (IOException badVersion) { return false; }
    }

    static boolean allowed(URL u) {
        String h = u.getHost();
        return "https".equals(u.getProtocol()) && (u.getPort() == -1 || u.getPort() == 443)
            && u.getUserInfo() == null && ("github.com".equals(h) || "api.github.com".equals(h)
            || "release-assets.githubusercontent.com".equals(h) || "objects.githubusercontent.com".equals(h));
    }

    static UpdateRelease parse(String json, String installed) throws IOException, JSONException {
        JSONObject release = new JSONObject(json);
        if (release.getBoolean("draft") || release.getBoolean("prerelease")) throw new IOException("Unpublished");
        String version = release.getString("tag_name");
        if (!newer(version, installed)) return null;
        String name = "ocarina-native-z-" + version + ".apk";
        JSONArray assets = release.getJSONArray("assets");
        for (int i = 0; i < assets.length(); ++i) {
            JSONObject a = assets.getJSONObject(i);
            if (name.equals(a.getString("name")) && "uploaded".equals(a.getString("state")))
                return new UpdateRelease(version, a.getString("browser_download_url"), a.getString("digest"), a.getLong("size"));
        }
        throw new IOException("Missing APK");
    }

    UpdateRelease(String tag, String link, String digest, long size) throws IOException {
        numbers(tag);
        String expected = "https://github.com/" + PROJECT + "/releases/download/" + tag + "/ocarina-native-z-" + tag + ".apk";
        if (!expected.equals(link) || !digest.matches("sha256:[0-9a-f]{64}") || size < 1 || size > 256L * 1024 * 1024)
            throw new IOException("Invalid release");
        version = tag; url = link; sha = digest.substring(7); bytes = size;
    }
}
