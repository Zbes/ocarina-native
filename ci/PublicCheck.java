package org.nxnative.android;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.nio.charset.StandardCharsets;
public final class PublicCheck {
  public static void main(String[] args) throws Exception {
    String s = new String(Files.readAllBytes(Paths.get(args[0])),StandardCharsets.UTF_8);
    UpdateRelease u = UpdateRelease.parse(s, "1.0");
    if(u == null || !u.version.equals("1.05") || !u.sha.equals("7ef6f9eef77ea6d86c9ff389f3fbca738f1e98a42feba229e0e14185cfa225d0") || UpdateRelease.parse(s,"1.05")!=null) throw new AssertionError();
    System.out.println("PASS: 1.0 Android updater accepts 1.05 URL, size and digest and offers no downgrade");
  }
}
