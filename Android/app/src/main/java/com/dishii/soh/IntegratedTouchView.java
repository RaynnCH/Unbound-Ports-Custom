package com.dishii.soh;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorMatrix;
import android.graphics.ColorMatrixColorFilter;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.util.Log;
import android.util.SparseArray;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import java.util.ArrayList;

/** SOH adapter for Ocarina ReTuned's normalized layout/editor and pointer ownership. */
final class IntegratedTouchView extends View {
    private final MainActivity host;
    private final SharedPreferences preferences;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private Typeface iconTypeface;
    private final Drawable modernCross, modernCrossItems;
    private final RectF modernDpad = new RectF();
    private float lastDpadOpacity = -1;
    private ColorMatrixColorFilter dpadOpacityFilter;
    private final ArrayList<Control> controls = new ArrayList<>();
    private final SparseArray<Control> fingers = new SparseArray<>();
    private boolean swipeLook = true, swipeInvertY;
    private float swipeSens = 1f;
    private int swipePointer = -1;
    private float swipeLastX, swipeLastY, swipePendX, swipePendY;
    private final Runnable swipeTick = new Runnable() {
        @Override public void run() {
            if (swipePointer < 0) return;
            float range = 24f * getResources().getDisplayMetrics().density;
            float sx = Math.max(-1f, Math.min(1f, swipePendX / range * swipeSens));
            float sy = Math.max(-1f, Math.min(1f, swipePendY / range * swipeSens));
            swipePendX = 0; swipePendY = 0;
            host.integratedLook(sx, swipeInvertY ? -sy : sy, true);
            postOnAnimation(this);
        }
    };
    private void endSwipe() {
        if (swipePointer < 0) return;
        swipePointer = -1; removeCallbacks(swipeTick);
        host.integratedLook(0, 0, false);
    }
    private final RectF[] editorButtons = {new RectF(), new RectF(), new RectF(), new RectF(), new RectF(), new RectF(), new RectF()};
    private final float[] anchors = new float[32]; // B, three C items, four D-pad items, Navi/C-up, A action
    private TouchLayout placement = new TouchLayout(), saved;
    private int mode, dragPointer = -1, state;
    private int lastPublishedVisible = -1; // diagnostic transition log
    // Native-touch menu chrome state bits: pause touch, journal, save prompt.
    private static final int MENU_CHROME_MASK = (1 << 19) | (1 << 20) | (1 << 21);
    // TabbedRemake pause draws its own Back/OK bar, so the touch chrome pills stay off.
    private static final int MENU_TABBED_REMAKE_BIT = 1 << 22;
    private final RectF chromeBack = new RectF(), chromeOk = new RectF();
    private int chromePointer = -1, chromeAction; // owner finger; action 1=Back, 2=OK, 0=forwarded pointer
    private int chromePointer2 = -1; // second forwarded finger (map pinch); never a chrome action
    private int songsPointer = -1; // finger owned by the L3 Songs capsule / song menu
    private boolean chromeForwarded;
    private float chromeLastX, chromeLastY;
    private int[] bindings;
    private boolean enabled, shown = true, editing, floatingLeft = true, floatingRight = true, suspended, transparentSticks;
    private float scale = 1, opacity = .55f, unit = 1, left, top, right, bottom;
    private String selected = "";
    private float dragX, dragY;
    private Control dragged;
    private int resizeCorner = -1;
    private float resizeStartX, resizeStartY, resizeWidth, resizeHeight, resizeScale, fixedX, fixedY;
    private TouchLayout gestureStart;

    private static final class Control {
        final String key, label;
        final int mask, slot, color, stick;
        int action = -1; // bound game action (TouchBindings), -1 = fixed control
        final RectF bounds;
        int pointer = -1;
        float cx, cy, dx, dy;
        Control(String key, String label, int mask, int slot, int color, int stick, RectF bounds) {
            this.key = key; this.label = label; this.mask = mask; this.slot = slot; this.color = color;
            this.stick = stick; this.bounds = bounds; cx = bounds.centerX(); cy = bounds.centerY();
        }
    }

    IntegratedTouchView(MainActivity host) {
        super(host); this.host = host;
        preferences = host.getSharedPreferences("soh-integrated-touch-layouts", Context.MODE_PRIVATE);
        modernCross = host.getDrawable(R.drawable.modern_touch_cross).mutate();
        modernCrossItems = host.getDrawable(R.drawable.modern_touch_cross_items).mutate();
        try {
            paint.setTypeface(Typeface.createFromAsset(host.getAssets(), "fonts/FiraSansCondensed-Bold.ttf"));
        } catch (RuntimeException missingFont) {
            paint.setTypeface(Typeface.create("sans-serif-condensed", Typeface.BOLD));
        }
        try {
            iconTypeface = Typeface.createFromAsset(host.getAssets(), "fonts/MaterialSymbolsRounded-Regular.ttf");
        } catch (RuntimeException missingFont) { iconTypeface = null; }
        setFocusable(false); setClickable(true); setContentDescription("Integrated touch controller");
        setVisibility(GONE);
    }

    void configure(int nextMode, boolean enabled, boolean floatingLeft, boolean floatingRight, float scale, float opacity, boolean transparentSticks) {
        if (mode != nextMode) {
            cancelInputs(); editing = false; mode = nextMode;
            placement = TouchLayout.decode(preferences.getString(placementKey(), ""));
            shown = true;
        }
        // Classic (0) keeps this view alive as a songs-only bridge: it draws
        // nothing and consumes only capsule/song-panel taps, every other
        // finger falls through to the Classic overlay underneath. GONE here
        // is why the L3 Songs capsule could never be tapped on Classic.
        boolean nextEnabled = enabled;
        if (nextEnabled != this.enabled && mode == nextMode) cancelInputs();
        this.enabled = nextEnabled;
        bindings = host.integratedTouchBindings(mode);
        this.floatingLeft = floatingLeft;
        this.floatingRight = floatingRight;
        this.transparentSticks = transparentSticks;
        this.scale = Math.max(.75f, Math.min(1.5f, scale));
        this.opacity = Math.max(.15f, Math.min(1, opacity));
        setVisibility(this.enabled ? VISIBLE : GONE);
        // No cancelInputs() here: configure() also runs on unrelated settings callbacks, and
        // cancelling wipes queued menu taps. Mode/enabled changes above already cancelled.
        layoutControls(); invalidate();
    }

    // Mode 4 moved onto the exact GameCube (mode 2) geometry in fix4, then
    // B/X swapped sides, and fix15 re-anchored triggers/LB/D-pad/bar/eye:
    // saved positions from any older dress would override the slots and
    // hide the new anchors, so mode 4 placements live under a versioned
    // key (preset4 -> preset4gc -> preset4gc2 -> preset4gc3). The editor
    // still works the same; Reset returns to the default basis.
    private String placementKey() { return mode == 4 ? "preset4gc3" : "preset" + mode; }

    void resume() { suspended = false; invalidate(); }
    void suspend() { suspended = true; if (editing) finishEditing(false); cancelInputs(); host.integratedTouchReset(); }
    boolean cancelEditing() { if (!editing) return false; finishEditing(false); return true; }
    void startEditing() {
        if (!enabled || editing) return;
        cancelInputs(); saved = placement.copy(); editing = true; selected = "";
        layoutControls(); invalidate();
        announceForAccessibility("Drag controls to move them. Add brings back a removed control, Remove hides the selected one, minus and plus resize it, corner handles also resize. Save, Reset and Cancel are at the top.");
    }
    private void finishEditing(boolean save) {
        if (save) preferences.edit().putString(placementKey(), placement.encode()).apply();
        else placement = saved;
        editing = false; dragged = null; dragPointer = -1; resizeCorner = -1; gestureStart = null;
        cancelInputs(); layoutControls(); invalidate();
    }

    private void add(String key, String label, int mask, int slot, int color,
                     float x, float y, float width, float height, int stick) {
        int bindingIndex = TouchBindings.index(key);
        int boundAction = -1;
        if (bindingIndex >= 0 && bindings != null && bindings.length == TouchBindings.KEYS.length) {
            int action = bindings[bindingIndex];
            boundAction = action;
            if (action == 0 && !editing) return;
            if (key.equals("fairy") && action != TouchBindings.NAVI && mode != 4) label = "Item";
            mask = TouchBindings.mask(action, (state & 4) != 0, (state & 64) != 0);
            slot = TouchBindings.slot(action, (state & 4) != 0);
        }
        float[] p = modern() && isDpadDirection(key) ? null : placement.get(key);
        float s = p == null ? 1 : p[2];
        boolean sharedFooter = modern() && (key.equals("settings") || key.equals("start") ||
                key.equals("map") || key.equals("cu"));
        // Modern's other controls use ReTuned's 16-unit margin. This shared row
        // uses GameCube's 12-unit margin too, including at larger UI scales.
        float adjustment = sharedFooter ? 4*unit : 0;
        float insetLeft=left-adjustment,insetRight=right-adjustment,insetTop=top-adjustment,insetBottom=bottom-adjustment;
        float w = Math.min(width * unit * s, getWidth() - insetLeft - insetRight);
        float h = Math.min(height * unit * s, getHeight() - insetTop - insetBottom);
        float cx = p == null ? x * getWidth() : p[0] * getWidth();
        float cy = p == null ? y * getHeight() : p[1] * getHeight();
        cx = Math.max(insetLeft + w/2, Math.min(getWidth() - insetRight - w/2, cx));
        cy = Math.max(insetTop + h/2, Math.min(getHeight() - insetBottom - h/2, cy));
        Control control = new Control(key, label, mask, slot, color, stick, new RectF(cx-w/2,cy-h/2,cx+w/2,cy+h/2));
        control.action = boundAction;
        controls.add(control);
    }
    private void face(String key, String label, int mask, int slot, int color, float x, float y, float size) {
        add(key, label, mask, slot, color, x, y, size, size, -1);
    }
    private void dockedFace(String key, String label, int mask, int slot, int color,
                            float rightOffset, float bottomOffset, float size) {
        // Dusklight's GameCube cluster uses fixed edge offsets instead of stretching
        // the button spacing with the display's aspect ratio. Saved centers still win.
        face(key,label,mask,slot,color,
                (getWidth()-(rightOffset+size/2)*unit)/getWidth(),
                (getHeight()-(bottomOffset+size/2)*unit)/getHeight(),size);
    }

    private int ringPointer = -1;     // finger dragging on the item strip (or on the size slider)
    private float stripStartX;         // where that drag started
    private int stripBase;             // item that was selected when the drag started (or was tapped)
    private int stripCount;
    // Quick-select size from the HUD slider (percent, 70..180; 125 = first-run default). Refreshed
    // from native on every strip/ring/slider touch; the strip and ring geometry below scales with it.
    private int quickSizePercent = 125;
    private float quickScale() { return quickSizePercent / 100f; }
    /** Distance between strip slot centres at the current slider size. Same formula (including the
     *  narrow-screen cap) as QuickStripSpacing in RemakeControlsOverlay. */
    private float stripSpacing() {
        float h = getHeight(), s = quickScale();
        float cap = Math.max(.18f, getWidth() / (4f * h) - .042f * s);
        return h * Math.min(.266f * s, cap);
    }
    /** The item strip (OoT Remake style) is centred at (W/2, .47H); at 100% size slots are .266H apart
     *  and .168H wide, both scaled by the HUD size slider. Keep in sync with RemakeControlsOverlay.
     *  Returns the strip offset (-3..3) of the slot under (x,y), or MIN_VALUE. */
    private int stripOffsetAt(float x, float y) {
        float h = getHeight(), spacing = stripSpacing(), half = h*.168f*quickScale()*.6f;
        if (Math.abs(y - h*.47f) > half) return Integer.MIN_VALUE;
        int k = Math.round((x - getWidth()*.5f) / spacing);
        if (k < -3 || k > 3 || Math.abs(x - (getWidth()*.5f + k*spacing)) > half) return Integer.MIN_VALUE;
        return k;
    }
    private void stripSelect(int index) {
        if (stripCount <= 0) return;
        host.integratedRingSelect(((index % stripCount) + stripCount) % stripCount);
    }
    private boolean stripMoved;       // the drag moved far enough to count as a slide, not a tap
    private int stripTapOffset;        // slot that was pressed; picked on release if the finger did not slide
    private boolean stripRing; private int stripRingStart; private boolean stripRingMoved;        // true while the drag is on the ring (not the slide strip)
    /** Item index under (x,y) on the quick-select ring (centre = screen centre, radius .30*H at 100%
     *  size, scaled by the HUD size slider and capped at .34*H), or -1. Keep in sync with
     *  QuickRingRadius in RemakeControlsOverlay. */
    private int ringIndexAt(float x, float y, int count) {
        float dx = x - getWidth()*.5f, dy = y - getHeight()*.5f;
        float radius = getHeight() * Math.min(.30f * quickScale(), .34f);
        float dist = (float)Math.hypot(dx, dy);
        if (count <= 0 || dist < radius*.30f || dist > radius*1.7f) return -1;
        double angle = Math.atan2(dy, dx) + Math.PI/2; // 0 = straight up, clockwise
        if (angle < 0) angle += 2*Math.PI;
        return (int)Math.round(angle / (2*Math.PI/count)) % count;
    }
    /** Starts a drag on the strip (Slide style: tapping a neighbouring slot selects it, dragging moves one item per
     *  slot width) or on the ring (Ring style: tap or slide on the circle). */
    private boolean stripBegin(float x, float y) {
        int[] info = host.integratedTouchRing();
        if (info == null || info.length < 2 || info[0] <= 0) return false;
        stripCount = info[0];
        if (info.length >= 4) quickSizePercent = Math.max(70, Math.min(180, info[3]));
        if (info.length >= 3 && info[2] == 1) {
            int hit = ringIndexAt(x, y, stripCount);
            if (hit < 0) return false;
            stripRing = true; stripRingStart = hit; stripRingMoved = false; host.integratedRingSelect(hit);
            return true;
        }
        stripRing = false;
        int k = stripOffsetAt(x, y);
        if (k == Integer.MIN_VALUE) return false;
        // Pressing does not pick anything yet: a slide moves the focus, a plain tap picks the slot on release.
        stripStartX = x;
        stripBase = Math.max(info[1], 0);
        stripTapOffset = k; stripMoved = false;
        return true;
    }
    private void stripDrag(float x, float y) {
        if (stripRing) {
            int hit = ringIndexAt(x, y, stripCount);
            if (hit >= 0) { if (hit != stripRingStart) stripRingMoved = true; host.integratedRingSelect(hit); }
            return;
        }
        // Dragging left slides the strip left, i.e. towards the next item (like the original R button).
        if (!stripMoved && Math.abs(x - stripStartX) < getHeight()*.04f) return;
        stripMoved = true;
        stripSelect(stripBase - Math.round((x - stripStartX) / stripSpacing()));
    }
    private boolean stripSlider;       // true while the ring finger is dragging the size slider
    private boolean stripSliderStep;   // gesture started on - / + : one 5% step, moves are ignored
    /** Size slider pill at the top centre of the quick-select HUD ("Size - [track] + 125%"), drawn by
     *  RemakeControlsOverlay.DrawQuickSizeSlider: centre (W/2, .0825H), half width .42H, track from
     *  -.21H to +.21H mapping to 70..180%, - / + buttons at -/+ .265H stepping 5%. Keep in sync.
     *  A second finger drags it while LB stays held; the size applies live and is saved on release. */
    private boolean sliderBegin(float x, float y) {
        float h = getHeight(), cx = getWidth()*.5f, cy = h*.0825f;
        if (Math.abs(y - cy) > h*.055f || Math.abs(x - cx) > h*.44f) return false;
        int[] info = host.integratedTouchRing();
        if (info != null && info.length >= 4) quickSizePercent = Math.max(70, Math.min(180, info[3]));
        stripSlider = true;
        stripSliderStep = Math.abs(Math.abs(x - cx) - h*.265f) < h*.035f;
        sliderApply(x, false, true);
        return true;
    }
    private void sliderApply(float x, boolean commit, boolean initial) {
        float h = getHeight(), cx = getWidth()*.5f;
        // The - / + buttons step once (on the initial touch) from the current value instead of
        // jumping to an end of the track; a track drag maps the finger position onto the range.
        // Commit (release) keeps the last value and only asks native to save it.
        if (!commit && stripSliderStep) {
            if (initial) quickSizePercent += x < cx ? -5 : 5;
        } else if (!commit) {
            float t = (x - (cx - h*.21f)) / (h*.42f);
            quickSizePercent = Math.round(70f + Math.max(0f, Math.min(1f, t)) * 110f);
        }
        quickSizePercent = Math.max(70, Math.min(180, quickSizePercent));
        host.integratedQuickSelectSize(quickSizePercent, commit);
    }
    /** ReDemake style while an ocarina song is being played: A, C-down, C-right, C-left, C-up are the five notes. */
    private boolean ocarinaNotes() { return mode == 4 && (state & 128) != 0 && (state & 1) == 0; }
    private static boolean isNoteKey(String key) {
        return key.equals("a") || key.equals("cd") || key.equals("cr") || key.equals("cl") || key.equals("fairy");
    }
    private boolean ringOpen() { return mode == 4 && (state & (1<<18)) != 0 && (state & 1) == 0; }

    // A native-touch menu owns the screen: gameplay controls hide and
    // touches forward to native as menu pointers. The layout itself stays
    // published visible (publishLayout) so native `active` does not flap
    // and eat held/pending input at every menu transition. This
    // must NOT exclude TabbedRemake: TabbedRemake draws its own Back/OK bar, but it still
    // needs the gameplay controls gone and its taps forwarded.
    private boolean menuTouchActive() {
        return (state & MENU_CHROME_MASK) != 0 && (state & 1) == 0 && !editing;
    }
    // Only the Back/OK pills (and their hit rects) are suppressed under TabbedRemake.
    private boolean chromePillsActive() {
        return menuTouchActive() && (state & MENU_TABBED_REMAKE_BIT) == 0;
    }
    // OK/Back berkelompok di kanan-bawah seperti footer pause Bluetufie
    // ("Select (A)" lalu "Back (B)"): icon kecil berwarna tombol HUD layout
    // aktif + tulisan OK/Back, bukan lingkaran besar di dua sudut.
    // Aksi yang dikirim (1=Back, 2=OK) tidak berubah.
    private void layoutChrome() {
        float h = 52*unit, gap = 10*unit, bottomEdge = getHeight()-bottom;
        float okW = 84*unit, backW = (state & (1 << 29)) != 0 ? 128*unit : 104*unit;
        float rightEdge = getWidth()-right;
        chromeBack.set(rightEdge-backW, bottomEdge-h, rightEdge, bottomEdge);
        chromeOk.set(rightEdge-backW-gap-okW, bottomEdge-h, rightEdge-backW-gap, bottomEdge);
    }
    private void drawChrome(Canvas canvas) {
        // Colours match each layout's face buttons in layoutControls().
        int okColor = mode == 1 ? 0xff346bcc : mode == 3 ? 0xff426e54 : 0xff22707b;
        // ReDemake: Back is the physical B button, so the pill is the red B
        // icon (not the blue-grey X attack slot).
        int backColor = mode == 1 ? 0xff38a05f
                : mode == 3 ? 0xff85535b : 0xffa13d42;
        // Icons follow the touch slot carrying the A/B action (button swap
        // included), in the HUD glyph family; static identity as fallback.
        drawChromeButton(canvas, chromeOk, chromeIcon(TouchBindings.ACTION_A, "A"), "OK", okColor,
                chromeAction == 2);
        drawChromeButton(canvas, chromeBack,
                chromeIcon(mode == 4 ? TouchBindings.EXTRA_L : TouchBindings.SWORD_B, "B"),
                (state & (1 << 29)) != 0 ? "Kembali" : "Back",
                backColor, chromeAction == 1);
    }
    private String chromeIcon(int action, String fallback) {
        for (Control c : controls) if (c.action == action) return glyphLabel(c);
        return fallback;
    }
    private void drawChromeButton(Canvas canvas, RectF bounds, String icon, String label, int color, boolean pressed) {
        float cx = bounds.left + 18*unit, cy = bounds.centerY(), r = 13*unit;
        paint.setStyle(Paint.Style.FILL);
        paint.setColor((color & 0xffffff) | (Math.round(255*opacity*(pressed ? .95f : .80f)) << 24));
        canvas.drawCircle(cx, cy, r, paint);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth((pressed ? 2.5f : 1.5f)*unit);
        paint.setColor(pressed ? 0xffffffff : ((Math.round(opacity*200) << 24) | 0xffffff));
        canvas.drawCircle(cx, cy, r - paint.getStrokeWidth()/2, paint);
        paint.setStyle(Paint.Style.FILL); paint.setColor(Color.WHITE);
        paint.setTextAlign(Paint.Align.CENTER); paint.setTextSize(15*unit);
        canvas.drawText(icon, cx, cy-(paint.ascent()+paint.descent())/2, paint);
        paint.setTextAlign(Paint.Align.LEFT); paint.setTextSize(16*unit);
        paint.setColor((Math.round(255*opacity) << 24) | 0xf2e8d0);
        canvas.drawText(label, bounds.left + 36*unit, cy-(paint.ascent()+paint.descent())/2, paint);
    }
    private void sendChromePointerNormalized(float x, float y, int phase, int pointerId) {
        chromeLastX = x; chromeLastY = y;
        try { host.integratedTouchPointer(x, y, phase, pointerId); }
        catch (UnsatisfiedLinkError notYetImplemented) { }
    }
    private void sendChromePointer(float x, float y, int phase, int pointerId) {
        sendChromePointerNormalized(
                Math.max(0f, Math.min(1f, x/Math.max(1, getWidth()))),
                Math.max(0f, Math.min(1f, y/Math.max(1, getHeight()))), phase, pointerId);
    }
    // One owner finger: chrome buttons fire their action, everything else is forwarded
    // to native as a normalized pointer. A second forwarded finger is also sent (map
    // pinch zoom); it never fires a chrome action. Further fingers are swallowed, and
    // the owner's release stays swallowed even if the chrome ended mid-gesture.
    private boolean chromeTouch(MotionEvent e) {
        int action = e.getActionMasked(), index = e.getActionIndex(), id = e.getPointerId(index);
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                if (!menuTouchActive()) return true;
                float x = e.getX(index), y = e.getY(index);
                if (chromePointer >= 0) {
                    // Back/OK pills win even while another finger scrolls the panel.
                    if (chromePillsActive() && (chromeBack.contains(x, y) || chromeOk.contains(x, y))) {
                        try { host.integratedTouchMenuAction(chromeBack.contains(x, y) ? 1 : 2); }
                        catch (UnsatisfiedLinkError notYetImplemented) { }
                        return true;
                    }
                    if (chromeForwarded && chromePointer2 < 0 && id != chromePointer) {
                        chromePointer2 = id;
                        sendChromePointer(x, y, 0, id);
                    }
                    return true;
                }
                chromePointer = id;
                if (chromePillsActive() && chromeBack.contains(x, y)) chromeAction = 1;
                else if (chromePillsActive() && chromeOk.contains(x, y)) chromeAction = 2;
                if (chromeAction != 0) {
                    try { host.integratedTouchMenuAction(chromeAction); }
                    catch (UnsatisfiedLinkError notYetImplemented) { }
                } else {
                    chromeForwarded = true;
                    sendChromePointer(x, y, 0, id);
                }
                invalidate();
                return true;
            }
            case MotionEvent.ACTION_MOVE: {
                if (chromeForwarded) {
                    int owner = e.findPointerIndex(chromePointer);
                    if (owner >= 0) sendChromePointer(e.getX(owner), e.getY(owner), 1, chromePointer);
                    if (chromePointer2 >= 0) {
                        int second = e.findPointerIndex(chromePointer2);
                        if (second >= 0) sendChromePointer(e.getX(second), e.getY(second), 1, chromePointer2);
                    }
                }
                return true;
            }
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP: {
                if (id == chromePointer2) {
                    if (chromeForwarded) sendChromePointer(e.getX(index), e.getY(index), 2, id);
                    chromePointer2 = -1;
                } else if (id == chromePointer) {
                    if (chromeForwarded) sendChromePointer(e.getX(index), e.getY(index), 2, id);
                    chromeForwarded = false; chromePointer = -1; chromeAction = 0;
                    invalidate();
                }
                return true;
            }
            case MotionEvent.ACTION_CANCEL: {
                if (chromeForwarded) {
                    sendChromePointer(e.getX(index), e.getY(index), 3, chromePointer);
                    if (chromePointer2 >= 0) sendChromePointer(e.getX(index), e.getY(index), 3, chromePointer2);
                }
                chromeForwarded = false; chromePointer = -1; chromePointer2 = -1; chromeAction = 0;
                invalidate();
                return true;
            }
            default:
                return true;
        }
    }

    // Only Modern (3) is "modern": ReDemake (4) is built on the GameCube (2)
    // basis, so margins, D-pad, sticks and the eye follow mode 2 exactly.
    private boolean modern() { return mode == 3; }

    private void layoutControls() {
        controls.clear();
        if (getWidth() <= 0 || getHeight() <= 0 || !enabled) return;
        if (mode == 0) { publishLayout(); return; } // Classic: songs bridge only, no controls of our own
        float density = getResources().getDisplayMetrics().density;
        float effectiveScale = scale * Math.max(.82f, Math.min(1.35f, getHeight()/(390*density)));
        // GameCube/ReDemake geometry is edge-anchored in units: cap the
        // effective scale (~1.15) so large scale + tall screen cannot push
        // the cluster/bar into each other. Other modes keep the old range.
        if (mode == 2 || mode == 4) effectiveScale = Math.min(1.15f, effectiveScale);
        unit = density * effectiveScale;
        left = right = bottom = top = (modern() ? 16 : 12) * unit;
        WindowInsets insets = getRootWindowInsets();
        if (insets != null && android.os.Build.VERSION.SDK_INT >= 30) {
            android.graphics.Insets safe = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            left += safe.left; right += safe.right; top += safe.top; bottom += safe.bottom;
        }
        layoutChrome();
        final int gray = 0xff626b78, yellow = 0xffdfb52b;
        if (shown || editing) {
            if (mode == 1) {
                face("a", "A", 0x8000, 9, 0xff346bcc, .79f,.80f,52);
                face("b", "B", 0x4000, 0, 0xff38a05f, .70f,.69f,44);
                face("cl", "◀", 2, 1, yellow, .84f,.54f,36);
                face("cd", "▼", 4, 2, yellow, .90f,.66f,36);
                face("cr", "▶", 1, 3, yellow, .96f,.54f,36);
                face("cu", "▲", 8, 8, yellow, .90f,.42f,36);
                add("z", "Z", 0x2000,-1,gray,.055f,.30f,64,32,-1);
                add("l", "L", 0x20,-1,gray,.055f,.40f,64,30,-1);
                add("r", "R", 0x10,-1,gray,.945f,.30f,64,32,-1);
            } else if (mode == 2) {
                dockedFace("a", "A",0x8000,9,0xff22707b,62,64,74);
                dockedFace("b", "B",0x4000,0,0xffa13d42,158,48,58);
                dockedFace("cl", "Y",2,1,0xff715b96,124,138,58);
                dockedFace("cr", "X",1,3,0xff537397,28,144,58);
                // Top-anchored triggers (centres 41/95 units from the top,
                // 63 from the safe edge); Extra/LB aligned under L at 95.
                // Keep in sync with TouchHudLayout.h style 2.
                float triggerLX=(left+51*unit)/getWidth(), triggerRX=(getWidth()-right-51*unit)/getWidth();
                add("cd", "Z",4,2,0xff764f9e,triggerRX,95*unit/getHeight(),78,46,-1);
                face("cu", "C↑", 8,8,yellow,(getWidth()-right-164*unit)/getWidth(),
                        (getHeight()-bottom-198*unit)/getHeight(),28);
                add("z", "L",0x2000,-1,gray,triggerLX,41*unit/getHeight(),78,46,-1);
                add("r", "R",0x10,-1,gray,triggerRX,41*unit/getHeight(),78,46,-1);
                add("l", "Extra",0x20,-1,gray,triggerLX,95*unit/getHeight(),52,27,-1);
            } else if (mode == 4) {
                // ReDemake = the GameCube (mode 2) layout itself: same slots,
                // offsets, sizes and colours as the mode 2 block above. Only
                // the key in each slot changes so the ReDemake functions stay
                // synced (bindings/remap/ocarina notes follow the key):
                // A slot = a (Action), left-of-A slot = b (X Attack), Y
                // slot = cd (Jump), old X slot = l (B Put Away), Z pill =
                // fairy (use item,
                // ItemDown like GameCube's Z), C-up slot = cr (next quick
                // item, ocarina note), L pill = z (Target, as GameCube),
                // R pill = r (quick item), Extra slot = cl (LB quick-select
                // hold). Keep in sync with TouchHudLayout.h style 4.
                dockedFace("a", "A",0x8000,9,0xff22707b,62,64,74);
                // B and X swapped sides (sword left of A, Put Away where X
                // was); bindings are untouched, only the dock offsets move.
                dockedFace("b", "X",0x4000,0,0xff537397,158,48,58);
                dockedFace("cd", "Y",4,2,0xff715b96,124,138,58);
                dockedFace("l", "B",0x20,-1,0xffa13d42,28,144,58);
                float triggerLX=(left+51*unit)/getWidth(), triggerRX=(getWidth()-right-51*unit)/getWidth();
                add("fairy", "Z",8,8,0xff764f9e,triggerRX,95*unit/getHeight(),78,46,-1);
                // Next-item anchored to the face cluster, not screen fractions.
                face("cr", "\u25b6", 1,3,yellow,(getWidth()-right-164*unit)/getWidth(),
                        (getHeight()-bottom-198*unit)/getHeight(),28);
                add("z", "L",0x2000,-1,gray,triggerLX,41*unit/getHeight(),78,46,-1);
                add("r", "R",0x10,-1,gray,triggerRX,41*unit/getHeight(),78,46,-1);
                add("cl", "LB",2,1,gray,triggerLX,95*unit/getHeight(),52,27,-1);
            } else {
                // Match ReTuned's Nintendo/Modern preset in density-independent,
                // edge-anchored coordinates rather than stretching a diamond.
                float[] face=TouchLayout.modernFaceCenters(getWidth(),getHeight(),right,bottom,unit);
                face("a","A",0x8000,9,0xff426e54,face[0]/getWidth(),face[1]/getHeight(),44);
                face("b","B",0x4000,0,0xff85535b,face[2]/getWidth(),face[3]/getHeight(),44);
                face("cl","X",2,1,0xff4d6d91,face[4]/getWidth(),face[5]/getHeight(),44);
                face("cd","Y",4,2,0xff918157,face[6]/getWidth(),face[7]/getHeight(),44);
                float lx=(left+31.5f*unit)/getWidth(), rx=(getWidth()-right-31.5f*unit)/getWidth();
                add("z","ZL",0x2000,-1,gray,lx,.28f,63,34.5f,-1);
                add("l","L",0x20,-1,gray,lx,.40f,63,34.5f,-1);
                add("cr","ZR",1,3,gray,rx,.28f,63,34.5f,-1);
                add("r","R",0x10,-1,gray,rx,.40f,63,34.5f,-1);
            }
            // D-pad items use SOH's four existing extra equipment slots.
            if (modern()) {
                float padTop=TouchLayout.modernDpadTop(getHeight(),top,bottom,unit);
                add("pad","D-pad",0,-1,gray,(left+42*unit)/getWidth(),(padTop+42*unit)/getHeight(),84,84,-1);
                modernDpad.set(find("pad").bounds);
                float arm=modernDpad.width()/3, armUnits=arm/unit;
                face("du","▲",0x800,4,gray,modernDpad.centerX()/getWidth(),(modernDpad.top+arm/2)/getHeight(),armUnits);
                face("dd","▼",0x400,5,gray,modernDpad.centerX()/getWidth(),(modernDpad.bottom-arm/2)/getHeight(),armUnits);
                face("dl","◀",0x200,6,gray,(modernDpad.left+arm/2)/getWidth(),modernDpad.centerY()/getHeight(),armUnits);
                face("dr","▶",0x100,7,gray,(modernDpad.right-arm/2)/getWidth(),modernDpad.centerY()/getHeight(),armUnits);
            } else {
                // Left-anchored D-pad: centre left+46 units, step 32, y=.48H.
                float dpadX=(left+46*unit)/getWidth(), dpadY=.48f;
                face("du","▲",0x800,4,gray,dpadX,dpadY-32*unit/getHeight(),28);
                face("dd","▼",0x400,5,gray,dpadX,dpadY+32*unit/getHeight(),28);
                face("dl","◀",0x200,6,gray,dpadX-32*unit/getWidth(),dpadY,28);
                face("dr","▶",0x100,7,gray,dpadX+32*unit/getWidth(),dpadY,28);
            }
            if (mode == 4) {
                // Bottom utility bar, the one addition to the GameCube basis:
                // Pause, first-person look, Map page, Quest Journal, Navi,
                // Settings, centred on the GameCube footer row so it clears
                // the left stick and the face cluster. Aim/Map/Journal/Navi
                // send semantic masks TouchHud_SetButton translates to real
                // actions; Pause keeps its Start binding.
                float barY=(getHeight()-bottom-20*unit)/getHeight();
                String[] barKeys={"start","aim","openmap","journal","navi","settings"};
                String[] barLabels={"Pause","Aim","Map","Journal","Navi","Settings"};
                int[] barMasks={0x1000,0x40000,0x100000,0x80000,0x20000,0};
                // Segment width clamps to the free row between the move
                // stick (.15W + 66 units) and the X button (216 units from
                // the right edge), 40..52 units, centred in that gap.
                float gapLeft=.15f*getWidth()+66*unit+8*unit;
                float gapRight=getWidth()-216*unit-8*unit;
                float segment=Math.max(40f,Math.min(52f,(gapRight-gapLeft)/6/unit));
                float barCx=(gapLeft+gapRight)/2;
                for (int i=0;i<barKeys.length;i++)
                    add(barKeys[i],barLabels[i],barMasks[i],-1,0xff141a24,
                            (barCx+(i-2.5f)*segment*unit)/getWidth(),barY,segment,36,-1);
            } else {
                add("start","Start",0x1000,-1,gray,.54f,.925f,54,22,-1);
                add("settings","Settings",0,-1,gray,.43f,.925f,58,22,-1);
            }
            if (mode != 4 && (mode >= 2 || (mode == 1 && (state & 32) != 0))) {
                Control start = find("start"), settings = find("settings");
                float gap = start != null && settings != null
                        ? Math.max(8*unit,start.bounds.left-settings.bounds.right) : 8*unit;
                float mapX = start == null ? .63f : (start.bounds.right+gap+18*unit)/getWidth();
                float mapY = start == null ? .91f : start.bounds.centerY()/getHeight();
                add("map","Map",0x10000,-1,gray,mapX,mapY,36,28,-1);
                if (mode == 2 || mode == 3) { // ReDemake (4) has no Fairy/C-up footer button
                    float fairyX = settings == null ? .28f : (settings.bounds.left-gap-18*unit)/getWidth();
                    float fairyY = settings == null ? .91f : settings.bounds.centerY()/getHeight();
                    add(mode==3?"cu":"fairy","Fairy",8,8,gray,fairyX,fairyY,36,28,-1);
                }
            }
            add("move","Move",0,-1,gray,modern()?(left+75*unit)/getWidth():.15f,
                    modern()?(getHeight()-bottom-75*unit)/getHeight():.80f,modern()?150:132,modern()?150:132,0);
            if (mode != 1 || editing || (state & 16) != 0)
                add("look","Look",0,-1,gray,mode==3?.62f:.59f,mode==3?.62f:.69f,modern()?150:120,modern()?150:120,1);
        }
        float eyeSize=modern()?30:28;
        face("eye","◉",0,-1,gray,(getWidth()-right-eyeSize/2*unit)/getWidth(),
                (getHeight()-bottom-eyeSize/2*unit)/getHeight(),eyeSize);
        publishLayout();
    }


    private void publishLayout() {
        java.util.Arrays.fill(anchors, 0);
        boolean naviUtilityIcon = false;
        for (Control c : controls) if (c.slot >= 0 && placement.isVisible(c.key)) {
            anchors[c.slot*3] = c.bounds.centerX()/getWidth();
            anchors[c.slot*3+1] = c.bounds.centerY()/getHeight();
            anchors[c.slot*3+2] = Math.min(c.bounds.width(), c.bounds.height())*.76f/getHeight();
            if (c.slot == 8) naviUtilityIcon = true; // icon anchors to the button bound to Navi, wherever it is
        }
        host.setRegularHudVisible(enabled && !shown && !editing);
        // Not menuTouchActive(): hiding the layout for pause/journal made
        // native `active` flap and ate held/pending input at transitions.
        // Gameplay input is gated natively (menu bit / explicit resets);
        // the anchors stay published so item icons keep their places.
        boolean visible = enabled && mode > 0 && shown && !editing && !suspended && (state & 1) == 0;
        if (lastPublishedVisible != (visible ? 1 : 0)) {
            lastPublishedVisible = visible ? 1 : 0;
            Log.i("SoH", "touch publish visible=" + visible + " mode=" + mode + " state=" + state
                    + " menuTouch=" + menuTouchActive() + " shown=" + shown + " editing=" + editing
                    + " suspended=" + suspended);
        }
        if (mode > 0 && getWidth() > 0 && getHeight() > 0) {
            Control map = find("map");
            float mapRight = map != null ? map.bounds.right / getWidth() : .68f;
            float diamondBottom = 0;
            for (Control c : controls) {
                if (placement.isVisible(c.key) && (c.key.equals("a") || c.key.equals("b") || c.key.equals("cl") ||
                        c.key.equals("cd") || (mode != 3 && c.key.equals("cr")))) {
                    diamondBottom = Math.max(diamondBottom, c.bounds.bottom / getHeight());
                }
            }
            anchors[30] = (1f + mapRight) * .5f;
            anchors[31] = (1f + (diamondBottom > 0 ? diamondBottom : .89f)) * .5f;
        }
        host.setRegularHudVisible(enabled && !shown && !editing);
        host.integratedTouchLayout(anchors, enabled && shown && !editing && !suspended && (state & 1) == 0, naviUtilityIcon);
    }

    private void release(Control c) {
        if (c.stick == 0) host.integratedTouchStick(0,0);
        else if (c.stick == 1) host.integratedLook(0,0,false);
        else if (c.mask != 0) host.integratedTouchButton(c.mask,false);
        c.pointer = -1; c.dx = c.dy = 0;
    }
    private void cancelInputs() {
        for (int i=0;i<fingers.size();i++) release(fingers.valueAt(i));
        fingers.clear(); endSwipe();
        host.integratedTouchReset();
        // End a forwarded chrome gesture after the reset, so the cancel actually reaches native;
        // the owner id stays so its release is swallowed.
        if (chromeForwarded) {
            chromeForwarded = false;
            sendChromePointerNormalized(chromeLastX, chromeLastY, 3, chromePointer);
            if (chromePointer2 >= 0) {
                sendChromePointerNormalized(chromeLastX, chromeLastY, 3, chromePointer2);
                chromePointer2 = -1;
            }
        }
        chromePointer = -1; chromeAction = 0; // owner must not swallow the next context's first tap
    }
    private void move(Control c, float x, float y) {
        float radius = Math.min(c.bounds.width(),c.bounds.height())*.34f;
        c.dx=(x-c.cx)/radius; c.dy=(y-c.cy)/radius;
        float length=(float)Math.hypot(c.dx,c.dy);
        if(length>1){c.dx/=length;c.dy/=length;}
        if(c.stick==0) host.integratedTouchStick(Math.round(c.dx*85),Math.round(-c.dy*85));
        else host.integratedLook(c.dx,c.dy,true);
    }
    private boolean isFloating(Control c) {
        return c.stick == 0 ? floatingLeft : c.stick == 1 && floatingRight;
    }

    // Plain GameCube-style chip: one flat fill and a single thin ring.
    // No inner rings, diamonds, triangles or other ornament -- the old
    // gold double-ring decoration read as clutter at button size.
    private void drawOrnamentChip(Canvas canvas, Control c, boolean down, int alpha, boolean hasContent,
                                  boolean footer, boolean round, boolean transparentBase) {
        boolean face = c.label.length() == 1 && "ABXY".contains(c.label);
        int fill = down ? 0x3a4a34 : face ? (c.color & 0xffffff) : footer ? 0x141a24 : 0x10141c;
        int fillAlpha = hasContent ? Math.min(alpha, 40) : face ? Math.round(alpha * .58f) : Math.round(alpha * .8f);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(transparentBase ? Color.TRANSPARENT : fill | (fillAlpha << 24));
        if (round) canvas.drawOval(c.bounds, paint);
        else canvas.drawRoundRect(c.bounds, c.bounds.height() / 2, c.bounds.height() / 2, paint);
        if (transparentBase) return;
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth((editing && selected.equals(c.key) ? 2.5f : 1.5f) * unit);
        paint.setColor(editing && selected.equals(c.key) ? 0xffffcf64
                : (Math.round(opacity * 200) << 24) | 0xffffff);
        RectF ring = new RectF(c.bounds);
        ring.inset(paint.getStrokeWidth() / 2, paint.getStrokeWidth() / 2);
        if (round) canvas.drawOval(ring, paint);
        else canvas.drawRoundRect(ring, ring.height() / 2, ring.height() / 2, paint);
    }

    // ReDemake (mode 4) renders exactly like GameCube (mode 2): the same
    // ornament chips, stick knobs and lettering. Only the bottom utility
    // bar below is drawn specially.
    private static boolean isBarKey(String key) {
        return key.equals("start") || key.equals("aim") || key.equals("openmap") ||
               key.equals("journal") || key.equals("navi") || key.equals("settings");
    }
    // One dark rounded bar behind the six utility segments (reference bottom bar).
    private void drawBottomBar(Canvas canvas) {
        if (mode != 4 || editing || ocarinaNotes() || (state & 1) != 0) return;
        RectF bar = null;
        for (Control c : controls) if (isBarKey(c.key) && placement.isVisible(c.key)) {
            if (bar == null) bar = new RectF(c.bounds); else bar.union(c.bounds);
        }
        if (bar == null) return;
        bar.inset(-3*unit, -3*unit);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor((Math.round(opacity*215) << 24) | 0x10141c);
        canvas.drawRoundRect(bar, 12*unit, 12*unit, paint);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(1.2f*unit);
        paint.setColor((Math.round(opacity*160) << 24) | 0x8a919c);
        canvas.drawRoundRect(bar, 12*unit, 12*unit, paint);
        paint.setStyle(Paint.Style.FILL);
    }
    // Vector icons for the bar segments: pause bars, eye, folded map, journal
    // book, Navi sparkle, settings grid. Drawn, not font glyphs, so they render
    // the same with or without the Material Symbols asset.
    private void drawBarSegment(Canvas canvas, Control c) {
        float cx = c.bounds.centerX(), cy = c.bounds.centerY() - 6*unit, r = 8*unit;
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(1.8f*unit);
        paint.setColor(Color.WHITE);
        switch (c.key) {
            case "start":
                paint.setStyle(Paint.Style.FILL);
                canvas.drawRect(cx-5*unit, cy-r, cx-1.5f*unit, cy+r, paint);
                canvas.drawRect(cx+1.5f*unit, cy-r, cx+5*unit, cy+r, paint);
                break;
            case "aim": // eye: outline + pupil
                canvas.drawOval(new RectF(cx-r*1.3f, cy-r*.75f, cx+r*1.3f, cy+r*.75f), paint);
                paint.setStyle(Paint.Style.FILL);
                canvas.drawCircle(cx, cy, 3*unit, paint);
                break;
            case "openmap": // folded map: outline + two fold lines
                canvas.drawRect(cx-r, cy-r*.8f, cx+r, cy+r*.8f, paint);
                canvas.drawLine(cx-r/3, cy-r*.8f, cx-r/3, cy+r*.8f, paint);
                canvas.drawLine(cx+r/3, cy-r*.8f, cx+r/3, cy+r*.8f, paint);
                break;
            case "journal": // book: cover + spine
                canvas.drawRect(cx-r*.8f, cy-r, cx+r*.8f, cy+r, paint);
                canvas.drawLine(cx-r*.35f, cy-r, cx-r*.35f, cy+r, paint);
                break;
            case "navi": { // four-point fairy sparkle
                android.graphics.Path star = new android.graphics.Path();
                star.moveTo(cx, cy-r); star.lineTo(cx+2.5f*unit, cy-2.5f*unit);
                star.lineTo(cx+r, cy); star.lineTo(cx+2.5f*unit, cy+2.5f*unit);
                star.lineTo(cx, cy+r); star.lineTo(cx-2.5f*unit, cy+2.5f*unit);
                star.lineTo(cx-r, cy); star.lineTo(cx-2.5f*unit, cy-2.5f*unit);
                star.close();
                paint.setStyle(Paint.Style.FILL); paint.setColor(0xffffdf79);
                canvas.drawPath(star, paint);
                break;
            }
            default: // settings: 3x3 grid
                paint.setStyle(Paint.Style.FILL);
                for (int gx=-1; gx<=1; gx++) for (int gy=-1; gy<=1; gy++)
                    canvas.drawCircle(cx+gx*6*unit, cy+gy*6*unit, 1.8f*unit, paint);
                break;
        }
        paint.setStyle(Paint.Style.FILL); paint.setColor(Color.WHITE);
        paint.setTextAlign(Paint.Align.CENTER); paint.setTextSize(9*unit);
        float fit = paint.measureText(c.label);
        if (fit > c.bounds.width()-6*unit)
            paint.setTextSize(paint.getTextSize()*(c.bounds.width()-6*unit)/fit);
        canvas.drawText(c.label, cx, c.bounds.bottom-4*unit-paint.descent(), paint);
    }
    private static boolean isDpadDirection(String key) {
        return key.equals("du") || key.equals("dd") || key.equals("dl") || key.equals("dr");
    }
    private boolean controlVisible(String key) {
        return key.equals("pad") ? placement.isDpadVisible() : placement.isVisible(key);
    }
    private void drawModernDpad(Canvas canvas) {
        if (!modern() || !(shown || editing) || (!editing && ((state&1)!=0 || !placement.isDpadVisible()))) return;
        float alpha = editing ? (placement.isDpadVisible() ? .75f : .25f) : opacity;
        if (alpha != lastDpadOpacity) {
            lastDpadOpacity=alpha;
            dpadOpacityFilter=new ColorMatrixColorFilter(new ColorMatrix(new float[]{
                1,0,0,0,0, 0,1,0,0,0, 0,0,1,0,0, 0,0,0,alpha/.28f,0}));
        }
        Drawable cross=!editing && (state&0xf000)!=0 ? modernCrossItems : modernCross;
        cross.setBounds(Math.round(modernDpad.left),Math.round(modernDpad.top),Math.round(modernDpad.right),Math.round(modernDpad.bottom));
        cross.setColorFilter(dpadOpacityFilter);
        int save=canvas.save();
        if (!editing) for(Control c:controls) if(isDpadDirection(c.key)&&!placement.isVisible(c.key)) canvas.clipOutRect(c.bounds);
        cross.draw(canvas);canvas.restoreToCount(save);
    }
    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        Log.i("SoH", "touch onAttachedToWindow mode=" + mode + " state=" + state);
        layoutControls(); invalidate();
    }
    @Override protected void onSizeChanged(int w,int h,int ow,int oh) { cancelInputs(); layoutControls(); }
    @Override protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (!enabled || suspended || host.isExtractionActive() || mode == 0) return;
        int next = host.integratedTouchState();
        if (next != state) {
            int diff = next ^ state;
            // Only real ownership changes cancel input: SoH menu (bit 1) and
            // menu chrome (bits 19-22). Play-state (bit 2) and pause-open
            // (bit 64) alone must not cancel: they flip during pause
            // opening/closing and ate the Start/held press that caused it.
            // Those (plus jump/ocarina binding bits) only relayout.
            boolean sceneChanged = (diff & (1 | MENU_CHROME_MASK | MENU_TABBED_REMAKE_BIT)) != 0;
            if ((diff & (1 | 2 | 64 | 128 | MENU_CHROME_MASK | MENU_TABBED_REMAKE_BIT)) != 0)
                Log.i("SoH", "touch state " + state + " -> " + next + " sceneChanged=" + sceneChanged
                        + " menuTouch=" + ((next & MENU_CHROME_MASK) != 0));
            if ((diff & (8|64|128)) != 0) bindings = host.integratedTouchBindings(mode);
            state=next;
            if (sceneChanged) { cancelInputs(); layoutControls(); }
            else if ((diff & (2|8|64|128)) != 0) layoutControls();
        }
        if (menuTouchActive()) {
            if (chromePillsActive()) drawChrome(canvas);
            publishLayout(); postInvalidateOnAnimation();
            return;
        }
        if (editing) { paint.setColor(0xee080b12); canvas.drawRect(0,0,getWidth(),getHeight(),paint); }
        drawModernDpad(canvas);
        drawBottomBar(canvas);
        for (Control c : controls) {
            if (modern() && (c.key.equals("pad") || isDpadDirection(c.key))) continue;
            boolean visible = controlVisible(c.key);
            if (!editing && !visible) continue;
            // HUD Remake Hide Vanilla A/B never hides touch controls:
            // ABXY, D-pad and shoulders always draw per layout. (Retired
            // native bits 23/24/28 are ignored here as a second guard, so
            // an older native library cannot blank the face cluster.)
            // The N64 layout keeps its original C-buttons; free camera is a
            // touch-only right-side region with no circle or knob drawn in play.
            if (!editing && mode == 1 && c.stick == 1) continue;
            if (!editing && (state&1)!=0 && !c.key.equals("settings") && !c.key.equals("eye")) continue;
            if (!editing && ocarinaNotes() && !isNoteKey(c.key) && c.stick < 0 && !c.key.equals("settings") &&
                    !c.key.equals("eye") && !c.key.equals("l") && !c.key.equals("start") && !c.key.equals("map") && !c.key.equals("pad") &&
                    !isDpadDirection(c.key)) continue; // only the note buttons stay while playing
            boolean down=c.pointer>=0;
            if(c.stick>=0 && !editing && isFloating(c) && !down) continue;
            // Item-bearing centers remain transparent so native HD icon textures show through.
            boolean hasContent = !editing && c.slot >= 0 && (state & (1 << (8+c.slot))) != 0;
            boolean footer = c.key.equals("settings") || c.key.equals("start") || c.key.equals("map");
            int alpha = editing ? (visible ? 190 : 45)
                    : Math.round(255 * opacity * (hasContent ? .12f : footer ? .34f : .58f));
            boolean transparentBase = c.stick >= 0 && (transparentSticks || isFloating(c)) && !editing;
            if (transparentBase) alpha = 0;
            boolean round = c.stick>=0 || Math.abs(c.bounds.width()-c.bounds.height())<.5f;
            boolean barSegment = mode == 4 && !editing && !ocarinaNotes() && isBarKey(c.key);
            if (barSegment) { // container + icon/label are the bar's own drawing
                if (down) {
                    paint.setStyle(Paint.Style.FILL); paint.setColor(0x40ffffff);
                    canvas.drawRoundRect(c.bounds, 9*unit, 9*unit, paint);
                }
            } else drawOrnamentChip(canvas, c, down, alpha, hasContent, footer, round, transparentBase);
            paint.setStyle(Paint.Style.FILL);paint.setColor(Color.WHITE);
            float buttonScale = Math.min(c.bounds.width(),c.bounds.height()) / (c.key.equals("a") && (mode==2||mode==4) ? 74*unit : 58*unit);
            // Mode 4's B button holds the Put Away key (no item slot): letter it
            // like a face button, not like a small footer label.
            boolean faceLetter = (c.slot >= 0 || c.mask == 0x01000000 || (mode==4 && c.key.equals("l"))) && c.label.length() == 1;
            // Item slots keep a small corner letter over the item icon, but
            // the A button's content is the action text across its middle:
            // its letter stays readable, centred under that text instead of
            // shrinking onto the circle edge.
            boolean aAction = hasContent && c.key.equals("a");
            paint.setTextAlign(hasContent && !aAction ? Paint.Align.RIGHT : Paint.Align.CENTER);
            paint.setTextSize((faceLetter ? (aAction ? 18 : hasContent ? 13 : c.key.equals("a") && (mode==2||mode==4) ? 31 : 24)*buttonScale : 13)*unit);
            if(c.stick>=0&&!editing) {
                float knobX = c.cx+c.dx*c.bounds.width()*.34f;
                float knobY = c.cy+c.dy*c.bounds.height()*.34f;
                paint.setColor((Math.round(opacity*235)<<24)|0x1a2029);
                canvas.drawCircle(knobX,knobY,13*unit,paint);
                paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth(1.5f*unit);
                paint.setColor((Math.round(opacity*200)<<24)|0xffffff);
                canvas.drawCircle(knobX,knobY,13*unit-paint.getStrokeWidth()/2,paint);
                paint.setStyle(Paint.Style.FILL);paint.setColor(Color.WHITE);
            } else if (barSegment) {
                drawBarSegment(canvas,c);
            } else if (ocarinaNotes() && isNoteKey(c.key)) {
                // Note letters replace the pad labels while playing the ocarina.
                String note = c.key.equals("a") ? "D" : c.key.equals("cd") ? "F"
                        : c.key.equals("cr") ? "A" : c.key.equals("cl") ? "B" : "D\u2191";
                paint.setTextAlign(Paint.Align.CENTER);
                paint.setTextSize(Math.min(c.bounds.width(),c.bounds.height())*.44f);
                canvas.drawText(note,c.bounds.centerX(),
                        c.bounds.centerY()-(paint.ascent()+paint.descent())/2,paint);
            } else if ((c.key.equals("fairy") || c.key.equals("map") || (mode==3&&c.key.equals("cu"))) && (c.slot == 8 || c.mask == 0x10000)) {
                Typeface letters = paint.getTypeface();
                if (iconTypeface != null) paint.setTypeface(iconTypeface);
                paint.setTextAlign(Paint.Align.CENTER);
                paint.setTextSize(Math.min(c.bounds.width(), c.bounds.height()) * .72f);
                paint.setColor(c.slot == 8 && hasContent ? 0xffffdf79 : Color.WHITE);
                String glyph = iconTypeface == null ? (c.slot == 8 ? "✦" : "▧") : (c.slot == 8 ? "\ue65f" : "\ue55b");
                canvas.drawText(glyph,c.bounds.centerX(),c.bounds.centerY()-(paint.ascent()+paint.descent())/2,paint);
                paint.setTypeface(letters);
            } else if (!(hasContent && c.key.equals("fairy"))) {
                float y=hasContent?c.bounds.bottom-(aAction?9:6)*unit*buttonScale-paint.descent():c.bounds.centerY()-(paint.ascent()+paint.descent())/2;
                float x=hasContent && !aAction?c.bounds.right-6*unit*buttonScale:c.bounds.centerX();
                canvas.drawText(glyphLabel(c) + (editing&&!visible?" (off)":""),x,y,paint);
            }
        }
        if(editing) {
            paint.setTextAlign(Paint.Align.CENTER);
            Control selectedControl = find(selected);
            if (selectedControl != null) {
                RectF frame = new RectF(selectedControl.bounds);
                frame.inset(-4*unit,-4*unit);
                paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth(1.5f*unit);paint.setColor(0xffffcf64);
                canvas.drawRect(frame,paint);
                paint.setStyle(Paint.Style.FILL);
                for(int corner=0;corner<4;corner++) {
                    float x=(corner&1)==0?frame.left:frame.right;
                    float y=(corner&2)==0?frame.top:frame.bottom;
                    paint.setColor(0xff273340);canvas.drawCircle(x,y,8*unit,paint);
                    paint.setStyle(Paint.Style.STROKE);paint.setColor(0xffffcf64);canvas.drawCircle(x,y,8*unit,paint);
                    paint.setStyle(Paint.Style.FILL);
                }
            }
            boolean canHide = !selected.isEmpty() && !selected.equals("settings") && !selected.equals("eye");
            String[] names={"Save","Add",canHide&&!controlVisible(selected)?"Show":"Remove","-","+","Reset","Cancel"};
            float panelUnit = Math.min(unit, getWidth()/500f);
            float gap=6*panelUnit,width=Math.min(84*panelUnit,(getWidth()-left-right-6*gap)/7);
            float start=(getWidth()-7*width-6*gap)/2, panelY=top+32*panelUnit;
            for(int i=0;i<7;i++) {
                RectF b=editorButtons[i];b.set(start+i*(width+gap),panelY,start+i*(width+gap)+width,panelY+40*panelUnit);
                paint.setColor(i==0?0xff66572c:(i==2&&!canHide)||((i==3||i==4)&&selected.isEmpty())?0xff20252d:0xff141a24);
                canvas.drawRoundRect(b,b.height()/2,b.height()/2,paint);
                paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth(1.2f*unit);paint.setColor(0xffe6c97a);
                canvas.drawRoundRect(b,b.height()/2,b.height()/2,paint);paint.setStyle(Paint.Style.FILL);
                paint.setColor((i==2&&!canHide)||((i==3||i==4)&&selected.isEmpty())?0xff888888:Color.WHITE);paint.setTextSize(14*panelUnit);
                float textWidth=paint.measureText(names[i]);
                if(textWidth>width-10*panelUnit)paint.setTextSize(paint.getTextSize()*(width-10*panelUnit)/textWidth);
                canvas.drawText(names[i],b.centerX(),b.centerY()-(paint.ascent()+paint.descent())/2,paint);
            }
            paint.setColor(Color.WHITE);paint.setTextSize(12*panelUnit);
            canvas.drawText(selectedControl==null?"Drag to move · Add/Remove controls · -/+ or corner handles resize":
                    "Selected: "+controlName(selectedControl)+" · "+(controlVisible(selected)?"On":"Off"),
                    getWidth()/2,panelY-12*panelUnit,paint);
        }
        publishLayout(); postInvalidateOnAnimation();
    }

    private boolean editorTouch(MotionEvent e) {
        int action=e.getActionMasked();
        if(action==MotionEvent.ACTION_DOWN) {
            float x=e.getX(),y=e.getY();
            for(int i=0;i<7;i++)if(editorButtons[i].contains(x,y)) {
                if(i==0)finishEditing(true);
                else if(i==1)addHiddenControl();
                else if(i==2)toggleSelectedVisibility();
                else if(i==3)resizeSelected(0.9f);
                else if(i==4)resizeSelected(1.1f);
                else if(i==5){placement.clear();selected="";layoutControls();}
                else if(i==6)finishEditing(false);
                invalidate();return true;
            }
            dragged=null;resizeCorner=-1;gestureStart=placement.copy();
            Control current=find(selected);
            if(current!=null) {
                RectF frame=new RectF(current.bounds);frame.inset(-4*unit,-4*unit);
                for(int corner=0;corner<4;corner++) {
                    float hx=(corner&1)==0?frame.left:frame.right;
                    float hy=(corner&2)==0?frame.top:frame.bottom;
                    if(Math.hypot(x-hx,y-hy)<=16*unit) {
                        dragged=current;resizeCorner=corner;dragPointer=e.getPointerId(0);
                        resizeStartX=x;resizeStartY=y;resizeWidth=current.bounds.width();resizeHeight=current.bounds.height();
                        float[] old=placement.get(selected);resizeScale=old==null?1:old[2];
                        fixedX=(corner&1)==0?current.bounds.right:current.bounds.left;
                        fixedY=(corner&2)==0?current.bounds.bottom:current.bounds.top;
                        return true;
                    }
                }
            }
            for(Control c:controls)if(c.stick<0&&c.bounds.contains(x,y)){dragged=c;break;}
            if(dragged==null)for(Control c:controls)if(c.bounds.contains(x,y)){dragged=c;break;}
            if(dragged!=null){selected=dragged.key;dragPointer=e.getPointerId(0);dragX=x-dragged.bounds.centerX();dragY=y-dragged.bounds.centerY();}
        } else if(action==MotionEvent.ACTION_MOVE && dragged!=null) {
            int index=e.findPointerIndex(dragPointer);
            if(index>=0) {
                if(resizeCorner>=0) {
                    float sx=(resizeCorner&1)==0?-1:1,sy=(resizeCorner&2)==0?-1:1;
                    float next=TouchLayout.resizedScale(resizeScale,resizeWidth,resizeHeight,
                            resizeWidth+sx*(e.getX(index)-resizeStartX),resizeHeight+sy*(e.getY(index)-resizeStartY));
                    float ratio=next/resizeScale;
                    placement.set(selected,(fixedX+sx*resizeWidth*ratio/2)/getWidth(),
                            (fixedY+sy*resizeHeight*ratio/2)/getHeight(),next);
                } else {
                    float[] old=placement.get(selected);
                    float cx=e.getX(index)-dragX, cy=e.getY(index)-dragY;
                    if (Math.abs(cx-getWidth()/2f)<8*unit) cx=getWidth()/2f;
                    if (Math.abs(cy-getHeight()/2f)<8*unit) cy=getHeight()/2f;
                    placement.set(selected,cx/getWidth(),cy/getHeight(),old==null?1:old[2]);
                }
                layoutControls();
            }
        } else if(action==MotionEvent.ACTION_UP||action==MotionEvent.ACTION_CANCEL ||
                (action==MotionEvent.ACTION_POINTER_UP&&e.getPointerId(e.getActionIndex())==dragPointer)) {
            if(action==MotionEvent.ACTION_CANCEL&&gestureStart!=null){placement=gestureStart;layoutControls();}
            dragged=null;dragPointer=-1;resizeCorner=-1;gestureStart=null;
        }
        invalidate();return true;
    }

    // HUD glyph family from native bits 25-27: 0 original, 1 Xbox,
    // 2 PlayStation, 3 Switch, 4 ReDemake light keys (Xbox letters).
    // The preset only changes the glyph drawn on the same touch button;
    // the button's physical identity (its slot) never moves.
    private String glyphLabel(Control c) {
        int family = (state >> 25) & 7;
        if (family == 0 || editing) return c.label;
        int face = -1; // 0 bottom, 1 right, 2 left, 3 top
        String shoulder = null;
        if (mode == 4) {
            switch (c.key) {
                case "a": face = 0; break;
                case "b": face = 2; break;
                case "cd": face = 3; break;
                case "l": face = 1; break;
                case "cl": shoulder = "LB"; break;
                case "z": shoulder = "LT"; break;
                case "r": shoulder = "RB"; break;
                case "fairy": shoulder = "RT"; break;
            }
        } else if (mode == 2) {
            switch (c.key) {
                case "a": face = 0; break;
                case "b": face = 1; break;
                case "cl": face = 3; break;
                case "cr": face = 2; break;
                case "cd": shoulder = "RT"; break;
                case "z": shoulder = "LB"; break;
                case "r": shoulder = "RB"; break;
            }
        } else if (mode == 1) {
            switch (c.key) {
                case "a": face = 0; break;
                case "b": face = 1; break;
                case "z": shoulder = "LT"; break;
                case "l": shoulder = "LB"; break;
                case "r": shoulder = "RB"; break;
            }
        } else {
            switch (c.key) {
                case "a": face = 0; break;
                case "b": face = 1; break;
                case "cl": face = 2; break;
                case "cd": face = 3; break;
                case "cr": shoulder = "RT"; break;
                case "z": shoulder = "LT"; break;
                case "l": shoulder = "LB"; break;
                case "r": shoulder = "RB"; break;
            }
        }
        if (face >= 0) {
            if (family == 2) return new String[]{"\u2715", "\u25cb", "\u25a1", "\u25b3"}[face];
            if (family == 3) return new String[]{"B", "A", "Y", "X"}[face];
            return new String[]{"A", "B", "X", "Y"}[face];
        }
        if (shoulder != null) {
            if (family == 2) {
                switch (shoulder) {
                    case "LB": return "L1";
                    case "RB": return "R1";
                    case "LT": return "L2";
                    case "RT": return "R2";
                }
            }
            if (family == 3) {
                switch (shoulder) {
                    case "LB": return "L";
                    case "RB": return "R";
                    case "LT": return "ZL";
                    case "RT": return "ZR";
                }
            }
            return shoulder;
        }
        return c.label;
    }
    private String controlName(Control c) {
        if (mode >= 2) return c.label;
        switch(c.key) {
            case "cu": return "C-up / Navi"; case "cl": return "C-left";
            case "cd": return "C-down"; case "cr": return "C-right";
            case "du": return "D-pad up"; case "dd": return "D-pad down";
            case "dl": return "D-pad left"; case "dr": return "D-pad right";
            default: return c.label;
        }
    }
    // Add: bring back the next removed control (and select it for placing).
    private void addHiddenControl() {
        for (Control c : controls) {
            if (!controlVisible(c.key) && !c.key.equals("settings") && !c.key.equals("eye")) {
                selected = c.key;
                if (c.key.equals("pad")) placement.setDpadVisible(true);
                else placement.setVisible(c.key, true);
                layoutControls(); invalidate();
                announceForAccessibility("Added " + controlName(c));
                return;
            }
        }
        announceForAccessibility("No removed controls to add");
    }
    private void resizeSelected(float factor) {
        Control c = find(selected);
        if (!editing || c == null) return;
        float[] old = placement.get(selected);
        float scale = Math.max(.5f, Math.min(2f, (old == null ? 1 : old[2]) * factor));
        placement.set(selected, c.bounds.centerX()/getWidth(), c.bounds.centerY()/getHeight(), scale);
        layoutControls(); invalidate();
        announceForAccessibility(controlName(c) + " size " + Math.round(scale*100) + "%");
    }
    private void toggleSelectedVisibility() {
        final String key=selected;
        Control c=find(key);
        if(!editing||c==null||key.equals("settings")||key.equals("eye"))return;
        boolean visible=!controlVisible(key);
        if(key.equals("pad")) {
            placement.setDpadVisible(visible);
        } else {
            placement.setVisible(key,visible);
        }
        layoutControls();invalidate();
        announceForAccessibility((visible?"Shown ":"Hidden ")+controlName(c));
    }
    private Control find(String key){for(Control c:controls)if(c.key.equals(key))return c;return null;}
    // L3 Songs capsule + song menu: both are drawn by the native overlay,
    // but this view sits above the SDL surface and owns every finger, so
    // native ImGui clicks never arrive on touch layouts (the capsule looked
    // tappable and did nothing). Native publishes the capsule hit rect
    // (normalized) and whether the menu is open; taps on the capsule and
    // inside the song panel forward to native as a pointer. Taps anywhere
    // else fall through to the layout controls even while the menu is
    // open, so touch D-pad/A/B keep working for menu navigation (the old
    // modal swallow ate them: no way back with B). This runs before
    // gameplay controls and swipe-look in every layout (Classic bridge
    // included), so the capsule can never be eaten by a stick, a face
    // button or the camera swipe underneath it.
    // Song panel geometry, keep in sync with DrawMenu in OcarinaSongMenu.cpp.
    private static final float PANEL_LEFT = .13f, PANEL_RIGHT = .87f, PANEL_TOP = .07f, PANEL_BOTTOM = .68f;
    private boolean songsTouch(MotionEvent e) {
        int action = e.getActionMasked(), index = e.getActionIndex(), id = e.getPointerId(index);
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            if (songsPointer >= 0) return false; // extra fingers stay free for B/A/D-pad
            float[] rect;
            try { rect = host.integratedSongsTouch(); }
            catch (UnsatisfiedLinkError notYetImplemented) { return false; }
            if (rect == null || rect.length < 6) return false;
            boolean capsuleVisible = rect[0] > .5f;
            boolean menuOpen = rect[5] > .5f;
            if (!capsuleVisible && !menuOpen) return false;
            float x = e.getX(index), y = e.getY(index);
            float pad = 12f * getResources().getDisplayMetrics().density;
            boolean onCapsule = capsuleVisible
                    && x >= rect[1] * getWidth() - pad && x <= (rect[1] + rect[3]) * getWidth() + pad
                    && y >= rect[2] * getHeight() - pad && y <= (rect[2] + rect[4]) * getHeight() + pad;
            boolean onPanel = menuOpen
                    && x >= PANEL_LEFT * getWidth() && x <= PANEL_RIGHT * getWidth()
                    && y >= PANEL_TOP * getHeight() && y <= PANEL_BOTTOM * getHeight();
            if (!onCapsule && !onPanel) return false;
            songsPointer = id;
            sendChromePointer(x, y, 0, id);
            return true;
        }
        if (songsPointer < 0) return false;
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP) {
            if (id != songsPointer) return false; // another finger's release belongs to its control
            sendChromePointer(e.getX(index), e.getY(index), 2, id);
            songsPointer = -1;
            return true;
        }
        if (action == MotionEvent.ACTION_CANCEL) {
            sendChromePointer(e.getX(index), e.getY(index), 3, songsPointer);
            songsPointer = -1;
            return true;
        }
        return e.findPointerIndex(songsPointer) >= 0 && e.getPointerCount() == 1;
    }
    @Override public boolean onTouchEvent(MotionEvent e) {
        if(!enabled||suspended||host.isExtractionActive())return false;
        if(mode==0)return songsTouch(e); // Classic: capsule/panel only, rest falls to the Classic overlay
        if(e.getActionMasked()==MotionEvent.ACTION_DOWN&&chromePointer>=0){
            // A fresh gesture means the previous chrome release was never delivered (e.g. suspend).
            if(chromeForwarded){chromeForwarded=false;sendChromePointerNormalized(chromeLastX,chromeLastY,3,chromePointer);}
            chromePointer=-1;chromeAction=0;
        }
        if(editing)return editorTouch(e);
        if(menuTouchActive()||chromePointer>=0)return chromeTouch(e);
        if(songsTouch(e))return true;
        int action=e.getActionMasked(),index=e.getActionIndex(),id=e.getPointerId(index);
        if(action==MotionEvent.ACTION_DOWN||action==MotionEvent.ACTION_POINTER_DOWN) {
            float x=e.getX(index),y=e.getY(index);Control chosen=null;
            // The size slider sits over the quick-select HUD: while it is open, a finger on the
            // slider pill owns the gesture before any gameplay control underneath it.
            if(ringOpen() && ringPointer<0 && sliderBegin(x,y)){ringPointer=id;return true;}
            for(Control c:controls)if(!c.key.equals("pad")&&placement.isVisible(c.key)&&c.stick<0&&c.pointer<0&&c.bounds.contains(x,y)&&
                    ((state&1)==0||c.key.equals("settings")||c.key.equals("eye"))&&
                    // Hit-test matches the drawing: hidden ocarina buttons are not blind taps.
                    (!ocarinaNotes()||isNoteKey(c.key)||c.key.equals("settings")||c.key.equals("eye")||
                     c.key.equals("l")||c.key.equals("start")||c.key.equals("map")||isDpadDirection(c.key)))
                    {chosen=c;break;}
            if(chosen==null && ringOpen() && ringPointer<0){
                if(stripBegin(x,y)){ringPointer=id;return true;}
            }
            // Fixed sticks use their editable bounds. Floating sticks use their
            // screen side, not the decorative/editor circle's old hit rectangle.
            if(chosen==null && (state&1)==0)for(Control c:controls)
                if(placement.isVisible(c.key)&&c.stick>=0&&!isFloating(c)&&c.pointer<0&&c.bounds.contains(x,y)){chosen=c;break;}
            if(chosen==null && (state&1)==0)for(Control c:controls)
                if(placement.isVisible(c.key)&&c.stick>=0&&isFloating(c)&&c.pointer<0&&
                        TouchLayout.floatingStickContains(c.stick,x/getWidth(),y/getHeight())){chosen=c;break;}
            if(chosen==null)return fingers.size()>0;
            if(chosen.key.equals("eye")){cancelInputs();shown=!shown;layoutControls();return true;}
            if(chosen.key.equals("settings")){cancelInputs();host.nativeGamepadBackPressed();return true;}
            chosen.pointer=id;fingers.put(id,chosen);
            if(chosen.stick>=0){if(isFloating(chosen)){chosen.cx=x;chosen.cy=y;}move(chosen,x,y);}
            else if((state&1)!=0)host.integratedMenuButton(chosen.mask,true);
            else host.integratedTouchButton(chosen.mask,true);
            invalidate();return true;
        }
        if(swipePointer>=0){
            if(action==MotionEvent.ACTION_MOVE){
                int si=e.findPointerIndex(swipePointer);
                if(si>=0){swipePendX+=e.getX(si)-swipeLastX;swipePendY+=e.getY(si)-swipeLastY;swipeLastX=e.getX(si);swipeLastY=e.getY(si);}
            }else if((action==MotionEvent.ACTION_UP||action==MotionEvent.ACTION_POINTER_UP)&&id==swipePointer){
                endSwipe();return true;
            }
        }
        if(action==MotionEvent.ACTION_MOVE){
            for(int i=0;i<e.getPointerCount();i++){
                Control c=fingers.get(e.getPointerId(i));if(c!=null&&c.stick>=0)move(c,e.getX(i),e.getY(i));
                if(ringOpen() && e.getPointerId(i)==ringPointer){
                    // A second finger taps a slot, drags along the strip, or drags the size
                    // slider while LB stays held.
                    if(stripSlider)sliderApply(e.getX(i),false,false); else stripDrag(e.getX(i),e.getY(i));
                }
            }
            invalidate();return fingers.size()>0||ringPointer>=0;
        }
        if((action==MotionEvent.ACTION_UP||action==MotionEvent.ACTION_POINTER_UP)&&id==ringPointer){
            if(stripSlider){sliderApply(e.getX(index),true,false);stripSlider=false;} // release: save the size
            else if(!stripRing&&!stripMoved&&stripTapOffset!=0)stripSelect(stripBase+stripTapOffset);
            else if((!stripRing&&!stripMoved&&stripTapOffset==0)||(stripRing&&!stripRingMoved))host.integratedRingUse();
            ringPointer=-1;return true;
        }
        if(action==MotionEvent.ACTION_UP||action==MotionEvent.ACTION_POINTER_UP){Control c=fingers.get(id);if(c!=null){host.integratedMenuButton(c.mask,false);release(c);fingers.remove(id);invalidate();return true;}}
        if(action==MotionEvent.ACTION_CANCEL){
            if(stripSlider){sliderApply(getWidth()*.5f,true,false);stripSlider=false;}
            ringPointer=-1;cancelInputs();layoutControls();return true;
        }
        return fingers.size()>0;
    }
}
