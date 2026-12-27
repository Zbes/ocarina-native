package org.nxnative.android;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.nio.charset.StandardCharsets;
public final class PublicCheck {
  public static void main(String[] args) throws Exception {
    String s = new String(Files.readAllBytes(Paths.get(args[0])),StandardCharsets.UTF_8);
    UpdateRelease u = UpdateRelease.parse(s, "0.9");
    if(u == null || !u.version.equals("1.0") || !u.sha.equals("dfb417117d27834bbb35593ddba58289b00d58621d88c7141cb178008bda307f") || UpdateRelease.parse(s,"1.0")!=null) throw new AssertionError();
    System.out.println("PASS: 0.9 Android updater accepts 1.0 URL, size and digest and offers no downgrade");
  }
}
