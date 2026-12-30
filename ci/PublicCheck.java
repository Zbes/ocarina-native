package org.nxnative.android;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.nio.charset.StandardCharsets;
public final class PublicCheck {
  public static void main(String[] args) throws Exception {
    if(args.length==0) {
      javax.net.ssl.HttpsURLConnection c=(javax.net.ssl.HttpsURLConnection)new java.net.URL(UpdateRelease.LATEST).openConnection();
      c.setRequestProperty("User-Agent","Ocarina-Native-Z");
      c.setRequestProperty("Accept-Encoding","identity");
      c.setUseCaches(false);
      c.setConnectTimeout(12000);
      c.setReadTimeout(20000);
      try {
        int code=c.getResponseCode();
        System.out.println("Android GitHub API status "+code+", requests left "+c.getHeaderField("x-ratelimit-remaining"));
        if(code!=200)throw new java.io.IOException("HTTP "+code);
        StringBuilder response=new StringBuilder();
        try(java.io.BufferedReader b=new java.io.BufferedReader(new java.io.InputStreamReader(c.getInputStream(),"UTF-8"))){
          String line;
          while((line=b.readLine())!=null)response.append(line);
        }
        UpdateRelease live=UpdateRelease.parse(response.toString(),"1.30.7");
        if(live==null||!live.version.equals("1.30.8"))throw new AssertionError();
        System.out.println("PASS: live metadata on Android guest");
      } finally {c.disconnect();}
      return;
    }
    String s = new String(Files.readAllBytes(Paths.get(args[0])),StandardCharsets.UTF_8);
    UpdateRelease u = UpdateRelease.parse(s, "1.30.7");
    if(u == null || !u.version.equals("1.30.8") || !u.sha.equals("5336f1184b2cafef899f78a97f23cc3a85e9ffdf76587298187473a9e511750b") || UpdateRelease.parse(s,"1.30.8")!=null) throw new AssertionError();
    System.out.println("PASS: 1.30.7 Android updater accepts 1.30.8 URL, size and digest and offers no downgrade");
  }
}
