package com.dishii.soh;

import android.app.Presentation;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.hardware.display.DisplayManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Display;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;

/** One SDL game, with a non-focus-stealing touch dashboard on the second display. */
final class DualScreen implements DisplayManager.DisplayListener {
    private final MainActivity activity;
    private final DisplayManager displays;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private DashboardWindow window;
    private int[] state = new int[9];
    private String[] labels = { "C-left", "C-down", "C-right", "D-up", "D-down", "D-left", "D-right" };
    private boolean resumed, navigating, selectingTarget;
    private int cell, target, sequence = -1;
    private int navigationRequest = -1;
    private boolean stickNeutral = true;
    private static final int FRAME_WIDTH = 1280, FRAME_HEIGHT = 960;
    private final int[] frame = new int[FRAME_WIDTH * FRAME_HEIGHT];
    private final Bitmap bitmap = Bitmap.createBitmap(FRAME_WIDTH, FRAME_HEIGHT, Bitmap.Config.ARGB_8888);
    private final Runnable poll = new Runnable() {
        @Override public void run() {
            if (!resumed) return;
            state = activity.dualScreenState();
            labels = activity.dualScreenLabels();
            Display display = findDisplay();
            if (state[0] == 0 || display == null) closeWindow();
            else if (window == null || window.getDisplay().getDisplayId() != display.getDisplayId()) {
                closeWindow();
                try {
                    window = new DashboardWindow(activity, display);
                    window.show();
                } catch (WindowManager.InvalidDisplayException | WindowManager.BadTokenException e) {
                    closeWindow();
                }
            }
            if (navigating && state[1] == 0) setNavigating(false);
            if (navigationRequest < 0) navigationRequest = state[8];
            else if (navigationRequest != state[8]) {
                navigationRequest = state[8];
                setNavigating(true);
            }
            activity.setDualScreenOverlayHidden(window != null && state[6] >= 0 && sequence > 0);
            if (window != null) {
                if (sequence != state[7] && activity.dualScreenPixels(frame)) {
                    bitmap.setPixels(frame, 0, FRAME_WIDTH, 0, 0, FRAME_WIDTH, FRAME_HEIGHT);
                    sequence = state[7];
                }
                window.dashboard.invalidate();
            }
            handler.postDelayed(this, 50);
        }
    };

    DualScreen(MainActivity activity) {
        this.activity = activity;
        displays = (DisplayManager) activity.getSystemService(Context.DISPLAY_SERVICE);
    }
    void resume() {
        if (resumed) return;
        resumed = true;
        displays.registerDisplayListener(this, handler);
        handler.post(poll);
    }
    void pause() {
        resumed = false;
        handler.removeCallbacks(poll);
        displays.unregisterDisplayListener(this);
        closeWindow();
    }
    private Display findDisplay() {
        for (Display display : displays.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION)) {
            if (display.isValid() && display.getState() == Display.STATE_ON &&
                    display.getDisplayId() != activity.getWindowManager().getDefaultDisplay().getDisplayId()) return display;
        }
        return null;
    }
    private void closeWindow() {
        if (window == null && !navigating) return;
        activity.dualScreenSurface(false);
        activity.setDualScreenOverlayHidden(false);
        setNavigating(false);
        if (window != null) { DashboardWindow old = window; window = null; old.dismiss(); }
        sequence = -1;
    }
    private void setNavigating(boolean value) {
        if (navigating == value) return;
        navigating = value;
        if (!value) selectingTarget = false;
        activity.dualScreenFocus(value);
        if (window != null) window.dashboard.invalidate();
    }
    private void confirm() {
        if (!navigating || state[1] == 0) return;
        if (!selectingTarget) {
            if ((state[3] & (1 << cell)) == 0) return;
            selectingTarget = true;
            target = 0;
        } else if ((state[4] & (1 << target)) != 0) {
            activity.dualScreenAssign(cell, target + 1, state[6]);
            selectingTarget = false;
        }
    }
    private void move(int dx, int dy) {
        if (selectingTarget) target = Math.floorMod(target + dx + dy, 7);
        else cell = Math.floorMod(cell / 6 + dy, 4) * 6 + Math.floorMod(cell % 6 + dx, 6);
        if (window != null) window.dashboard.invalidate();
    }
    boolean key(KeyEvent event) {
        if (window == null) return false;
        final int code = event.getKeyCode();
        if (code == KeyEvent.KEYCODE_VOLUME_UP || code == KeyEvent.KEYCODE_VOLUME_DOWN ||
                code == KeyEvent.KEYCODE_VOLUME_MUTE) return false;
        if (code == KeyEvent.KEYCODE_BUTTON_THUMBL && (state[0] & 2) != 0) {
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0 && state[1] != 0)
                setNavigating(!navigating);
            return true;
        }
        if (!navigating) return false;
        if (event.getAction() == KeyEvent.ACTION_DOWN) {
            switch (code) {
                case KeyEvent.KEYCODE_DPAD_LEFT: move(-1, 0); break;
                case KeyEvent.KEYCODE_DPAD_RIGHT: move(1, 0); break;
                case KeyEvent.KEYCODE_DPAD_UP: move(0, -1); break;
                case KeyEvent.KEYCODE_DPAD_DOWN: move(0, 1); break;
                case KeyEvent.KEYCODE_BUTTON_A: if (event.getRepeatCount() == 0) confirm(); break;
                case KeyEvent.KEYCODE_BUTTON_B:
                case KeyEvent.KEYCODE_BACK:
                    if (selectingTarget) selectingTarget = false;
                    else setNavigating(false);
                    break;
                case KeyEvent.KEYCODE_BUTTON_START: setNavigating(false); break;
            }
        }
        return true;
    }
    boolean motion(MotionEvent event) {
        if (!navigating || (event.getSource() & InputDevice.SOURCE_JOYSTICK) == 0) return false;
        float x = event.getAxisValue(MotionEvent.AXIS_X), y = event.getAxisValue(MotionEvent.AXIS_Y);
        float hatX = event.getAxisValue(MotionEvent.AXIS_HAT_X), hatY = event.getAxisValue(MotionEvent.AXIS_HAT_Y);
        if (Math.abs(hatX) > .5f || Math.abs(hatY) > .5f) { x = hatX; y = hatY; }
        if (Math.abs(x) < .35f && Math.abs(y) < .35f) stickNeutral = true;
        else if (stickNeutral) {
            stickNeutral = false;
            if (Math.abs(x) >= Math.abs(y)) move(x > 0 ? 1 : -1, 0);
            else move(0, y > 0 ? 1 : -1);
        }
        return true;
    }
    @Override public void onDisplayAdded(int id) { handler.removeCallbacks(poll); handler.post(poll); }
    @Override public void onDisplayChanged(int id) { onDisplayAdded(id); }
    @Override public void onDisplayRemoved(int id) { onDisplayAdded(id); }

    private final class DashboardWindow extends Presentation {
        Dashboard dashboard;
        DashboardWindow(Context context, Display display) { super(context, display); }
        @Override protected void onCreate(Bundle bundle) {
            super.onCreate(bundle);
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE |
                    WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            dashboard = new Dashboard(getContext());
            setContentView(dashboard);
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN |
                    View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
            setOnDismissListener(dialog -> {
                activity.dualScreenSurface(false);
                setNavigating(false);
                if (window == this) window = null;
            });
        }
    }
    private final class Dashboard extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
        private float scale, left, top;
        Dashboard(Context context) { super(context); setBackgroundColor(Color.rgb(20, 12, 35)); }
        @Override protected void onSizeChanged(int w, int h, int oldW, int oldH) {
            scale = Math.min(w / 320f, h / 288f);
            left = (w - 320 * scale) / 2;
            top = (h - 288 * scale) / 2;
            activity.dualScreenSurface(w > 0 && h > 0);
        }
        private void text(Canvas canvas, String text, float x, float y, int color, float size) {
            paint.setColor(color); paint.setTextSize(size); paint.setStyle(Paint.Style.FILL);
            canvas.drawText(text, x, y, paint);
        }
        @Override protected void onDraw(Canvas canvas) {
            canvas.save(); canvas.translate(left, top); canvas.scale(scale, scale);
            text(canvas, "UNBOUND", 12, 15, 0xffcdb6ff, 11);
            text(canvas, navigating ? "Done / B" : ((state[0] & 2) != 0 ? "Assign Items / L3" : "Assign Items"), 218, 15, Color.WHITE, 9);
            if (sequence > 0 && state[6] >= 0) canvas.drawBitmap(bitmap, null, new RectF(0, 24, 320, 264), paint);
            else text(canvas, "Load Ocarina of Time or a supported Master Quest", 12, 140, Color.WHITE, 10);
            if (navigating && !selectingTarget) {
                paint.setColor(0xffcfadff); paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(1.5f);
                canvas.drawRoundRect(new RectF(18 + cell % 6 * 26, 102 + cell / 6 * 26,
                        44 + cell % 6 * 26, 128 + cell / 6 * 26), 3, 3, paint);
                paint.setStyle(Paint.Style.FILL);
            }
            if (selectingTarget) {
                paint.setColor(0xee25153b); canvas.drawRoundRect(new RectF(10, 204, 310, 261), 5, 5, paint);
                text(canvas, "Assign to:", 18, 217, Color.WHITE, 9);
                for (int i = 0; i < 7; ++i) {
                    int color = (state[4] & (1 << i)) == 0 ? 0xff777777 : i == target ? 0xffdfbaff : Color.WHITE;
                    text(canvas, labels[i].isEmpty() ? "Slot " + (i + 1) : labels[i], 18 + i * 41, 244, color, 9);
                }
            }
            text(canvas, navigating ? "Choose item → choose slot • A confirms • B returns" : "Live HUD & map • Touch Assign Items or use Dual Screen settings",
                    12, 280, 0xffd4c7e5, 9);
            canvas.restore();
        }
        @Override public boolean onTouchEvent(MotionEvent event) {
            if (event.getActionMasked() != MotionEvent.ACTION_UP) return true;
            float x = (event.getX() - left) / scale, y = (event.getY() - top) / scale;
            if (y < 24 && x >= 200) { if (state[1] != 0) setNavigating(!navigating); return true; }
            if (!navigating) return true;
            if (selectingTarget && y >= 220 && y <= 261 && x >= 10 && x < 307) {
                target = Math.min(6, (int)((x - 10) / 42)); confirm(); return true;
            }
            if (!selectingTarget && x >= 18 && x < 174 && y >= 102 && y < 206) {
                cell = Math.min(3, (int)((y - 102) / 26)) * 6 + Math.min(5, (int)((x - 18) / 26));
                confirm();
            }
            invalidate(); return true;
        }
    }
}
