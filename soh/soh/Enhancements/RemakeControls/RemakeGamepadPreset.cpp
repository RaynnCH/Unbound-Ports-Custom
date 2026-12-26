// Gamepad layout preset for Modern Item Switching (ported from ReDemake's "Apply Remake Layout").
#include <imgui.h>
#include <cstdint>
#include <cstdio>
#include <memory>

#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/controller/controldeck/ControlDeck.h>
#include <ship/controller/controldevice/controller/mapping/sdl/SDLButtonToButtonMapping.h>
#include <ship/controller/controldevice/controller/mapping/sdl/SDLAxisDirectionToButtonMapping.h>
#include "soh/cvar_prefixes.h"
#include "soh/OTRGlobals.h"
#include "soh/ShipInit.hpp"

extern "C" {
#include "z64.h"
}

namespace {
constexpr uint8_t kPort = 0;
constexpr int32_t kAxisPositive = 1;

struct ButtonBind {
    CONTROLLERBUTTONS_T bitmask;
    SDL_GameControllerButton button;
};
struct AxisBind {
    CONTROLLERBUTTONS_T bitmask;
    SDL_GameControllerAxis axis;
};

// Final ReDemake layout (Xbox names). Carriers are internal: the router and
// RemakeControls_ModifyPlayerInput turn them into the real actions, so e.g.
// physical B rides BTN_L (Back in UI, put away / dodge in gameplay) and the
// focused ("main") item rides BTN_CUP (RT) plus D-Pad Up.
const ButtonBind kButtons[] = {
    { BTN_CLEFT, SDL_CONTROLLER_BUTTON_LEFTSHOULDER }, // LB: hold = item carousel, D-Left/Right pick prev/next
    { BTN_R, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER },    // RB: shield manual (vanilla R; crouch without a shield)
    { BTN_B, SDL_CONTROLLER_BUTTON_X },                // X: attack, gameplay only (router suppresses it in UI)
    { BTN_CDOWN, SDL_CONTROLLER_BUTTON_Y },            // Y: jump (RemakeControls jump carrier + carousel sort)
    { BTN_CUSTOM_JUMP, SDL_CONTROLLER_BUTTON_Y },      // Y: also Manual Jump / vault (clears the old L3 default)
    { BTN_A, SDL_CONTROLLER_BUTTON_A },                // A: OK / actions; tap roll, hold after roll = sprint
    { BTN_L, SDL_CONTROLLER_BUTTON_B },                // B: Back in UI; put away / dodge (with LT + direction)
    { BTN_CUSTOM_MAP, SDL_CONTROLLER_BUTTON_BACK },    // View/Select: tap = Map, hold = Journal (router)
    { BTN_START, SDL_CONTROLLER_BUTTON_START },        // Menu (Start): tap = pause, hold = SoH debug menu
    { BTN_CUSTOM_SHOW_OCARINA_SONGS, SDL_CONTROLLER_BUTTON_LEFTSTICK }, // L3: ocarina songs (ocarina out only)
    { BTN_CUSTOM_MODIFIER1, SDL_CONTROLLER_BUTTON_RIGHTSTICK },         // R3: Navi / first person (C-Up to the game)
    { BTN_DUP, SDL_CONTROLLER_BUTTON_DPAD_UP },        // D-Up: main (focused) item, same as RT
    { BTN_DDOWN, SDL_CONTROLLER_BUTTON_DPAD_DOWN },    // D-Down: pinned item (C-Down slot)
    { BTN_DLEFT, SDL_CONTROLLER_BUTTON_DPAD_LEFT },    // D-Left: pinned item (C-Left slot); carousel prev while open
    { BTN_DRIGHT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT },  // D-Right: pinned item (C-Right slot); carousel next while open
};
const AxisBind kAxes[] = {
    { BTN_Z, SDL_CONTROLLER_AXIS_TRIGGERLEFT },    // LT: lock-on hold; shield auto-raises while held (if equipped)
    { BTN_CUP, SDL_CONTROLLER_AXIS_TRIGGERRIGHT }, // RT: main (focused) item, same as D-Pad Up
};
// Slots that must end up with no gamepad binding so no button works twice:
// C-Right was RB (carousel next) before RB became shield, and the dedicated
// Sprint button is unused by SprintMode 3 (tap/hold A), so a stale binding
// on e.g. L3/RB must not survive.
const CONTROLLERBUTTONS_T kClearOnly[] = { BTN_CRIGHT, BTN_CUSTOM_SPRINT };

void Bind(const std::shared_ptr<Ship::ControllerButton>& button,
          const std::shared_ptr<Ship::ControllerButtonMapping>& mapping) {
    if (!button || !mapping) return;
    button->AddButtonMapping(mapping);
    mapping->SaveToConfig();
    button->SaveButtonMappingIdsToConfig();
}

bool ApplyOcarina();
bool ApplyStandardOcarina(bool clearCustom);
bool Apply() {
    const auto context = Ship::Context::GetRawInstance();
    if (!context || !context->GetControlDeck()) return false;
    auto controller = context->GetControlDeck()->GetControllerByPort(kPort);
    if (controller == nullptr) return false;
#ifdef CVAR_PREFIX_CONTROLLERS
    CVarSetInteger(CVAR_PREFIX_CONTROLLERS ".Port1.HasConfig", 1);
#endif
    // Marker for the UI/gameplay input router: only set here, and the router
    // still verifies the live X->BTN_B / B->BTN_L / A->BTN_A bindings.
    CVarSetInteger(CVAR_SETTING("RemakeGamepadLayout.Active"), 1);
    // The WW/PR Controller HUD preset remaps SDL buttons itself and would
    // overwrite this layout in ControllerHud_MapButtons; turn it off.
    CVarSetInteger(CVAR_SETTING("ControllerHud.PresetBindings"), 0);
    CVarSetInteger(CVAR_SETTING("FreeLook.Enabled"), 1);
    CVarSetInteger(CVAR_SETTING("Controls.RightStickAim"), 1);
    // The layout assumes these systems (same package the touch ReDemake
    // profile applies): Modern Item Switching for the carousel/main item,
    // Manual Jump for Y, and SprintMode 3 (tap A = roll, hold A after the
    // roll keeps sprinting) instead of a dedicated Sprint button.
    const struct {
        const char* cvar;
        int value;
    } kEnhancements[] = {
        { CVAR_ENHANCEMENT("RemakeControls"), 1 },
        { CVAR_ENHANCEMENT("ManualJump"), 1 },
        { CVAR_ENHANCEMENT("Sprint"), 1 },
        { CVAR_ENHANCEMENT("SprintMode"), 3 },
    };
    for (const auto& e : kEnhancements) {
        CVarSetInteger(e.cvar, e.value);
        ShipInit::Init(e.cvar); // re-register hooks, like the touch profile does
    }
    for (CONTROLLERBUTTONS_T bitmask : kClearOnly) {
        auto button = controller->GetButton(bitmask);
        if (button) button->ClearAllButtonMappingsForDeviceType(Ship::PhysicalDeviceType::SDLGamepad);
    }
    for (const ButtonBind& b : kButtons) {
        auto button = controller->GetButton(b.bitmask);
        if (!button) continue;
        button->ClearAllButtonMappingsForDeviceType(Ship::PhysicalDeviceType::SDLGamepad);
        Bind(button, std::make_shared<Ship::SDLButtonToButtonMapping>(kPort, b.bitmask,
                                                                      static_cast<int32_t>(b.button)));
    }
    for (const AxisBind& a : kAxes) {
        auto button = controller->GetButton(a.bitmask);
        if (!button) continue;
        button->ClearAllButtonMappingsForDeviceType(Ship::PhysicalDeviceType::SDLGamepad);
        Bind(button, std::make_shared<Ship::SDLAxisDirectionToButtonMapping>(
                         kPort, a.bitmask, static_cast<int32_t>(a.axis), kAxisPositive));
    }
    CVarSetInteger(CVAR_SETTING("Controls.Profile"), 0);
    CVarSetInteger(CVAR_SETTING("TouchControls.Style"), 4);
    CVarSetInteger(CVAR_ENHANCEMENT("RemakeHudStyle"), 4);
    CVarSetInteger(CVAR_ENHANCEMENT("HudIconsFollowBinding"), 1);
    // The layout clears C-Right, so standard ocarina would lose A4:
    // applying ReDemake always applies its ocarina notes too.
    ApplyOcarina();
    return true;
}
bool ApplyProfile(int profile) {
    if (profile == 0) return Apply();
    const auto context = Ship::Context::GetRawInstance();
    if (!context || !context->GetControlDeck()) return false;
    auto controller = context->GetControlDeck()->GetControllerByPort(kPort);
    if (controller == nullptr) return false;
    CVarSetInteger(CVAR_SETTING("Controls.Profile"), profile);
    if (profile == 3) return true; // Custom keeps bindings and router marker
    CVarSetInteger(CVAR_SETTING("RemakeGamepadLayout.Active"), 0);
    CVarSetInteger(CVAR_SETTING("ControllerHud.PresetBindings"), 0);
    CVarSetInteger(CVAR_ENHANCEMENT("RemakeControls"), 0);
    ShipInit::Init(CVAR_ENHANCEMENT("RemakeControls"));
    ApplyStandardOcarina(true); // no stale custom notes across profiles
    CVarSetInteger(CVAR_SETTING("TouchControls.Style"), profile == 1 ? 0 : 2);
    CVarSetInteger(CVAR_ENHANCEMENT("RemakeHudStyle"), profile == 1 ? 0 : 4);
    static const ButtonBind kClassic[] = {
        { BTN_A, SDL_CONTROLLER_BUTTON_A }, { BTN_B, SDL_CONTROLLER_BUTTON_B },
        { BTN_CLEFT, SDL_CONTROLLER_BUTTON_X }, { BTN_CDOWN, SDL_CONTROLLER_BUTTON_Y },
        { BTN_CRIGHT, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER }, { BTN_CUP, SDL_CONTROLLER_BUTTON_LEFTSHOULDER },
        { BTN_L, SDL_CONTROLLER_BUTTON_BACK }, { BTN_R, SDL_CONTROLLER_BUTTON_RIGHTSTICK },
        { BTN_START, SDL_CONTROLLER_BUTTON_START },
        { BTN_DUP, SDL_CONTROLLER_BUTTON_DPAD_UP }, { BTN_DDOWN, SDL_CONTROLLER_BUTTON_DPAD_DOWN },
        { BTN_DLEFT, SDL_CONTROLLER_BUTTON_DPAD_LEFT }, { BTN_DRIGHT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT },
    };
    static const ButtonBind kGameCube[] = {
        { BTN_A, SDL_CONTROLLER_BUTTON_A }, { BTN_B, SDL_CONTROLLER_BUTTON_B },
        { BTN_CRIGHT, SDL_CONTROLLER_BUTTON_X }, { BTN_CUP, SDL_CONTROLLER_BUTTON_Y },
        { BTN_CLEFT, SDL_CONTROLLER_BUTTON_DPAD_LEFT }, { BTN_CDOWN, SDL_CONTROLLER_BUTTON_DPAD_DOWN },
        { BTN_L, SDL_CONTROLLER_BUTTON_LEFTSHOULDER }, { BTN_R, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER },
        { BTN_START, SDL_CONTROLLER_BUTTON_START },
        { BTN_DUP, SDL_CONTROLLER_BUTTON_DPAD_UP }, { BTN_DRIGHT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT },
    };
    const ButtonBind* table = profile == 1 ? kClassic : kGameCube;
    const size_t count = profile == 1 ? sizeof(kClassic) / sizeof(kClassic[0])
                                      : sizeof(kGameCube) / sizeof(kGameCube[0]);
    for (size_t i = 0; i < count; i++) {
        auto button = controller->GetButton(table[i].bitmask);
        if (!button) continue;
        button->ClearAllButtonMappingsForDeviceType(Ship::PhysicalDeviceType::SDLGamepad);
        Bind(button, std::make_shared<Ship::SDLButtonToButtonMapping>(kPort, table[i].bitmask,
                                                                      static_cast<int32_t>(table[i].button)));
    }
    auto z = controller->GetButton(BTN_Z);
    if (z) {
        z->ClearAllButtonMappingsForDeviceType(Ship::PhysicalDeviceType::SDLGamepad);
        Bind(z, std::make_shared<Ship::SDLAxisDirectionToButtonMapping>(
                    kPort, BTN_Z, static_cast<int32_t>(SDL_CONTROLLER_AXIS_TRIGGERLEFT), kAxisPositive));
    }
    return true;
}

} // namespace

extern "C" void RemakeGamepadPreset_Draw() {
    static double messageUntil = 0.0;
    static bool failed = false;
    ImGui::TextWrapped("Controller profile (touch style is separate, under Touch Controls):");
    if (ImGui::Button("Classic N64")) { failed = !ApplyProfile(1); messageUntil = ImGui::GetTime() + 4.0; }
    ImGui::SameLine();
    if (ImGui::Button("GameCube")) { failed = !ApplyProfile(2); messageUntil = ImGui::GetTime() + 4.0; }
    ImGui::SameLine();
    if (ImGui::Button("Custom (keep bindings)")) { failed = !ApplyProfile(3); messageUntil = ImGui::GetTime() + 4.0; }
    ImGui::TextWrapped("Sets the gamepad bindings of port 1 to the final ReDemake layout (Xbox button names) and "
                       "lets the right stick move the camera. A OK / roll / sprint, B Back in menus, X attack "
                       "(gameplay), Y jump, RT (tap use, hold aim) and D-Pad Up use the main item.");
    if (ImGui::Button("Apply Remake Gamepad Layout")) ImGui::OpenPopup("Apply Remake Gamepad Layout##Confirm");
    if (ImGui::BeginPopupModal("Apply Remake Gamepad Layout##Confirm", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(
            "This replaces the gamepad (SDL) bindings on port 1 (face buttons, shoulders, triggers,\n"
            "D-Pad, stick clicks, View, Menu), turns on Free Look and Right Stick Aiming, and enables\n"
            "Modern Item Switching, Manual Jump and Sprint (tap A to roll, hold A to keep sprinting).\n"
            "Keyboard bindings are not changed.\n\n"
            "  A  ->  OK / actions; tap while running = roll, keep holding = sprint\n"
            "  B  ->  Back in menus/dialogs; put away in gameplay; LT + direction + B = dodge/backflip\n"
            "  X  ->  attack (gameplay only)\n  Y  ->  jump\n"
            "  LT  ->  lock-on (hold); shield raises automatically while held, if a shield is equipped\n"
            "  RT and D-Pad Up  ->  main (focused) item\n"
            "  LB  ->  hold for the item carousel; while open, D-Pad Left / Right pick previous / next\n"
            "  RB  ->  shield (manual)\n"
            "  D-Pad Left / Right / Down  ->  pinned items (C-Left / C-Right / C-Down slots)\n"
            "  R3 (right stick click)  ->  Navi / first person; right stick moves the camera\n"
            "  L3 (left stick click)  ->  ocarina songs, while the ocarina is out\n"
            "  View/Select  ->  tap: Map; hold: Journal\n"
            "  Menu (Start)  ->  tap: pause; hold: SoH debug/settings menu\n"
            "  Pause: LB/RB switch tabs, A OK, B Back, X equip/assign, Y sort/detail\n\n"
            "To undo, use Set Defaults in the controller editor.");
        ImGui::Spacing();
        if (ImGui::Button("Apply")) {
            failed = !Apply();
            messageUntil = ImGui::GetTime() + 4.0;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (ImGui::GetTime() < messageUntil)
        ImGui::TextWrapped("%s", failed ? "Could not find the controller on port 1." : "Remake gamepad layout applied.");
}

namespace {
// Ocarina note buttons of the ReDemake layout (Xbox names): A = LB, C-Down = RB, C-Right = Y, C-Left = X, C-Up = A.
const ButtonBind kOcarinaButtons[] = {
    { BTN_CUSTOM_OCARINA_NOTE_D4, SDL_CONTROLLER_BUTTON_LEFTSHOULDER },  // A (D4)
    { BTN_CUSTOM_OCARINA_NOTE_F4, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER }, // C-Down (F4)
    { BTN_CUSTOM_OCARINA_NOTE_A4, SDL_CONTROLLER_BUTTON_Y },             // C-Right (A4)
    { BTN_CUSTOM_OCARINA_NOTE_B4, SDL_CONTROLLER_BUTTON_X },             // C-Left (B4)
    { BTN_CUSTOM_OCARINA_NOTE_D5, SDL_CONTROLLER_BUTTON_A },             // C-Up (D5)
};

bool ApplyStandardOcarina(bool clearCustom) {
    const auto context = Ship::Context::GetRawInstance();
    if (!context || !context->GetControlDeck()) return false;
    auto controller = context->GetControlDeck()->GetControllerByPort(kPort);
    if (controller == nullptr) return false;
    // Standard preset: Customize off, notes on the vanilla A/C bindings.
    // Gamepad bindings themselves are not touched; Restore also clears
    // the dormant custom note bindings so no stale LB/RB survives.
    CVarSetInteger(CVAR_SETTING("CustomOcarina.Enabled"), 0);
    if (clearCustom) {
        for (const ButtonBind& b : kOcarinaButtons) {
            auto button = controller->GetButton(b.bitmask);
            if (button) button->ClearAllButtonMappingsForDeviceType(Ship::PhysicalDeviceType::SDLGamepad);
        }
    }
    return true;
}

int LiveSdlButtonFor(CONTROLLERBUTTONS_T bitmask) {
    const auto context = Ship::Context::GetRawInstance();
    if (!context || !context->GetControlDeck()) return -1;
    auto controller = context->GetControlDeck()->GetControllerByPort(kPort);
    auto button = controller ? controller->GetButton(bitmask) : nullptr;
    if (!button) return -1;
    for (const auto& entry : button->GetAllButtonMappings()) {
        if (entry.second == nullptr || entry.second->GetMappingType() != MAPPING_TYPE_GAMEPAD) continue;
        int port = 0, bit = 0, sdl = -1;
        if (sscanf(entry.first.c_str(), "P%d-B%d-SDLB%d", &port, &bit, &sdl) == 3) return sdl;
    }
    return -1;
}

} // namespace
extern "C" int RemakeGamepadPreset_LiveSdlButtonFor(int bitmask) {
    return LiveSdlButtonFor(static_cast<CONTROLLERBUTTONS_T>(bitmask));
}
namespace {
bool ApplyOcarina() {
    const auto context = Ship::Context::GetRawInstance();
    if (!context || !context->GetControlDeck()) return false;
    auto controller = context->GetControlDeck()->GetControllerByPort(kPort);
    if (controller == nullptr) return false;
#ifdef CVAR_PREFIX_CONTROLLERS
    CVarSetInteger(CVAR_PREFIX_CONTROLLERS ".Port1.HasConfig", 1);
#endif
    CVarSetInteger(CVAR_SETTING("CustomOcarina.Enabled"), 1);
    for (const ButtonBind& b : kOcarinaButtons) {
        auto button = controller->GetButton(b.bitmask);
        if (!button) continue;
        button->ClearAllButtonMappingsForDeviceType(Ship::PhysicalDeviceType::SDLGamepad);
        Bind(button, std::make_shared<Ship::SDLButtonToButtonMapping>(kPort, b.bitmask,
                                                                      static_cast<int32_t>(b.button)));
    }
    return true;
}
} // namespace

void RemakeHud_DrawOcarinaPreview();


namespace {
int ApplyShowOcarinaSongsStick(SDL_GameControllerButton stick) {
    const auto context = Ship::Context::GetRawInstance();
    if (!context || !context->GetControlDeck()) return 0;
    auto controller = context->GetControlDeck()->GetControllerByPort(kPort);
    auto button = controller ? controller->GetButton(BTN_CUSTOM_SHOW_OCARINA_SONGS) : nullptr;
    if (!button) return 0;
    button->ClearAllButtonMappingsForDeviceType(Ship::PhysicalDeviceType::SDLGamepad);
    Bind(button, std::make_shared<Ship::SDLButtonToButtonMapping>(kPort, BTN_CUSTOM_SHOW_OCARINA_SONGS,
                                                                  static_cast<int32_t>(stick)));
    CVarSetInteger(CVAR_ENHANCEMENT("ShowOcarinaSongsSeeded"), 1);
    return 1;
}
} // namespace
extern "C" int RemakeShowOcarinaSongs_ApplyL3() {
    return ApplyShowOcarinaSongsStick(SDL_CONTROLLER_BUTTON_LEFTSTICK);
}
extern "C" int RemakeShowOcarinaSongs_ApplyR3() {
    return ApplyShowOcarinaSongsStick(SDL_CONTROLLER_BUTTON_RIGHTSTICK);
}
extern "C" int RemakeShowOcarinaSongs_Clear() {
    const auto context = Ship::Context::GetRawInstance();
    if (!context || !context->GetControlDeck()) return 0;
    auto controller = context->GetControlDeck()->GetControllerByPort(kPort);
    auto button = controller ? controller->GetButton(BTN_CUSTOM_SHOW_OCARINA_SONGS) : nullptr;
    if (!button) return 0;
    button->ClearAllButtonMappingsForDeviceType(Ship::PhysicalDeviceType::SDLGamepad);
    CVarSetInteger(CVAR_ENHANCEMENT("ShowOcarinaSongsSeeded"), 1);
    return 1;
}

extern "C" void RemakeOcarinaPreset_Draw() {
    static double messageUntil = 0.0;
    static const char* message = "";
    const bool custom = CVarGetInteger(CVAR_SETTING("CustomOcarina.Enabled"), 0) != 0;
    ImGui::TextWrapped("Ocarina button preset (applies immediately, pitch first on every disc):");
    if (ImGui::Button("Apply Standard Ocarina Layout")) {
        message = ApplyStandardOcarina(false) ? "Standard ocarina layout applied: D4 A, F4 C-Down, A4 C-Right, "
                                                "B4 C-Left, D5 C-Up."
                                              : "Could not find the controller on port 1.";
        messageUntil = ImGui::GetTime() + 4.0;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Turns Customize Ocarina Controls off. Notes follow the vanilla bindings:\n"
                          "D4: A   F4: C-Down   A4: C-Right   B4: C-Left   D5: C-Up\n"
                          "No gamepad binding is changed; the staff glyph follows the live A/C binding.");
    }
    ImGui::SameLine();
    if (ImGui::Button("Apply ReDemake Ocarina Layout")) {
        message = ApplyOcarina() ? "ReDemake ocarina layout applied: D4 LB, F4 RB, A4 Y, B4 X, D5 A."
                                 : "Could not find the controller on port 1.";
        messageUntil = ImGui::GetTime() + 4.0;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Turns on Customize Ocarina Controls and sets the gamepad notes on port 1:\n"
                          "D4: LB   F4: RB   A4: Y   B4: X   D5: A\n"
                          "Only the gamepad bindings of the five notes change. Back stays on the B button, "
                          "so pair this with Apply Remake Gamepad Layout (B = put away).");
    }
    ImGui::SameLine();
    if (ImGui::Button("Restore Ocarina Layout")) {
        message = ApplyStandardOcarina(true) ? "Ocarina layout restored to Standard; custom note bindings cleared."
                                            : "Could not find the controller on port 1.";
        messageUntil = ImGui::GetTime() + 4.0;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Back to the Standard layout and clears the custom note gamepad bindings.");
    }
    RemakeHud_DrawOcarinaPreview();
    if (custom && LiveSdlButtonFor(BTN_B) >= 0 &&
        LiveSdlButtonFor(BTN_B) == LiveSdlButtonFor(BTN_CUSTOM_OCARINA_NOTE_B4)) {
        ImGui::TextWrapped("Warning: the B4 note and Back share the same physical button, so that note also "
                           "puts the ocarina away. Apply Remake Gamepad Layout (B = put away) or rebind B4.");
    }
    if (CVarGetInteger(CVAR_SETTING("CustomOcarina.Dpad"), 0) != 0) {
        ImGui::TextWrapped("D-pad ocarina is on: D-Pad Up plays D5, so the song menu stays in the pause Quest tab.");
    }
    if (ImGui::GetTime() < messageUntil) ImGui::TextWrapped("%s", message);
}
