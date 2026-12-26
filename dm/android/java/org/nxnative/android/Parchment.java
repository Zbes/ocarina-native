package org.nxnative.android;

import android.graphics.*;
import android.graphics.drawable.Drawable;

/** Shared launcher / drawer surfaces. Texture is generated once, on the UI
 * thread. There is no timer, per-frame bitmap or game render hook. */
final class Parchment extends Drawable {
    static final int PAGE = 0, COVER = 1, BANNER = 2, GOLD = 3, FIELD = 4;
    static final int INK = 0xFF25190F, IVORY = 0xFFFFF3D6, BRASS = 0xFFFFD581;
    private static Bitmap grain;
    private final int style;
    private final float dp;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint paper = new Paint();
    private final Path path = new Path();
    private final RectF box = new RectF();
    private Shader shade, edge;
    private final int[] colors;

    Parchment(float dp, int style) {
        this.dp = dp;
        this.style = style;
        colors = style == GOLD ? new int[]{0xFFFFDB86, 0xFFF5BB56, 0xFFD99435}
               : style == BANNER ? new int[]{0xFF432B1A, 0xFF694624, 0xFF976635}
               : style == COVER ? new int[]{0xFF8B6236, 0xFF53371E, 0xFF301F14}
               : style == FIELD ? new int[]{0xFF674823, 0xFF53391E, 0xFF412B17}
               : new int[]{0xFF392619, 0xFF291C13, 0xFF201710};
        if (grain == null) {
            java.util.Random random = new java.util.Random(70);
            int[] texels = new int[128 * 128];
            for (int i = 0; i < texels.length; i++) {
                int a = random.nextInt(19);
                texels[i] = a << 24 | (random.nextBoolean() ? 0xFFE4A4 : 0x1D0A02);
            }
            grain = Bitmap.createBitmap(texels, 128, 128, Bitmap.Config.ARGB_8888);
        }
        paper.setShader(new BitmapShader(grain, Shader.TileMode.REPEAT, Shader.TileMode.REPEAT));
    }
    @Override protected void onBoundsChange(Rect r) {
        if (r.isEmpty()) return;
        float inset = dp * .5f;
        box.set(r.left + inset, r.top + inset, r.right - inset, r.bottom - inset);
        shade = new LinearGradient(0, r.top, 0, r.bottom, colors, null, Shader.TileMode.CLAMP);
        edge = new LinearGradient(r.left, 0, r.right, 0,
            new int[]{0x480C0500, 0x00B48042, 0x0FC79155, 0x00B48042, 0x480C0500},
            new float[]{0, .09f, .50f, .91f, 1}, Shader.TileMode.CLAMP);
    }
    @Override public void getOutline(Outline out) { out.setRoundRect(getBounds(), dp * 5); }
    @Override public void draw(Canvas c) {
        if (box.isEmpty()) return;
        float r = dp * 5;
        paint.setStyle(Paint.Style.FILL);
        paint.setShader(shade); c.drawRoundRect(box, r, r, paint);
        paint.setShader(edge); c.drawRoundRect(box, r, r, paint);
        paint.setShader(null); c.drawRoundRect(box, r, r, paper);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(Math.max(1f, dp * .8f));
        paint.setColor(style == GOLD ? 0xFFFFE6AA : 0x98C39358);
        c.drawRoundRect(box,r,r,paint);
        if (style == GOLD || style == FIELD || box.width() < 72 * dp || box.height() < 60 * dp) return;
        paint.setColor(0xA5FFD287);
        for (int i = 0; i < 4; i++) {
            c.save();
            c.translate((i & 1) == 0 ? box.left : box.right, i < 2 ? box.top : box.bottom);
            c.scale((i & 1) == 0 ? dp : -dp, i < 2 ? dp : -dp);
            paint.setStrokeWidth(.9f);
            path.reset();
            path.moveTo(5, 29); path.lineTo(5, 12); path.lineTo(12, 5); path.lineTo(29, 5);
            path.moveTo(6, 6); path.lineTo(14, 14);
            path.cubicTo(20, 20, 22, 8, 16, 10); path.quadTo(14, 11, 17, 12);
            path.moveTo(14,14); path.cubicTo(20, 20, 8, 22, 10, 16); path.quadTo(11, 14, 12, 17);
            c.drawPath(path,paint);
            c.restore();
        }
    }
    @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    @Override public void setColorFilter(ColorFilter filter) { paint.setColorFilter(filter); }
    @Override public void setAlpha(int alpha) { paint.setAlpha(alpha); paper.setAlpha(alpha); }
    static Drawable motif(float dp, boolean reverse) {
        Path p = new Path();
        p.moveTo(0, 8); p.lineTo(8, 8);
        p.lineTo(13, 4); p.lineTo(21, 8); p.lineTo(13, 12); p.lineTo(8, 8);
        p.cubicTo(4, 4, 10, 2, 10, 5); p.moveTo(8, 8); p.cubicTo(4, 12, 10, 14, 10, 11);
        if (reverse) { Matrix m = new Matrix(); m.setScale(-1, 1, 11, 8); p.transform(m); }
        android.graphics.drawable.ShapeDrawable d = new android.graphics.drawable.ShapeDrawable(
            new android.graphics.drawable.shapes.PathShape(p, 22, 16));
        d.getPaint().setStyle(Paint.Style.STROKE); d.getPaint().setStrokeWidth(1.25f);
        d.getPaint().setAntiAlias(true); d.getPaint().setColor(BRASS);
        d.setBounds(0, 0, Math.round(dp * 22), Math.round(dp * 16));
        return d;
    }
}
