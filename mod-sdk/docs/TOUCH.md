# Touch styles and actions

A mod can register its own integrated touch-control layout. The host still
owns everything physical: rendering the overlay (Android and iOS), the
**Edit Layout** editor (drag, resize, hide/show, persisted per style),
binding assignments in Settings > Touch Controls, item-icon anchors, and
input routing. The mod only *defines* the layout and, optionally, custom
actions that utility buttons dispatch back into the mod.

Guard both calls with `SOH_MOD_API_HAS` so the mod still loads on an older
host:

```c
if (!SOH_MOD_API_HAS(api, RegisterTouchStyle)) return; // no touch hook here
```

## Custom actions first

A utility button that does something only your mod knows (open a panel,
toggle a mode) dispatches a named action. Register actions before the
style that references them; a style naming an unregistered action is
refused whole, so a half-wired layout can never appear.

```c
static void OnOpenMap(void* userData) { /* game thread */ }

SOHModTouchActionDef openMap = { sizeof(SOHModTouchActionDef),
    "mymod.open_map", "Open Map", OnOpenMap, NULL, NULL };
api->RegisterTouchAction(&openMap);
```

Callbacks run on the **game thread**, in press/release order. Presses are
dropped while the host menu captures input; releases always run, so mod
state cannot stick. Keys are namespaced (`[a-z0-9][a-z0-9._-]{0,63}`),
permanent, and first-come: a duplicate key is refused, never replaced.

## Defining a style

```c
static const SOHModTouchControl kControls[] = {
    // key, label, action, custom, x, y, w, h, slot, stick, color, flags
    { "a", "A", SOH_TOUCH_ACTION_A, NULL, 99, 101, 74, 74, -1, -1, 0x22707b,
      SOH_TOUCH_ANCHOR_RIGHT | SOH_TOUCH_ANCHOR_BOTTOM },
    { "openmap", "Map", SOH_TOUCH_ACTION_CUSTOM, "mymod.open_map",
      0.475f, 32, 52, 36, -1, -1, 0x141a24,
      SOH_TOUCH_FLAG_UTILITY | SOH_TOUCH_ANCHOR_BOTTOM },
    // ... every control, including move/look sticks and eye
};

SOHModTouchStyle style = { sizeof(SOHModTouchStyle) };
style.key = "mymod";            // permanent; bindings/placements key on it
style.label = "My Layout";      // Settings > Touch Controls combobox entry
style.baseStyle = SOH_TOUCH_STYLE_GAMECUBE;
style.controls = kControls;
style.controlCount = sizeof(kControls) / sizeof(kControls[0]);
style.enabledCvar = "gMods.MyMod.Enabled"; // off = hidden, falls back to base
api->RegisterTouchStyle(&style);
```

Rules the host validates (any violation refuses the whole style):

- `baseStyle` is a host integrated style (N64/GameCube/Modern). It decides
  inherited geometry, right-stick behaviour, and the fallback layout.
- Control keys are `[a-z0-9_]{1,24}`, unique in the style, stable across
  releases — editor placements persist by key. Labels are never
  NULL/empty; they show on the button and in the binding menu.
- The sixteen host binding keys (`a b cl cd cr cu z l r du dd dl dr start
  fairy map`) are rebindable by the player; for those, `action` is the
  *default* assignment. Any other key with a host action is fixed to it.
  A control has exactly one dispatch path: host action **or** custom
  action, never both.
- Host-handled keys: `settings` (opens the menu), `eye` (show/hide the
  overlay), `move`/`look` (sticks 0/1), `pad` (Modern D-pad plate). If a
  full layout omits `settings`/`eye`, the host adds them — a mod layout
  can never trap the player.
- Geometry: `x`/`y` are the control centre, normalised `0..1` by default.
  With `SOH_TOUCH_ANCHOR_LEFT/RIGHT/TOP/BOTTOM` the matching coordinate is
  an offset in host touch units from that safe-area edge, so docked
  clusters keep their spacing on wide screens. `width`/`height` are host
  touch units. `slot` is a HUD item-icon slot `0..9` or `-1` to derive it
  from the action. `color` is `0xRRGGBB`, `0` for host gray.
  `SOH_TOUCH_FLAG_UTILITY` draws a flat utility-bar segment;
  `SOH_TOUCH_FLAG_FIXED` makes a control un-hideable in the editor.
- `SOH_TOUCH_STYLE_INHERIT_BASE` starts from the base style's full layout
  and applies your controls as additions/overrides by key — the cheap way
  to add a utility bar to GameCube. Without it, your list is the layout.
- `jumpControlKey` fixes one bindable control as the Manual Jump button
  (no Jump Button choice is offered for the style). Without it, the
  player chooses as on the base style.
- `enabledCvar` / `enabledCvar2`: when either is set and `0`, the style
  disappears from the combobox and the overlay falls back to the base
  style, live. Use both for master + feature toggles.

## Identity, persistence, removal

Registered styles get dynamic ids `>= 4` (at most four mod styles). The id
is **not** stable across boots, so the host persists the style *key*
(`TouchControls.StyleKey`) next to the numeric setting and resolves the
key back to the current id. Binding assignments
(`TouchControls.Bindings.<style-key>.<control-key>`) and editor placements
(`preset.<style-key>`) are keyed the same way, so they survive
registration-order changes. If the mod is removed, the saved style shows
as "Mod style (unavailable)" with fallback controls; the player's config
is never silently rewritten.

## What you don't get (yet)

- Live control rects back into the mod (for overlay anchoring).
- Rebinding a button to a custom action; custom actions live on their own
  utility controls.
- Ocarina-note / quick-select-ring special modes; those are host layout
  behaviours a style definition cannot express today.

The ReDemake mod (`mod-sdk/mods/redemake/touch.c`) is a complete worked
example: full GameCube geometry with remapped keys plus a
Pause/Aim/Map/Journal/Navi/Settings utility bar.
