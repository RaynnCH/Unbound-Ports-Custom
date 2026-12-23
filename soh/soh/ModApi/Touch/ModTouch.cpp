#include "soh/ModApi/Touch/ModTouchRegistry.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <set>

// Registry for generic mod touch styles/actions. Deliberately free of game
// dependencies (no CVars, no PlayState) so it can be unit-tested standalone
// and called from ModInit before the menu/overlay exist.
namespace {

struct Action {
    std::string key, label;
    SOHModTouchActionFunc onPress = nullptr, onRelease = nullptr;
    void* userData = nullptr;
};

std::mutex sMutex;
std::deque<Action> sActions;
std::deque<ModTouch::Style> sStyles; // deque: Style* handed out stays valid
uint32_t sGeneration = 0;
std::deque<std::pair<std::string, bool>> sQueue;

bool ValidNamespacedKey(const char* key) {
    if (key == nullptr) return false;
    const size_t length = std::strlen(key);
    if (length == 0 || length > 64) return false;
    for (size_t i = 0; i < length; ++i) {
        const char c = key[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                        (i > 0 && (c == '.' || c == '_' || c == '-'));
        if (!ok) return false;
    }
    return true;
}

bool ValidControlKey(const char* key) {
    if (key == nullptr) return false;
    const size_t length = std::strlen(key);
    if (length == 0 || length > 24) return false;
    for (size_t i = 0; i < length; ++i) {
        const char c = key[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    }
    return true;
}

bool ValidLabel(const char* label) {
    if (label == nullptr) return false;
    const size_t length = std::strlen(label);
    if (length == 0 || length > 64) return false;
    // '|' and newline are the Android encoding separators.
    return std::strchr(label, '|') == nullptr && std::strchr(label, '\n') == nullptr;
}

bool IsHostSpecialKey(const std::string& key) {
    return key == "settings" || key == "eye" || key == "move" || key == "look" || key == "pad";
}

int BindingIndexOf(const std::string& key) {
    for (int i = 0; i < TouchHud::BindingCount; ++i) {
        if (key == TouchHud::Keys[i]) return i;
    }
    return -1;
}

const Action* FindActionLocked(const std::string& key) {
    for (const auto& action : sActions) {
        if (action.key == key) return &action;
    }
    return nullptr;
}

} // namespace

extern "C" bool ModTouch_RegisterAction(const SOHModTouchActionDef* def) {
    if (def == nullptr || def->structSize < offsetof(SOHModTouchActionDef, userData) + sizeof(void*)) return false;
    if (!ValidNamespacedKey(def->key) || !ValidLabel(def->label)) return false;
    if (def->onPress == nullptr && def->onRelease == nullptr) return false;
    std::lock_guard lock(sMutex);
    if (sActions.size() >= 64 || FindActionLocked(def->key) != nullptr) return false;
    sActions.push_back({ def->key, def->label, def->onPress, def->onRelease, def->userData });
    ++sGeneration;
    return true;
}

extern "C" bool ModTouch_RegisterStyle(const SOHModTouchStyle* def) {
    if (def == nullptr ||
        def->structSize < offsetof(SOHModTouchStyle, controlCount) + sizeof(uint32_t)) return false;
    if (!ValidNamespacedKey(def->key) || !ValidLabel(def->label)) return false;
    if (def->baseStyle < SOH_TOUCH_STYLE_N64 || def->baseStyle > SOH_TOUCH_STYLE_MODERN) return false;
    if (def->controls == nullptr || def->controlCount == 0 || def->controlCount > 64) return false;

    ModTouch::Style style;
    style.baseStyle = def->baseStyle;
    style.key = def->key;
    style.label = def->label;
    if (def->structSize >= offsetof(SOHModTouchStyle, flags) + sizeof(uint32_t)) style.flags = def->flags;
    if (def->structSize >= offsetof(SOHModTouchStyle, enabledCvar) + sizeof(const char*) &&
        def->enabledCvar != nullptr) {
        if (std::strlen(def->enabledCvar) > 128) return false;
        style.enabledCvar = def->enabledCvar;
    }
    if (def->structSize >= offsetof(SOHModTouchStyle, enabledCvar2) + sizeof(const char*) &&
        def->enabledCvar2 != nullptr) {
        if (std::strlen(def->enabledCvar2) > 128) return false;
        style.enabledCvar2 = def->enabledCvar2;
    }
    if (def->structSize >= offsetof(SOHModTouchStyle, jumpControlKey) + sizeof(const char*) &&
        def->jumpControlKey != nullptr) {
        if (!ValidControlKey(def->jumpControlKey)) return false;
        style.jumpControlKey = def->jumpControlKey;
    }

    std::set<std::string> seen;
    for (uint32_t i = 0; i < def->controlCount; ++i) {
        const SOHModTouchControl& in = def->controls[i];
        if (!ValidControlKey(in.key) || !ValidLabel(in.label)) return false;
        if (!seen.insert(in.key).second) return false;
        if (in.action != SOH_TOUCH_ACTION_CUSTOM &&
            (in.action < 0 || in.action >= SOH_TOUCH_ACTION_COUNT)) return false;
        if (in.slot < -1 || in.slot > 9 || in.stick < -1 || in.stick > 1) return false;
        if (!std::isfinite(in.x) || !std::isfinite(in.y) || !std::isfinite(in.width) ||
            !std::isfinite(in.height)) return false;
        if (in.width <= 0 || in.width > 400 || in.height <= 0 || in.height > 400) return false;
        const bool anchorX = (in.flags & (SOH_TOUCH_ANCHOR_LEFT | SOH_TOUCH_ANCHOR_RIGHT)) != 0;
        const bool anchorY = (in.flags & (SOH_TOUCH_ANCHOR_TOP | SOH_TOUCH_ANCHOR_BOTTOM)) != 0;
        if ((in.flags & SOH_TOUCH_ANCHOR_LEFT) && (in.flags & SOH_TOUCH_ANCHOR_RIGHT)) return false;
        if ((in.flags & SOH_TOUCH_ANCHOR_TOP) && (in.flags & SOH_TOUCH_ANCHOR_BOTTOM)) return false;
        if (anchorX ? (in.x < -100 || in.x > 1000) : (in.x < -0.5f || in.x > 1.5f)) return false;
        if (anchorY ? (in.y < -100 || in.y > 1000) : (in.y < -0.5f || in.y > 1.5f)) return false;
        ModTouch::Control control;
        control.key = in.key;
        control.label = in.label;
        control.action = in.action;
        if (in.action == SOH_TOUCH_ACTION_CUSTOM) {
            if (!ValidNamespacedKey(in.customAction)) return false;
            control.customAction = in.customAction;
        } else if (in.customAction != nullptr) {
            return false; // one dispatch path per control, never both
        }
        if (in.action == SOH_TOUCH_ACTION_DISABLED && !IsHostSpecialKey(control.key) &&
            BindingIndexOf(control.key) < 0) {
            return false; // a dead non-bindable button is a definition bug
        }
        control.x = in.x;
        control.y = in.y;
        control.width = in.width;
        control.height = in.height;
        control.slot = in.slot;
        control.stick = in.stick;
        control.color = in.color;
        control.flags = in.flags;
        style.controls.push_back(std::move(control));
    }
    if (!style.jumpControlKey.empty()) {
        const ModTouch::Control* jump = style.FindControl(style.jumpControlKey);
        if (jump == nullptr || BindingIndexOf(jump->key) < 0) return false;
    }

    std::lock_guard lock(sMutex);
    if (static_cast<int>(sStyles.size()) >= SOH_TOUCH_STYLE_MAX - SOH_TOUCH_STYLE_FIRST_MOD) return false;
    for (const auto& existing : sStyles) {
        if (existing.key == style.key) return false;
    }
    for (const auto& control : style.controls) {
        if (!control.customAction.empty() && FindActionLocked(control.customAction) == nullptr) return false;
    }
    style.id = SOH_TOUCH_STYLE_FIRST_MOD + static_cast<int>(sStyles.size());
    for (int i = 0; i < TouchHud::BindingCount; ++i) {
        style.bindingCvars[i] =
            std::string(CVAR_SETTING("TouchControls.Bindings.")) + style.key + "." + TouchHud::Keys[i];
    }
    style.jumpCvar = std::string(CVAR_SETTING("TouchControls.JumpButton.")) + style.key;
    sStyles.push_back(std::move(style));
    ++sGeneration;
    return true;
}

namespace ModTouch {

const Style* FindStyle(int id) {
    std::lock_guard lock(sMutex);
    for (const auto& style : sStyles) {
        if (style.id == id) return &style;
    }
    return nullptr;
}

const Style* FindStyleByKey(const char* key) {
    if (key == nullptr || key[0] == '\0') return nullptr;
    std::lock_guard lock(sMutex);
    for (const auto& style : sStyles) {
        if (style.key == key) return &style;
    }
    return nullptr;
}

std::vector<const Style*> Styles() {
    std::lock_guard lock(sMutex);
    std::vector<const Style*> result;
    for (const auto& style : sStyles) result.push_back(&style);
    return result;
}

uint32_t Generation() {
    std::lock_guard lock(sMutex);
    return sGeneration;
}

int ResolveStyle(int savedStyle, const char* savedKey) {
    if (const Style* byKey = FindStyleByKey(savedKey)) return byKey->id;
    return std::clamp(savedStyle, 0, SOH_TOUCH_STYLE_MAX - 1);
}

int BaseStyle(int style) {
    if (style <= 0) return 0;
    if (style <= SOH_TOUCH_STYLE_MODERN) return style;
    const Style* found = FindStyle(style);
    return found != nullptr ? found->baseStyle : TouchHud::DefaultStyle;
}

const char* BindingCvar(int style, int index) {
    index = std::clamp(index, 0, TouchHud::BindingCount - 1);
    if (const Style* found = FindStyle(style)) return found->bindingCvars[index].c_str();
    return TouchHud::BindingCvar(std::clamp(style, 0, SOH_TOUCH_STYLE_MODERN), index);
}

int DefaultAction(int style, int index) {
    index = std::clamp(index, 0, TouchHud::BindingCount - 1);
    if (const Style* found = FindStyle(style)) {
        if (const Control* control = found->FindControl(TouchHud::Keys[index])) {
            if (control->action >= 0) return control->action;
        }
        if (found->flags & SOH_TOUCH_STYLE_INHERIT_BASE) {
            return TouchHud::DefaultAction(found->baseStyle, index);
        }
        return TouchHud::Disabled;
    }
    return TouchHud::DefaultAction(std::clamp(style, 0, SOH_TOUCH_STYLE_MODERN), index);
}

const char* BindingLabel(int style, int index) {
    index = std::clamp(index, 0, TouchHud::BindingCount - 1);
    if (const Style* found = FindStyle(style)) {
        if (const Control* control = found->FindControl(TouchHud::Keys[index])) {
            return control->label.c_str();
        }
    }
    return TouchHud::Keys[index]; // never null: menus build every label up front
}

bool HasBindableControl(int style, int index) {
    index = std::clamp(index, 0, TouchHud::BindingCount - 1);
    const Style* found = FindStyle(style);
    if (found == nullptr) return style >= 1 && style <= SOH_TOUCH_STYLE_MODERN;
    if (found->FindControl(TouchHud::Keys[index]) != nullptr) return true;
    return (found->flags & SOH_TOUCH_STYLE_INHERIT_BASE) != 0;
}

const char* JumpCvar(int style) {
    if (const Style* found = FindStyle(style)) return found->jumpCvar.c_str();
    return TouchHud::JumpCvar(std::clamp(style, 0, SOH_TOUCH_STYLE_MODERN));
}

bool HasFixedJumpControl(int style) {
    const Style* found = FindStyle(style);
    return found != nullptr && !found->jumpControlKey.empty();
}

int JumpIndex(int style, int choice) {
    if (const Style* found = FindStyle(style)) {
        if (!found->jumpControlKey.empty()) return BindingIndexOf(found->jumpControlKey);
        return TouchHud::JumpIndex(found->baseStyle, choice);
    }
    return TouchHud::JumpIndex(style, choice);
}

void QueueAction(const char* key, bool pressed) {
    if (!ValidNamespacedKey(key)) return;
    std::lock_guard lock(sMutex);
    if (FindActionLocked(key) == nullptr) return;
    if (sQueue.size() >= 64) sQueue.pop_front();
    sQueue.emplace_back(key, pressed);
}

void DispatchQueued(bool menuCaptured) {
    std::deque<std::pair<std::string, bool>> pending;
    {
        std::lock_guard lock(sMutex);
        pending.swap(sQueue);
    }
    for (const auto& [key, pressed] : pending) {
        if (pressed && menuCaptured) continue; // menu owns the screen; releases still run
        Action action;
        {
            std::lock_guard lock(sMutex);
            const Action* found = FindActionLocked(key);
            if (found == nullptr) continue;
            action = *found;
        }
        const SOHModTouchActionFunc func = pressed ? action.onPress : action.onRelease;
        if (func != nullptr) func(action.userData);
    }
}

const char* PlacementKey(int style) {
    if (const Style* found = FindStyle(style)) {
        // Registry-owned, built once per style on first use.
        static std::mutex keyMutex;
        static std::deque<std::pair<int, std::string>> keys;
        std::lock_guard lock(keyMutex);
        for (const auto& [id, key] : keys) {
            if (id == style) return key.c_str();
        }
        keys.emplace_back(style, "preset." + found->key);
        return keys.back().second.c_str();
    }
    static const char* const hostKeys[] = { "preset0", "preset1", "preset2", "preset3",
                                            "preset4", "preset5", "preset6", "preset7" };
    return hostKeys[std::clamp(style, 0, SOH_TOUCH_STYLE_MAX - 1)];
}

std::string EncodeControls(int style) {
    const Style* found = FindStyle(style);
    if (found == nullptr) return {};
    std::string out = "v1 inherit=";
    out += (found->flags & SOH_TOUCH_STYLE_INHERIT_BASE) ? "1" : "0";
    out += " base=" + std::to_string(found->baseStyle) + "\n";
    char buffer[512];
    for (const auto& c : found->controls) {
        std::snprintf(buffer, sizeof(buffer), "%s|%s|%d|%s|%d|%d|%.4f|%.4f|%.2f|%.2f|%u|%u\n",
                      c.key.c_str(), c.label.c_str(), c.action,
                      c.customAction.empty() ? "-" : c.customAction.c_str(), c.slot, c.stick,
                      static_cast<double>(c.x), static_cast<double>(c.y),
                      static_cast<double>(c.width), static_cast<double>(c.height), c.color, c.flags);
        out += buffer;
    }
    return out;
}

} // namespace ModTouch
