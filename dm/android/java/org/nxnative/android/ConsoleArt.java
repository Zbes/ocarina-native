package org.nxnative.android;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.view.View;
import java.util.Locale;

// Shared vector postcard. Only the launcher and the pre-game status canvas use it.
final class ConsoleArt extends View {
    ConsoleArt(Context context) { super(context); setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO); }
    @Override protected void onDraw(Canvas canvas) {
        scene(canvas, 0, 0, getWidth(), getHeight());
    }

    private static Paint ink(int tint) {
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setColor(tint);
        return p;
    }
    private static Paint wash(float y, float bottom, int from, int to) {
        Paint p = ink(from);
        p.setShader(new LinearGradient(0, y, 0, bottom, from, to, Shader.TileMode.CLAMP));
        return p;
    }
    private static void star(Canvas c, float x, float y, float r, int tint) {
        Path s = new Path();
        s.moveTo(x, y-r);
        s.quadTo(x+r*.1f, y-r*.1f, x+r*.8f, y);
        s.quadTo(x+r*.1f, y+r*.1f, x, y+r);
        s.quadTo(x-r*.1f, y+r*.1f, x-r*.8f, y);
        s.quadTo(x-r*.1f, y-r*.1f, x, y-r);
        c.drawPath(s, ink(tint));
    }
    private static void pine(Canvas c, float x, float y, float h, int tint) {
        Paint p = ink(tint);
        c.drawRoundRect(x-h*.04f, y-h*.55f, x+h*.04f, y, 2, 2, p);
        Path leaf = new Path();
        leaf.moveTo(x, y-h);
        leaf.lineTo(x-h*.25f, y-h*.15f);
        leaf.quadTo(x, y-h*.10f, x+h*.25f, y-h*.15f);
        leaf.close();
        c.drawPath(leaf, p);
    }
    private static void scene(Canvas c, float x, float y, float width, float height) {
        c.save();
        float k = Math.min(width/440f, height/340f);
        c.translate(x+(width-440*k)/2, y+(height-340*k)/2);
        c.scale(k, k);
        c.save();
        Path sky = new Path();
        sky.addRoundRect(17, 13, 423, 327, 116, 116, Path.Direction.CW);
        c.clipPath(sky);
        c.drawRect(0,0,440,340,wash(0,260,0xFFABE7E4,0xFFFFF5CD));
        c.drawCircle(324, 99, 67, ink(0x44FFFFFF));
        c.drawCircle(324, 99, 52, ink(0xFFFFE092));
        Paint cloud = ink(0xCCFFFFFF);
        c.drawRoundRect(37, 79, 171, 93, 7, 7, cloud);
        c.drawRoundRect(81, 65, 143, 86, 11, 11, cloud);
        c.drawRoundRect(305, 120, 432, 131, 6, 6, cloud);
        Path hills = new Path();
        hills.moveTo(0, 155); hills.quadTo(97, 101, 223, 227);
        hills.quadTo(345, 121, 440, 166); hills.lineTo(440,340); hills.lineTo(0,340);
        c.drawPath(hills, ink(0xFF8CCFB2));
        hills.reset(); hills.moveTo(0,193); hills.quadTo(121,171,263,246);
        hills.quadTo(360,191,440,199); hills.lineTo(440,340); hills.lineTo(0,340);
        c.drawPath(hills, ink(0xFF45AB98));
        pine(c, 66,243,95,0xFF147C77); pine(c,102,241,56,0xFF147C77);
        pine(c,365,244,76,0xFF147C77); pine(c,399,244,103,0xFF106B69);
        c.drawOval(-72, 229, 512, 440, wash(231,327,0xFFB9E098,0xFF69C494));
        Path path = new Path(); path.moveTo(238,232);
        path.cubicTo(130,253,359,257,171,340); path.lineTo(300,340);
        path.cubicTo(357,257,163,255,244,232); c.drawPath(path,ink(0xFFFFE5AC));
        c.drawOval(-120,257,186,456,ink(0xFF187D72));
        c.drawOval(308,256,546,440,ink(0xFF187D72));
        pine(c,40,304,124,0xFF105461); pine(c,131,295,52,0xFF105461);
        pine(c,342,296,66,0xFF105461);
        for(int i=0;i<13;i++) c.drawCircle(62+i*26, 266+(i%5)*8, i%3+1, ink(0xFFFFEFBA));
        c.restore();

        // Glazed wind instrument with a short mouthpiece and recessed finger holes.
        c.save(); c.rotate(-22,220,149);
        Path shell = new Path();
        shell.moveTo(99,140); shell.cubicTo(139,127,204,85,272,100);
        shell.cubicTo(351,117,325,201,248,199);
        shell.lineTo(231,198); shell.lineTo(206,235); shell.lineTo(179,220);
        shell.lineTo(190,187); shell.cubicTo(155,177,120,160,99,157);
        shell.quadTo(84,149,99,140);
        c.save(); c.translate(0,7); c.drawPath(shell,ink(0x45174456)); c.restore();
        Paint edge = ink(0xFFFCFFFA); edge.setStyle(Paint.Style.STROKE); edge.setStrokeWidth(10); edge.setStrokeJoin(Paint.Join.ROUND);
        c.drawPath(shell, edge); c.drawPath(shell,wash(110,207,0xFF529EE3,0xFF214284));
        Paint gloss=ink(0x6AFFFFFF);
        Path shine = new Path(); shine.moveTo(130,143); shine.quadTo(220,87,289,117);
        shine.quadTo(227,103,130,143); c.drawPath(shine,gloss);
        for (int i=0;i<7;i++) {
            float cx=161+(i%4)*35+(i>=4 ? 34 : 0), cy=i<4 ? 139 : 169;
            c.drawCircle(cx, cy+2, 9, gloss); c.drawCircle(cx,cy,9,ink(0xFF142D5F));
        }
        c.restore();
        star(c, 146, 108,16,0xFFFFFFFF); star(c, 242,46,11,0xFFFFFFFF);
        star(c, 319,180,20,0xFFFFFBDF); star(c, 345,163,8,0xFFFFFFFF);
        star(c, 113,223,9,0xFFFFE9A9);
        c.restore();
    }

    private static void label(Canvas c, Paint p, String s, float x, float y, float size, int color, boolean bold, float max) {
        p.setTypeface(bold ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
        p.setTextSize(size); p.setColor(color);
        float width = p.measureText(s);
        if (width > max) p.setTextSize(size*max/width);
        c.drawText(s, x, y, p);
    }

    // Called on the native render thread, never touches an Android View.
    // Return the actual button bounds in the same normalized space as prep_tap.
    static void preparation(Canvas c, boolean ko, int done, int total, int seconds, int minutes, boolean custom, float[] target) {
        int w=c.getWidth(), h=c.getHeight();
        float k=Math.min(w/1080f,h/560f), dx=(w-1080*k)/2, dy=(h-560*k)/2;
        c.drawColor(Launcher.INK); c.save(); c.translate(dx,dy); c.scale(k,k);
        Paint p=ink(Launcher.TEXT);
        label(c,p,"Ocarina Android",44,57,23,Launcher.TEXT,true,265);
        c.drawRoundRect(795,24,1036,68,22,22,ink(Launcher.LIFT));
        c.drawCircle(819,46,5,ink(Launcher.READY));
        String driver=custom ? (ko?"사용자 GPU 드라이버":"Custom GPU driver") : (ko?"시스템 GPU 드라이버":"System GPU driver");
        label(c,p,driver,837,53,18,Launcher.READY,true,180);
        c.drawRoundRect(36,88,1044,526,36,36,ink(Launcher.PANEL));
        scene(c,630,128,385,340);
        label(c,p,ko?"그래픽 준비":"GRAPHICS",78,150,18,Launcher.READY,true,400);
        label(c,p,ko?"셰이더를 준비하고 있어요":"Preparing shaders",76,210,43,Launcher.TEXT,true,530);
        label(c,p,ko?"준비가 끝나면 게임이 자동으로 시작돼요.":"Your game will start automatically when ready.",78,249,20,Launcher.TEXT2,false,525);
        float f=total>0 ? Math.min(1f,Math.max(0f,(float)done/total)) : 0;
        c.drawRoundRect(78,282,596,298,8,8,ink(Launcher.LIFT));
        if (f>0) c.drawRoundRect(78,282,78+518*f,298,8,8,ink(Launcher.READY));
        String progress=String.format(Locale.ROOT,"%,d / %,d",done,total);
        label(c,p,progress,78,333,18,Launcher.TEXT2,false,185);
        String clock=String.format(Locale.ROOT,"%d:%02d",seconds/60,seconds%60);
        String eta=minutes>0 ? (ko?"약 "+minutes+"분 남음":"~"+minutes+" min left") : (ko?clock+" 경과":clock+" elapsed");
        label(c,p,eta,284,333,18,Launcher.TEXT2,false,208);
        p.setTextAlign(Paint.Align.RIGHT);
        label(c,p,(int)(f*100)+"%",596,335,25,Launcher.READY,true,90);
        p.setTextAlign(Paint.Align.LEFT);
        c.drawRoundRect(78,386,281,456,35,35,ink(Launcher.CREAM));
        Path play=new Path(); play.moveTo(105,411); play.lineTo(120,421); play.lineTo(105,431);
        c.drawPath(play,ink(Launcher.WHITE));
        label(c,p,ko?"바로 플레이":"Play now",139,429,23,Launcher.WHITE,true,119);
        label(c,p,ko?"지금 시작하면 게임 중에도":"Starting early can cause",304,414,18,Launcher.TEXT2,false,293);
        label(c,p,ko?"셰이더를 준비해 끊길 수 있어요.":"stutters during play.",304,441,18,Launcher.TEXT2,false,293);
        label(c,p,ko?"A 또는 START로 바로 플레이":"Press A or START to play now",81,491,16,Launcher.READY,true,490);
        c.restore();
        target[0]=(dx+78*k)/w; target[1]=(dy+386*k)/h;
        target[2]=(dx+281*k)/w; target[3]=(dy+456*k)/h;
    }
}
