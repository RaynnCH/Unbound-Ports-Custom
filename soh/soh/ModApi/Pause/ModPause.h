#ifndef SOH_MOD_API_PAUSE_H
#define SOH_MOD_API_PAUSE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#include "z64.h" // PlayState, Input (anonymous typedefs, cannot forward-declare)

// Pause replacement: one mod owns the interactive pause menu (update + draw)
// while the host keeps the open/close/save/game-over state machine, the page
// content (item/equipment/map/quest grids, cursor, equip animations, Link
// preview) and the save prompt transitions. Generic: any mod may register;
// the highest-priority enabled replacement wins, ties keep registration order.
//
// The host calls, for the active replacement only:
//   onOpen   once when the pause session starts (state leaves 0 for 3..7)
//   onUpdate each frame in the interactive state (6, no equip/ocarina
//            sub-state) and in the save-prompt choice phases (state 7,
//            so an owned save panel can navigate/confirm); return true to
//            consume the frame's pause input
//            (START-close / B-save / OnKaleidoInput are then skipped).
//            Page-content input (cursor, equip buttons) is read by the
//            vanilla page draw, so consuming here does not block it; clear
//            bits in input->press.button to block those.
//   onDraw   instead of the vanilla rotating-cube pages + info panel, for
//            states 4..7 and 0x12 (opening, interactive, save prompt,
//            closing). Game-over (0xB..0x11) and the debug editor stay host.
//            Draw in the pause view the host set up; call the PauseDraw*
//            services for vanilla page content, then draw your own chrome
//            (320x240 GBI overlay space, like OnInterfaceDrawEnd).
//   onClose  once when the session ends (state back to 0, or game over).
//
// enabledCvar: player toggle; NULL means always enabled. The replacement is
// re-evaluated every frame, so toggling takes effect on the next pause frame;
// a session never switches owner mid-pause (the owner is latched at onOpen).
typedef struct {
    uint32_t structSize;
    const char* key;         // stable, unique per mod, e.g. "redemake.tabbed"
    const char* label;       // human name for logs/conflict reports
    const char* enabledCvar; // NULL = always enabled
    int32_t priority;
    void (*onOpen)(PlayState* play);
    void (*onClose)(PlayState* play);
    bool (*onUpdate)(PlayState* play, Input* input);
    void (*onDraw)(PlayState* play);
    // Append-only below this line; check structSize before reading.
    uint32_t flags; // SOH_PAUSE_REPLACEMENT_* bits
    const char* alsoEnabledCvar; // second toggle that must also be on (e.g. a master switch), or NULL
    // Defaults for the two toggles when their CVars have never been set.
    // A menu widget's DefaultValue only materialises once the menu is
    // built, so a replacement that is on by default must say so here or
    // the host reads the unset CVar as off. Zero (old structs) = off.
    int32_t enabledDefault;
    int32_t alsoEnabledDefault;
} SOHModPauseReplacement;

// The replacement draws its own save-prompt panel in onDraw (state 7) and
// confirms choices through PauseSavePromptConfirm. The host then suppresses
// the Better Save textbox (its state machine still runs; the panel bypasses
// the textbox choice gate exactly like a host panel would have to).
#define SOH_PAUSE_REPLACEMENT_OWNS_SAVE_PANEL (1u << 0)

// Vanilla pause pages a replacement can ask the host to draw / select.
// Values match the engine's PauseMenuPage (PAUSE_ITEM/MAP/QUEST/EQUIP).
typedef enum {
    SOH_PAUSE_PAGE_ITEMS = 0,
    SOH_PAUSE_PAGE_MAP = 1,
    SOH_PAUSE_PAGE_COLLECTION = 2, // quest status / collectables
    SOH_PAUSE_PAGE_EQUIPMENT = 3,
} SOHModPausePage;

// PauseSetHudOffset hideMask bits (applied while a replacement session runs).
#define SOH_PAUSE_HUD_HIDE_C_BUTTONS (1u << 0)
#define SOH_PAUSE_HUD_HIDE_RUPEES (1u << 1)
#define SOH_PAUSE_HUD_HIDE_ALL (1u << 2) // skip the whole vanilla interface draw

// Save prompt phases reported by PauseGetSavePromptState.
#define SOH_SAVE_PROMPT_NONE 0     // not in the save prompt
#define SOH_SAVE_PROMPT_ASK_SAVE 1 // "Would you like to save?" Yes/No
#define SOH_SAVE_PROMPT_ASK_CONTINUE 2 // Better Save continue question, or vanilla "Saved!"
#define SOH_SAVE_PROMPT_BUSY 3     // opening/closing/respawn transition; choices not accepted

typedef struct {
    uint32_t structSize;
    int32_t phase;       // SOH_SAVE_PROMPT_*
    int32_t choiceCount; // choices the panel should show for this phase
    bool betterSave;     // Better Save Menu is enabled
    bool dungeon;        // continue question is the 3-way dungeon variant
} SOHSavePromptState;

// Pin callback for PauseDrawVanillaMapPage: called with the map page matrix
// (including the caller's zoom/pan) still loaded, after the vanilla map and
// its own pins. Draw in map vertex space; dungeon says which map is shown.
typedef void (*SOHModPauseMapPinFunc)(PlayState* play, bool dungeon, void* userData);

bool ModPause_RegisterReplacement(const SOHModPauseReplacement* replacement);
// True while a replacement session owns the pause (latched owner, states 3..7/0x12).
bool ModPause_IsReplacementActive(PlayState* play);
// True when the active replacement opted into drawing the save panel.
bool ModPause_OwnsSavePanel(PlayState* play);

// Services (also exposed on SOHModApi). All are no-ops / false outside the
// pause states they document; none of them bypass vanilla rules (age checks,
// equip animations, save transitions stay host-side).
bool ModPause_SetPage(PlayState* play, int32_t page); // select vanilla page instantly (tab switch)
int32_t ModPause_GetPage(PlayState* play);
void ModPause_Close(PlayState* play);            // START-close transition
bool ModPause_RequestSavePrompt(PlayState* play); // B-button save prompt transition
void ModPause_SetHudOffset(int16_t dy, uint32_t hideMask);
bool ModPause_DrawVanillaPage(PlayState* play, int32_t page);
bool ModPause_DrawVanillaMapPage(PlayState* play, float scale, float transX, float transY,
                                 SOHModPauseMapPinFunc drawPins, void* userData);
bool ModPause_DrawInfoPanel(PlayState* play); // vanilla name/info panel
bool ModPause_EquipItem(PlayState* play, uint8_t button, uint16_t item, uint16_t slot);
bool ModPause_EquipEquipment(PlayState* play, int16_t slot); // equip grid cell 0..15 (A-press commit)
bool ModPause_GetSavePromptState(PlayState* play, SOHSavePromptState* state);
bool ModPause_SavePromptConfirm(PlayState* play, int32_t choiceIndex);

// Host-side dispatch, called from the kaleido scope update/draw and the HUD.
void ModPause_OnKaleidoUpdate(PlayState* play); // session latch, onOpen/onClose
bool ModPause_OnKaleidoInput(PlayState* play, Input* input); // true = consumed
bool ModPause_DrawReplacement(PlayState* play);                     // true = replacement drew
int16_t ModPause_GetHudOffsetY(PlayState* play);
uint32_t ModPause_GetHudHideMask(PlayState* play);
// Consumed by the vanilla page draw: a queued equipment A-press commit.
bool ModPause_ConsumePendingEquipmentEquip(PlayState* play);

#ifdef __cplusplus
}
#endif

#endif
