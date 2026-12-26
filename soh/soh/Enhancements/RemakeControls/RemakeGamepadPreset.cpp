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

// Layout of the Xbox/PlayStation controller diagram.
const ButtonBind kButtons[] = {
    { BTN_CLEFT, SDL_CONTROLLER_BUTTON_LEFTSHOULDER },   // LB: item carousel / previous item
    { BTN_CRIGHT, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER }, // RB: item carousel / next item
    { BTN_B, SDL_CONTROLLER_BUTTON_X },                  // X: attack (ReDemake pair is A/X, never A/Y)
    { BTN_CDOWN, SDL_CONTROLLER_BUTTON_Y },              // Y: jump
    { BTN_A, SDL_CONTROLLER_BUTTON_A },                  // A: actions
    { BTN_L, SDL_CONTROLLER_BUTTON_B },                  // B: put away
    { BTN_R, SDL_CONTROLLER_BUTTON_BACK },               // View (Back): shield (the original function of R)
    { BTN_START, SDL_CONTROLLER_BUTTON_START },          // Menu (Start): open menu
    { BTN_CUSTOM_SHOW_OCARINA_SONGS, SDL_CONTROLLER_BUTTON_LEFTSTICK }, // L3: Show Ocarina Songs
};
const AxisBind kAxes[] = {
    { BTN_Z, SDL_CONTROLLER_AXIS_TRIGGERLEFT },    // LT: target / shield
    { BTN_CUP, SDL_CONTROLLER_AXIS_TRIGGERRIGHT }, // RT: use the focused item
};
// Slots that must end up with no gamepad binding so no button works twice.
const CONTROLLERBUTTONS_T kClearOnly[] = { BTN_CUSTOM_MAP };

void Bind(const std::shared_ptr<Ship::ControllerButton>& button,
          const std::shared_ptr<Ship::ControllerButtonMapping>& mapping) {
    if (!button || !mapping) return;
    button->AddButtonMapping(mapping);
    mapping->SaveToConfig();
    button->SaveButtonMappingIdsToConfig();
}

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
    return true;
}
} // namespace

extern "C" void RemakeGamepadPreset_Draw() {
    static double messageUntil = 0.0;
    static bool failed = false;
    ImGui::TextWrapped("Sets the gamepad bindings of port 1 to the layout used by Modern Item Switching (Xbox button "
                       "names) and lets the right stick move the camera. X attack (gameplay), A OK, B Back in "
                       "menus / put away in gameplay.");
    if (ImGui::Button("Apply Remake Gamepad Layout")) ImGui::OpenPopup("Apply Remake Gamepad Layout##Confirm");
    if (ImGui::BeginPopupModal("Apply Remake Gamepad Layout##Confirm", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(
            "This replaces the gamepad (SDL) bindings of A, B, L, R, Z, Start and the four C buttons on\n"
            "port 1, and turns on Free Look and Right Stick Aiming. The D-Pad, the sticks and the\n"
            "keyboard bindings are not changed. Same layout as the original ReDemake.\n\n"
            "  LT (ZL)  ->  Z (target)\n  RT (ZR)  ->  C-Up (use the focused item)\n"
            "  LB (L)  ->  C-Left (item carousel / previous item)\n  RB (R)  ->  C-Right (item carousel / next item)\n"
            "  X  ->  B (attack, gameplay only)\n  Y  ->  C-Down (jump)\n  A  ->  A (OK / actions)\n  B  ->  L (Back in menus / put away in gameplay)\n"
            "  Menu (Start)  ->  Start\n  L3 (LS click)  ->  Show Ocarina Songs\n\n"
            "While the carousel is open, D-Pad left / right also pick the previous / next item.\n"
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
