#include <libultraship/bridge/consolevariablebridge.h>

#include "soh/cvar_prefixes.h"
#include "soh/OTRGlobals.h" // BTN_CUSTOM_MODIFIER1 (R3 Navi carrier)

#include "RemakeControls.h"
#include "soh/Enhancements/controls/ItemAssign.h"
#include <atomic>

extern "C" {
#include "z64.h"
#include "macros.h"
#include "variables.h"
#include "functions.h"
extern PlayState* gPlayState;

// Definidas em z_parameter.c
void Interface_LoadItemIcon1(PlayState* play, u16 button);
void func_80083108(PlayState* play);
s32 Player_InCsMode(PlayState* play);
}

#define CVAR_REMAKE_CONTROLS_NAME CVAR_ENHANCEMENT("RemakeControls")
#define CVAR_REMAKE_CONTROLS_DEFAULT 1
#define CVAR_REMAKE_CONTROLS_VALUE CVarGetInteger(CVAR_REMAKE_CONTROLS_NAME, CVAR_REMAKE_CONTROLS_DEFAULT)

// Carousel sorting: 0 = inventory slot order, 1 = grouped by type
#define CVAR_REMAKE_SORT_NAME CVAR_ENHANCEMENT("RemakeControlsSortByType")

// Quick-select size, set from the slider on the HUD itself while it is open (no menu setting):
// a scale factor for the strip / ring, persisted here. Keep the range in sync with
// RemakeControlsOverlay.cpp (drawing) and IntegratedTouchView.java (touch geometry).
#define CVAR_REMAKE_QUICK_SIZE_NAME CVAR_ENHANCEMENT("RemakeQuickSelectSize")
#define QUICK_SIZE_MIN_PERCENT 70
#define QUICK_SIZE_MAX_PERCENT 180
#define QUICK_SIZE_DEFAULT_PERCENT 125

// Jump (X / Shift): 1 = on (default), 0 = off. Only applies with modern mode on.
// No checkbox in the menu yet; used to turn jump off without turning off the rest.
#define CVAR_REMAKE_JUMP_NAME CVAR_ENHANCEMENT("RemakeControlsJump")

// ---- HUD: focused item in the corner of the screen (drawn in RemakeControlsOverlay.cpp) ----
static bool sCornerHidden = false;

// ---- Jump: the X press (C-down) is recorded here and consumed by z_player.c in the same frame ----
static bool sJumpPressValid = false;
static u32 sJumpPressFrame = 0;

extern "C" int RemakeControls_IsEnabled(void) {
    return CVAR_REMAKE_CONTROLS_VALUE;
}

// Does D-Pad equip items? Yes if the old option "D-Pad equips items" is on OR modern mode is on.
extern "C" int HudRemake_IsEnabled(void) {
    return CVarGetInteger(CVAR_ENHANCEMENT("HudRemakeMode"), 0);
}
extern "C" int HudRemake_HideAB(void) {
    return HudRemake_IsEnabled() && CVarGetInteger(CVAR_ENHANCEMENT("HudRemakeHideAB"), 1);
}
extern "C" int HudRemake_ZrTag(void) {
    return HudRemake_IsEnabled() && CVarGetInteger(CVAR_ENHANCEMENT("HudRemakeZrTag"), 1);
}
extern "C" int HudRemake_MinimapAlways(void) {
    return HudRemake_IsEnabled() && CVarGetInteger(CVAR_ENHANCEMENT("HudRemakeMinimapAlways"), 1);
}

// Map Remake package: cyan minimap in a gold hairline frame, cinematic
// location name, dungeon/warp icons and dark unexplored areas on the pause
// map, a small sun/moon clock compass and a Navi story marker. Every part
// has its own toggle (Settings > ReDemake > Map Remake) and the master
// toggle returns the whole map to vanilla. It rides on HUD Remake mode or
// the ReDemake button style, like the parchment minimap frame before it, so
// a plain vanilla HUD never sees it.
extern "C" int MapRemake_IsEnabled(void) {
    return CVarGetInteger(CVAR_ENHANCEMENT("MapRemakeMode"), 1) &&
           (HudRemake_IsEnabled() || CVarGetInteger(CVAR_ENHANCEMENT("RemakeHudStyle"), 0) == 4);
}
extern "C" int MapRemake_MinimapOn(void) {
    return MapRemake_IsEnabled() && CVarGetInteger(CVAR_ENHANCEMENT("MapRemakeMinimap"), 1);
}
extern "C" int MapRemake_LocationNameOn(void) {
    return MapRemake_IsEnabled() && CVarGetInteger(CVAR_ENHANCEMENT("MapRemakeLocationName"), 1);
}
extern "C" int MapRemake_PauseIconsOn(void) {
    return MapRemake_IsEnabled() && CVarGetInteger(CVAR_ENHANCEMENT("MapRemakePauseIcons"), 1);
}
extern "C" int MapRemake_UnexploredDarkOn(void) {
    return MapRemake_IsEnabled() && CVarGetInteger(CVAR_ENHANCEMENT("MapRemakeUnexploredDark"), 1);
}
extern "C" int MapRemake_NaviMarkerOn(void) {
    return MapRemake_IsEnabled() && CVarGetInteger(CVAR_ENHANCEMENT("MapRemakeNaviMarker"), 1);
}
extern "C" int MapRemake_MinimapAlpha(int baseAlpha) {
    if (!MapRemake_MinimapOn()) {
        return baseAlpha;
    }
    int opacity = CVarGetInteger(CVAR_ENHANCEMENT("MapRemakeMinimapOpacity"), 85);
    opacity = opacity < 20 ? 20 : (opacity > 100 ? 100 : opacity);
    return baseAlpha * opacity / 100;
}
extern "C" int MapRemake_MinimapDisabled(void) {
    return WREG(31) != 0; // R_MINIMAP_DISABLED
}
// Story objective area (worldMapArea index), from the same vanilla progress
// flags the Quest Log reads: stones, songs and medallions. Temples that can
// be done in any order point at the first one still missing.
extern "C" int MapRemake_NaviTargetArea(void) {
    if (IS_RANDO || gSaveContext.gameMode != GAMEMODE_NORMAL) {
        return -1;
    }
    if (!CHECK_QUEST_ITEM(QUEST_KOKIRI_EMERALD) && !LINK_IS_ADULT) {
        return 4; // Kokiri Forest (Great Deku Tree)
    }
    if (!LINK_IS_ADULT) {
        if (!CHECK_QUEST_ITEM(QUEST_SONG_LULLABY)) {
            return 14; // Market (Hyrule Castle)
        }
        if (!CHECK_QUEST_ITEM(QUEST_GORON_RUBY)) {
            return 16; // Death Mountain Trail (Dodongo's Cavern)
        }
        if (!CHECK_QUEST_ITEM(QUEST_ZORA_SAPPHIRE)) {
            return 7; // Zora's Domain (Jabu-Jabu)
        }
        return 14; // Market (Temple of Time)
    }
    if (!CHECK_QUEST_ITEM(QUEST_MEDALLION_FOREST)) {
        return 5; // Sacred Forest Meadow
    }
    if (!CHECK_QUEST_ITEM(QUEST_MEDALLION_FIRE)) {
        return 17; // Death Mountain Crater
    }
    if (!CHECK_QUEST_ITEM(QUEST_MEDALLION_WATER)) {
        return 6; // Lake Hylia
    }
    if (!CHECK_QUEST_ITEM(QUEST_MEDALLION_SHADOW)) {
        return 2; // Graveyard
    }
    if (!CHECK_QUEST_ITEM(QUEST_MEDALLION_SPIRIT)) {
        return 11; // Desert Colossus
    }
    if (!CHECK_QUEST_ITEM(QUEST_MEDALLION_LIGHT)) {
        return 14; // Market (Temple of Time)
    }
    return 21; // Ganon's Castle
}
extern "C" int HudRemake_ShowContextPrompt(int action) {
    if (!HudRemake_IsEnabled() || !CVarGetInteger(CVAR_ENHANCEMENT("HudRemakeContextPrompt"), 1)) {
        return 0;
    }
    // Interaction actions only: Check/Enter/Open/Climb/Speak/Grab and friends.
    // Attack and None never raise the prompt, so walking stays clean.
    return action != DO_ACTION_NONE && action != DO_ACTION_ATTACK && action != DO_ACTION_PUTAWAY &&
           action < DO_ACTION_MAX;
}

// The parchment staff replaces the vanilla ocarina staff and the vanilla
// "You played" textbox, so those vanilla draws are suppressed while HUD
// Remake is on (only in the modes the staff actually covers; song
// demonstrations keep the vanilla staff). Message state timers live in
// the message switch, not in the draw, so suppressing the draw is safe.
extern "C" int HudRemake_HideVanillaOcarina(int msgMode) {
    if (!HudRemake_IsEnabled()) {
        return 0;
    }
    switch (msgMode) {
        case MSGMODE_OCARINA_STARTING:
        case MSGMODE_OCARINA_PLAYING:
        case MSGMODE_OCARINA_CORRECT_PLAYBACK:
        // MSGMODE_OCARINA_FAIL keeps the vanilla red-X feedback box.
        case MSGMODE_OCARINA_NOTES_DROP:
        case MSGMODE_OCARINA_AWAIT_INPUT:
        case MSGMODE_SONG_PLAYED:
        case MSGMODE_SETUP_DISPLAY_SONG_PLAYED:
        case MSGMODE_DISPLAY_SONG_PLAYED:
        case MSGMODE_DISPLAY_SONG_PLAYED_TEXT_BEGIN:
        case MSGMODE_DISPLAY_SONG_PLAYED_TEXT:
            return 1;
        default:
            return 0;
    }
}

extern "C" int RemakeControls_DpadEquipsActive(void) {
    return CVAR_REMAKE_CONTROLS_VALUE || HudRemake_IsEnabled() ||
           CVarGetInteger(CVAR_ENHANCEMENT("DpadEquips"), 0);
}

// With the system on, the original C-left/C-down/C-right icons are no longer drawn.
extern "C" int RemakeControls_HideOriginalCButtons(void) {
    return CVAR_REMAKE_CONTROLS_VALUE || HudRemake_IsEnabled();
}

extern "C" void RemakeControls_SetCornerHidden(int hidden) {
    sCornerHidden = hidden != 0;
}

bool RemakeControls_IsCornerHidden() {
    return sCornerHidden;
}

// N64 buttons used as "carriers" (final ReDemake layout, Xbox names):
//   RT -> C-up      : use main (focused) item; D-Pad Up does the same
//   LB -> C-left    : hold = item carousel, D-Left/Right pick previous/next
//   RB -> R         : shield manual (no carrier; C-right is cleared by the preset)
//   Y  -> C-down    : jump (see RemakeControls_ConsumeJumpPress; the jump itself is in z_player.c)
//   R3 -> Modifier1 : Navi / first person, presented to the game as C-up
//   D-Left/Right/Down keep their pinned item slots (C-left/right/down items)
static const u16 kRemakeCarrierButtons = BTN_CUP | BTN_CLEFT | BTN_CRIGHT | BTN_CDOWN;

#ifndef AGE_REQ_NONE
#define AGE_REQ_NONE 9
#endif

// Does the slot item apply to Link's current age? Uses the same tables as the pause menu
// (gSlotAgeReqs and gItemAgeReqs), read live because SoH changes them in z_play.c.
static bool IsSlotUsableForCurrentAge(int slot) {
    const u8 item = gSaveContext.inventory.items[slot];
    if (item == ITEM_NONE || item == ITEM_SOLD_OUT) {
        return false;
    }
    const int slotReq = gSlotAgeReqs[slot];
    const int itemReq = gItemAgeReqs[item];
    return (slotReq == AGE_REQ_NONE || slotReq == gSaveContext.linkAge) &&
           (itemReq == AGE_REQ_NONE || itemReq == gSaveContext.linkAge);
}

// Item position in the "by type" sort (lower = appears first). Numbers are the inventory ITEM_* values
// (same as GetItemName in RemakeControlsOverlay.cpp). To change the order, just reorder this list.
static int GetItemTypeRank(int item) {
    static const u8 kTypeOrder[] = {
        // Ranged attacks and combat tools
        0x03, // Fairy Bow
        0x04, // Fire Arrow
        0x0C, // Ice Arrow
        0x12, // Light Arrow
        0x06, // Fairy Slingshot
        0x0A, // Hookshot
        0x0B, // Longshot
        0x0E, // Boomerang
        0x11, // Megaton Hammer
        // Explosives and consumables
        0x02, // Bomb
        0x09, // Bombchu
        0x00, // Deku Stick
        0x01, // Deku Nut
        0x10, // Magic Beans
        // Magias e utilidades
        0x05, // Din's Fire
        0x0D, // Farore's Wind
        0x13, // Nayru's Love
        0x0F, // Lens of Truth
        // Ocarinas
        0x07, // Fairy Ocarina
        0x08, // Ocarina of Time
        // Bottles (all contents, 0x14 to 0x20, count as one group)
        0x14,
    };
    if (item >= 0x14 && item <= 0x20) {
        item = 0x14;
    }
    for (int i = 0; i < (int)ARRAY_COUNT(kTypeOrder); i++) {
        if (kTypeOrder[i] == item) {
            return i;
        }
    }
    return 100 + item; // the rest (trade items and masks) goes at the end, by item number
}

bool RemakeControls_IsSortByType() {
    return CVarGetInteger(CVAR_REMAKE_SORT_NAME, 0) != 0;
}

extern "C" int RemakeControls_SortByType(void) {
    return RemakeControls_IsSortByType() ? 1 : 0;
}

extern "C" int RemakeControls_ToggleSortByType(void) {
    CVarSetInteger(CVAR_REMAKE_SORT_NAME, RemakeControls_IsSortByType() ? 0 : 1);
    return RemakeControls_SortByType();
}

// Items usable at the current age, in carousel order. On ties, slot order applies.
int RemakeControls_GetCarouselSlots(int* outSlots, int maxSlots) {
    int count = 0;
    for (int s = 0; s < (int)ARRAY_COUNT(gSaveContext.inventory.items) && count < maxSlots; s++) {
        // Pinned D-pad items stay out of the carousel: cycling focus onto one
        // would swap it off its pinned slot.
        bool pinned = false;
        for (int target = 4; target <= 6; target++) {
            if (gSaveContext.equips.cButtonSlots[target] == s) {
                pinned = true;
            }
        }
        const bool onHorse = gPlayState != nullptr && GET_PLAYER(gPlayState) != nullptr &&
                             (GET_PLAYER(gPlayState)->stateFlags1 & PLAYER_STATE1_ON_HORSE) != 0;
        const u8 item = gSaveContext.inventory.items[s];
        const bool horseItem = item == ITEM_BOW || item == ITEM_BOW_ARROW_FIRE || item == ITEM_BOW_ARROW_ICE ||
                               item == ITEM_BOW_ARROW_LIGHT;
        if (!pinned && IsSlotUsableForCurrentAge(s) && (!onHorse || horseItem)) {
            outSlots[count++] = s;
        }
    }
    if (RemakeControls_IsSortByType()) {
        // Insertion sort (at most 24 items), stable
        for (int i = 1; i < count; i++) {
            const int slot = outSlots[i];
            const int rank = GetItemTypeRank(gSaveContext.inventory.items[slot]);
            int j = i - 1;
            while (j >= 0 && GetItemTypeRank(gSaveContext.inventory.items[outSlots[j]]) > rank) {
                outSlots[j + 1] = outSlots[j];
                j--;
            }
            outSlots[j + 1] = slot;
        }
    }
    return count;
}

// The focused item lives in the C-left slot (buttonItems[1] / cButtonSlots[0]).
// This way the HUD, ammo, the "disabled button" and all the game's usage rules work unchanged.
// Returns false if there is no valid item for the current age.
static bool CycleFocusedItem(PlayState* play, int dir) {
    int slots[ARRAY_COUNT(gSaveContext.inventory.items)];
    const int count = RemakeControls_GetCarouselSlots(slots, (int)ARRAY_COUNT(slots));
    if (count == 0) {
        return false;
    }

    // Position of the focused item in the list; if it is not in it, start from one end
    const int current = gSaveContext.equips.cButtonSlots[0];
    int idx = (dir > 0) ? -1 : count;
    for (int i = 0; i < count; i++) {
        if (slots[i] == current) {
            idx = i;
            break;
        }
    }
    idx = ((idx + dir) % count + count) % count;

    const int slot = slots[idx];
    if (!ItemAssign_Assign(play, 0, gSaveContext.inventory.items[slot], slot)) {
        return false;
    }
    func_80083108(play); // recalculates active/disabled buttons for the new item
    return true;
}

// Focuses the item at carousel position idx (used by the touch ring). Returns true if the focus changed.
static bool FocusCarouselIndex(PlayState* play, int idx) {
    int slots[ARRAY_COUNT(gSaveContext.inventory.items)];
    const int count = RemakeControls_GetCarouselSlots(slots, (int)ARRAY_COUNT(slots));
    if (idx < 0 || idx >= count) {
        return false;
    }
    const int slot = slots[idx];
    if (gSaveContext.equips.cButtonSlots[0] == slot) {
        return false;
    }
    if (!ItemAssign_Assign(play, 0, gSaveContext.inventory.items[slot], slot)) {
        return false;
    }
    func_80083108(play);
    return true;
}

// Ensures the focused item is valid:
//  - nothing focused: focuses the first item in the list by itself (if there are no items, stays empty);
//  - focused item no longer usable (changed age, old save): moves to the next valid one.
static void ValidateFocusedItem(PlayState* play) {
    // The focused item is never empty while a valid item exists; the single
    // assignment model owns that rule (and logs automatic re-focus).
    if (!ItemAssign_EnsureFocus(play)) {
        func_80083108(play);
    }
}

// ---- Item carousel (step 1: pause only; the item strip on screen comes later) ----
// Holding L or R pauses the world. While open, L/R change the focused item.
// Releasing both closes the carousel and the game resumes.
static bool sCarouselOpen = false;
static std::atomic<int> sTouchSelect{ -1 };
static std::atomic<bool> sTouchUse{ false };
static int sOpenFocusSlot = -1;
static bool sCancelSuppress = false;
static int sStickDir = 0;
static u32 sStickNextFrame = 0;
// Pending slider value from the Android overlay (percent), -1 = none; bit 16 = commit (save).
static std::atomic<int> sTouchSize{ -1 };

static bool CanUseCarousel(PlayState* play) {
    return gSaveContext.gameMode == GAMEMODE_NORMAL && play->msgCtx.msgMode == MSGMODE_NONE &&
           play->gameOverCtx.state == GAMEOVER_INACTIVE && play->transitionMode == TRANS_MODE_OFF &&
           play->transitionTrigger == TRANS_TRIGGER_OFF && !Player_InCsMode(play);
}

// Pause menu cursor sound, played on each item change in the carousel.
static void PlayCarouselCursorSound() {
    Audio_PlaySfxGeneral(NA_SE_SY_CURSOR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                           &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
}

// Called by Play_Update (z_play.c), right after isPaused is computed.
// Returns 1 if the world should stay frozen this frame.
extern "C" s32 RemakeControls_UpdateCarousel(PlayState* play, s32 isPaused) {
    if (!CVAR_REMAKE_CONTROLS_VALUE || isPaused || !CanUseCarousel(play)) {
        sCarouselOpen = false;
        sTouchSelect = -1;
        sCancelSuppress = false;
        return 0;
    }

    // Reads raw physical input directly: LB arrives here as C-left (touch
    // may still send C-right). Holding LB opens the carousel; while it is
    // open D-Pad Left / Right pick the previous / next item (RB is shield
    // now, so it never cycles). Releasing LB closes it on the focused item.
    const Input* input = &play->state.input[0];
    const bool prevPress = CHECK_BTN_ANY(input->press.button, BTN_CLEFT) ||
                           (sCarouselOpen && CHECK_BTN_ANY(input->press.button, BTN_DLEFT));
    const bool nextPress = CHECK_BTN_ANY(input->press.button, BTN_CRIGHT) ||
                           (sCarouselOpen && CHECK_BTN_ANY(input->press.button, BTN_DRIGHT));
    const bool held = CHECK_BTN_ANY(input->cur.button, BTN_CLEFT | BTN_CRIGHT);
    if (sCancelSuppress) {
        if (!held) sCancelSuppress = false;
        return 0;
    }

    // The press that opens the carousel only opens it: the focused item stays the same. Later presses change it.
    bool justOpened = false;
    if (!sCarouselOpen) {
        if (!(CHECK_BTN_ANY(input->press.button, BTN_CLEFT) || CHECK_BTN_ANY(input->press.button, BTN_CRIGHT))) {
            return 0;
        }
        sCarouselOpen = true;
        justOpened = true;
        ValidateFocusedItem(play); // ensures a focused item already on first open
        sOpenFocusSlot = gSaveContext.equips.cButtonSlots[0];
        sStickDir = 0;
    }

    if (!held) {
        sCarouselOpen = false;
        return 0;
    }

    // B cancels and restores the item focused when the carousel opened.
    if (!justOpened && CHECK_BTN_ANY(input->press.button, BTN_B)) {
        if (sOpenFocusSlot >= 0 && gSaveContext.equips.cButtonSlots[0] != sOpenFocusSlot) {
            ItemAssign_Assign(play, 0, gSaveContext.inventory.items[sOpenFocusSlot], sOpenFocusSlot);
            func_80083108(play);
        }
        sCarouselOpen = false;
        sCancelSuppress = held;
        sTouchSelect = -1;
        PlayCarouselCursorSound();
        return 0;
    }
    // Jump carrier (Y by default) toggles sort; B is cancel, never sort.
    if (CHECK_BTN_ANY(input->press.button, BTN_CDOWN)) {
        CVarSetInteger(CVAR_REMAKE_SORT_NAME, RemakeControls_IsSortByType() ? 0 : 1);
        PlayCarouselCursorSound();
    }

    if (justOpened) {
        sTouchSelect = -1;
        return 1;
    }

    {
        const int pick = sTouchSelect.exchange(-1);
        if (pick >= 0 && FocusCarouselIndex(play, pick)) {
            PlayCarouselCursorSound();
        }
    }

    if (prevPress) {
        if (CycleFocusedItem(play, -1)) PlayCarouselCursorSound();
    } else if (nextPress) {
        if (CycleFocusedItem(play, 1)) PlayCarouselCursorSound();
    } else {
        const int dir = input->cur.stick_x < -42 ? -1 : input->cur.stick_x > 42 ? 1 : 0;
        if (dir == 0) {
            sStickDir = 0;
        } else if (dir != sStickDir || play->gameplayFrames >= sStickNextFrame) {
            if (CycleFocusedItem(play, dir)) PlayCarouselCursorSound();
            sStickNextFrame = play->gameplayFrames + (dir != sStickDir ? 18 : 7);
            sStickDir = dir;
        }
    }
    return 1;
}

void RemakeControls_GetRingInfo(int* count, int* sel) {
    int slots[ARRAY_COUNT(gSaveContext.inventory.items)];
    const int n = RemakeControls_GetCarouselSlots(slots, (int)ARRAY_COUNT(slots));
    int s = -1;
    for (int i = 0; i < n; i++) {
        if (slots[i] == gSaveContext.equips.cButtonSlots[0]) {
            s = i;
            break;
        }
    }
    if (count) {
        *count = n;
    }
    if (sel) {
        *sel = s;
    }
}

void RemakeControls_TouchSelect(int index) {
    sTouchSelect = index;
}
void RemakeControls_TouchUseFocused() {
    sTouchUse = true;
}

static int ClampQuickSizePercent(int percent) {
    return percent < QUICK_SIZE_MIN_PERCENT ? QUICK_SIZE_MIN_PERCENT
           : percent > QUICK_SIZE_MAX_PERCENT ? QUICK_SIZE_MAX_PERCENT
                                              : percent;
}

void RemakeControls_TouchSetSizePercent(int percent, bool commit) {
    sTouchSize = ClampQuickSizePercent(percent) | (commit ? 1 << 16 : 0);
}

int RemakeControls_QuickSelectSizePercent() {
    const int pending = sTouchSize.load();
    if (pending >= 0) {
        return ClampQuickSizePercent(pending & 0xFFFF);
    }
    const float scale = CVarGetFloat(CVAR_REMAKE_QUICK_SIZE_NAME, QUICK_SIZE_DEFAULT_PERCENT / 100.0f);
    return ClampQuickSizePercent((int)(scale * 100.0f + 0.5f));
}

bool RemakeControls_TouchSizePoll(int* percent, bool* commit) {
    const int pending = sTouchSize.exchange(-1);
    if (pending < 0) {
        return false;
    }
    if (percent) {
        *percent = ClampQuickSizePercent(pending & 0xFFFF);
    }
    if (commit) {
        *commit = (pending & (1 << 16)) != 0;
    }
    return true;
}

bool RemakeControls_TouchQuickActive() {
#ifdef __ANDROID__
    return CVarGetInteger(CVAR_SETTING("TouchControls.Style"), 0) == 4;
#else
    return false;
#endif
}

bool RemakeControls_TouchRingActive() {
    return RemakeControls_TouchQuickActive() && CVarGetInteger(CVAR_ENHANCEMENT("RemakeTouchQuickSelect"), 0) == 1;
}

bool RemakeControls_IsCarouselOpen() {
    return sCarouselOpen;
}

bool RemakeControls_IsSlotUsable(int slot) {
    return IsSlotUsableForCurrentAge(slot);
}

// Called by z_player.c when Link is free to jump. Returns 1 if X was pressed this frame.
// The frame is checked so a stale press (buffered while Link could not jump) never fires later.
extern "C" int RemakeControls_ConsumeJumpPress(PlayState* play) {
    if (!sJumpPressValid) {
        return 0;
    }
    sJumpPressValid = false;
    return sJumpPressFrame == play->gameplayFrames;
}

// Called by Player_Update (z_player.c) on Link's local copy of the input.
extern "C" void RemakeControls_ModifyPlayerInput(Input* input) {
    if (!CVAR_REMAKE_CONTROLS_VALUE) {
        return;
    }

    if (gPlayState == nullptr) {
        return;
    }

    // LT (Z) lock-on also raises the shield, like Z+R in the original, but
    // only when a shield is actually equipped: vanilla R without a shield
    // is crouch, which must not trigger just from locking on. RB stays the
    // manual shield/crouch button. Sprint's block-shield option reads the
    // shielding state, so it keeps working unchanged.
    Player* player = GET_PLAYER(gPlayState);
    if (player != nullptr && player->currentShield != PLAYER_SHIELD_NONE) {
        if (CHECK_BTN_ANY(input->cur.button, BTN_Z)) {
            input->cur.button |= BTN_R;
        }
        if (CHECK_BTN_ANY(input->press.button, BTN_Z)) {
            input->press.button |= BTN_R;
        }
    }

    // X (C-down) is jump: records the press before the carriers are consumed.
    if (CHECK_BTN_ANY(input->press.button, BTN_CDOWN) && CVarGetInteger(CVAR_REMAKE_JUMP_NAME, 1)) {
        sJumpPressValid = true;
        sJumpPressFrame = gPlayState->gameplayFrames;
    }

    const bool touchUse = sTouchUse.exchange(false);
    // RT (C-up carrier) and D-Pad Up both use the main (focused) item.
    const bool useHeld = CHECK_BTN_ANY(input->cur.button, BTN_CUP | BTN_DUP) || touchUse;
    const bool usePress = CHECK_BTN_ANY(input->press.button, BTN_CUP | BTN_DUP) || touchUse;

    // R3 (Modifier1 carrier) is Navi / first person: the game sees the
    // plain C-up it expects. D-Pad Up is the main item now, never Navi.
    const bool naviHeld = CHECK_BTN_ANY(input->cur.button, BTN_CUSTOM_MODIFIER1);
    const bool naviPress = CHECK_BTN_ANY(input->press.button, BTN_CUSTOM_MODIFIER1);

    // Consumes the carriers: the game cannot react to them as real C
    // buttons, and D-Pad Up / Modifier1 never reach it as item slots.
    input->cur.button &= ~(kRemakeCarrierButtons | BTN_DUP | BTN_CUSTOM_MODIFIER1);
    input->press.button &= ~(kRemakeCarrierButtons | BTN_DUP | BTN_CUSTOM_MODIFIER1);

    if (naviHeld) {
        input->cur.button |= BTN_CUP;
    }
    if (naviPress) {
        input->press.button |= BTN_CUP;
    }

    ValidateFocusedItem(gPlayState);

    // Main item: the game sees a plain C-left (the focused slot).
    if (useHeld) {
        input->cur.button |= BTN_CLEFT;
    }
    if (usePress) {
        input->press.button |= BTN_CLEFT;
    }
}
