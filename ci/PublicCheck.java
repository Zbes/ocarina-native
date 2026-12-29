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
        UpdateRelease live=UpdateRelease.parse(response.toString(),"1.192");
        if(live==null||!live.version.equals("1.193"))throw new AssertionError();
        System.out.println("PASS: live metadata on Android guest");
      } finally {c.disconnect();}
      return;
    }
    String s = new String(Files.readAllBytes(Paths.get(args[0])),StandardCharsets.UTF_8);
    UpdateRelease u = UpdateRelease.parse(s, "1.192");
    if(u == null || !u.version.equals("1.193") || !u.sha.equals("e55173be8958dee8787b6ceb1129ff858087cf2d80d798bb7e8929828268b54c") || UpdateRelease.parse(s,"1.193")!=null) throw new AssertionError();
    System.out.println("PASS: 1.192 Android updater accepts 1.193 URL, size and digest and offers no downgrade");
  }
}
