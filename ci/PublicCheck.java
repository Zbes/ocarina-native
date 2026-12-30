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
        UpdateRelease live=UpdateRelease.parse(response.toString(),"1.30.1");
        if(live==null||!live.version.equals("1.30.2"))throw new AssertionError();
        System.out.println("PASS: live metadata on Android guest");
      } finally {c.disconnect();}
      return;
    }
    String s = new String(Files.readAllBytes(Paths.get(args[0])),StandardCharsets.UTF_8);
    UpdateRelease u = UpdateRelease.parse(s, "1.30.1");
    if(u == null || !u.version.equals("1.30.2") || !u.sha.equals("c2f1119fec00fb5092af48181a89364fda0c078bf6992d02a3238c98665fe090") || UpdateRelease.parse(s,"1.30.2")!=null) throw new AssertionError();
    System.out.println("PASS: 1.30.1 Android updater accepts 1.30.2 URL, size and digest and offers no downgrade");
  }
}
