#ifndef Z_KALEIDO_SCOPE_H
#define Z_KALEIDO_SCOPE_H
#include "soh/ModApi/Layout/ModLayout.h"

#include <libultraship/libultra.h>
#include "global.h"
#include "soh/Enhancements/game-interactor/GameInteractor_Hooks.h"

extern u8 gAmmoItems[];
extern s16 D_8082AAEC[];
extern s16 D_8082AB2C[];
extern u8 gEquipAgeReqs[][4];
extern u8 gSlotAgeReqs[];
extern u8 gItemAgeReqs[];
extern u8 gAreaGsFlags[];

#define MAP_48x85_TEX_WIDTH 48
#define MAP_48x85_TEX_HEIGHT 85
#define MAP_48x85_TEX_SIZE ((MAP_48x85_TEX_WIDTH * MAP_48x85_TEX_HEIGHT) / 2) // 48x85 CI4 texture

#define AGE_REQ_ADULT LINK_AGE_ADULT
#define AGE_REQ_CHILD LINK_AGE_CHILD
#define AGE_REQ_NONE 9

#define CHECK_AGE_REQ_EQUIP(i, j)                                           \
    GameInteractor_Should(VB_PLAYER_MEETS_AGE_REQ,                          \
                          (gEquipAgeReqs[i][j] == AGE_REQ_NONE) ||          \
                              (gEquipAgeReqs[i][j] == ((void)0, gSaveContext.linkAge)), \
                          gEquipAgeReqs[i][j])

#define CHECK_AGE_REQ_SLOT(slotIndex)                                       \
    GameInteractor_Should(VB_SLOT_MEETS_AGE_REQ,                            \
                          (gSlotAgeReqs[slotIndex] == AGE_REQ_NONE) ||      \
                              (gSlotAgeReqs[slotIndex] == ((void)0, gSaveContext.linkAge)), \
                          slotIndex)

#define CHECK_AGE_REQ_ITEM(itemIndex)                                       \
    GameInteractor_Should(VB_ITEM_MEETS_AGE_REQ,                            \
                          (gItemAgeReqs[itemIndex] == AGE_REQ_NONE) ||      \
                              (gItemAgeReqs[itemIndex] == gSaveContext.linkAge), \
                          itemIndex)

void KaleidoScope_DrawQuestStatus(PlayState* play, GraphicsContext* gfxCtx);
s32 KaleidoScope_UpdateQuestStatusPoint(PauseContext* pauseCtx, s32 point);
void KaleidoScope_DrawDebugEditor(PlayState* play);
void KaleidoScope_DrawPlayerWork(PlayState* play);
void KaleidoScope_DrawEquipment(PlayState* play);
bool KaleidoScope_EquipSlotOwned(s16 slot);
bool KaleidoScope_EquipSlotEquipped(s16 slot);
u16 KaleidoScope_EquipCursorItemForSlot(PlayState* play, s16 slot);
bool KaleidoScope_EquipCommitSlot(PlayState* play, s16 slot);
void KaleidoScope_EquipTimerTick(PlayState* play);
s16 KaleidoScope_EquipAssignableSlot(u16 item);
void KaleidoScope_SetEquipPreview(s16 type, s16 value);
void KaleidoScope_ClearEquipPreview(void);
void KaleidoScope_DrawLinkOvalScreen(PlayState* play, s32 cx, s32 cy, s32 hw, s32 hh);
void KaleidoScope_SetCursorVtx(PauseContext* pauseCtx, u16 index, Vtx* vtx);
void KaleidoScope_DrawItemSelect(PlayState* play);
void KaleidoScope_SetupItemEquip(PlayState* play, u16 item, u16 slot, s16 animX, s16 animY);
void KaleidoScope_DrawAmmoCountAt(PauseContext* pauseCtx, GraphicsContext* gfxCtx, s16 item, Vtx* digitVtx);
void KaleidoScope_DrawAmmoDigits(GraphicsContext* gfxCtx, s16 ammo, Vtx* digitVtx);
s8 ItemInSlotUsesAmmo(s16 slot);
void KaleidoScope_SetupItemEquipToTarget(PlayState* play, s32 target, u16 item, u16 slot, s16 animX, s16 animY);
void KaleidoScope_UpdateItemEquip(PlayState* play);
void KaleidoScope_DrawDungeonMap(PlayState* play, GraphicsContext* gfxCtx);
void KaleidoScope_DrawWorldMap(PlayState* play, GraphicsContext* gfxCtx);
void KaleidoScope_UpdatePrompt(PlayState* play);
Gfx* KaleidoScope_QuadTextureIA4(Gfx* gfx, void* texture, s16 width, s16 height, u16 point);
Gfx* KaleidoScope_QuadTextureIA8(Gfx* gfx, void* texture, s16 width, s16 height, u16 point);
void KaleidoScope_MoveCursorToSpecialPos(PlayState* play, u16 specialPos);
void KaleidoScope_DrawQuadTextureRGBA32(GraphicsContext* gfxCtx, void* texture, u16 width, u16 height, u16 point);
void KaleidoScope_ProcessPlayerPreRender();
void KaleidoScope_SetupPlayerPreRender(PlayState* play);
void KaleidoScope_DrawCursor(PlayState* play, u16 pageIndex);
void KaleidoScope_UpdateDungeonMap(PlayState* play);

void PauseMapMark_Draw(PlayState* play);

// Native map interface (z_kaleido_map_PAL.c): current-position pin/name,
// zoom/pan, destination marker and area/floor list for Tabbed (mode 0) and
// TabbedRemake (mode 1). Transform feeds the map matrix call sites; Update owns
// gamepad C-buttons/A and stick/D-pad pan while zoomed; Pointer consumes
// tap/drag/pinch on the map UI; returns 0 for events that belong to the
// tab bar / sidebar / TabbedRemake rail handlers, 1 when consumed, 2/3 for a
// zoom-1 horizontal tab swipe (left/right).
void KaleidoScope_MapViewSetDungeon(bool dungeon);
void KaleidoScope_MapViewTransform(f32* scale, f32* transY, f32* transZ);
void KaleidoScope_MapViewUpdate(PlayState* play);
s32 KaleidoScope_MapViewPointer(PlayState* play, s32 mode, f32 x, f32 y, s32 phase, s32 pointerId);
void KaleidoScope_MapViewDrawOverlay(PlayState* play, s32 mode);
void KaleidoScope_MapViewDrawWorldPins(PlayState* play, GraphicsContext* gfxCtx);
void KaleidoScope_MapViewDrawDungeonPins(PlayState* play, GraphicsContext* gfxCtx);
bool KaleidoScope_MapViewListOpen(void);
void KaleidoScope_MapViewCloseList(void);

void KaleidoScope_UpdateCursorSize(PauseContext* pauseCtx);
bool KaleidoScope_PauseVtxUsable(const void* vtx);
bool KaleidoScope_TabbedRemakeMapTapStep(PlayState* play, s32 dirX, s32 dirY);

void KaleidoScope_ResetItemCycling();
void KaleidoScope_HandleItemCycles(PlayState* play);
void KaleidoScope_SetView(PauseContext* pauseCtx, f32 x, f32 y, f32 z);
void KaleidoScope_SwitchPage(PauseContext* pauseCtx, u8 pt);

// Shared screen-space helpers for the standalone TabbedRemake pause (z_kaleido_tabbed_remake.c).
// All of these draw colour fills, polygon shapes, the tab font or verified item
// icons only; the IA8 quest disc texture is never used by TabbedRemake.
bool KaleidoScope_TabbedRemakeEnabled(void);
bool KaleidoScope_TabbedSavePanelActive(PlayState* play);
bool KaleidoScope_SavePanelConfirm(PlayState* play, s32 index);
void KaleidoScope_TabBarFill(PlayState* play, s32 left, s32 top, s32 right, s32 bottom, u8 r, u8 g, u8 b, u8 a);
void KaleidoScope_SetupFillState(PlayState* play);
s32 KaleidoScope_FontWidthQ(const char* str, s32 len, s32 sc);
void KaleidoScope_FontDraw(PlayState* play, const char* str, s32 len, s32 xq, s32 y, s32 sc, u8 r, u8 g, u8 b, u8 a);
void KaleidoScope_FontDrawCentered(PlayState* play, const char* str, s32 cxq, s32 y, s32 sc, u8 r, u8 g, u8 b, u8 a);
s32 KaleidoScope_FontDrawWrapped(PlayState* play, const char* str, s32 cxq, s32 y, s32 lineH, s32 maxWq, s32 sc,
                                 u8 r, u8 g, u8 b, u8 a);
void KaleidoScope_DrawDiamond(PlayState* play, s32 cx, s32 cy, s32 r, u8 cr, u8 cg, u8 cb, u8 a);
void KaleidoScope_TabbedRemakeDrawBackdrop(PlayState* play, u8 alpha);
bool KaleidoScope_GetItemText(u16 item, const char** name, const char** desc, const char** magic);
bool KaleidoScope_GetItemQty(u16 item, s32* qty, s32* maxQty);
bool KaleidoScope_GetQuestSlotText(s16 slot, const char** name, const char** desc);
bool KaleidoScope_IsQuestSlotOwned(s16 slot);
void KaleidoScope_TabbedRemakeDrawMapContent(PlayState* play, f32 shiftX);
void KaleidoScope_MapSidebarOpenSavePrompt(PlayState* play);
void KaleidoScope_MapSidebarLoadSlot(PlayState* play, s32 slot);
bool KaleidoScope_MapSidebarSlotUsable(s32 slot);

// Standalone TabbedRemake pause (z_kaleido_tabbed_remake.c)
void KaleidoScope_TabbedRemakeDraw(PlayState* play);
void KaleidoScope_TabbedRemakeUpdateInput(PlayState* play);
void KaleidoScope_TabbedRemakeTouchUpdate(PlayState* play);
bool KaleidoScope_TabbedRemakeBlocksPageToggle(void);
bool KaleidoScope_TabbedRemakeMapInputActive(void);
void KaleidoScope_TabbedRemakeCycleTab(PlayState* play, s32 dir);

typedef struct {
    void* icon;
    bool ageAllowed;
} KaleidoCycleIcon;

void KaleidoScope_DrawCycleIcons(PlayState* play, u8 slot, KaleidoCycleIcon left, KaleidoCycleIcon right);
void KaleidoScope_DrawCycleIconsAt(PlayState* play, u8 slot, KaleidoCycleIcon left, KaleidoCycleIcon right,
                                  s16 centerX, s16 centerY, bool isCycling, bool hovered);

#endif
