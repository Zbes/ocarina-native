package org.nxnative.android;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.view.View;

/** Decorative vector art for the empty library. All geometry is local to the launcher. */
final class ConsoleArt extends View {
    private final Paint ink = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final RectF rect = new RectF();
    private static final int DARK = 0xFF192E40, IVORY = 0xFFFFFCF3;

    ConsoleArt(Context context) {
        super(context);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
    }

    void dot(Canvas c, float x, float y, float r, int color) {
        ink.setColor(color);
        c.drawCircle(x, y, r, ink);
    }
    void box(Canvas c, float x, float y, float w, float h, float r, int color) {
        ink.setColor(color);
        c.drawRoundRect(x, y, x + w, y + h, r, r, ink);
    }
    void shape(Canvas c, int color) {
        path.close();
        ink.setColor(color);
        c.drawPath(path, ink);
        path.rewind();
    }
    void star(Canvas c, float x, float y, float r, int color) {
        path.moveTo(x, y - r);
        path.quadTo(x + 1, y - 1, x + r, y);
        path.quadTo(x + 1, y + 1, x, y + r);
        path.quadTo(x - 1, y + 1, x - r, y);
        path.quadTo(x - 1, y - 1, x, y - r);
        shape(c, color);
    }
    void tree(Canvas c, float x, float y, float h, int color) {
        box(c, x - 1, y - 7, 2, 7, 1, color);
        path.moveTo(x, y - h); path.lineTo(x + .26f * h, y - 4);
        path.lineTo(x - .26f * h, y - 4); shape(c, color);
    }
    void postcard(Canvas c) {
        c.save();
        rect.set(104, 87, 306, 190);
        path.addRoundRect(rect, 7, 7, Path.Direction.CW);
        c.clipPath(path);
        path.rewind();
        c.drawColor(0xFF87E0EC);
        dot(c, 253, 117, 18, 0xFFFFDF7B);
        box(c, 225, 112, 23, 5, 3, IVORY);
        box(c, 257, 121, 38, 5, 3, IVORY);
        box(c, 123, 109, 39, 5, 3, IVORY);
        dot(c, 140, 108, 6, IVORY);
        dot(c, 148, 109, 4, IVORY);
        path.moveTo(98, 148); path.lineTo(172, 98); path.lineTo(201, 127);
        path.lineTo(222, 109); path.lineTo(291, 167); path.lineTo(98, 167);
        shape(c, 0xFF538E9B);
        path.moveTo(172, 98); path.lineTo(207, 133); path.lineTo(180, 126);
        shape(c, 0xFF36697B);
        path.moveTo(151, 112); path.lineTo(172, 98); path.lineTo(191, 117);
        path.lineTo(176, 112); path.lineTo(171, 118); path.lineTo(165, 111);
        shape(c, IVORY);
        path.moveTo(96, 122); path.quadTo(200, 155, 310, 127);
        path.lineTo(310, 205); path.lineTo(96, 205); shape(c, 0xFF4DAD82);
        path.moveTo(98, 148); path.quadTo(172, 133, 236, 149);
        path.quadTo(272, 137, 313, 139); path.lineTo(313, 197); path.lineTo(98, 197);
        shape(c, 0xFFB9DD7B);
        path.moveTo(117, 197); path.cubicTo(140, 166, 244, 164, 204, 146);
        path.cubicTo(268, 164, 184, 164, 171, 197); shape(c, 0xFFFFE4A4);
        for (int i = 0; i < 5; i++) {
            tree(c, 110 + i * 15, 161 - i * 2, 38 - i * 5, 0xFF33856C);
            tree(c, 300 - i * 12, 165, 43 - i * 6, 0xFF27695D);
        }
        dot(c, 113, 201, 43, 0xFF206953); dot(c, 288, 242, 75, 0xFF277361);
        tree(c, 273, 185, 46, 0xFF174E48); tree(c, 130, 177, 42, 0xFF1D5A56);
        star(c, 195, 136, 5, IVORY); star(c, 238, 165, 3, IVORY);
        c.restore();
    }

    @Override protected void onDraw(Canvas c) {
        super.onDraw(c);
        float scale = Math.min(getWidth() / 410f, getHeight() / 280f);
        if (scale <= 0) return;
        int save = c.save();
        c.translate((getWidth() - 410f * scale) / 2, (getHeight() - 280f * scale) / 2);
        c.scale(scale, scale);
        dot(c, 209, 138, 130, 0xFFD9F3E7);
        dot(c, 210, 138, 107, 0xFFC0EADA);
        for (int x = 0; x < 6; x++) for (int y = 0; y < 5; y++) {
            dot(c, 39 + 10 * x, 47 + 10 * y, 1.5f, 0xFF7CC0B5);
            dot(c, 321 + 10 * x, 190 + 10 * y, 1.5f, 0xFF7CC0B5);
        }
        star(c, 112, 36, 15, 0xFFF9B627); star(c, 321, 30, 10, 0xFFEF4350);
        star(c, 71, 251, 8, 0xFF009180); star(c, 285, 238, 14, 0xFFF9B627);
        dot(c, 365, 50, 5, 0xFF32C9BB); dot(c, 92, 223, 4, 0xFFE84455);
        c.rotate(-8, 205, 140);
        box(c, 38, 91, 340, 133, 40, 0x27153445);
        box(c, 35, 73, 340, 137, 40, DARK);
        box(c, 38, 73, 89, 129, 38, 0xFF1AC6C3);
        box(c, 283, 73, 89, 129, 38, 0xFFFF4F52);
        box(c, 92, 73, 226, 129, 3, DARK);
        postcard(c);
        dot(c, 66, 118, 15, DARK); dot(c, 66, 116, 11, 0xFF385465);
        box(c, 52, 154, 28, 10, 3, DARK); box(c, 61, 145, 10, 28, 3, DARK);
        dot(c, 343, 166, 13, DARK); dot(c, 343, 164, 9, 0xFF385465);
        dot(c, 343, 105, 6, DARK); dot(c, 343, 133, 6, DARK);
        dot(c, 329, 119, 6, DARK); dot(c, 357, 119, 6, DARK);
        box(c, 76, 87, 10, 3, 1.5f, DARK); box(c, 324, 87, 10, 3, 1.5f, DARK);
        box(c, 327.5f, 83.5f, 3, 10, 1.5f, DARK);
        c.restoreToCount(save);
    }
}
