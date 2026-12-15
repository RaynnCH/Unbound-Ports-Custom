#pragma once
#include <stdint.h>
#include <libultraship/libultra/controller.h>
#ifdef __cplusplus
extern "C" {
#endif
struct PlayState;
int DualScreen_HudTarget(void);
int DualScreen_MirrorHud(void);
int DualScreen_UsingBottom(void);
void DualScreen_DrawMap(struct PlayState* play);
int DualScreen_ShowMap(void);
int DualScreen_IsAssigning(void);
void DualScreen_FilterPad(OSContPad* pad);
void DualScreen_BeginHud(struct PlayState* play);
void DualScreen_Top(struct PlayState* play);
void DualScreen_Bottom(struct PlayState* play);
void DualScreen_EndHud(struct PlayState* play);
void DualScreen_PublishFrame(void);
#ifdef __cplusplus
}
void DrawDualScreenOptions();
#endif
