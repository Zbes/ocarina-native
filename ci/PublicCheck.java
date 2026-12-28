package org.nxnative.android;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.nio.charset.StandardCharsets;
public final class PublicCheck {
  public static void main(String[] args) throws Exception {
    String s = new String(Files.readAllBytes(Paths.get(args[0])),StandardCharsets.UTF_8);
    UpdateRelease u = UpdateRelease.parse(s, "1.07");
    if(u == null || !u.version.equals("1.08") || !u.sha.equals("5c4afca1d8e6aa460aa68f8acfb3ed39fc8247d913453b0e3d764b66cb2443c7") || UpdateRelease.parse(s,"1.08")!=null) throw new AssertionError();
    System.out.println("PASS: 1.07 Android updater accepts 1.08 URL, size and digest and offers no downgrade");
  }
}
