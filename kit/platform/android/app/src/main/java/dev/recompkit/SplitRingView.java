package dev.recompkit;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.View;

/**
 * The ring that counts down while a stack is dragged and held still, until
 * the drop opens the game's split window (host/input_touch.cpp split_ring),
 * as RecompSplitRing draws it on iOS: a dark track, a gold arc filling up,
 * and once full a divide sign at its corner and a small bounce. It takes no
 * touches; the host places it over the finger.
 */
public class SplitRingView extends View {
    private final float density;
    private final Paint track = new Paint(Paint.ANTI_ALIAS_FLAG), fill = new Paint(Paint.ANTI_ALIAS_FLAG),
            badge = new Paint(Paint.ANTI_ALIAS_FLAG), sign = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF oval = new RectF();
    private float progress;
    private boolean held;

    /** The ring's size, in dp. */
    static final int SIZE = 96;

    public SplitRingView(Context context) {
        super(context);
        density = context.getResources().getDisplayMetrics().density;
        track.setStyle(Paint.Style.STROKE);
        track.setStrokeWidth(7 * density);
        track.setColor(0x73140f0a);
        fill.setStyle(Paint.Style.STROKE);
        fill.setStrokeWidth(5 * density);
        fill.setStrokeCap(Paint.Cap.ROUND);
        fill.setColor(0xf2fad673);
        badge.setColor(0xcc140f0a);
        sign.setColor(0xfffad673);
        sign.setStrokeWidth(2.2f * density);
        sign.setStrokeCap(Paint.Cap.ROUND);
        setClickable(false);
        setFocusable(false);
        setVisibility(GONE);
    }

    /** True when the ring became full just now. */
    boolean setProgress(float p) {
        progress = Math.max(0, Math.min(1, p));
        boolean full = progress >= 1;
        boolean became = full && !held;
        if (full != held) {
            held = full;
            if (held) {
                setScaleX(1.12f);
                setScaleY(1.12f);
                animate().scaleX(1).scaleY(1).setDuration(180).start();
            }
        }
        invalidate();
        return became;
    }

    @Override
    protected void onDraw(Canvas c) {
        float d = SIZE * density, inset = 6 * density;
        oval.set(inset, inset, d - inset, d - inset);
        c.drawOval(oval, track);
        c.drawArc(oval, -90, 360 * progress, false, fill);
        if (held) {
            // The divide sign, on a dark disc at the top right.
            float r = 11 * density, cx = d - 13 * density, cy = 13 * density;
            c.drawCircle(cx, cy, r, badge);
            c.drawLine(cx - 5 * density, cy, cx + 5 * density, cy, sign);
            c.drawCircle(cx, cy - 4 * density, 1.6f * density, sign);
            c.drawCircle(cx, cy + 4 * density, 1.6f * density, sign);
        }
    }
}
