package dev.recompkit;

import android.animation.ValueAnimator;
import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.Handler;
import android.os.Looper;
import android.text.Layout;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * The control panel over the game (host/sdl/platform_ui_desktop.cpp
 * platform_ui_control_panel), as RecompControlPanel draws it on iOS: the
 * game's frame (touch-ui/camera-panel/ in the app's files, layout.json in the
 * art's pixels) round a grid of round buttons, each with its name under it -
 * the camera's four over a 3D map, then the commands the game's screen
 * offers, in the player's order. The corner arrow folds it into itself. A
 * command held shows its name and keys and, dragged onto another command, takes
 * its place; the order is kept per screen, as the folded state is. A press goes
 * to the host (RecompActivity.panelPress), which acts on its next turn.
 * Sizes are iOS's points as dp; the host has placed the panel with the same.
 */
final class ControlPanelView extends View {
    // ---- the art --------------------------------------------------------
    static final class Art {
        File folder;
        JSONObject sprites, buttons;
        float capTop, capBottom, capLeft, capRight;
        final Map<String, Bitmap> images = new HashMap<>();

        static Art load(File folder) {
            try {
                File f = new File(folder, "layout.json");
                byte[] data = new byte[(int) f.length()];
                try (FileInputStream in = new FileInputStream(f)) {
                    int off = 0, n;
                    while (off < data.length && (n = in.read(data, off, data.length - off)) > 0)
                        off += n;
                }
                JSONObject layout = new JSONObject(new String(data, StandardCharsets.UTF_8));
                Art a = new Art();
                a.folder = folder;
                a.sprites = layout.getJSONObject("sprites");
                a.buttons = layout.optJSONObject("buttons");
                if (a.buttons == null)
                    a.buttons = new JSONObject();
                JSONArray caps = layout.optJSONArray("caps"), capsX = layout.optJSONArray("caps_x");
                if (caps != null && caps.length() == 2) {
                    a.capTop = (float) caps.getDouble(0);
                    a.capBottom = (float) caps.getDouble(1);
                }
                if (capsX != null && capsX.length() == 2) {
                    a.capLeft = (float) capsX.getDouble(0);
                    a.capRight = (float) capsX.getDouble(1);
                }
                if (!a.sprites.has("frame") || !a.sprites.has("btn-collapse") || !a.sprites.has("btn-zoom-in"))
                    return null;
                return a;
            } catch (Exception e) {
                android.util.Log.e("recomp", "[panel] no art in " + folder, e);
                return null;
            }
        }

        Bitmap image(String name, String state) {
            String file = state != null ? name + "-" + state + ".png" : name + ".png";
            if (images.containsKey(file))
                return images.get(file);
            Bitmap b = BitmapFactory.decodeFile(new File(folder, file).getPath());
            images.put(file, b);
            return b;
        }
    }

    static final class Command {
        String id, label, brief, keys, symbol;
    }

    // RECOMP_CAMERA_* steps (runtime/native_seam.h) by sprite: 1 zoom in, 2 zoom out, 3 left, 4 right.
    private static final String[] CAMERA_NAMES = {"btn-zoom-in", "btn-zoom-out", "btn-rotate-left", "btn-rotate-right"};
    private static final int GOLD = Color.rgb(250, 230, 168);

    /** A cell: its button's face and where its disc is (view pixels). */
    private static final class Cell {
        Bitmap normal, pushed;
        String glyph;        // a blank button's letter, where the art has no face
        RectF button = new RectF();
        float cx, cy;        // the disc's centre
        RectF box = new RectF();
        String label;
        int step;            // a camera button's step, 0 for a command
        Command command;
        float dx, dy;        // dragged by
    }

    private final Art art;
    private final boolean phone;
    private final String screen;
    private final SharedPreferences prefs;
    private final List<Cell> cells = new ArrayList<>();
    private final Set<String> active = new HashSet<>();
    private final float d;   // a button's diameter, px
    private final float s;   // art pixels to view pixels
    private final float w, h;
    private final RectF frameRect = new RectF();
    private Bitmap frameBitmap;
    private Cell arrow;
    private boolean collapsed;
    private float fold = 0; // 0 open, 1 folded
    // The arrow hangs over the frame's corner; the view, drawn into a bitmap of
    // its own size, reaches that much past the frame, or the arrow is cut there.
    private int overLeft, overBottom;
    private ValueAnimator folding;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final TextPaint labelPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG);
    private final Paint ring = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Runnable rebuild;

    // The touch under way.
    private Cell down;
    private boolean held, dragging;
    private float downX, downY;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable longPress = this::onHeld;

    ControlPanelView(Context context, Art art, JSONObject doc, SharedPreferences prefs, Runnable rebuild) {
        super(context);
        this.art = art;
        this.prefs = prefs;
        this.rebuild = rebuild;
        phone = doc.optBoolean("phone");
        screen = doc.optString("screen");
        final boolean camera = doc.optBoolean("camera");
        final float dp = context.getResources().getDisplayMetrics().density;
        // A button's diameter in dp: the host's (a larger screen's buttons take
        // the size of the game's round ones), as iOS's camera_button_pt.
        final float bd = (float) doc.optDouble("button", phone ? 44 : 64), grow = phone ? 1 : bd / 64;
        d = bd * dp;
        final float cw = (bd + (phone ? 16 : 24 * grow)) * dp, ch = (bd + 3 + (phone ? 24 : 30 * grow)) * dp;
        s = d / (float) (2 * num(art.sprites.optJSONObject("btn-zoom-in"), "radius"));
        JSONObject fr = art.sprites.optJSONObject("frame"), rot = art.sprites.optJSONObject("btn-rotate-left");
        JSONArray rc = rot.optJSONArray("center");
        final float left = (float) (rc.optDouble(0) - rot.optDouble("radius") - fr.optDouble("x"));
        final float top = (float) (rc.optDouble(1) - rot.optDouble("radius") - fr.optDouble("y"));
        List<Command> commands = ordered(doc.optJSONArray("commands"));
        final int count = (camera ? CAMERA_NAMES.length : 0) + commands.size();
        final int cols = Math.max(1, Math.min(doc.optInt("cols", 1), Math.max(count, 1)));
        final int rows = Math.max(1, (count + cols - 1) / cols);
        w = cols * cw + 2 * left * s;
        h = rows * ch + (2 * top + 40) * s;
        frameRect.set(0, 0, w, h);
        labelPaint.setColor(GOLD);
        labelPaint.setTypeface(Typeface.DEFAULT_BOLD);
        labelPaint.setTextSize((phone ? 9.5f : Math.max(9.5f, 12f * bd / 64)) * dp);
        labelPaint.setShadowLayer(1.5f * dp, 0, 1 * dp, Color.argb(217, 0, 0, 0));
        ring.setStyle(Paint.Style.STROKE);
        ring.setStrokeWidth(3 * dp);
        ring.setColor(Color.rgb(255, 209, 89));
        ring.setShadowLayer(4 * dp, 0, 0, Color.rgb(255, 209, 89));
        setLayerType(LAYER_TYPE_SOFTWARE, null); // the ring's and the labels' shadows
        int k = 0;
        if (camera) {
            // In the art's order, top down.
            List<String> topDown = new ArrayList<>(Arrays.asList(CAMERA_NAMES));
            topDown.sort((a, b) -> Double.compare(art.sprites.optJSONObject(a).optDouble("y"),
                                                  art.sprites.optJSONObject(b).optDouble("y")));
            for (String name : topDown) {
                JSONObject sp = art.sprites.optJSONObject(name);
                JSONArray c = sp.optJSONArray("center");
                Cell cell = cell(k++, cols, left, top, cw, ch, art.image(name, "normal"), art.image(name, "pushed"),
                                 (float) (c.optDouble(0) - sp.optDouble("x")), (float) (c.optDouble(1) - sp.optDouble("y")),
                                 (float) sp.optDouble("w"), (float) sp.optDouble("h"), (float) sp.optDouble("radius"), null);
                cell.step = Arrays.asList(CAMERA_NAMES).indexOf(name) + 1;
            }
        }
        for (Command c : commands) {
            String face = art.buttons.has(c.id) ? c.id : "blank";
            JSONObject b = art.buttons.optJSONObject(face);
            if (b == null)
                continue;
            JSONArray bc = b.optJSONArray("center");
            Bitmap normal = art.image("btn-" + face, "normal");
            if (normal == null)
                continue;
            Cell cell = cell(k++, cols, left, top, cw, ch, normal, art.image("btn-" + face, "pushed"),
                             (float) bc.optDouble(0), (float) bc.optDouble(1), (float) b.optDouble("w"),
                             (float) b.optDouble("h"), (float) b.optDouble("radius"),
                             c.brief.isEmpty() ? c.label : c.brief);
            cell.command = c;
            if (face.equals("blank"))
                cell.glyph = glyph(c);
        }
        // The arrow at the frame's bottom-left corner, as the art has it; a finger gets 44 dp.
        JSONObject a = art.sprites.optJSONObject("btn-collapse");
        JSONArray ac = a.optJSONArray("center");
        arrow = new Cell();
        arrow.normal = art.image("btn-collapse", "normal");
        arrow.pushed = art.image("btn-collapse", "pushed");
        arrow.cx = (float) ((ac.optDouble(0) - fr.optDouble("x")) * s);
        arrow.cy = (float) (h - (fr.optDouble("y") + fr.optDouble("h") - ac.optDouble(1)) * s);
        final float ix = (float) ((ac.optDouble(0) - a.optDouble("x")) * s), iy = (float) ((ac.optDouble(1) - a.optDouble("y")) * s);
        arrow.button.set(arrow.cx - ix, arrow.cy - iy, arrow.cx - ix + (float) a.optDouble("w") * s,
                         arrow.cy - iy + (float) a.optDouble("h") * s);
        arrow.box.set(arrow.cx - Math.max(22 * dp, (float) a.optDouble("radius") * s),
                      arrow.cy - Math.max(22 * dp, (float) a.optDouble("radius") * s),
                      arrow.cx + Math.max(22 * dp, (float) a.optDouble("radius") * s),
                      arrow.cy + Math.max(22 * dp, (float) a.optDouble("radius") * s));
        overLeft = (int) Math.ceil(Math.max(0, -arrow.button.left) + dp);
        overBottom = (int) Math.ceil(Math.max(0, arrow.button.bottom - h) + dp);
        collapsed = prefs.getBoolean("collapsed", false);
        fold = collapsed ? 1 : 0;
        frameBitmap = stretched(art.image("frame", null));
    }

    private static double num(JSONObject o, String key) {
        return o == null ? 0 : o.optDouble(key);
    }

    /** The view's size in px, the arrow's overhang with it. */
    int widthPx() {
        return (int) Math.ceil(w) + overLeft;
    }

    int heightPx() {
        return (int) Math.ceil(h) + overBottom;
    }

    /** How far the view begins to the left of its frame, in px. */
    int overLeftPx() {
        return overLeft;
    }

    private Cell cell(int k, int cols, float left, float top, float cw, float ch, Bitmap normal, Bitmap pushed,
                      float centerX, float centerY, float spriteW, float spriteH, float radius, String label) {
        Cell c = new Cell();
        c.box.set(left * s + (k % cols) * cw, top * s + (float) (k / cols) * ch, 0, 0);
        c.box.right = c.box.left + cw;
        c.box.bottom = c.box.top + ch;
        final float bs = d / (2 * radius);
        c.cx = c.box.centerX();
        c.cy = c.box.top + d / 2;
        c.button.set(c.cx - centerX * bs, c.cy - centerY * bs, c.cx - centerX * bs + spriteW * bs,
                     c.cy - centerY * bs + spriteH * bs);
        c.normal = normal;
        c.pushed = pushed != null ? pushed : normal;
        c.label = label;
        cells.add(c);
        return c;
    }

    /** A blank button's face: the command's first letter (iOS draws its system symbol). */
    private static String glyph(Command c) {
        String name = !c.brief.isEmpty() ? c.brief : c.label;
        return name.isEmpty() ? "?" : name.substring(0, Character.charCount(name.codePointAt(0))).toUpperCase();
    }

    /** The frame stretched to the panel's size at the art's own scale, then scaled down as a whole. */
    private Bitmap stretched(Bitmap src) {
        if (src == null)
            return null;
        final int fw = Math.max(1, Math.round(w / s)), fh = Math.max(1, Math.round(h / s));
        Bitmap out = Bitmap.createBitmap(fw, fh, Bitmap.Config.ARGB_8888);
        Canvas c = new Canvas(out);
        Paint p = new Paint(Paint.FILTER_BITMAP_FLAG);
        final int sw = src.getWidth(), sh = src.getHeight();
        final int l = (int) art.capLeft, r = (int) art.capRight, t = (int) art.capTop, b = (int) art.capBottom;
        int[] xs = {0, l, sw - r, sw}, ys = {0, t, sh - b, sh};
        int[] dx = {0, l, fw - r, fw}, dy = {0, t, fh - b, fh};
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) {
                if (xs[i + 1] <= xs[i] || ys[j + 1] <= ys[j] || dx[i + 1] <= dx[i] || dy[j + 1] <= dy[j])
                    continue;
                c.drawBitmap(src, new Rect(xs[i], ys[j], xs[i + 1], ys[j + 1]),
                             new Rect(dx[i], dy[j], dx[i + 1], dy[j + 1]), p);
            }
        return out;
    }

    // ---- the player's order -------------------------------------------------
    private List<Command> ordered(JSONArray list) {
        List<Command> all = new ArrayList<>();
        if (list != null)
            for (int i = 0; i < list.length(); ++i) {
                JSONObject o = list.optJSONObject(i);
                if (o == null || o.optString("id").isEmpty())
                    continue;
                Command c = new Command();
                c.id = o.optString("id");
                c.label = o.optString("label", c.id);
                c.brief = o.optString("short");
                c.keys = o.optString("keys");
                c.symbol = o.optString("symbol");
                all.add(c);
            }
        String saved = prefs.getString("order." + screen, "");
        if (saved.isEmpty())
            return all;
        List<String> rank = Arrays.asList(saved.split(","));
        List<Command> out = new ArrayList<>(), unranked = new ArrayList<>();
        for (Command c : all)
            (rank.contains(c.id) ? out : unranked).add(c);
        out.sort((a, b) -> Integer.compare(rank.indexOf(a.id), rank.indexOf(b.id)));
        out.addAll(unranked);
        return out;
    }

    private void move(Command from, Command to) {
        List<String> ids = new ArrayList<>();
        for (Cell c : cells)
            if (c.command != null)
                ids.add(c.command.id);
        int a = ids.indexOf(from.id), b = ids.indexOf(to.id);
        if (a < 0 || b < 0)
            return;
        ids.remove(a);
        ids.add(b, from.id);
        prefs.edit().putString("order." + screen, TextUtils.join(",", ids)).apply();
    }

    void setActive(String ids) {
        active.clear();
        if (ids != null && !ids.isEmpty())
            active.addAll(Arrays.asList(ids.split(" ")));
        invalidate();
    }

    // ---- drawing --------------------------------------------------------------
    @Override
    protected void onDraw(Canvas canvas) {
        canvas.translate(overLeft, 0);
        if (fold < 1) {
            canvas.save();
            // Folded, the frame and the cells shrink into the arrow.
            final float k = 1 - 0.85f * fold;
            canvas.translate(arrow.cx * (1 - k), arrow.cy * (1 - k));
            canvas.scale(k, k);
            paint.setAlpha((int) (255 * (1 - fold)));
            if (frameBitmap != null)
                canvas.drawBitmap(frameBitmap, null, frameRect, paint);
            for (Cell c : cells) {
                if (c == down && dragging)
                    continue;
                drawCell(canvas, c);
            }
            if (down != null && dragging)
                drawCell(canvas, down);
            canvas.restore();
            paint.setAlpha(255);
        }
        canvas.save();
        canvas.rotate(180 * fold, arrow.cx, arrow.cy);
        canvas.drawBitmap(down == arrow ? arrow.pushed : arrow.normal, null, arrow.button, paint);
        canvas.restore();
    }

    private void drawCell(Canvas canvas, Cell c) {
        final boolean lifted = c == down && dragging;
        canvas.save();
        canvas.translate(c.dx, c.dy);
        if (lifted)
            canvas.scale(1.15f, 1.15f, c.box.centerX(), c.box.centerY());
        final boolean on = c.command != null && active.contains(c.command.id);
        canvas.drawBitmap(c == down || on ? c.pushed : c.normal, null, c.button, paint);
        if (c.glyph != null) {
            TextPaint g = new TextPaint(labelPaint);
            g.setTextSize(d * 0.42f);
            g.setTextAlign(Paint.Align.CENTER);
            canvas.drawText(c.glyph, c.cx, c.cy - (g.descent() + g.ascent()) / 2, g);
        }
        if (on)
            canvas.drawCircle(c.cx, c.cy, d / 2 - 1, ring);
        if (c.label != null && !c.label.isEmpty()) {
            final int lw = (int) c.box.width();
            StaticLayout l = StaticLayout.Builder.obtain(c.label, 0, c.label.length(), labelPaint, lw)
                .setAlignment(Layout.Alignment.ALIGN_CENTER).setMaxLines(2)
                .setEllipsize(TextUtils.TruncateAt.END).build();
            canvas.translate(c.box.left, c.box.top + d + 2);
            l.draw(canvas);
        }
        canvas.restore();
    }

    // ---- touch ----------------------------------------------------------------
    private Cell hit(float x, float y) {
        if (arrow.box.contains(x, y))
            return arrow;
        if (collapsed)
            return null;
        for (Cell c : cells) {
            final float r = Math.max(d / 2, c.box.width() / 2);
            final float dx = x - c.cx, dy = y - c.cy;
            if (dx * dx + dy * dy <= r * r)
                return c;
        }
        return null;
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        final float x = e.getX() - overLeft, y = e.getY();
        switch (e.getActionMasked()) {
        case MotionEvent.ACTION_DOWN:
            down = hit(x, y);
            if (down == null)
                // On the frame: kept off the map; beside it, or folded, on to the game.
                return !collapsed && frameRect.contains(x, y);
            held = dragging = false;
            downX = x;
            downY = y;
            if (down.command != null)
                handler.postDelayed(longPress, 350);
            invalidate();
            return true;
        case MotionEvent.ACTION_MOVE:
            if (down == null)
                return true;
            if (dragging) {
                down.dx = x - downX;
                down.dy = y - downY;
                invalidate();
            } else if (!held && Math.hypot(x - downX, y - downY) > d / 2) {
                handler.removeCallbacks(longPress);
                down = null;
                invalidate();
            }
            return true;
        case MotionEvent.ACTION_UP:
        case MotionEvent.ACTION_CANCEL:
            handler.removeCallbacks(longPress);
            Cell was = down;
            down = null;
            final boolean up = e.getActionMasked() == MotionEvent.ACTION_UP;
            if (was == null)
                return true;
            if (dragging) {
                // The command whose cell it was let go over takes it before it.
                final float cx = was.box.centerX() + was.dx, cy = was.box.centerY() + was.dy;
                was.dx = was.dy = 0;
                dragging = false;
                for (Cell c : cells)
                    if (c != was && c.command != null && c.box.contains(cx, cy)) {
                        performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
                        move(was.command, c.command);
                        rebuild.run();
                        return true;
                    }
                invalidate();
                return true;
            }
            invalidate();
            if (!up || held || hit(x, y) != was)
                return true;
            performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
            if (was == arrow) {
                collapsed = !collapsed;
                prefs.edit().putBoolean("collapsed", collapsed).apply();
                animateFold(collapsed ? 1 : 0);
            } else if (was.command != null) {
                RecompActivity.panelPress(0, was.command.id);
            } else {
                RecompActivity.panelPress(was.step, null);
            }
            return true;
        default:
            return true;
        }
    }

    private void onHeld() {
        if (down == null || down.command == null)
            return;
        held = dragging = true;
        performHapticFeedback(HapticFeedbackConstants.LONG_PRESS);
        showTip(down);
        invalidate();
    }

    private void animateFold(float to) {
        if (folding != null)
            folding.cancel();
        folding = ValueAnimator.ofFloat(fold, to).setDuration(220);
        folding.addUpdateListener(a -> {
            fold = (float) a.getAnimatedValue();
            invalidate();
        });
        folding.start();
    }

    /** A command's name and keys beside its button for a moment. */
    private void showTip(Cell c) {
        if (!(getParent() instanceof ViewGroup))
            return;
        final ViewGroup parent = (ViewGroup) getParent();
        final float dp = getResources().getDisplayMetrics().density;
        final TextView tip = new TextView(getContext());
        tip.setText(c.command.keys.isEmpty() ? c.command.label : c.command.label + " · " + c.command.keys);
        tip.setTextColor(GOLD);
        tip.setTypeface(Typeface.DEFAULT_BOLD);
        tip.setTextSize(14);
        tip.setGravity(Gravity.CENTER);
        tip.setPadding((int) (10 * dp), (int) (6 * dp), (int) (10 * dp), (int) (6 * dp));
        android.graphics.drawable.GradientDrawable bg = new android.graphics.drawable.GradientDrawable();
        bg.setColor(Color.argb(230, 20, 15, 10));
        bg.setCornerRadius(8 * dp);
        tip.setBackground(bg);
        tip.measure(MeasureSpec.UNSPECIFIED, MeasureSpec.UNSPECIFIED);
        final float left = getX() + overLeft, ax = left + c.cx, ay = getY() + c.cy;
        final boolean right = ax < parent.getWidth() / 2f;
        tip.setX(right ? left + c.box.right + 8 * dp : left + c.box.left - 8 * dp - tip.getMeasuredWidth());
        tip.setY(ay - tip.getMeasuredHeight() / 2f);
        parent.addView(tip, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                                                       ViewGroup.LayoutParams.WRAP_CONTENT));
        tip.animate().alpha(0).setStartDelay(1600).setDuration(250)
            .withEndAction(() -> parent.removeView(tip)).start();
    }
}
