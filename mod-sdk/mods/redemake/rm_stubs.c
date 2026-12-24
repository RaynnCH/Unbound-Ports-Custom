/* Shipwright-Android services the pause code asks for that Unbound does not
 * have (RemakeControls, TouchHud menu, MapRemake, QuestLog): neutral answers,
 * so the pause behaves like the original with those features off. */
#include "rm_compat933.h"
#include "rm_item_assign.h"
#include "variables.h"
#include "macros.h"
#include <libultraship/bridge/consolevariablebridge.h>

int TouchMenu_Enabled(void) { return 0; }
int TouchMenu_PauseActive(void) { return 0; }
void TouchMenu_ClearPointers(void) {}
int MapRemake_NaviMarkerOn(void) { return CVarGetInteger("gMods.ReDemake.MapNaviMarker", 1) != 0; }
int MapRemake_NaviTargetArea(void) { return -1; }
int MapRemake_PauseIconsOn(void) { return CVarGetInteger("gMods.ReDemake.MapPauseIcons", 1) != 0; }
int MapRemake_UnexploredDarkOn(void) { return CVarGetInteger("gMods.ReDemake.MapUnexploredDark", 1) != 0; }
bool RedemakeJournal_OpenFromUtility(void);
bool RedemakeJournal_IsEnabled(void);
bool RedemakeJournal_IsOpen(void);
int QuestLog_IsOpen(void) { return RedemakeJournal_IsOpen() ? 1 : 0; }
int RemakeControls_IsEnabled(void) { return CVarGetInteger("gMods.ReDemake.QuickSelect", 1) != 0; }
int RemakeControls_DpadEquipsActive(void) { return CVarGetInteger("gEnhancements.DpadEquips", 0) != 0; }
void RemakeControls_ToggleSortByType(void) {
    CVarSetInteger("gMods.ReDemake.QuickSelectSortByType",
                   CVarGetInteger("gMods.ReDemake.QuickSelectSortByType", 0) == 0 ? 1 : 0);
}
const char* RemakeHud_BindingLabel(int mask, const char* fallback) {
    (void)mask;
    return fallback;
}

/* Vanilla assignment model: C-Left/Down/Right, plus D-pad with DpadEquips. */
static int Dpad(void) {
    return CVarGetInteger("gEnhancements.DpadEquips", 0) != 0;
}
int ItemAssign_TargetCount(void) { return Dpad() ? 7 : 3; }
int ItemAssign_TargetAt(int index) { return index; }
int ItemAssign_IsTargetActive(int target) { return target >= 0 && target < ItemAssign_TargetCount(); }
int ItemAssign_IsFocusTarget(int target) { (void)target; return 0; }
int ItemAssign_IsPinnedTarget(int target) { (void)target; return 0; }
const char* ItemAssign_TargetLabel(int target) {
    static const char* const kLabel[7] = { "C-Left", "C-Down", "C-Right", "D-Up", "D-Down", "D-Left", "D-Right" };
    return (target >= 0 && target < 7) ? kLabel[target] : "?";
}
int ItemAssign_TargetForPress(unsigned int press, int dpadAssignAllowed) {
    static const u16 kMask[7] = { BTN_CLEFT, BTN_CDOWN, BTN_CRIGHT, BTN_DUP, BTN_DDOWN, BTN_DLEFT, BTN_DRIGHT };
    for (int i = 0; i < 7; i++) {
        if ((press & kMask[i]) && (i < 3 || (dpadAssignAllowed && Dpad()))) {
            return i;
        }
    }
    return -1;
}
int ItemAssign_Validate(int slot, int item) {
    return slot >= 0 && item != ITEM_NONE && item != ITEM_SOLD_OUT;
}
void ItemAssign_NormalizeVariant(int* item, int* slot) { (void)item; (void)slot; }
int ItemAssign_IsAssigned(int target, int slot, int item) {
    if (target < 0 || target >= 7) {
        return 0;
    }
    return gSaveContext.equips.cButtonSlots[target] == slot && gSaveContext.equips.buttonItems[target + 1] == item;
}
int ItemAssign_Assign(PlayState* play, int target, int item, int slot) {
    RM_HostEquip(play, target, (u16)item, (u16)slot);
    return 1;
}
void ItemAssign_Clear(PlayState* play, int target) { (void)play; (void)target; }
int ItemAssign_EnsureFocus(PlayState* play) { (void)play; return 0; }
void QuestLog_OpenFromPause(void) { RedemakeJournal_OpenFromUtility(); }
void RM_ToggleSettings(void);
void SohGui_ToggleMenuFromPause(void) { RM_ToggleSettings(); }
int RemakeControls_SortByType(void) { return CVarGetInteger("gMods.ReDemake.QuickSelectSortByType", 0) != 0; }
int RemakeHud_BindingConflictSummary(char* buf, int bufSize) {
    if (buf != NULL && bufSize > 0) {
        buf[0] = '\0';
    }
    return 0;
}
int RemakeHud_Icon(int kind, int x, int y, int size, int alpha) {
    (void)kind; (void)x; (void)y; (void)size; (void)alpha;
    return 0;
}
int RemakeHud_IconsActive(void) { return 0; }
