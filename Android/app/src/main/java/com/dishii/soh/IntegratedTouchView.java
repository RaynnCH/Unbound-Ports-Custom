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
import android.util.SparseArray;
import android.util.SparseBooleanArray;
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
    // Pointers claimed by a mod overlay (no touch-control hit); phases match SOHPointerPhase.
    private final SparseBooleanArray overlayPointers = new SparseBooleanArray();
    private final RectF[] editorButtons = {new RectF(), new RectF(), new RectF(), new RectF()};
    private final float[] anchors = new float[32]; // Ten HUD slots, then the wallet center.
    private TouchLayout placement = new TouchLayout(), saved;
    private int mode, dragPointer = -1, state;
    private int baseMode, generation = -1;
    private boolean inheritBase, cfgEnabled;
    private String placementKey = "preset3";
    private final ArrayList<CustomDef> customDefs = new ArrayList<>();
    private float safeLeft, safeTop, safeRight, safeBottom;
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
        final RectF bounds;
        int pointer = -1;
        float cx, cy, dx, dy;
        String customAction; // mod action key to dispatch, null = host mask
        boolean fixed, utility;
        Control(String key, String label, int mask, int slot, int color, int stick, RectF bounds) {
            this.key = key; this.label = label; this.mask = mask; this.slot = slot; this.color = color;
            this.stick = stick; this.bounds = bounds; cx = bounds.centerX(); cy = bounds.centerY();
        }
    }

    /** One mod-defined control, parsed from the native registry encoding. */
    private static final class CustomDef {
        String key, label, customAction;
        int action, slot, stick, color, flags;
        float x, y, w, h;
    }
    // Flag values mirror SOH_TOUCH_ANCHOR_*/SOH_TOUCH_FLAG_* in ModTouch.h.
    private static final int ANCHOR_LEFT = 1, ANCHOR_RIGHT = 2, ANCHOR_TOP = 4, ANCHOR_BOTTOM = 8;
    private static final int FLAG_UTILITY = 16, FLAG_FIXED = 32;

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
        setFocusable(false); setContentDescription("Integrated touch controller");
        setVisibility(GONE);
    }

    private int effectiveMode() { return mode >= 4 ? baseMode : mode; }
    private boolean customOnly() { return mode >= 4 && !inheritBase; }

    private void loadCustomDefs() {
        customDefs.clear(); inheritBase = false; baseMode = mode;
        placementKey = "preset" + mode;
        if (mode < 4) return;
        baseMode = Math.max(1, Math.min(3, host.integratedTouchBaseStyle(mode)));
        String key = host.integratedTouchPlacementKey(mode);
        if (key != null && !key.isEmpty()) placementKey = key;
        String encoded = host.integratedTouchControls(mode);
        if (encoded == null || encoded.isEmpty()) return; // unregistered: fallback controls only
        for (String line : encoded.split("\n")) {
            if (line.startsWith("v1 ")) { inheritBase = line.contains("inherit=1"); continue; }
            String[] f = line.split("\\|", -1);
            if (f.length != 12) continue;
            try {
                CustomDef def = new CustomDef();
                def.key = f[0]; def.label = f[1]; def.action = Integer.parseInt(f[2]);
                def.customAction = "-".equals(f[3]) ? null : f[3];
                def.slot = Integer.parseInt(f[4]); def.stick = Integer.parseInt(f[5]);
                def.x = Float.parseFloat(f[6]); def.y = Float.parseFloat(f[7]);
                def.w = Float.parseFloat(f[8]); def.h = Float.parseFloat(f[9]);
                def.color = 0xff000000 | Integer.parseUnsignedInt(f[10]);
                def.flags = Integer.parseInt(f[11]);
                customDefs.add(def);
            } catch (NumberFormatException ignored) { }
        }
    }

    void configure(int nextMode, boolean enabled, boolean floatingLeft, boolean floatingRight, float scale, float opacity, boolean transparentSticks) {
        cfgEnabled = enabled;
        generation = host.integratedTouchGeneration();
        if (mode != nextMode) {
            cancelInputs(); editing = false; mode = nextMode;
            loadCustomDefs();
            placement = TouchLayout.decode(preferences.getString(placementKey, ""));
            shown = true;
        } else {
            String previousKey = placementKey;
            loadCustomDefs();
            if (!placementKey.equals(previousKey))
                placement = TouchLayout.decode(preferences.getString(placementKey, ""));
        }
        this.enabled = enabled && mode > 0;
        bindings = host.integratedTouchBindings(mode);
        this.floatingLeft = floatingLeft;
        this.floatingRight = floatingRight;
        this.transparentSticks = transparentSticks;
        this.scale = Math.max(.75f, Math.min(1.5f, scale));
        this.opacity = Math.max(.15f, Math.min(1, opacity));
        setVisibility(this.enabled ? VISIBLE : GONE);
        cancelInputs(); layoutControls(); invalidate();
    }

    void resume() { suspended = false; invalidate(); }
    void suspend() { suspended = true; if (editing) finishEditing(false); cancelInputs(); host.integratedTouchReset(); }
    boolean cancelEditing() { if (!editing) return false; finishEditing(false); return true; }
    void startEditing() {
        if (!enabled || editing) return;
        cancelInputs(); saved = placement.copy(); editing = true; selected = "";
        layoutControls(); invalidate();
        announceForAccessibility("Drag controls to move them. Select a control and drag a corner handle to resize. Save, Reset, Cancel and Hide or Show are at the top.");
    }
    private void finishEditing(boolean save) {
        if (save) preferences.edit().putString(placementKey, placement.encode()).apply();
        else placement = saved;
        editing = false; dragged = null; dragPointer = -1; resizeCorner = -1; gestureStart = null;
        cancelInputs(); layoutControls(); invalidate();
    }

    private void add(String key, String label, int mask, int slot, int color,
                     float x, float y, float width, float height, int stick) {
        int bindingIndex = TouchBindings.index(key);
        if (bindingIndex >= 0 && bindings != null && bindings.length == TouchBindings.KEYS.length) {
            int action = bindings[bindingIndex];
            if (action == 0 && !editing) return;
            if (key.equals("fairy") && action != TouchBindings.NAVI) label = "Item";
            mask = TouchBindings.mask(action, (state & 4) != 0, (state & 64) != 0);
            slot = TouchBindings.slot(action, (state & 4) != 0);
        }
        float[] p = effectiveMode() == 3 && isDpadDirection(key) ? null : placement.get(key);
        float s = p == null ? 1 : p[2];
        boolean sharedFooter = effectiveMode() == 3 && (key.equals("settings") || key.equals("start") ||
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
        controls.add(new Control(key, label, mask, slot, color, stick, new RectF(cx-w/2,cy-h/2,cx+w/2,cy+h/2)));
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

    private void addCustom(CustomDef def) {
        int mask = 0, slot = def.slot;
        String label = def.label;
        int bindingIndex = TouchBindings.index(def.key);
        if (bindingIndex >= 0 && def.customAction == null && bindings != null &&
                bindings.length == TouchBindings.KEYS.length) {
            int action = bindings[bindingIndex];
            if (action == 0 && !editing) return;
            // A mod label is authoritative: ReDemake's fairy key is the Z pill, not "Item".
            mask = TouchBindings.mask(action, (state & 4) != 0, (state & 64) != 0);
            if (slot < 0) slot = TouchBindings.slot(action, (state & 4) != 0);
        } else if (def.customAction == null && def.action > 0) {
            mask = TouchBindings.mask(def.action, (state & 4) != 0, (state & 64) != 0);
            if (slot < 0) slot = TouchBindings.slot(def.action, (state & 4) != 0);
        }
        float[] placed = effectiveMode() == 3 && isDpadDirection(def.key) ? null : placement.get(def.key);
        float sc = placed == null ? 1 : placed[2];
        float w = Math.min(def.w * unit * sc, getWidth() - left - right);
        float h = Math.min(def.h * unit * sc, getHeight() - top - bottom);
        float cx, cy;
        if (placed != null) { cx = placed[0] * getWidth(); cy = placed[1] * getHeight(); }
        else {
            cx = (def.flags & ANCHOR_RIGHT) != 0 ? getWidth() - safeRight - def.x * unit
               : (def.flags & ANCHOR_LEFT) != 0 ? safeLeft + def.x * unit : def.x * getWidth();
            cy = (def.flags & ANCHOR_BOTTOM) != 0 ? getHeight() - safeBottom - def.y * unit
               : (def.flags & ANCHOR_TOP) != 0 ? safeTop + def.y * unit : def.y * getHeight();
        }
        cx = Math.max(left + w/2, Math.min(getWidth() - right - w/2, cx));
        cy = Math.max(top + h/2, Math.min(getHeight() - bottom - h/2, cy));
        Control control = new Control(def.key, label, mask, slot,
                def.color == 0xff000000 ? 0xff626b78 : def.color, def.stick,
                new RectF(cx-w/2, cy-h/2, cx+w/2, cy+h/2));
        control.customAction = def.customAction;
        control.fixed = (def.flags & FLAG_FIXED) != 0 || def.key.equals("settings") || def.key.equals("eye");
        control.utility = (def.flags & FLAG_UTILITY) != 0;
        controls.add(control);
    }

    private void layoutControls() {
        controls.clear();
        if (getWidth() <= 0 || getHeight() <= 0 || !enabled) return;
        float density = getResources().getDisplayMetrics().density;
        float effectiveScale = scale * Math.max(.82f, Math.min(1.35f, getHeight()/(390*density)));
        // GameCube/ReDemake geometry is edge-anchored in units: cap the
        // effective scale (~1.15, 933 mode 2/4) so a large Size setting on a
        // tall screen cannot push the cluster and utility bar into each other.
        if (effectiveMode() == 2) effectiveScale = Math.min(1.15f, effectiveScale);
        unit = density * effectiveScale;
        left = right = bottom = top = (effectiveMode() == 3 ? 16 : 12) * unit;
        safeLeft = safeRight = safeTop = safeBottom = 0;
        WindowInsets insets = getRootWindowInsets();
        if (insets != null && android.os.Build.VERSION.SDK_INT >= 30) {
            android.graphics.Insets safe = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            left += safe.left; right += safe.right; top += safe.top; bottom += safe.bottom;
            safeLeft = safe.left; safeRight = safe.right; safeTop = safe.top; safeBottom = safe.bottom;
        }
        final int gray = 0xff626b78, yellow = 0xffdfb52b;
        if ((shown || editing) && !customOnly()) {
            if (effectiveMode() == 1) {
                face("a", "A", 0x8000, 9, 0xff346bcc, .79f,.80f,52);
                face("b", "B", 0x4000, 0, 0xff38a05f, .70f,.69f,44);
                face("cl", "◀", 2, 1, yellow, .84f,.54f,36);
                face("cd", "▼", 4, 2, yellow, .90f,.66f,36);
                face("cr", "▶", 1, 3, yellow, .96f,.54f,36);
                face("cu", "▲", 8, 8, yellow, .90f,.42f,36);
                add("z", "Z", 0x2000,-1,gray,.10f,.13f,64,32,-1);
                add("l", "L", 0x20,-1,gray,.10f,.25f,64,30,-1);
                add("r", "R", 0x10,-1,gray,.90f,.13f,64,32,-1);
            } else if (effectiveMode() == 2) {
                dockedFace("a", "A",0x8000,9,0xff22707b,62,64,74);
                dockedFace("b", "B",0x4000,0,0xffa13d42,158,48,58);
                dockedFace("cl", "Y",2,1,0xff715b96,124,138,58);
                dockedFace("cr", "X",1,3,0xff537397,28,144,58);
                float triggerLX=(left+51*unit)/getWidth(), triggerRX=(getWidth()-right-51*unit)/getWidth();
                add("cd", "Z",4,2,0xff764f9e,triggerRX,95*unit/getHeight(),78,46,-1);
                face("cu", "C↑", 8,8,yellow,(getWidth()-right-164*unit)/getWidth(),
                        (getHeight()-bottom-198*unit)/getHeight(),28);
                add("z", "L",0x2000,-1,gray,triggerLX,41*unit/getHeight(),78,46,-1);
                add("r", "R",0x10,-1,gray,triggerRX,41*unit/getHeight(),78,46,-1);
                add("l", "Extra",0x20,-1,gray,triggerLX,95*unit/getHeight(),52,27,-1);
            } else {
                // Match ReTuned's Nintendo/Modern preset in density-independent,
                // edge-anchored coordinates rather than stretching a diamond.
                float[] face=TouchLayout.modernFaceCenters(getWidth(),getHeight(),right,bottom,unit);
                face("a","A",0x8000,9,0xff426e54,face[0]/getWidth(),face[1]/getHeight(),44);
                face("b","B",0x4000,0,0xff85535b,face[2]/getWidth(),face[3]/getHeight(),44);
                face("cl","X",2,1,0xff4d6d91,face[4]/getWidth(),face[5]/getHeight(),44);
                face("cd","Y",4,2,0xff918157,face[6]/getWidth(),face[7]/getHeight(),44);
                float lx=(left+31.5f*unit)/getWidth(), rx=(getWidth()-right-31.5f*unit)/getWidth();
                add("z","ZL",0x2000,-1,gray,lx,(top+17.25f*unit)/getHeight(),63,34.5f,-1);
                add("l","L",0x20,-1,gray,lx,(top+61.75f*unit)/getHeight(),63,34.5f,-1);
                add("cr","ZR",1,3,gray,rx,(top+17.25f*unit)/getHeight(),63,34.5f,-1);
                add("r","R",0x10,-1,gray,rx,(top+61.75f*unit)/getHeight(),63,34.5f,-1);
            }
            // D-pad items use SOH's four existing extra equipment slots.
            if (effectiveMode() == 3) {
                float padTop=TouchLayout.modernDpadTop(getHeight(),top,bottom,unit);
                add("pad","D-pad",0,-1,gray,(left+48*unit)/getWidth(),(padTop+48*unit)/getHeight(),96,96,-1);
                modernDpad.set(find("pad").bounds);
                float arm=modernDpad.width()/3, armUnits=arm/unit;
                face("du","▲",0x800,4,gray,modernDpad.centerX()/getWidth(),(modernDpad.top+arm/2)/getHeight(),armUnits);
                face("dd","▼",0x400,5,gray,modernDpad.centerX()/getWidth(),(modernDpad.bottom-arm/2)/getHeight(),armUnits);
                face("dl","◀",0x200,6,gray,(modernDpad.left+arm/2)/getWidth(),modernDpad.centerY()/getHeight(),armUnits);
                face("dr","▶",0x100,7,gray,(modernDpad.right-arm/2)/getWidth(),modernDpad.centerY()/getHeight(),armUnits);
            } else {
                // Left-anchored D-pad (933): centre left+46 units, step 32, y=.48H,
                // so spacing does not stretch with the display aspect ratio.
                float dpadX=(left+46*unit)/getWidth(), dpadY=.48f;
                face("du","▲",0x800,4,gray,dpadX,dpadY-32*unit/getHeight(),28);
                face("dd","▼",0x400,5,gray,dpadX,dpadY+32*unit/getHeight(),28);
                face("dl","◀",0x200,6,gray,dpadX-32*unit/getWidth(),dpadY,28);
                face("dr","▶",0x100,7,gray,dpadX+32*unit/getWidth(),dpadY,28);
            }
            add("start","Start",0x1000,-1,gray,.54f,.925f,54,22,-1);
            add("settings","Settings",0,-1,gray,.43f,.925f,58,22,-1);
            if (effectiveMode() == 2 || effectiveMode() == 3 || (effectiveMode() == 1 && (state & 32) != 0)) {
                Control start = find("start"), settings = find("settings");
                float gap = start != null && settings != null
                        ? Math.max(8*unit,start.bounds.left-settings.bounds.right) : 8*unit;
                float mapX = start == null ? .63f : (start.bounds.right+gap+18*unit)/getWidth();
                float mapY = start == null ? .91f : start.bounds.centerY()/getHeight();
                add("map","Map",0x10000,-1,gray,mapX,mapY,36,28,-1);
                if (effectiveMode() == 2 || effectiveMode() == 3) {
                    float fairyX = settings == null ? .28f : (settings.bounds.left-gap-18*unit)/getWidth();
                    float fairyY = settings == null ? .91f : settings.bounds.centerY()/getHeight();
                    add(effectiveMode()==3?"cu":"fairy","Fairy",8,8,gray,fairyX,fairyY,36,28,-1);
                }
            }
            add("move","Move",0,-1,gray,effectiveMode()==3?(left+75*unit)/getWidth():.15f,
                    effectiveMode()==3?(getHeight()-bottom-75*unit)/getHeight():.80f,effectiveMode()==3?150:132,effectiveMode()==3?150:132,0);
            if (effectiveMode() != 1 || editing || (state & 16) != 0)
                add("look","Look",0,-1,gray,effectiveMode()==3?.62f:.59f,effectiveMode()==3?.62f:.69f,effectiveMode()==3?150:120,effectiveMode()==3?150:120,1);
        }
        if (mode >= 4 && (shown || editing)) {
            for (CustomDef def : customDefs) {
                if (def.key.equals("eye")) continue; // guaranteed below, exactly once
                Control existing = find(def.key);
                if (existing != null) controls.remove(existing); // override by key
                addCustom(def);
            }
            // A mod layout can never trap the player.
            if (customOnly() && find("settings") == null)
                add("settings","Settings",0,-1,gray,.43f,.925f,58,22,-1);
            layoutUtilityBar();
        }
        CustomDef eyeDef = null;
        if (mode >= 4) for (CustomDef def : customDefs) if (def.key.equals("eye")) eyeDef = def;
        if (eyeDef != null) addCustom(eyeDef);
        else face("eye","◉",0,-1,gray,effectiveMode()==3?(getWidth()-right-15*unit)/getWidth():.95f,
                effectiveMode()==3?(getHeight()-bottom-15*unit)/getHeight():.92f,effectiveMode()==3?30:28);
        publishLayout();
    }

    // Utility-flagged controls form one contiguous bottom bar (933 preset4gc3):
    // segment width clamps 40..52 units to the free row between the move stick
    // and the nearest right-side button overlapping the bar row (ReDemake's X),
    // centred in that gap. Fraction x in the definition only sets the order;
    // a saved editor centre still wins, a saved scale scales its segment.
    private void layoutUtilityBar() {
        ArrayList<Control> bar = new ArrayList<>();
        for (Control c : controls) if (c.utility) bar.add(c);
        if (bar.size() < 2) return;
        float barTop = Float.MAX_VALUE, barBottom = -Float.MAX_VALUE, firstCy = bar.get(0).bounds.centerY();
        for (Control c : bar) {
            if (Math.abs(c.bounds.centerY() - firstCy) > c.bounds.height()) return; // not one row
            barTop = Math.min(barTop, c.bounds.top); barBottom = Math.max(barBottom, c.bounds.bottom);
        }
        float gapLeft = left, gapRight = getWidth() - right;
        Control move = find("move");
        if (move != null) gapLeft = Math.max(gapLeft, move.bounds.right + 8*unit);
        for (Control c : controls) {
            if (c.utility || c.stick >= 0 || c.key.equals("eye")) continue;
            if (c.bounds.bottom > barTop && c.bounds.top < barBottom && c.bounds.centerX() > getWidth()/2f)
                gapRight = Math.min(gapRight, c.bounds.left - 8*unit);
        }
        if (gapRight <= gapLeft) return;
        float segment = Math.max(40f, Math.min(52f, (gapRight - gapLeft) / bar.size() / unit));
        float barCx = (gapLeft + gapRight) / 2;
        for (int i = 0; i < bar.size(); i++) {
            Control c = bar.get(i);
            float[] placed = placement.get(c.key);
            float w = segment * unit * (placed == null ? 1 : placed[2]);
            float cx = placed == null ? barCx + (i - (bar.size() - 1) / 2f) * segment * unit
                                      : c.bounds.centerX();
            c.bounds.left = cx - w/2; c.bounds.right = cx + w/2; c.cx = cx;
        }
    }

    // Plain GameCube-style chip (933): one flat fill and a single thin ring.
    private void drawChip(Canvas canvas, Control c, boolean down, int alpha, boolean hasContent,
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
                : editing && !controlVisible(c.key) ? 0xff777777
                : (Math.round(opacity * 200) << 24) | 0xffffff);
        RectF ring = new RectF(c.bounds);
        ring.inset(paint.getStrokeWidth() / 2, paint.getStrokeWidth() / 2);
        if (round) canvas.drawOval(ring, paint);
        else canvas.drawRoundRect(ring, ring.height() / 2, ring.height() / 2, paint);
    }

    // One dark rounded bar behind the utility segments (933 reference bottom bar).
    private void drawBottomBar(Canvas canvas) {
        if (editing || (state & 1) != 0) return;
        RectF bar = null;
        for (Control c : controls) if (c.utility && placement.isVisible(c.key)) {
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
    // book, Navi sparkle, settings grid (933). Unknown keys keep their label only.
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
            case "aim":
                canvas.drawOval(new RectF(cx-r*1.3f, cy-r*.75f, cx+r*1.3f, cy+r*.75f), paint);
                paint.setStyle(Paint.Style.FILL);
                canvas.drawCircle(cx, cy, 3*unit, paint);
                break;
            case "openmap":
                canvas.drawRect(cx-r, cy-r*.8f, cx+r, cy+r*.8f, paint);
                canvas.drawLine(cx-r/3, cy-r*.8f, cx-r/3, cy+r*.8f, paint);
                canvas.drawLine(cx+r/3, cy-r*.8f, cx+r/3, cy+r*.8f, paint);
                break;
            case "journal":
                canvas.drawRect(cx-r*.8f, cy-r, cx+r*.8f, cy+r, paint);
                canvas.drawLine(cx-r*.35f, cy-r, cx-r*.35f, cy+r, paint);
                break;
            case "navi": {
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
            case "settings":
                paint.setStyle(Paint.Style.FILL);
                for (int gx=-1; gx<=1; gx++) for (int gy=-1; gy<=1; gy++)
                    canvas.drawCircle(cx+gx*6*unit, cy+gy*6*unit, 1.8f*unit, paint);
                break;
            default:
                break;
        }
        paint.setStyle(Paint.Style.FILL); paint.setColor(Color.WHITE);
        paint.setTextAlign(Paint.Align.CENTER); paint.setTextSize(9*unit);
        float fit = paint.measureText(c.label);
        if (fit > c.bounds.width()-6*unit)
            paint.setTextSize(paint.getTextSize()*(c.bounds.width()-6*unit)/fit);
        canvas.drawText(c.label, cx, c.bounds.bottom-4*unit-paint.descent(), paint);
    }

    private void publishLayout() {
        java.util.Arrays.fill(anchors, 0);
        boolean naviUtilityIcon = false;
        for (Control c : controls) if (c.slot >= 0 && placement.isVisible(c.key)) {
            anchors[c.slot*3] = c.bounds.centerX()/getWidth();
            anchors[c.slot*3+1] = c.bounds.centerY()/getHeight();
            anchors[c.slot*3+2] = Math.min(c.bounds.width(), c.bounds.height())*.76f/getHeight();
            if (c.slot == 8) naviUtilityIcon = c.key.equals("fairy") || c.key.equals("map") || (effectiveMode()==3&&c.key.equals("cu"));
        }
        if (mode > 0 && getWidth() > 0 && getHeight() > 0) {
            Control map = find("map") != null ? find("map") : find("openmap");
            float mapRight = map != null ? map.bounds.right / getWidth() : .68f;
            float diamondBottom = 0;
            for (Control c : controls) {
                if (placement.isVisible(c.key) && (c.key.equals("a") || c.key.equals("b") || c.key.equals("cl") ||
                        c.key.equals("cd") || (effectiveMode() != 3 && c.key.equals("cr")))) {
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
        else if (c.customAction != null) host.integratedTouchAction(c.customAction,false);
        else if (c.mask != 0) host.integratedTouchButton(c.mask,false);
        c.pointer = -1; c.dx = c.dy = 0;
    }
    private void cancelInputs() {
        for (int i=0;i<fingers.size();i++) release(fingers.valueAt(i));
        fingers.clear(); host.integratedTouchReset();
        for (int i=0;i<overlayPointers.size();i++) {
            try { host.integratedOverlayPointer(0,0,3,overlayPointers.keyAt(i)); }
            catch (UnsatisfiedLinkError notYetLoaded) { }
        }
        overlayPointers.clear();
    }
    private boolean overlayPointer(MotionEvent e,int index,int phase) {
        if (getWidth()<=0||getHeight()<=0) return false;
        try {
            return host.integratedOverlayPointer(e.getX(index)/getWidth(),e.getY(index)/getHeight(),
                    phase,e.getPointerId(index));
        } catch (UnsatisfiedLinkError notYetLoaded) { return false; }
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
    private static boolean isDpadDirection(String key) {
        return key.equals("du") || key.equals("dd") || key.equals("dl") || key.equals("dr");
    }
    private boolean controlVisible(String key) {
        return key.equals("pad") ? placement.isDpadVisible() : placement.isVisible(key);
    }
    private void drawModernDpad(Canvas canvas) {
        if (effectiveMode() != 3 || !(shown || editing) || (!editing && ((state&1)!=0 || !placement.isDpadVisible()))) return;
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
    @Override protected void onSizeChanged(int w,int h,int ow,int oh) { cancelInputs(); layoutControls(); }
    @Override protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (!enabled || suspended || host.isExtractionActive()) return;
        // Mods register after the menu/overlay configure; follow the
        // resolved style (key identity, enabled fallback) and registry.
        int resolved = host.integratedTouchResolvedStyle();
        if (resolved != mode || host.integratedTouchGeneration() != generation) {
            host.noteIntegratedTouchMode(resolved);
            configure(resolved, cfgEnabled, floatingLeft, floatingRight, scale, opacity, transparentSticks);
            return;
        }
        int next = host.integratedTouchState();
        if (next != state) {
            // Icon/action changes affect lettering, not pointer ownership or held input.
            boolean sceneChanged = ((next ^ state) & 255) != 0;
            if (((next ^ state) & (8|64|128)) != 0) bindings = host.integratedTouchBindings(mode);
            state=next;
            if (sceneChanged) { cancelInputs(); layoutControls(); }
        }
        if (editing) { paint.setColor(0xee080b12); canvas.drawRect(0,0,getWidth(),getHeight(),paint); }
        drawModernDpad(canvas);
        drawBottomBar(canvas);
        for (Control c : controls) {
            if (effectiveMode()==3 && (c.key.equals("pad") || isDpadDirection(c.key))) continue;
            boolean visible = controlVisible(c.key);
            if (!editing && !visible) continue;
            // The N64 layout keeps its original C-buttons; free camera is a
            // touch-only right-side region with no circle or knob drawn in play.
            if (!editing && effectiveMode() == 1 && c.stick == 1) continue;
            if (!editing && (state&1)!=0 && !c.key.equals("settings") && !c.key.equals("eye")) continue;
            boolean down=c.pointer>=0;
            if(c.stick>=0 && !editing && isFloating(c) && !down) continue;
            // Item-bearing centers remain transparent so native HD icon textures show through.
            boolean hasContent = !editing && c.slot >= 0 && (state & (1 << (8+c.slot))) != 0;
            boolean footer = c.key.equals("settings") || c.key.equals("start") || c.key.equals("map");
            int alpha = editing ? (visible ? 190 : 45)
                    : Math.round(255 * opacity * (hasContent ? .12f : footer && !c.utility ? .34f : .58f));
            boolean transparentBase = c.stick >= 0 && (transparentSticks || isFloating(c)) && !editing;
            boolean round = c.stick>=0 || Math.abs(c.bounds.width()-c.bounds.height())<.5f;
            boolean barSegment = c.utility && !editing && (state&1)==0;
            if (barSegment) { // container + icon/label are the bar's own drawing
                if (down) {
                    paint.setStyle(Paint.Style.FILL); paint.setColor(0x40ffffff);
                    canvas.drawRoundRect(c.bounds, 9*unit, 9*unit, paint);
                }
            } else drawChip(canvas, c, down, alpha, hasContent, footer, round, transparentBase);
            paint.setStyle(Paint.Style.FILL);paint.setColor(Color.WHITE);
            float buttonScale = Math.min(c.bounds.width(),c.bounds.height()) / (c.key.equals("a") && effectiveMode()==2 ? 74*unit : 58*unit);
            // A square single-letter button letters like a face button even with
            // no item slot (ReDemake's B put-away); pills keep the small label.
            boolean faceLetter = c.label.length() == 1 && (c.slot >= 0 || c.mask == 0x01000000 ||
                    (Math.abs(c.bounds.width()-c.bounds.height())<.5f && c.bounds.width() >= 44*unit));
            paint.setTextAlign(hasContent ? Paint.Align.RIGHT : Paint.Align.CENTER);
            paint.setTextSize((faceLetter ? (hasContent ? 13 : c.key.equals("a") && effectiveMode()==2 ? 31 : 24)*buttonScale : 13)*unit);
            if (c.utility && paint.measureText(c.label) > c.bounds.width() - 6*unit)
                paint.setTextSize(paint.getTextSize() * (c.bounds.width() - 6*unit) / paint.measureText(c.label));
            if(c.stick>=0&&!editing) {
                float knobX = c.cx+c.dx*c.bounds.width()*.34f, knobY = c.cy+c.dy*c.bounds.height()*.34f;
                paint.setColor((Math.round(opacity*235)<<24)|0x1a2029);
                canvas.drawCircle(knobX,knobY,13*unit,paint);
                paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth(1.5f*unit);
                paint.setColor((Math.round(opacity*200)<<24)|0xffffff);
                canvas.drawCircle(knobX,knobY,13*unit-paint.getStrokeWidth()/2,paint);
                paint.setStyle(Paint.Style.FILL);paint.setColor(Color.WHITE);
            } else if (barSegment) {
                drawBarSegment(canvas,c);
            } else if ((c.key.equals("fairy") || c.key.equals("map") || (effectiveMode()==3&&c.key.equals("cu"))) && (c.slot == 8 || c.mask == 0x10000)) {
                Typeface letters = paint.getTypeface();
                if (iconTypeface != null) paint.setTypeface(iconTypeface);
                paint.setTextAlign(Paint.Align.CENTER);
                paint.setTextSize(Math.min(c.bounds.width(), c.bounds.height()) * .72f);
                paint.setColor(c.slot == 8 && hasContent ? 0xffffdf79 : Color.WHITE);
                String glyph = iconTypeface == null ? (c.slot == 8 ? "✦" : "▧") : (c.slot == 8 ? "\ue65f" : "\ue55b");
                canvas.drawText(glyph,c.bounds.centerX(),c.bounds.centerY()-(paint.ascent()+paint.descent())/2,paint);
                paint.setTypeface(letters);
            } else if (!(hasContent && c.key.equals("fairy"))) {
                float y=hasContent?c.bounds.bottom-6*unit*buttonScale-paint.descent():c.bounds.centerY()-(paint.ascent()+paint.descent())/2;
                float x=hasContent?c.bounds.right-6*unit*buttonScale:c.bounds.centerX();
                canvas.drawText(c.label + (editing&&!visible?" (off)":""),x,y,paint);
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
            Control selectedForHide = find(selected);
            boolean canHide = !selected.isEmpty() && !selected.equals("settings") && !selected.equals("eye") &&
                    (selectedForHide == null || !selectedForHide.fixed);
            String[] names={"Save","Reset","Cancel",canHide&&!controlVisible(selected)?"Show":"Hide"};
            float panelUnit = Math.min(unit, getWidth()/500f);
            float gap=8*panelUnit,width=Math.min(90*panelUnit,(getWidth()-left-right-3*gap)/4);
            float start=(getWidth()-4*width-3*gap)/2, panelY=top+32*panelUnit;
            for(int i=0;i<4;i++) {
                RectF b=editorButtons[i];b.set(start+i*(width+gap),panelY,start+i*(width+gap)+width,panelY+40*panelUnit);
                paint.setColor(i==0?0xff66572c:i==3&&!canHide?0xff20252d:0xff2b3a4b);
                canvas.drawRoundRect(b,5*unit,5*unit,paint);
                paint.setColor(i==3&&!canHide?0xff888888:Color.WHITE);paint.setTextSize(14*panelUnit);
                float textWidth=paint.measureText(names[i]);
                if(textWidth>width-10*panelUnit)paint.setTextSize(paint.getTextSize()*(width-10*panelUnit)/textWidth);
                canvas.drawText(names[i],b.centerX(),b.centerY()-(paint.ascent()+paint.descent())/2,paint);
            }
            paint.setColor(Color.WHITE);paint.setTextSize(12*panelUnit);
            canvas.drawText(selectedControl==null?"Select a control · Drag to move · Drag corner handles to resize":
                    "Selected: "+controlName(selectedControl)+" · "+(controlVisible(selected)?"On":"Off"),
                    getWidth()/2,panelY-12*panelUnit,paint);
        }
        publishLayout(); postInvalidateOnAnimation();
    }

    private boolean editorTouch(MotionEvent e) {
        int action=e.getActionMasked();
        if(action==MotionEvent.ACTION_DOWN) {
            float x=e.getX(),y=e.getY();
            for(int i=0;i<4;i++)if(editorButtons[i].contains(x,y)) {
                if(i==0)finishEditing(true);
                else if(i==1){placement.clear();selected="";layoutControls();}
                else if(i==2)finishEditing(false);
                else if(i==3)toggleSelectedVisibility();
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
                    placement.set(selected,(e.getX(index)-dragX)/getWidth(),(e.getY(index)-dragY)/getHeight(),old==null?1:old[2]);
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
    private void toggleSelectedVisibility() {
        final String key=selected;
        Control c=find(key);
        if(!editing||c==null||c.fixed||key.equals("settings")||key.equals("eye"))return;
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
    @Override public boolean onTouchEvent(MotionEvent e) {
        if(!enabled||suspended||host.isExtractionActive())return false;
        if(editing)return editorTouch(e);
        int action=e.getActionMasked(),index=e.getActionIndex(),id=e.getPointerId(index);
        if(action==MotionEvent.ACTION_DOWN||action==MotionEvent.ACTION_POINTER_DOWN) {
            float x=e.getX(index),y=e.getY(index);Control chosen=null;
            for(Control c:controls)if(!c.key.equals("pad")&&placement.isVisible(c.key)&&c.stick<0&&c.pointer<0&&c.bounds.contains(x,y)&&
                    ((state&1)==0||c.key.equals("settings")||c.key.equals("eye"))){chosen=c;break;}
            // Fixed sticks use their editable bounds. Floating sticks use their
            // screen side, not the decorative/editor circle's old hit rectangle.
            if(chosen==null && (state&1)==0)for(Control c:controls)
                if(placement.isVisible(c.key)&&c.stick>=0&&!isFloating(c)&&c.pointer<0&&c.bounds.contains(x,y)){chosen=c;break;}
            if(chosen==null && (state&1)==0)for(Control c:controls)
                if(placement.isVisible(c.key)&&c.stick>=0&&isFloating(c)&&c.pointer<0&&
                        TouchLayout.floatingStickContains(c.stick,x/getWidth(),y/getHeight())){chosen=c;break;}
            if(chosen==null){
                // No touch-control hit: offer the touch to mod overlays.
                if((state&1)==0&&overlayPointer(e,index,0)){overlayPointers.put(id,true);return true;}
                return fingers.size()>0||overlayPointers.size()>0;
            }
            if(chosen.key.equals("eye")){cancelInputs();shown=!shown;layoutControls();return true;}
            if(chosen.key.equals("settings")){cancelInputs();host.nativeGamepadBackPressed();return true;}
            chosen.pointer=id;fingers.put(id,chosen);
            if(chosen.stick>=0){if(isFloating(chosen)){chosen.cx=x;chosen.cy=y;}move(chosen,x,y);}
            else if(chosen.customAction!=null)host.integratedTouchAction(chosen.customAction,true);
            else if((state&1)!=0)host.integratedMenuButton(chosen.mask,true);
            else host.integratedTouchButton(chosen.mask,true);
            invalidate();return true;
        }
        if(action==MotionEvent.ACTION_MOVE){for(int i=0;i<e.getPointerCount();i++){Control c=fingers.get(e.getPointerId(i));if(c!=null&&c.stick>=0)move(c,e.getX(i),e.getY(i));else if(overlayPointers.get(e.getPointerId(i)))overlayPointer(e,i,1);}invalidate();return fingers.size()>0||overlayPointers.size()>0;}
        if(action==MotionEvent.ACTION_UP||action==MotionEvent.ACTION_POINTER_UP){Control c=fingers.get(id);if(c!=null){host.integratedMenuButton(c.mask,false);release(c);fingers.remove(id);invalidate();return true;}if(overlayPointers.get(id)){overlayPointer(e,index,2);overlayPointers.delete(id);return true;}}
        if(action==MotionEvent.ACTION_CANCEL){cancelInputs();layoutControls();return true;}
        return fingers.size()>0||overlayPointers.size()>0;
    }
}
