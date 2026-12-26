#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int TouchHud_IsActive(void);
int TouchHud_SwapCorners(void);
void TouchHud_WalletOrigin(int16_t* x, int16_t* y);
int16_t TouchHud_MinimapShift(int16_t originalX);
int TouchHud_RegularHudVisible(void);
void TouchHud_SetRegularHudVisible(int visible);
int TouchHud_ItemHidden(int slot);
int TouchHud_ItemRect(int slot, int16_t* x, int16_t* y, int16_t* size);
void TouchHud_MarkContent(int slot);
int TouchHud_MapPressed(void);
int TouchHud_NaviUtilityIcon(void);
int TouchHud_NaviPressed(void);
uint32_t TouchHud_Buttons(void);
void TouchHud_Stick(int8_t* x, int8_t* y);
int TouchHud_SetRightStick(int x, int y);
uint32_t TouchHud_RightStick(int8_t* x, int8_t* y);
// Platform-neutral interface used by Android JNI and the native Apple overlay.
// Semantic touch-button masks (not N64 buttons): TouchHud_SetButton translates
// them to the real action. 0x10000 toggles the minimap, 0x20000 talks to Navi
// (the pendingNavi latch alone, deliberately no C-up carrier: a plain C-up
// press becomes first-person look whenever Navi is not calling). The ReDemake
// bottom bar adds: first-person look (plain C-up / D-pad up, no Navi latch),
// open the pause menu on the Map page, and open pause + Quest Journal.
#define TOUCH_MASK_TOGGLE_MINIMAP 0x10000u
#define TOUCH_MASK_NAVI 0x20000u
#define TOUCH_MASK_FIRST_PERSON 0x40000u
#define TOUCH_MASK_OPEN_JOURNAL 0x80000u
#define TOUCH_MASK_OPEN_MAP 0x100000u
int TouchHud_GetState(void);
int TouchHud_GetBindings(int style, int32_t* bindings, int count);
void TouchHud_SetButton(uint32_t mask, int down);
void TouchHud_SetStick(int x, int y);
void TouchHud_Reset(void);
void TouchHud_SetLayout(const float* values, int count, int visible, int useNaviIcon);
// Native touch menus: direct taps in the tabbed pause menu / save prompt / Quest Journal.
// Pointer coordinates are normalized to 0..1 across the screen; phase is 0=down, 1=move, 2=up, 3=cancel.
// TouchHud_GetState bits: 1<<19 pause touch active (TabbedRemake also covers the
// opening/save-prompt/closing states), 1<<20 Quest Journal open, 1<<21 save
// prompt, 1<<22 TabbedRemake pause (suppress Back/OK pills only, keep touch routing).
#define TOUCH_MENU_ACTION_BACK 1
#define TOUCH_MENU_ACTION_OK 2
int TouchMenu_Enabled(void);
int TouchMenu_PauseActive(void); // native touch pause is on screen (tabbed, state 6): hide gameplay HUD
void TouchMenu_Pointer(float x, float y, int phase, int pointerId);
int TouchMenu_PollPointer(float* x, float* y, int* phase, int* pointerId);
void TouchMenu_ClearPointers(void);
void TouchMenu_QueueAction(int action);
int TouchMenu_PollAction(void);
int TouchMenu_BackPressed(void);
// Explicit file-select presence, published by FileChoose_Main every frame and
// cleared on destroy. GAMEMODE_FILE_SELECT is never set on the normal boot
// path (title -> file select), so it must not gate touch chrome or the input
// router. Active = the whole file-select gamestate (router UI context);
// Interactive = a state that accepts taps / Back-OK chrome right now.
void FileSelect_SetActive(int active, int interactive);
int FileSelect_IsActive(void);
int FileSelect_IsInteractive(void);
// L3 Songs capsule + song menu touch bridge. The capsule is drawn by the
// native overlay, but on Android the Java touch view sits above the SDL
// surface and owns every finger, so ImGui mouse clicks never arrive there.
// Native publishes the capsule hit rect (normalized 0..1) and whether the
// song menu is open; Java forwards taps inside the rect (and every tap
// while the menu is open) through TouchMenu_Pointer for the menu to drain.
void TouchHud_SetSongsTouchRect(float x, float y, float w, float h, int visible, int menuOpen);
int TouchHud_SongsTouchRect(float* out); // out[6]: visible, x, y, w, h, menuOpen
#ifdef __cplusplus
}
#endif
