#pragma once
// Host-side view of the generic touch registry (ModTouch.h is the mod ABI).
// Every function here is total: any style id / binding index a stale config
// or a removed mod can produce returns a safe host fallback, never a null
// label, an out-of-range table read or a throw. That is the run #10 rule:
// startup builds every label up front, for styles nobody selected.
#include "soh/ModApi/Touch/ModTouch.h"
#include "soh/Enhancements/controls/TouchHudBindings.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ModTouch {

struct Control {
    std::string key, label, customAction;
    int action = SOH_TOUCH_ACTION_DISABLED;
    float x = 0, y = 0, width = 0, height = 0;
    int slot = -1, stick = -1;
    uint32_t color = 0, flags = 0;
};

struct Style {
    int id = 0;
    int baseStyle = SOH_TOUCH_STYLE_MODERN;
    std::string key, label, enabledCvar, enabledCvar2, jumpControlKey;
    uint32_t flags = 0;
    std::vector<Control> controls;
    // Stable CVar paths, keyed by style key (not the dynamic id).
    std::array<std::string, TouchHud::BindingCount> bindingCvars;
    std::string jumpCvar;
    const Control* FindControl(const std::string& controlKey) const {
        for (const auto& control : controls) {
            if (control.key == controlKey) return &control;
        }
        return nullptr;
    }
};

const Style* FindStyle(int id);
const Style* FindStyleByKey(const char* key);
std::vector<const Style*> Styles();
// Bumped on every successful registration; overlays poll it to pick up
// styles registered after they were configured (menu builds before mods).
uint32_t Generation();

// The style a saved setting means right now: a registered key wins over the
// numeric id (ids move when the mod set changes); an unregistered dynamic
// id is returned as-is so the overlay can show its fallback controls and
// the menu can label it unavailable instead of silently rewriting config.
int ResolveStyle(int savedStyle, const char* savedKey);
// Base host style whose geometry/behaviour a style follows (itself for host
// styles, clamped to 1..3 for integrated styles, 0 for Classic).
int BaseStyle(int style);

// Binding tables, dynamic-aware and total (see header comment).
const char* BindingCvar(int style, int index);
int DefaultAction(int style, int index);
const char* BindingLabel(int style, int index);
bool HasBindableControl(int style, int index);
const char* JumpCvar(int style);
// Binding index Manual Jump overrides, or -1. A style with jumpControlKey
// fixes it; otherwise the base style's player-chosen mapping applies.
int JumpIndex(int style, int choice);
bool HasFixedJumpControl(int style);

// Custom-action dispatch: QueueAction is called from the platform overlay
// thread; DispatchQueued runs callbacks on the game thread.
void QueueAction(const char* key, bool pressed);
void DispatchQueued(bool menuCaptured);

// "preset.<key>" for a registered style (editor placement persistence),
// "preset<id>" for host styles. Returned pointer is registry-owned/stable
// for registered styles; for host styles it points to a static table.
const char* PlacementKey(int style);
// Line-encoded control list for the Android overlay; empty for host styles.
// Format documented in mod-sdk/docs/TOUCH.md.
std::string EncodeControls(int style);

} // namespace ModTouch
