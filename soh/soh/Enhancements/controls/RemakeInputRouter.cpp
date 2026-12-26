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
#include "soh/OTRGlobals.h" // BTN_CUSTOM_MAP / BTN_CUSTOM_JUMP carriers
#include "soh/Enhancements/controls/TouchHud.h"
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
void SohGui_ToggleMenuFromPause(void); // same SoH (debug/settings) menu toggle as Esc / pause Settings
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
    if (FileSelect_IsActive()) {
        // Load screen (explicit flag from FileChoose; gameMode is never
        // GAMEMODE_FILE_SELECT on the normal boot path): A = Decision,
        // B = Back, X inert, in every file-select sub-menu.
        return true;
    }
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
uint32_t sPrevButtons = 0; // raw carriers last frame, for B / Select press edges

// View/Select rides BTN_CUSTOM_MAP: tap = Map pulse, hold = Journal
// (queued through pause, where the Journal lives). Start: tap = Pause
// pulse, hold = SoH debug/settings menu. Carriers are swallowed so a hold
// never also fires the tap action.
constexpr uint32_t kHoldMs = 450;
bool sSelectDown = false, sSelectHoldFired = false;
uint32_t sSelectDownSince = 0;
bool sStartDown = false, sStartHoldFired = false;
uint32_t sStartDownSince = 0;
bool sJournalQueued = false;
uint32_t sJournalQueuedSince = 0;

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
    const uint32_t prevButtons = sPrevButtons;
    sPrevButtons = buttons;
    if (!active) {
        sSelectDown = sStartDown = false;
        sSelectHoldFired = sStartHoldFired = false;
        sJournalQueued = false;
        return buttons;
    }
    uint32_t cur = buttons & ~sSuppressed;
    const bool ocarina = OcarinaPlaying();

    const bool selectHeld = (buttons & BTN_CUSTOM_MAP) != 0;
    cur &= ~BTN_CUSTOM_MAP;
    if (selectHeld && !sSelectDown) {
        sSelectDown = true; sSelectHoldFired = false; sSelectDownSince = SDL_GetTicks();
    } else if (selectHeld && !sSelectHoldFired && SDL_GetTicks() - sSelectDownSince >= kHoldMs) {
        sSelectHoldFired = true;
        if (QuestLog_IsOpen()) QuestLog_Close();
        else if (gPlayState != nullptr && gPlayState->pauseCtx.state == 6) QuestLog_OpenFromPause();
        else { sJournalQueued = true; sJournalQueuedSince = SDL_GetTicks(); }
    } else if (!selectHeld && sSelectDown) {
        sSelectDown = false;
        if (!sSelectHoldFired && !ui && !ocarina) cur |= BTN_CUSTOM_MAP;
        sSelectHoldFired = false;
    }
    if (sJournalQueued && SDL_GetTicks() - sJournalQueuedSince > 2500) sJournalQueued = false;
    if (sJournalQueued && gPlayState != nullptr && gPlayState->pauseCtx.state == 6) {
        sJournalQueued = false;
        QuestLog_OpenFromPause();
    }
    const bool startHeld = (buttons & BTN_START) != 0;
    cur &= ~BTN_START;
    if (startHeld && !sStartDown) {
        sStartDown = true; sStartHoldFired = false; sStartDownSince = SDL_GetTicks();
    } else if (startHeld && !sStartHoldFired && SDL_GetTicks() - sStartDownSince >= kHoldMs) {
        sStartHoldFired = true;
        SohGui_ToggleMenuFromPause();
    } else if (!startHeld && sStartDown) {
        sStartDown = false;
        if (!sStartHoldFired) cur |= BTN_START;
        sStartHoldFired = false;
    }
    if (sJournalQueued && !ui && !ocarina) cur |= BTN_START; // open pause for queued Journal

    if (ui) {
        const bool back = (cur & BTN_L) != 0;
        if (QuestLog_IsOpen()) {
            // Journal owns input: B closes, LB/RB cycle its tabs, D-Up/Down
            // select. Nothing leaks to the pause behind it.
            uint32_t journal = cur & (BTN_DUP | BTN_DDOWN);
            if (cur & BTN_CLEFT) journal |= BTN_CLEFT;
            if (cur & BTN_R) journal |= BTN_CRIGHT;
            if (back && (prevButtons & BTN_L) == 0) QuestLog_Close();
            return journal;
        }
        const bool attack = (cur & BTN_B) != 0;
        const bool paused = gPlayState != nullptr && gPlayState->pauseCtx.state != 0 &&
                            !OcarinaSongMenu_IsOpen() && !RemakeControls_IsCarouselOpen();
        const bool dialog = gPlayState != nullptr && gPlayState->pauseCtx.state == 0 &&
                            gPlayState->msgCtx.msgMode != MSGMODE_NONE;
        cur &= ~(BTN_B | BTN_L);
        if (back) cur |= BTN_B;
        if (dialog) {
            cur &= BTN_A | BTN_B | BTN_DUP | BTN_DDOWN | BTN_DLEFT | BTN_DRIGHT | BTN_START;
        }
        if (paused) {
            const int page = gPlayState->pauseCtx.pageIndex;
            if (attack && page == PAUSE_ITEM) cur |= BTN_CUP;   // X = assign focus
            if (attack && page == PAUSE_EQUIP) cur |= BTN_A;    // X = equip
            if ((cur & BTN_CLEFT) && page != PAUSE_MAP) { cur &= ~BTN_CLEFT; cur |= BTN_L; } // LB prev tab; Map keeps LB list
            if ((cur & BTN_CUSTOM_JUMP) && !(cur & BTN_CDOWN)) cur |= BTN_CDOWN; // touch Y = sort/zoom
        }
        // Y is jump + carousel sort: the sort reads BTN_CDOWN, but the
        // Manual Jump carrier must never fire from pause/dialog/carousel.
        cur &= ~BTN_CUSTOM_JUMP;
        return cur;
    }

    // Physical B press edge (BTN_L carrier, not latched from a transition).
    const bool backPressed = (cur & BTN_L) != 0 && (prevButtons & BTN_L) == 0;
    if (ocarina && OcarinaSongMenu_IsOpen()) {
        // B closes the song menu only (the menu reads the raw carrier);
        // it must not also put the ocarina away in the same press.
        cur &= ~(BTN_B | BTN_L);
        return cur;
    }
    if (ocarina) {
        // X (BTN_B carrier) is attack-only and must not put the ocarina
        // away; physical B does, as a one-frame BTN_B pulse (the same exit
        // the touch Back button sends).
        cur &= ~(BTN_B | BTN_L);
        if (backPressed) {
            cur |= BTN_B;
        }
        return cur;
    }

    if (backPressed && gPlayState != nullptr) {
        // Dodge/backflip is vanilla A + direction while Z-targeting, and
        // put away is the A context action when the sword/item is out.
        // Physical B therefore pulses A for one frame, but only in those
        // two cases, so it can never talk/grab/roll by accident. Direction
        // is last frame's stick (padmgr is still building this frame's).
        const Input& prevInput = gPlayState->state.input[0];
        const bool directionHeld = prevInput.cur.stick_x > 40 || prevInput.cur.stick_x < -40 ||
                                   prevInput.cur.stick_y > 40 || prevInput.cur.stick_y < -40;
        const bool dodge = (cur & BTN_Z) != 0 && directionHeld;
        const bool putAway = gPlayState->interfaceCtx.unk_1F0 == DO_ACTION_PUTAWAY;
        if (dodge || putAway) {
            cur |= BTN_A; // held B does not repeat: next frame A is gone again
        }
    }
    // Gameplay otherwise passes through (X attacks via BTN_B, LT lock-on
    // via BTN_Z, RT/D-Up main item, D-pad pinned items, RB shield),
    // minus any latch still held from the transition.
    return cur;
}
