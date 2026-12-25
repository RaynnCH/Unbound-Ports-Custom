#ifndef ITEM_ASSIGN_H
#define ITEM_ASSIGN_H

// Single item-assignment model shared by the pause menu (Tabbed chips, gamepad,
// TabbedRemake), the RemakeControls carousel and equipment assign-to-button.
//
// A "target" is a logical assignment slot, identified by its index into
// gSaveContext.equips.cButtonSlots[7] / buttonItems[target + 1]:
//   0 = C-Left, 1 = C-Down, 2 = C-Right,
//   3 = D-Up,   4 = D-Down, 5 = D-Left, 6 = D-Right.
//
// Which targets exist depends on the control scheme:
//   RemakeControls on : target 0 is the carousel FOCUS (used with RT/R2/ZR),
//                       targets 4/5/6 are PINNED to D-Down/D-Left/D-Right.
//                       Targets 1/2/3 are dead legacy slots: hidden, never
//                       written, but their saved contents are left untouched.
//   RemakeControls off, Controller HUD style (Project Restoration /
//                     Wind Waker HD) : C x3 + the style's assignable D-pad
//                     directions (Restoration D-Up/D-Down, Wind Waker
//                     D-Down/D-Left). The ocarina/Navi directions are not
//                     targets; their saved items return with the Original HUD.
//   RemakeControls off, DpadEquips on : C x3 + D x4 (targets 0..6).
//   Vanilla           : C x3 (targets 0..2).
// RemakeControls takes precedence over a Controller HUD style here, so
// Modern Item Switching keeps its focus + pinned D-pad targets unchanged.
//
// Invariants enforced by ItemAssign_Assign:
//   - One item lives on one target: assigning an item that is already on
//     another active target swaps the two targets automatically. The one
//     exception is pinned <-> focus: that pair may hold the same item, so
//     quick-switch/manual focus assignment never changes a pinned item's
//     identity (and pinning the focused item never empties the focus).
//     The carousel also excludes pinned items entirely.
//   - The focused item is never empty while a valid item exists: if a swap
//     or clear would empty it, ItemAssign_EnsureFocus immediately focuses
//     another valid item (preferring one that is not pinned) and logs it.
//   - Age requirement, sold-out and magic-arrow variant normalisation are
//     validated here, not at the call sites.

#ifdef __cplusplus
extern "C" {
#endif

struct PlayState;

// Number of assignment targets in the current scheme, and the target index of
// the i-th chip/button (in display order).
int ItemAssign_TargetCount(void);
int ItemAssign_TargetAt(int index);

// True when the target is part of the current scheme.
int ItemAssign_IsTargetActive(int target);
// RemakeControls focus target (0) / pinned targets (4, 5, 6).
int ItemAssign_IsFocusTarget(int target);
int ItemAssign_IsPinnedTarget(int target);

// Short label for a target in the current scheme and button-name family
// (RT/R2/ZR for the focus, D-Down..., C-Left...). Never NULL.
const char* ItemAssign_TargetLabel(int target);

// Maps a pause-menu button press to a target, or -1 when the press does not
// assign in the current scheme. dpadAssignAllowed is the caller's D-Pad gate
// (DPadOnPause navigation vs. equip). In RemakeControls the carrier buttons
// C-Left/C-Down/C-Right (carousel/jump) never assign; C-Up (RT) assigns focus.
int ItemAssign_TargetForPress(unsigned int pressButton, int dpadAssignAllowed);

// Validates an inventory slot/item pair for assignment (age, sold out, empty).
// slot may be >= 24 for assignable equipment (tunic/boots/shield slots); those
// skip the inventory age table and are validated by the equipment path.
int ItemAssign_Validate(int slot, int item);

// Normalises magic-arrow variants: ITEM_ARROW_* becomes ITEM_BOW_ARROW_* on
// SLOT_BOW unless SeparateArrows is on. Writes through the pointers.
void ItemAssign_NormalizeVariant(int* item, int* slot);

// True when the slot/item is currently assigned to the target.
int ItemAssign_IsAssigned(int target, int slot, int item);

// Commits an assignment immediately (icons reloaded, invariants applied,
// BombArrows commit hook honoured). Returns 1 on success, 0 when validation
// rejects the assignment (nothing is written then).
int ItemAssign_Assign(struct PlayState* play, int target, int item, int slot);

// Clears a target. Clearing the focus re-focuses another valid item at once
// (the focused item is never empty while one exists).
void ItemAssign_Clear(struct PlayState* play, int target);

// Guarantees a valid focused item in RemakeControls: keeps the current focus
// when valid, otherwise focuses the first valid inventory item (preferring
// one that is not pinned) and logs the automatic change. Returns 1 when a
// focused item exists afterwards.
int ItemAssign_EnsureFocus(struct PlayState* play);

#ifdef __cplusplus
}
#endif

#endif // ITEM_ASSIGN_H
