package org.nxnative.android;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.nio.charset.StandardCharsets;
public final class PublicCheck {
  public static void main(String[] args) throws Exception {
    String s = new String(Files.readAllBytes(Paths.get(args[0])),StandardCharsets.UTF_8);
    UpdateRelease u = UpdateRelease.parse(s, "1.05");
    if(u == null || !u.version.equals("1.06") || !u.sha.equals("0d555bc6e6b41c439f4a7d2cfb6db6cb692e4b521cbc64213fa38d8058ad49fc") || UpdateRelease.parse(s,"1.06")!=null) throw new AssertionError();
    System.out.println("PASS: 1.05 Android updater accepts 1.06 URL, size and digest and offers no downgrade");
  }
}
