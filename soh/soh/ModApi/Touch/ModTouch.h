#ifndef SOH_MOD_API_MOD_TOUCH_H
#define SOH_MOD_API_MOD_TOUCH_H

#include <stdbool.h>
#include <stdint.h>

// Generic touch-control styles and actions for mods.
//
// The host owns the overlay (Android Java view, iOS native view), the layout
// editor (drag / resize / hide, persisted per style), the binding menu and
// input routing. A mod only *defines* a style: a list of controls with
// geometry, plus optionally custom actions that utility buttons dispatch to
// mod callbacks. Nothing here is specific to one mod.
//
// Host styles keep their historic ids; registered styles are allocated
// dynamic ids >= SOH_TOUCH_STYLE_FIRST_MOD. The numeric id is NOT stable
// across boots (it depends on which mods load, in which order): the host
// persists the style *key* next to the numeric setting and resolves the key
// back to the current id, so bindings and editor placements (also keyed by
// the style key) survive registration-order changes and mod removal.

#define SOH_TOUCH_STYLE_CLASSIC 0
#define SOH_TOUCH_STYLE_N64 1
#define SOH_TOUCH_STYLE_GAMECUBE 2
#define SOH_TOUCH_STYLE_MODERN 3
#define SOH_TOUCH_STYLE_FIRST_MOD 4
// Host + mod styles together. Registration beyond this is refused, never
// truncated: every style-indexed table in the host is sized or generated
// from the registry up to this bound (see docs/TOUCH.md, "run #10 rule").
#define SOH_TOUCH_STYLE_MAX 8

// Host game actions a touch control can be bound to. The values are the
// host's TouchHud action ids and never change; new host actions append
// before SOH_TOUCH_ACTION_COUNT.
typedef enum {
    SOH_TOUCH_ACTION_DISABLED = 0,
    SOH_TOUCH_ACTION_A = 1,
    SOH_TOUCH_ACTION_SWORD_B = 2,
    SOH_TOUCH_ACTION_TARGET = 3,
    SOH_TOUCH_ACTION_SHIELD = 4,
    SOH_TOUCH_ACTION_NAVI = 5,
    SOH_TOUCH_ACTION_ITEM_LEFT = 6,
    SOH_TOUCH_ACTION_ITEM_DOWN = 7,
    SOH_TOUCH_ACTION_ITEM_RIGHT = 8,
    SOH_TOUCH_ACTION_EXTRA_L = 9,
    SOH_TOUCH_ACTION_FIRST_PERSON = 10,
    SOH_TOUCH_ACTION_PAUSE = 11,
    SOH_TOUCH_ACTION_DPAD_UP = 12,
    SOH_TOUCH_ACTION_DPAD_DOWN = 13,
    SOH_TOUCH_ACTION_DPAD_LEFT = 14,
    SOH_TOUCH_ACTION_DPAD_RIGHT = 15,
    SOH_TOUCH_ACTION_TOGGLE_MAP = 16,
    SOH_TOUCH_ACTION_MANUAL_JUMP = 17,
    SOH_TOUCH_ACTION_MODIFIER_1 = 18,
    SOH_TOUCH_ACTION_MODIFIER_2 = 19,
    SOH_TOUCH_ACTION_COUNT = 20,
    // The control dispatches its customAction instead of a host action.
    SOH_TOUCH_ACTION_CUSTOM = -1,
} SOHModTouchAction;

// Control geometry: x/y are the control *centre*. By default they are
// normalised screen coordinates (0..1). With an ANCHOR flag the matching
// coordinate is instead an offset in host touch units from that screen
// edge (safe-area inset included), which is how docked clusters keep their
// spacing on wide screens. width/height are always in host touch units.
#define SOH_TOUCH_ANCHOR_LEFT (1u << 0)
#define SOH_TOUCH_ANCHOR_RIGHT (1u << 1)
#define SOH_TOUCH_ANCHOR_TOP (1u << 2)
#define SOH_TOUCH_ANCHOR_BOTTOM (1u << 3)
// Drawn as a utility-bar segment (flat, small label) instead of a button.
#define SOH_TOUCH_FLAG_UTILITY (1u << 4)
// The layout editor cannot hide this control (settings/eye are always so).
#define SOH_TOUCH_FLAG_FIXED (1u << 5)

// Style flags.
// Start from the base style's full layout, then apply this style's controls
// as additions / overrides by key. Without it the control list is the whole
// layout (the host still guarantees settings + eye controls exist).
#define SOH_TOUCH_STYLE_INHERIT_BASE (1u << 0)

// One control. This struct is a fixed ABI (arrays of it are handed over), so
// it never grows; new per-control data goes in a new registration call.
// key: [a-z0-9_]{1,24}, unique in the style, stable across releases (editor
// placements persist by key). The sixteen host binding keys
// (a,b,cl,cd,cr,cu,z,l,r,du,dd,dl,dr,start,fairy,map) are rebindable in
// Settings > Touch Controls; for those, `action` is the *default*
// assignment. Any other key with a host action is fixed to that action.
// Host-handled keys: "settings" (opens the menu), "eye" (show/hide the
// overlay), "move"/"look" (sticks, stick 0/1), "pad" (Modern D-pad plate).
typedef struct {
    const char* key;
    const char* label;        // never NULL/empty; shown on the button and in menus
    int32_t action;           // SOHModTouchAction, or SOH_TOUCH_ACTION_CUSTOM
    const char* customAction; // registered action key when action is CUSTOM, else NULL
    float x, y;               // centre; normalised, or edge offset with ANCHOR flags
    float width, height;      // host touch units
    int8_t slot;              // HUD item-icon slot 0..9, or -1 (derived from action)
    int8_t stick;             // -1 button, 0 move stick, 1 look stick
    uint32_t color;           // 0xRRGGBB, 0 = host default gray
    uint32_t flags;           // SOH_TOUCH_ANCHOR_* / SOH_TOUCH_FLAG_*
} SOHModTouchControl;

// A custom action a utility control can dispatch. Callbacks run on the game
// thread, in press/release order, never while the host menu captures input
// (presses are dropped then; releases always run so mod state cannot stick).
typedef void (*SOHModTouchActionFunc)(void* userData);
typedef struct {
    uint32_t structSize;
    const char* key;   // [a-z0-9][a-z0-9._-]{0,63}, namespaced, permanent
    const char* label; // shown in docs/menus; never NULL/empty
    SOHModTouchActionFunc onPress;   // may be NULL
    SOHModTouchActionFunc onRelease; // may be NULL
    void* userData;
} SOHModTouchActionDef;

// A touch style. structSize lets this grow at the end: fields after
// controlCount are optional and read only when structSize covers them.
typedef struct {
    uint32_t structSize;
    const char* key;   // [a-z0-9][a-z0-9._-]{0,63}, namespaced, permanent
    const char* label; // combobox entry in Settings > Touch Controls
    int32_t baseStyle; // host style 1..3: geometry/labels/right-stick behaviour inherited
    const SOHModTouchControl* controls;
    uint32_t controlCount;
    // Optional from here on.
    uint32_t flags;           // SOH_TOUCH_STYLE_*
    const char* enabledCvar;  // when set and 0, the style is hidden and falls back to baseStyle
    const char* jumpControlKey; // control fixed as the Manual Jump button; NULL = player chooses
    const char* enabledCvar2;   // second gate (e.g. master + feature toggle), same semantics
} SOHModTouchStyle;

#ifdef __cplusplus
extern "C" {
#endif

// Registration is ModInit-time, append-only and first-come: a duplicate key
// is refused (returns false), never replaced. Register actions before the
// style that references them; a style naming an unregistered custom action
// is refused whole, so a half-wired layout can never appear.
bool ModTouch_RegisterAction(const SOHModTouchActionDef* action);
bool ModTouch_RegisterStyle(const SOHModTouchStyle* style);

#ifdef __cplusplus
}
#endif

#endif
