#ifndef SOH_MOD_API_MOD_GAMEPAD_H
#define SOH_MOD_API_MOD_GAMEPAD_H

#include <stdbool.h>
#include <stdint.h>

// Physical buttons in the Xbox layout, whatever the player bound in the controller mapper; these bits never change.
#define SOH_GAMEPAD_A (1u << 0)
#define SOH_GAMEPAD_B (1u << 1)
#define SOH_GAMEPAD_X (1u << 2)
#define SOH_GAMEPAD_Y (1u << 3)
#define SOH_GAMEPAD_LB (1u << 4)
#define SOH_GAMEPAD_RB (1u << 5)
#define SOH_GAMEPAD_LT (1u << 6)
#define SOH_GAMEPAD_RT (1u << 7)
#define SOH_GAMEPAD_BACK (1u << 8)
#define SOH_GAMEPAD_START (1u << 9)
#define SOH_GAMEPAD_LS (1u << 10)
#define SOH_GAMEPAD_RS (1u << 11)
#define SOH_GAMEPAD_DPAD_UP (1u << 12)
#define SOH_GAMEPAD_DPAD_DOWN (1u << 13)
#define SOH_GAMEPAD_DPAD_LEFT (1u << 14)
#define SOH_GAMEPAD_DPAD_RIGHT (1u << 15)

typedef enum {
    SOH_GAMEPAD_STICK_LEFT,
    SOH_GAMEPAD_STICK_RIGHT,
} SOHGamepadStick;

// One entry of a gamepad layout a mod asks the host to apply (the
// "host.gamepad.applyBindings" service). sdlButton / sdlAxis are SDL
// GameController button / axis values, or -1 for the unused half.
#define SOH_GAMEPAD_BINDING_CLEAR_ONLY 1u
typedef struct {
    uint32_t button;       // N64/custom button bitmask (BTN_*)
    int32_t sdlButton;     // SDL_GameControllerButton, or -1
    int32_t sdlAxis;       // SDL_GameControllerAxis, or -1
    int32_t axisDirection; // +1 / -1 for axis bindings
    uint32_t flags;        // SOH_GAMEPAD_BINDING_*
} SOHGamepadBinding;

// Button-name families for GetBindingLabel. AUTO follows the first connected
// gamepad (Xbox names when there is none).
#define SOH_BINDING_FAMILY_AUTO (-1)
#define SOH_BINDING_FAMILY_XBOX 0
#define SOH_BINDING_FAMILY_PLAYSTATION 1
#define SOH_BINDING_FAMILY_NINTENDO 2

#ifdef __cplusplus
extern "C" {
#endif

bool ModGamepad_IsConnected(uint8_t port);
// Zero while game input is blocked (unfocused window, menu navigation), like the game's own gamepad input.
uint32_t ModGamepad_GetButtons(uint8_t port);
// x and y in -1..1, up and right positive; false (and zeroes) when no gamepad reads or input is blocked.
bool ModGamepad_GetStick(uint8_t port, uint8_t stick, float* x, float* y);
// Replaces the SDL-gamepad mappings of each entry's button on the port (keyboard
// and mouse mappings are untouched) and saves them. CLEAR_ONLY entries end up
// with no gamepad mapping. False when there is no controller on the port.
bool ModGamepad_ApplyBindings(uint8_t port, const SOHGamepadBinding* bindings, uint32_t count);
// The SDL_GameControllerButton currently bound to button on the port (first
// SDL-gamepad mapping), or -1 when none is.
int32_t ModGamepad_GetSdlButton(uint8_t port, uint32_t button);
// The physical control bound to a button mask on port 1, named for the family:
// gamepad first, then the touch slot bound to the action, then keyboard/mouse.
// False (out untouched) when nothing is bound.
bool ModGamepad_GetBindingLabel(uint32_t buttonMask, int32_t family, char* out, uint32_t capacity);
// How many other button masks share a physical control with buttonMask on
// port 1 (same gamepad button/axis, touch slot, or key). Writes up to
// capacity of their masks into conflicts (may be NULL) and returns the total.
uint32_t ModGamepad_GetBindingConflicts(uint32_t buttonMask, uint32_t* conflicts, uint32_t capacity);

#ifdef __cplusplus
}
#endif

#endif
