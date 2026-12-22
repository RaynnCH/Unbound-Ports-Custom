#pragma once
#include <array>
#include <string>
#include <cstdint>
#include "soh/cvar_prefixes.h"

namespace TouchHud {
// Fresh mobile installs use Modern; saved style selections remain authoritative.
constexpr int DefaultStyle = 3;
constexpr int MaxStyle = 4;
constexpr int ReDemakeStyle = 4;
// Kept in sync with Android's TouchBindings. These are game actions, not SDL
// controller bindings; changing them must never edit ControlDeck mappings.
enum Action { Disabled, ActionA, SwordB, Target, Shield, Navi, ItemLeft, ItemDown,
              ItemRight, ExtraL, FirstPerson, Pause, DpadUp, DpadDown, DpadLeft, DpadRight, ToggleMap, ManualJump,
              Modifier1, Modifier2, Sprint, ShowOcarinaSongs, ActionCount };
constexpr int BindingCount = 16;
inline uint32_t ActionMask(int action, bool paused = false) {
    constexpr uint32_t masks[] = {0,0x8000,0x4000,0x2000,0x10,0x20000,2,4,1,0x20,8,0x1000,
                                 0x800,0x400,0x200,0x100,0x10000,0x01000000,0x40,0x80,0x10000000,0x04000000};
    if (action == Navi && paused) return 8;
    return action >= 0 && action < ActionCount ? masks[action] : 0;
}
inline int ActionSlot(int action) {
    constexpr int slots[] = {-1,9,0,-1,-1,8,1,2,3,-1,-1,-1,4,5,6,7,-1,-1,-1,-1,-1,-1};
    return action >= 0 && action < ActionCount ? slots[action] : -1;
}
inline constexpr std::array<const char*, BindingCount> Keys = {
    "a", "b", "cl", "cd", "cr", "cu", "z", "l", "r", "du", "dd", "dl", "dr", "start", "fairy", "map"
};
inline constexpr std::array<int, BindingCount> DefaultActions = {
    ActionA, SwordB, ItemLeft, ItemDown, ItemRight, Navi, Target, ExtraL, Shield,
    DpadUp, DpadDown, DpadLeft, DpadRight, Pause, Disabled, Disabled
};
inline int DefaultAction(int style, int index) {
    if (style == 3) {
        // Match the PR/WW HUD: X=C-down, Y=C-left, R=C-right, ZR=shield.
        if (index == 2) return ItemDown;
        if (index == 3) return ItemLeft;
        if (index == 4) return Shield;
        if (index == 8) return ItemRight;
    }
    if (style == 4) {
        // ReDemake (source 2329cd3): A action, X sword left of A, Y ManualJump,
        // LB/RB quick-select carriers, RT focused-item carrier, B put away.
        constexpr int rd[BindingCount] = {ActionA, SwordB, ItemLeft, ManualJump, ItemRight, Disabled, Target, ExtraL,
                                          ItemRight, DpadUp, DpadDown, DpadLeft, DpadRight, Pause, ItemDown, ToggleMap};
        return rd[index];
    }
    if ((style == 1 || style == 3) && index == 15) return ToggleMap;
    if (style == 2) {
        if (index == 5 || index == 7) return Disabled;
        if (index == 14) return Navi;
        if (index == 15) return ToggleMap;
    }
    return DefaultActions.at(index);
}
inline const char* BindingCvar(int style, int index) {
    static const auto paths = [] {
        std::array<std::array<std::string, BindingCount>, 5> result;
        for (int s = 0; s < 5; ++s) for (int i = 0; i < BindingCount; ++i)
            result[s][i] = std::string(CVAR_SETTING("TouchControls.Bindings.")) + std::to_string(s) + "." + Keys[i];
        return result;
    }();
    return paths.at(style).at(index).c_str();
}
inline int JumpIndex(int style, int choice) {
    if (style < 1 || style > 4 || choice < 1 || choice > 3) return -1;
    constexpr int indices[4][3] = {{2,3,4}, {4,2,3}, {2,3,4}, {2,3,4}};
    return indices[style-1][choice-1];
}
// Sprint slot architecture for the next batch. No sprint action is exposed
// or defaulted in this batch, so no non-functional sprint button can appear.
inline int SprintIndex(int style, int choice) {
    if (style < 1 || style > 4 || choice < 1 || choice > 5) return -1;
    constexpr int indices[4][5] = {{2,3,4,7,8}, {4,2,3,6,8}, {2,3,4,7,8}, {2,3,4,7,8}};
    return indices[style-1][choice-1];
}
inline const char* SprintCvar(int style) {
    static const std::array<std::string,5> paths = {
        CVAR_SETTING("TouchControls.SprintButton.0"), CVAR_SETTING("TouchControls.SprintButton.1"),
        CVAR_SETTING("TouchControls.SprintButton.2"), CVAR_SETTING("TouchControls.SprintButton.3"),
        CVAR_SETTING("TouchControls.SprintButton.4")
    };
    return paths.at(style).c_str();
}
inline const char* JumpCvar(int style) {
    static const std::array<std::string,5> paths = {
        CVAR_SETTING("TouchControls.JumpButton.0"), CVAR_SETTING("TouchControls.JumpButton.1"),
        CVAR_SETTING("TouchControls.JumpButton.2"), CVAR_SETTING("TouchControls.JumpButton.3"),
        CVAR_SETTING("TouchControls.JumpButton.4")
    };
    return paths.at(style).c_str();
}
}
