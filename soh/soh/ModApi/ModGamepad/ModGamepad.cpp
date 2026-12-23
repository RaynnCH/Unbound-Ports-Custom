#include "ModGamepad.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include <libultraship/bridge/consolevariablebridge.h>
#include <libultraship/libultraship.h>
#include <ship/controller/controldevice/controller/mapping/sdl/SDLAxisDirectionToButtonMapping.h>
#include <ship/controller/controldevice/controller/mapping/sdl/SDLButtonToButtonMapping.h>
#include <SDL2/SDL.h>

#include "soh/Enhancements/controls/TouchHud.h"
#include "soh/Enhancements/controls/TouchHudBindings.h"
#include "soh/cvar_prefixes.h"

namespace {

struct ButtonBit {
    SDL_GameControllerButton button;
    uint32_t bit;
};

constexpr ButtonBit kButtonBits[] = {
    { SDL_CONTROLLER_BUTTON_A, SOH_GAMEPAD_A },
    { SDL_CONTROLLER_BUTTON_B, SOH_GAMEPAD_B },
    { SDL_CONTROLLER_BUTTON_X, SOH_GAMEPAD_X },
    { SDL_CONTROLLER_BUTTON_Y, SOH_GAMEPAD_Y },
    { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SOH_GAMEPAD_LB },
    { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SOH_GAMEPAD_RB },
    { SDL_CONTROLLER_BUTTON_BACK, SOH_GAMEPAD_BACK },
    { SDL_CONTROLLER_BUTTON_START, SOH_GAMEPAD_START },
    { SDL_CONTROLLER_BUTTON_LEFTSTICK, SOH_GAMEPAD_LS },
    { SDL_CONTROLLER_BUTTON_RIGHTSTICK, SOH_GAMEPAD_RS },
    { SDL_CONTROLLER_BUTTON_DPAD_UP, SOH_GAMEPAD_DPAD_UP },
    { SDL_CONTROLLER_BUTTON_DPAD_DOWN, SOH_GAMEPAD_DPAD_DOWN },
    { SDL_CONTROLLER_BUTTON_DPAD_LEFT, SOH_GAMEPAD_DPAD_LEFT },
    { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, SOH_GAMEPAD_DPAD_RIGHT },
};

std::unordered_map<int32_t, SDL_GameController*> GetPortGamepads(uint8_t port) {
    if (port >= MAXCONTROLLERS) {
        return {};
    }
    return Ship::Context::GetRawInstance()
        ->GetControlDeck()
        ->GetConnectedPhysicalDeviceManager()
        ->GetConnectedSDLGamepadsForPort(port);
}

bool IsGamepadInputBlocked() {
    return Ship::Context::GetRawInstance()->GetControlDeck()->GamepadGameInputBlocked();
}

// The same trigger threshold the controller mapper uses to turn a trigger into a button.
int16_t GetTriggerThreshold() {
    const int32_t percentage = Ship::Context::GetRawInstance()
                                   ->GetControlDeck()
                                   ->GetGlobalSDLDeviceSettings()
                                   ->GetTriggerAxisThresholdPercentage();

    return static_cast<int16_t>(SDL_JOYSTICK_AXIS_MAX * (percentage / 100.0f));
}

uint32_t ReadGamepadButtons(SDL_GameController* gamepad, int16_t triggerThreshold) {
    uint32_t buttons = 0;

    for (const ButtonBit& entry : kButtonBits) {
        if (SDL_GameControllerGetButton(gamepad, entry.button)) {
            buttons |= entry.bit;
        }
    }
    if (SDL_GameControllerGetAxis(gamepad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > triggerThreshold) {
        buttons |= SOH_GAMEPAD_LT;
    }
    if (SDL_GameControllerGetAxis(gamepad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > triggerThreshold) {
        buttons |= SOH_GAMEPAD_RT;
    }
    return buttons;
}

float ToUnitAxis(int16_t value) {
    return std::clamp(value / static_cast<float>(SDL_JOYSTICK_AXIS_MAX), -1.0f, 1.0f);
}

} // namespace

extern "C" bool ModGamepad_IsConnected(uint8_t port) {
    return !GetPortGamepads(port).empty();
}

extern "C" uint32_t ModGamepad_GetButtons(uint8_t port) {
    if (IsGamepadInputBlocked()) {
        return 0;
    }
    const int16_t triggerThreshold = GetTriggerThreshold();
    uint32_t buttons = 0;

    for (const auto& [instanceId, gamepad] : GetPortGamepads(port)) {
        buttons |= ReadGamepadButtons(gamepad, triggerThreshold);
    }
    return buttons;
}

// With several gamepads on one port, the most deflected stick wins, as when the mapper merges them.
extern "C" bool ModGamepad_GetStick(uint8_t port, uint8_t stick, float* x, float* y) {
    *x = 0.0f;
    *y = 0.0f;
    if (stick > SOH_GAMEPAD_STICK_RIGHT || IsGamepadInputBlocked()) {
        return false;
    }
    const bool isRight = stick == SOH_GAMEPAD_STICK_RIGHT;
    const auto axisX = isRight ? SDL_CONTROLLER_AXIS_RIGHTX : SDL_CONTROLLER_AXIS_LEFTX;
    const auto axisY = isRight ? SDL_CONTROLLER_AXIS_RIGHTY : SDL_CONTROLLER_AXIS_LEFTY;
    bool hasRead = false;
    float strongest = -1.0f;

    for (const auto& [instanceId, gamepad] : GetPortGamepads(port)) {
        const float readX = ToUnitAxis(SDL_GameControllerGetAxis(gamepad, axisX));
        const float readY = -ToUnitAxis(SDL_GameControllerGetAxis(gamepad, axisY));
        const float deflection = std::hypot(readX, readY);

        hasRead = true;
        if (deflection > strongest) {
            strongest = deflection;
            *x = readX;
            *y = readY;
        }
    }
    return hasRead;
}

namespace {

std::shared_ptr<Ship::Controller> GetPortController(uint8_t port) {
    auto* context = Ship::Context::GetRawInstance();
    if (context == nullptr || context->GetControlDeck() == nullptr || port >= MAXCONTROLLERS) {
        return nullptr;
    }
    return context->GetControlDeck()->GetControllerByPort(port);
}

// GetButton() default-inserts a null entry for an unknown mask, which other
// host code iterating GetAllButtons() does not expect; look the mask up first
// so a mod-supplied mask the host never registered stays harmless.
std::shared_ptr<Ship::ControllerButton> FindButton(const std::shared_ptr<Ship::Controller>& controller,
                                                   uint32_t buttonMask) {
    if (!controller) {
        return nullptr;
    }
    const auto buttons = controller->GetAllButtons();
    const auto found = buttons.find(buttonMask);
    return found != buttons.end() ? found->second : nullptr;
}

int ResolveFamily(int32_t family) {
    if (family >= SOH_BINDING_FAMILY_XBOX && family <= SOH_BINDING_FAMILY_NINTENDO) {
        return family;
    }
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        if (!SDL_IsGameController(i)) {
            continue;
        }
        switch (SDL_GameControllerTypeForIndex(i)) {
            case SDL_CONTROLLER_TYPE_PS3:
            case SDL_CONTROLLER_TYPE_PS4:
            case SDL_CONTROLLER_TYPE_PS5:
                return SOH_BINDING_FAMILY_PLAYSTATION;
            case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
            case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
            case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
            case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
                return SOH_BINDING_FAMILY_NINTENDO;
            default:
                return SOH_BINDING_FAMILY_XBOX;
        }
    }
    return SOH_BINDING_FAMILY_XBOX;
}

// Face position 0..3 is bottom/right/left/top (SDL A/B/X/Y order).
const char* FaceLabel(int face, int family) {
    static const char* const kLabels[3][4] = {
        { "A", "B", "X", "Y" },
        { "Cross", "Circle", "Square", "Triangle" },
        { "B", "A", "Y", "X" },
    };
    return kLabels[family][face];
}

const char* SdlButtonLabel(int sdlButton, int family) {
    if (sdlButton >= 0 && sdlButton <= 3) {
        return FaceLabel(sdlButton, family);
    }
    switch (sdlButton) {
        case SDL_CONTROLLER_BUTTON_BACK:
            return family == 1 ? "Share" : (family == 2 ? "-" : "View");
        case SDL_CONTROLLER_BUTTON_GUIDE:
            return family == 1 ? "PS" : (family == 2 ? "Home" : "Guide");
        case SDL_CONTROLLER_BUTTON_START:
            return family == 1 ? "Opts" : (family == 2 ? "+" : "Menu");
        case SDL_CONTROLLER_BUTTON_LEFTSTICK:
            return family == 2 ? "LS" : "L3";
        case SDL_CONTROLLER_BUTTON_RIGHTSTICK:
            return family == 2 ? "RS" : "R3";
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
            return family == 1 ? "L1" : (family == 2 ? "L" : "LB");
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
            return family == 1 ? "R1" : (family == 2 ? "R" : "RB");
        case SDL_CONTROLLER_BUTTON_DPAD_UP:
            return "D-Up";
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
            return "D-Down";
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
            return "D-Left";
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
            return "D-Right";
        default:
            return nullptr;
    }
}

const char* SdlAxisLabel(int sdlAxis, int family) {
    switch (sdlAxis) {
        case SDL_CONTROLLER_AXIS_LEFTX:
        case SDL_CONTROLLER_AXIS_LEFTY:
            return "LS";
        case SDL_CONTROLLER_AXIS_RIGHTX:
        case SDL_CONTROLLER_AXIS_RIGHTY:
            return "RS";
        case SDL_CONTROLLER_AXIS_TRIGGERLEFT:
            return family == 1 ? "L2" : (family == 2 ? "ZL" : "LT");
        case SDL_CONTROLLER_AXIS_TRIGGERRIGHT:
            return family == 1 ? "R2" : (family == 2 ? "ZR" : "RT");
        default:
            return nullptr;
    }
}

// The touch slot bound to a mask in the active style, or -1. Navi also
// answers C-Up, as in the touch bindings themselves.
int TouchSlotForMask(uint32_t buttonMask) {
    if (!TouchHud_IsActive()) {
        return -1;
    }
    const int style = std::clamp(CVarGetInteger(CVAR_SETTING("TouchControls.Style"), TouchHud::DefaultStyle), 0, 3);
    int32_t bindings[TouchHud::BindingCount];
    if (TouchHud_GetBindings(style, bindings, TouchHud::BindingCount) != TouchHud::BindingCount) {
        return -1;
    }
    for (int i = 0; i < TouchHud::BindingCount; i++) {
        const bool navi = buttonMask == 0x0008 && bindings[i] == TouchHud::Navi; // BTN_CUP
        if (TouchHud::ActionMask(bindings[i]) == buttonMask || navi) {
            return i;
        }
    }
    return -1;
}

const char* TouchSlotLabel(int slot) {
    static const char* const kLabels[TouchHud::BindingCount] = { "A",      "B",      "C-Left", "C-Down",
                                                                  "C-Right", "C-Up",   "Z",      "L",
                                                                  "R",       "D-Up",   "D-Down", "D-Left",
                                                                  "D-Right", "Start",  "Navi",   "Map" };
    return slot >= 0 && slot < TouchHud::BindingCount ? kLabels[slot] : nullptr;
}

// Every physical control bound to a mask, as stable ids for conflict checks:
// gamepad button/axis per port, keyboard/mouse by name, and the touch slot.
std::set<std::string> PhysicalKeysForMask(uint32_t buttonMask) {
    std::set<std::string> keys;
    auto controller = GetPortController(0);
    auto button = FindButton(controller, buttonMask);
    if (button) {
        for (const auto& [id, mapping] : button->GetAllButtonMappings()) {
            if (mapping == nullptr) {
                continue;
            }
            int port = 0, bit = 0, sdl = -1;
            char direction = 0;
            if (mapping->GetMappingType() == MAPPING_TYPE_GAMEPAD) {
                if (std::sscanf(id.c_str(), "P%d-B%d-SDLB%d", &port, &bit, &sdl) == 3 && sdl >= 0) {
                    keys.insert("pad" + std::to_string(port) + "-button" + std::to_string(sdl));
                } else if (std::sscanf(id.c_str(), "P%d-B%d-SDLA%d-AD%c", &port, &bit, &sdl, &direction) == 4 &&
                           sdl >= 0) {
                    keys.insert("pad" + std::to_string(port) + "-axis" + std::to_string(sdl) + direction);
                }
            } else if (mapping->GetMappingType() == MAPPING_TYPE_KEYBOARD ||
                       mapping->GetMappingType() == MAPPING_TYPE_MOUSE) {
                const std::string name = mapping->GetPhysicalInputName();
                if (!name.empty()) {
                    keys.insert(std::string(mapping->GetMappingType() == MAPPING_TYPE_KEYBOARD ? "key-" : "mouse-") +
                                name);
                }
            }
        }
    }
    const int slot = TouchSlotForMask(buttonMask);
    if (slot >= 0) {
        keys.insert("touch-slot" + std::to_string(slot));
    }
    return keys;
}

} // namespace

extern "C" bool ModGamepad_ApplyBindings(uint8_t port, const SOHGamepadBinding* bindings, uint32_t count) {
    auto controller = GetPortController(port);
    if (controller == nullptr || (bindings == nullptr && count > 0)) {
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        const SOHGamepadBinding& entry = bindings[i];
        auto button = FindButton(controller, entry.button);
        if (!button) {
            continue;
        }
        const bool clearOnly = (entry.flags & SOH_GAMEPAD_BINDING_CLEAR_ONLY) != 0;
        const bool validButton = entry.sdlButton >= 0 && entry.sdlButton < SDL_CONTROLLER_BUTTON_MAX;
        const bool validAxis = entry.sdlAxis >= 0 && entry.sdlAxis < SDL_CONTROLLER_AXIS_MAX;
        if (!clearOnly && !validButton && !validAxis) {
            continue;
        }
        button->ClearAllButtonMappingsForDeviceType(Ship::PhysicalDeviceType::SDLGamepad);
        if (clearOnly) {
            button->SaveButtonMappingIdsToConfig();
            continue;
        }
        std::shared_ptr<Ship::ControllerButtonMapping> mapping;
        if (validButton) {
            mapping = std::make_shared<Ship::SDLButtonToButtonMapping>(port, entry.button, entry.sdlButton);
        } else if (validAxis) {
            mapping = std::make_shared<Ship::SDLAxisDirectionToButtonMapping>(
                port, entry.button, entry.sdlAxis, entry.axisDirection < 0 ? -1 : 1);
        }
        if (mapping) {
            button->AddButtonMapping(mapping);
            mapping->SaveToConfig();
        }
        button->SaveButtonMappingIdsToConfig();
    }
    CVarSetInteger((std::string(CVAR_PREFIX_CONTROLLERS ".Port") + std::to_string(port + 1) + ".HasConfig").c_str(),
                   1);
    return true;
}

extern "C" int32_t ModGamepad_GetSdlButton(uint8_t port, uint32_t buttonMask) {
    auto controller = GetPortController(port);
    auto button = FindButton(controller, buttonMask);
    if (!button) {
        return -1;
    }
    for (const auto& [id, mapping] : button->GetAllButtonMappings()) {
        if (mapping == nullptr || mapping->GetMappingType() != MAPPING_TYPE_GAMEPAD) {
            continue;
        }
        int parsedPort = 0, bit = 0, sdl = -1;
        if (std::sscanf(id.c_str(), "P%d-B%d-SDLB%d", &parsedPort, &bit, &sdl) == 3) {
            return sdl;
        }
    }
    return -1;
}

extern "C" bool ModGamepad_GetBindingLabel(uint32_t buttonMask, int32_t family, char* out, uint32_t capacity) {
    if (out == nullptr || capacity == 0) {
        return false;
    }
    const int resolvedFamily = ResolveFamily(family);
    auto controller = GetPortController(0);
    auto button = FindButton(controller, buttonMask);
    if (button) {
        for (const auto& [id, mapping] : button->GetAllButtonMappings()) {
            if (mapping == nullptr || mapping->GetMappingType() != MAPPING_TYPE_GAMEPAD) {
                continue;
            }
            int port = 0, bit = 0, sdl = -1;
            const char* label = nullptr;
            if (std::sscanf(id.c_str(), "P%d-B%d-SDLB%d", &port, &bit, &sdl) == 3 && sdl >= 0) {
                label = SdlButtonLabel(sdl, resolvedFamily);
            } else if (std::sscanf(id.c_str(), "P%d-B%d-SDLA%d", &port, &bit, &sdl) == 3 && sdl >= 0) {
                label = SdlAxisLabel(sdl, resolvedFamily);
            }
            if (label != nullptr) {
                std::snprintf(out, capacity, "%s", label);
                return true;
            }
        }
    }
    if (const char* label = TouchSlotLabel(TouchSlotForMask(buttonMask))) {
        std::snprintf(out, capacity, "%s", label);
        return true;
    }
    if (button) {
        for (const auto& [id, mapping] : button->GetAllButtonMappings()) {
            if (mapping == nullptr || (mapping->GetMappingType() != MAPPING_TYPE_KEYBOARD &&
                                       mapping->GetMappingType() != MAPPING_TYPE_MOUSE)) {
                continue;
            }
            const std::string name = mapping->GetPhysicalInputName();
            if (!name.empty()) {
                std::snprintf(out, capacity, "%s", name.c_str());
                return true;
            }
        }
    }
    return false;
}

extern "C" uint32_t ModGamepad_GetBindingConflicts(uint32_t buttonMask, uint32_t* conflicts, uint32_t capacity) {
    const std::set<std::string> mine = PhysicalKeysForMask(buttonMask);
    if (mine.empty()) {
        return 0;
    }
    auto controller = GetPortController(0);
    if (!controller) {
        return 0;
    }
    std::vector<uint32_t> found;
    for (const auto& [mask, button] : controller->GetAllButtons()) {
        if (mask == buttonMask) {
            continue;
        }
        for (const std::string& key : PhysicalKeysForMask(mask)) {
            if (mine.contains(key)) {
                found.push_back(mask);
                break;
            }
        }
    }
    std::sort(found.begin(), found.end());
    if (conflicts != nullptr) {
        const uint32_t written = std::min<uint32_t>(capacity, static_cast<uint32_t>(found.size()));
        for (uint32_t i = 0; i < written; i++) {
            conflicts[i] = found[i];
        }
    }
    return static_cast<uint32_t>(found.size());
}
