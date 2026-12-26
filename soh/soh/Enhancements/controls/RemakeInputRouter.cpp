// UI/gameplay button router for the ReDemake layout. See RemakeInputRouter.h.
// Runs in PadMgr_ProcessInputs after ControllerHud_MapButtons and the touch
// buttons are merged, before press/release are derived, so every consumer
// (pause, dialog, journal, song menu, carousel) sees the routed buttons and
// no SDL binding is ever double-bound.
#include "soh/Enhancements/controls/RemakeInputRouter.h"

#include <SDL2/SDL.h>
#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>

#include "soh/cvar_prefixes.h"
#include "soh/Enhancements/controls/TouchHudBindings.h"
#include "soh/Enhancements/QuestLog/QuestLog.h"
#include "soh/Enhancements/RemakeControls/RemakeControls.h"

extern "C" {
#include "z64.h"
#include "macros.h"
#include "variables.h"
int OcarinaSongMenu_IsOpen(void);
int OcarinaSongMenu_IsPerforming(void);
int RemakeGamepadPreset_LiveSdlButtonFor(int bitmask);
}

namespace {

bool ContextReady() {
    const auto context = Ship::Context::GetRawInstance();
    return context && context->GetConsoleVariables();
}

bool TouchStyleActive() {
    // DefaultStyle is Modern (3); only an explicit ReDemake (4) selection routes.
    return CVarGetInteger(CVAR_SETTING("TouchControls.Style"), TouchHud::DefaultStyle) == 4;
}

bool GamepadPresetActive() {
    if (!CVarGetInteger(CVAR_SETTING("RemakeGamepadLayout.Active"), 0)) {
        return false;
    }
    // The WW/PR Controller HUD preset remaps SDL buttons itself; routing on
    // top of it would transform already-remapped carriers.
    if (CVarGetInteger(CVAR_SETTING("ControllerHud.PresetBindings"), 1)) {
        return false;
    }
    return RemakeGamepadPreset_LiveSdlButtonFor(BTN_B) == SDL_CONTROLLER_BUTTON_X &&
           RemakeGamepadPreset_LiveSdlButtonFor(BTN_L) == SDL_CONTROLLER_BUTTON_B &&
           RemakeGamepadPreset_LiveSdlButtonFor(BTN_A) == SDL_CONTROLLER_BUTTON_A;
}

bool OcarinaPlaying() {
    if (OcarinaSongMenu_IsPerforming()) {
        return true;
    }
    if (gPlayState == nullptr) {
        return false;
    }
    switch (gPlayState->msgCtx.msgMode) {
        case MSGMODE_OCARINA_STARTING:
        case MSGMODE_OCARINA_PLAYING:
        case MSGMODE_OCARINA_AWAIT_INPUT:
            return true;
        default:
            break;
    }
    Player* player = GET_PLAYER(gPlayState);
    return player != nullptr && (player->stateFlags2 & PLAYER_STATE2_OCARINA_PLAYING) != 0;
}

bool UiContext() {
    if (OcarinaPlaying()) {
        return false;
    }
    if (QuestLog_IsOpen() || OcarinaSongMenu_IsOpen() || RemakeControls_IsCarouselOpen()) {
        return true;
    }
    if (gPlayState == nullptr) {
        return false;
    }
    return gPlayState->pauseCtx.state != 0 || gPlayState->msgCtx.msgMode != MSGMODE_NONE;
}

// Suppress-until-release latches, one per carrier. Armed on a context
// transition for every carrier held at that moment, so a button held across
// the transition (B held entering pause, X held leaving pause, B held while
// Back closes the menu) cannot leak a fresh press into the new context.
uint32_t sSuppressed = 0;
bool sWasUi = false;
bool sWasActive = false;
bool sInitialized = false;

} // namespace

extern "C" int RemakeInputRouter_Active(void) {
    if (!ContextReady()) {
        return 0;
    }
    return (TouchStyleActive() || GamepadPresetActive()) ? 1 : 0;
}

extern "C" int RemakeInputRouter_BackMask(void) {
    return RemakeInputRouter_Active() ? BTN_L : BTN_B;
}

extern "C" uint32_t RemakeInputRouter_Route(uint32_t buttons) {
    const bool active = RemakeInputRouter_Active() != 0;
    const bool ui = active && UiContext();
    if (!sInitialized) {
        sInitialized = true; // first frame: sync only, nothing to leak yet
        sWasActive = active;
        sWasUi = ui;
    } else if (active != sWasActive || ui != sWasUi) {
        // Context (or gate) changed under held buttons: latch both carriers
        // that are currently down until they are released.
        sSuppressed |= buttons & (BTN_B | BTN_L);
        sWasActive = active;
        sWasUi = ui;
    }
    sSuppressed &= buttons; // released carriers clear their latch
    if (!active) {
        return buttons;
    }
    uint32_t cur = buttons & ~sSuppressed;
    if (ui) {
        const bool back = (cur & BTN_L) != 0;
        cur &= ~(BTN_B | BTN_L);
        if (back) {
            cur |= BTN_B;
        }
    }
    // Gameplay: carriers pass through as-is (X attacks via BTN_B, B puts
    // away via BTN_L), minus any latch still held from the transition.
    return cur;
}
