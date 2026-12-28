package org.nxnative.android;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.nio.charset.StandardCharsets;
public final class PublicCheck {
  public static void main(String[] args) throws Exception {
    String s = new String(Files.readAllBytes(Paths.get(args[0])),StandardCharsets.UTF_8);
    UpdateRelease u = UpdateRelease.parse(s, "1.06");
    if(u == null || !u.version.equals("1.07") || !u.sha.equals("317cec1be1f08506590d9f0861510ca5971a91598c6ba6041cf36a75389b6cc1") || UpdateRelease.parse(s,"1.07")!=null) throw new AssertionError();
    System.out.println("PASS: 1.06 Android updater accepts 1.07 URL, size and digest and offers no downgrade");
  }
}
