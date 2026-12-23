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
int TouchHud_GetState(void);
int TouchHud_GetBindings(int style, int32_t* bindings, int count);
void TouchHud_SetButton(uint32_t mask, int down);
void TouchHud_SetStick(int x, int y);
void TouchHud_Reset(void);
void TouchHud_SetLayout(const float* values, int count, int visible, int useNaviIcon);
// Contextual Back / overlay pointer dispatch (ModApi/Overlay/ModOverlay.h);
// returns 1 when a mod overlay consumed the event.
int TouchMenu_BackPressed(void);
int TouchMenu_OverlayPointer(float x, float y, int phase, int pointerId);
// Generic mod touch styles (ModApi/Touch/ModTouch.h): the overlay queues a
// custom action by key; callbacks dispatch on the game thread.
void TouchHud_SetCustomAction(const char* key, int down);
// Style the saved setting resolves to now (registered key wins over the
// numeric id; a disabled mod style falls back to its base style).
int TouchHud_ResolvedStyle(void);
int TouchHud_StyleGeneration(void);
int TouchHud_StyleBase(int style);
#ifdef __cplusplus
}
#endif
