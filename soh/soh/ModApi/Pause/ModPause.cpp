#include "ModPause.h"

#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

#include <libultraship/bridge/consolevariablebridge.h>
#include <spdlog/spdlog.h>

#include "soh/cvar_prefixes.h"

extern "C" {
#include "functions.h"
#include "macros.h"
#include "variables.h"
#include "z64scene.h"

// Implemented in z_kaleido_scope_PAL.c, next to the page content they drive.
bool KaleidoScope_ModPauseSetPage(PlayState* play, int32_t page);
bool KaleidoScope_ModPauseDrawVanillaPage(PlayState* play, int32_t page);
bool KaleidoScope_ModPauseDrawVanillaMapPage(PlayState* play, float scale, float transX, float transY,
                                             SOHModPauseMapPinFunc drawPins, void* userData);
bool KaleidoScope_ModPauseDrawInfoPanel(PlayState* play);
bool KaleidoScope_ModPauseEquipItem(PlayState* play, uint8_t button, uint16_t item, uint16_t slot);
void KaleidoScope_ModPauseClose(PlayState* play);
bool KaleidoScope_ModPauseRequestSavePrompt(PlayState* play);
}

namespace {

struct Replacement {
    std::string key;
    std::string label;
    std::string enabledCvar;
    std::string alsoEnabledCvar;
    int32_t priority = 0;
    void (*onOpen)(PlayState*) = nullptr;
    void (*onClose)(PlayState*) = nullptr;
    bool (*onUpdate)(PlayState*, Input*) = nullptr;
    void (*onDraw)(PlayState*) = nullptr;
    uint32_t flags = 0;
    int32_t enabledDefault = 0;
    int32_t alsoEnabledDefault = 0;
};

std::vector<Replacement> sReplacements;
// Latched for the whole pause session so toggling a CVar mid-pause (or a
// higher-priority mod registering late) never swaps the owner under the player.
const Replacement* sSessionOwner = nullptr;
bool sSessionOpen = false;
int16_t sHudOffsetY = 0;
uint32_t sHudHideMask = 0;
int16_t sPendingEquipmentSlot = -1;

bool IsEnabled(const Replacement& replacement) {
    return (replacement.enabledCvar.empty() ||
            CVarGetInteger(replacement.enabledCvar.c_str(), replacement.enabledDefault) != 0) &&
           (replacement.alsoEnabledCvar.empty() ||
            CVarGetInteger(replacement.alsoEnabledCvar.c_str(), replacement.alsoEnabledDefault) != 0);
}

const Replacement* PickReplacement() {
    const Replacement* best = nullptr;
    for (const Replacement& replacement : sReplacements) {
        if (!IsEnabled(replacement)) {
            continue;
        }
        if (best == nullptr || replacement.priority > best->priority) {
            best = &replacement;
        }
    }
    return best;
}

bool IsPauseSessionState(uint16_t state) {
    return (state >= 3 && state <= 7) || state == 0x12;
}

bool BetterSaveEnabled() {
    return CVarGetInteger(CVAR_ENHANCEMENT("BetterSaveMenu"), 0) != 0;
}

bool IsDungeonScene(int16_t scene) {
    switch (scene) {
        case SCENE_DEKU_TREE:
        case SCENE_DEKU_TREE_BOSS:
        case SCENE_DODONGOS_CAVERN:
        case SCENE_DODONGOS_CAVERN_BOSS:
        case SCENE_JABU_JABU:
        case SCENE_JABU_JABU_BOSS:
        case SCENE_FOREST_TEMPLE:
        case SCENE_FOREST_TEMPLE_BOSS:
        case SCENE_FIRE_TEMPLE:
        case SCENE_FIRE_TEMPLE_BOSS:
        case SCENE_WATER_TEMPLE:
        case SCENE_WATER_TEMPLE_BOSS:
        case SCENE_SPIRIT_TEMPLE:
        case SCENE_SPIRIT_TEMPLE_BOSS:
        case SCENE_SHADOW_TEMPLE:
        case SCENE_SHADOW_TEMPLE_BOSS:
        case SCENE_BOTTOM_OF_THE_WELL:
        case SCENE_GERUDO_TRAINING_GROUND:
        case SCENE_ICE_CAVERN:
        case SCENE_INSIDE_GANONS_CASTLE:
        case SCENE_GANONS_TOWER:
        case SCENE_GANONS_TOWER_COLLAPSE_EXTERIOR:
        case SCENE_GANONS_TOWER_COLLAPSE_INTERIOR:
        case SCENE_GANONDORF_BOSS:
        case SCENE_GANON_BOSS:
        case SCENE_INSIDE_GANONS_CASTLE_COLLAPSE:
            return true;
        default:
            return false;
    }
}

// The exit transition shared by the vanilla prompt and BetterSaveMenu's
// HandleSaveMenu: restore buttons/HUD and slide the prompt out (phase 2 =
// close without saving, phase 5 = close after Continue / "Saved!").
void SavePromptExit(PlayState* play, uint16_t nextPhase) {
    PauseContext* pauseCtx = &play->pauseCtx;
    Interface_SetDoAction(play, DO_ACTION_NONE);
    gSaveContext.buttonStatus[0] = gSaveContext.buttonStatus[1] = gSaveContext.buttonStatus[2] =
        gSaveContext.buttonStatus[3] = BTN_ENABLED;
    gSaveContext.buttonStatus[5] = gSaveContext.buttonStatus[6] = gSaveContext.buttonStatus[7] =
        gSaveContext.buttonStatus[8] = BTN_ENABLED;
    gSaveContext.hudVisibilityMode = 0;
    Interface_ChangeHudVisibilityMode(50);
    pauseCtx->unk_1EC = nextPhase;
    WREG(2) = -6240;
    YREG(8) = static_cast<int16_t>(pauseCtx->unk_204);
    func_800F64E0(0);
}

void PlaySaveSfx() {
    Audio_PlaySfxGeneral(NA_SE_SY_PIECE_OF_HEART, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                         &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
}

} // namespace

extern "C" {

bool ModPause_RegisterReplacement(const SOHModPauseReplacement* replacement) {
    constexpr uint32_t kMinSize = offsetof(SOHModPauseReplacement, onDraw) + sizeof(replacement->onDraw);
    if (replacement == nullptr || replacement->structSize < kMinSize || replacement->key == nullptr ||
        replacement->key[0] == '\0' || replacement->onDraw == nullptr) {
        SPDLOG_WARN("[ModPause] Rejected a pause replacement with a missing key/onDraw or a short struct");
        return false;
    }
    for (const Replacement& existing : sReplacements) {
        if (existing.key == replacement->key) {
            SPDLOG_WARN("[ModPause] Pause replacement '{}' is already registered", replacement->key);
            return false;
        }
    }
    Replacement entry;
    entry.key = replacement->key;
    entry.label = replacement->label != nullptr ? replacement->label : replacement->key;
    entry.enabledCvar = replacement->enabledCvar != nullptr ? replacement->enabledCvar : "";
    entry.priority = replacement->priority;
    entry.onOpen = replacement->onOpen;
    entry.onClose = replacement->onClose;
    entry.onUpdate = replacement->onUpdate;
    entry.onDraw = replacement->onDraw;
    if (replacement->structSize >= offsetof(SOHModPauseReplacement, flags) + sizeof(replacement->flags)) {
        entry.flags = replacement->flags;
    }
    if (replacement->structSize >=
            offsetof(SOHModPauseReplacement, alsoEnabledCvar) + sizeof(replacement->alsoEnabledCvar) &&
        replacement->alsoEnabledCvar != nullptr) {
        entry.alsoEnabledCvar = replacement->alsoEnabledCvar;
    }
    if (replacement->structSize >=
        offsetof(SOHModPauseReplacement, enabledDefault) + sizeof(replacement->enabledDefault)) {
        entry.enabledDefault = replacement->enabledDefault;
    }
    if (replacement->structSize >=
        offsetof(SOHModPauseReplacement, alsoEnabledDefault) + sizeof(replacement->alsoEnabledDefault)) {
        entry.alsoEnabledDefault = replacement->alsoEnabledDefault;
    }
    sReplacements.push_back(std::move(entry));
    SPDLOG_INFO("[ModPause] Registered pause replacement '{}' (priority {})", sReplacements.back().key,
                sReplacements.back().priority);
    return true;
}

bool ModPause_IsReplacementActive(PlayState* play) {
    return play != nullptr && sSessionOpen && sSessionOwner != nullptr && IsPauseSessionState(play->pauseCtx.state);
}

bool ModPause_OwnsSavePanel(PlayState* play) {
    return ModPause_IsReplacementActive(play) && (sSessionOwner->flags & SOH_PAUSE_REPLACEMENT_OWNS_SAVE_PANEL) != 0;
}

bool ModPause_SetPage(PlayState* play, int32_t page) {
    if (play == nullptr || page < SOH_PAUSE_PAGE_ITEMS || page > SOH_PAUSE_PAGE_EQUIPMENT) {
        return false;
    }
    return KaleidoScope_ModPauseSetPage(play, page);
}

int32_t ModPause_GetPage(PlayState* play) {
    return play != nullptr ? play->pauseCtx.pageIndex : -1;
}

void ModPause_Close(PlayState* play) {
    if (play != nullptr && play->pauseCtx.state == 6 && play->pauseCtx.unk_1E4 == 0) {
        KaleidoScope_ModPauseClose(play);
    }
}

bool ModPause_RequestSavePrompt(PlayState* play) {
    if (play == nullptr || play->pauseCtx.state != 6 || play->pauseCtx.unk_1E4 != 0) {
        return false;
    }
    return KaleidoScope_ModPauseRequestSavePrompt(play);
}

void ModPause_SetHudOffset(int16_t dy, uint32_t hideMask) {
    sHudOffsetY = dy;
    sHudHideMask = hideMask;
}

bool ModPause_DrawVanillaPage(PlayState* play, int32_t page) {
    if (play == nullptr || page < SOH_PAUSE_PAGE_ITEMS || page > SOH_PAUSE_PAGE_EQUIPMENT) {
        return false;
    }
    return KaleidoScope_ModPauseDrawVanillaPage(play, page);
}

bool ModPause_DrawVanillaMapPage(PlayState* play, float scale, float transX, float transY,
                                 SOHModPauseMapPinFunc drawPins, void* userData) {
    if (play == nullptr || scale <= 0.0f) {
        return false;
    }
    return KaleidoScope_ModPauseDrawVanillaMapPage(play, scale, transX, transY, drawPins, userData);
}

bool ModPause_DrawInfoPanel(PlayState* play) {
    return play != nullptr && KaleidoScope_ModPauseDrawInfoPanel(play);
}

bool ModPause_EquipItem(PlayState* play, uint8_t button, uint16_t item, uint16_t slot) {
    if (play == nullptr || play->pauseCtx.state != 6 || play->pauseCtx.unk_1E4 != 0 || button < 1 || button > 7) {
        return false;
    }
    return KaleidoScope_ModPauseEquipItem(play, button, item, slot);
}

bool ModPause_EquipEquipment(PlayState* play, int16_t slot) {
    if (play == nullptr || play->pauseCtx.state != 6 || play->pauseCtx.unk_1E4 != 0 || slot < 0 || slot > 15) {
        return false;
    }
    // The vanilla equipment draw owns the commit (age rules, toggle-off,
    // custom equipment); queue an A press on that cell for the next page draw.
    PauseContext* pauseCtx = &play->pauseCtx;
    pauseCtx->cursorPoint[PAUSE_EQUIP] = slot;
    pauseCtx->cursorX[PAUSE_EQUIP] = slot % 4;
    pauseCtx->cursorY[PAUSE_EQUIP] = slot / 4;
    pauseCtx->cursorSpecialPos = 0;
    sPendingEquipmentSlot = slot;
    return true;
}

bool ModPause_ConsumePendingEquipmentEquip(PlayState* play) {
    if (play == nullptr || sPendingEquipmentSlot < 0 || play->pauseCtx.pageIndex != PAUSE_EQUIP) {
        return false;
    }
    sPendingEquipmentSlot = -1;
    return true;
}

bool ModPause_GetSavePromptState(PlayState* play, SOHSavePromptState* state) {
    if (play == nullptr || state == nullptr ||
        state->structSize < offsetof(SOHSavePromptState, dungeon) + sizeof(state->dungeon)) {
        return false;
    }
    PauseContext* pauseCtx = &play->pauseCtx;
    state->betterSave = BetterSaveEnabled();
    state->dungeon = IsDungeonScene(gSaveContext.savedSceneNum) ||
                     CVarGetInteger(CVAR_ENHANCEMENT("RememberSaveLocation"), 0) != 0;
    if (pauseCtx->state != 7) {
        state->phase = SOH_SAVE_PROMPT_NONE;
        state->choiceCount = 0;
        return true;
    }
    if (pauseCtx->unk_1EC <= 1) {
        state->phase = pauseCtx->unk_1EC == 1 ? SOH_SAVE_PROMPT_ASK_SAVE : SOH_SAVE_PROMPT_BUSY;
        state->choiceCount = 2; // Yes / No
    } else if (pauseCtx->unk_1EC == 4) {
        state->phase = SOH_SAVE_PROMPT_ASK_CONTINUE;
        state->choiceCount = state->betterSave ? (state->dungeon ? 3 : 2) : 1;
    } else {
        state->phase = SOH_SAVE_PROMPT_BUSY;
        state->choiceCount = 0;
    }
    return true;
}

bool ModPause_SavePromptConfirm(PlayState* play, int32_t choiceIndex) {
    // Runs the same transitions as BetterSaveMenu's HandleSaveMenu (and the
    // vanilla prompt when Better Save is off), minus the textbox: a panel
    // that suppresses the textbox can never satisfy its TEXT_STATE_CHOICE
    // gate, so confirming through the textbox would deadlock the prompt.
    if (play == nullptr || play->pauseCtx.state != 7) {
        return false;
    }
    PauseContext* pauseCtx = &play->pauseCtx;
    SOHSavePromptState prompt = { sizeof(SOHSavePromptState) };
    if (!ModPause_GetSavePromptState(play, &prompt) || choiceIndex < 0 || choiceIndex >= prompt.choiceCount) {
        return false;
    }
    if (prompt.phase == SOH_SAVE_PROMPT_ASK_SAVE) {
        play->msgCtx.choiceIndex = static_cast<uint8_t>(choiceIndex);
        pauseCtx->promptChoice = static_cast<int16_t>(choiceIndex);
        Message_CloseTextbox(play);
        if (choiceIndex == 0) {
            PlaySaveSfx();
            Play_PerformSave(play);
            pauseCtx->unk_1EC = 4;
            pauseCtx->promptChoice = 0; // continue question starts on Continue
            play->msgCtx.choiceIndex = 0;
        } else {
            SavePromptExit(play, 2);
        }
        return true;
    }
    if (prompt.phase == SOH_SAVE_PROMPT_ASK_CONTINUE) {
        play->msgCtx.choiceIndex = static_cast<uint8_t>(choiceIndex);
        pauseCtx->promptChoice = static_cast<int16_t>(choiceIndex);
        Message_CloseTextbox(play);
        if (!prompt.betterSave || choiceIndex == 0) {
            SavePromptExit(play, 5);
        } else {
            PlaySaveSfx();
            Play_SaveSceneFlags(play);
            Sram_OpenSave();
            pauseCtx->promptChoice = 0;
            if (choiceIndex == 2) {
                gSaveContext.ship.resetToSpawn = 1;
            }
            pauseCtx->unk_1EC = 7; // BetterSaveMenu runs the respawn/reload
        }
        return true;
    }
    return false;
}

void ModPause_OnKaleidoUpdate(PlayState* play) {
    if (play == nullptr) {
        return;
    }
    uint16_t state = play->pauseCtx.state;
    if (!sSessionOpen && IsPauseSessionState(state)) {
        sSessionOwner = PickReplacement();
        sSessionOpen = true;
        sHudOffsetY = 0;
        sHudHideMask = 0;
        sPendingEquipmentSlot = -1;
        if (sSessionOwner != nullptr && sSessionOwner->onOpen != nullptr) {
            sSessionOwner->onOpen(play);
        }
    } else if (sSessionOpen && !IsPauseSessionState(state)) {
        if (sSessionOwner != nullptr && sSessionOwner->onClose != nullptr) {
            sSessionOwner->onClose(play);
        }
        sSessionOwner = nullptr;
        sSessionOpen = false;
        sHudOffsetY = 0;
        sHudHideMask = 0;
        sPendingEquipmentSlot = -1;
    }
}

bool ModPause_OnKaleidoInput(PlayState* play, Input* input) {
    bool interactive = play != nullptr && play->pauseCtx.state == 6 && play->pauseCtx.unk_1E4 == 0;
    bool saveChoice = play != nullptr && play->pauseCtx.state == 7 &&
                      (play->pauseCtx.unk_1EC == 1 || play->pauseCtx.unk_1EC == 4);
    if (!ModPause_IsReplacementActive(play) || (!interactive && !saveChoice) || sSessionOwner->onUpdate == nullptr) {
        return false;
    }
    return sSessionOwner->onUpdate(play, input);
}

bool ModPause_DrawReplacement(PlayState* play) {
    if (!ModPause_IsReplacementActive(play) || play->pauseCtx.debugState != 0) {
        return false;
    }
    sSessionOwner->onDraw(play);
    return true;
}

int16_t ModPause_GetHudOffsetY(PlayState* play) {
    return ModPause_IsReplacementActive(play) ? sHudOffsetY : 0;
}

uint32_t ModPause_GetHudHideMask(PlayState* play) {
    return ModPause_IsReplacementActive(play) ? sHudHideMask : 0;
}

} // extern "C"
