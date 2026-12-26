#include <libultraship/bridge/consolevariablebridge.h>

#include "soh/cvar_prefixes.h"
#include "ItemAssign.h"
#include "TouchHudBindings.h"
#include "ControllerHud.h"

extern "C" {
#include "z64.h"
#include "macros.h"
#include "variables.h"
#include "functions.h"

// Defined in RemakeControls.cpp / RemakeControlsOverlay.cpp (C linkage)
int RemakeControls_IsEnabled(void);
int RemakeControls_DpadEquipsActive(void);
int RemakeHud_ButtonFamily(void);
const char* RemakeHud_BindingLabel(int mask, const char* fallback);

// Defined in BombArrows.cpp (C linkage)
unsigned char BombArrows_HandleEquipCommit(PlayState* play, unsigned short targetButtonIndex, unsigned short* item,
                                           unsigned short* slot);

// Defined in z_parameter.c
void Interface_LoadItemIcon1(PlayState* play, unsigned short button);
void Interface_LoadItemIcon2(PlayState* play, unsigned short button);
}

#ifndef AGE_REQ_NONE
#define AGE_REQ_NONE 9
#endif

namespace {

// Display order of the targets per scheme.
const int kRemakeTargets[] = { 0, 4, 5, 6 };          // focus, D-Down, D-Left, D-Right
const int kDpadEquipsTargets[] = { 0, 1, 2, 3, 4, 5, 6 };
const int kVanillaTargets[] = { 0, 1, 2 };

bool RemakeOn() {
    return RemakeControls_IsEnabled() != 0;
}

const int* SchemeTargets(int* count) {
    if (RemakeOn()) {
        *count = (int)ARRAY_COUNT(kRemakeTargets);
        return kRemakeTargets;
    }
    if (ControllerHud_ThemedStyle() != 0) {
        // C x3 plus only the selected style's assignable D-pad directions.
        static int themedTargets[7];
        const unsigned int assignable = ControllerHud_AssignableDpadButtons();
        int n = 0;
        themedTargets[n++] = 0;
        themedTargets[n++] = 1;
        themedTargets[n++] = 2;
        if (assignable & BTN_DUP) {
            themedTargets[n++] = 3;
        }
        if (assignable & BTN_DDOWN) {
            themedTargets[n++] = 4;
        }
        if (assignable & BTN_DLEFT) {
            themedTargets[n++] = 5;
        }
        if (assignable & BTN_DRIGHT) {
            themedTargets[n++] = 6;
        }
        *count = n;
        return themedTargets;
    }
    if (RemakeControls_DpadEquipsActive() != 0) {
        *count = (int)ARRAY_COUNT(kDpadEquipsTargets);
        return kDpadEquipsTargets;
    }
    *count = (int)ARRAY_COUNT(kVanillaTargets);
    return kVanillaTargets;
}

void ClearTarget(PlayState* play, int target) {
    gSaveContext.equips.buttonItems[target + 1] = ITEM_NONE;
    gSaveContext.equips.cButtonSlots[target] = SLOT_NONE;
    if (play != nullptr) {
        Interface_LoadItemIcon2(play, (unsigned short)(target + 1));
    }
}

} // namespace

extern "C" int ItemAssign_TargetCount(void) {
    int count = 0;
    SchemeTargets(&count);
    return count;
}

extern "C" int ItemAssign_TargetAt(int index) {
    int count = 0;
    const int* targets = SchemeTargets(&count);
    if (index < 0 || index >= count) {
        return -1;
    }
    return targets[index];
}

extern "C" int ItemAssign_IsTargetActive(int target) {
    int count = 0;
    const int* targets = SchemeTargets(&count);
    for (int i = 0; i < count; i++) {
        if (targets[i] == target) {
            return 1;
        }
    }
    return 0;
}

extern "C" int ItemAssign_IsFocusTarget(int target) {
    return (RemakeOn() && target == 0) ? 1 : 0;
}

extern "C" int ItemAssign_IsPinnedTarget(int target) {
    return (RemakeOn() && target >= 4 && target <= 6) ? 1 : 0;
}

namespace {

// Physical touch-button names per style, indexed like TouchHud::Keys. Used so
// chip labels follow the active binding instead of a static name.
const char* TouchButtonName(int style, int index) {
    static const char* names[5][TouchHud::BindingCount] = {
        { "A", "B", "C-Left", "C-Down", "C-Right", "C-Up", "Z", "L", "R", "D-Up", "D-Down", "D-Left", "D-Right",
          "Start", "Fairy", "Map" },
        { "A", "B", "C-Left", "C-Down", "C-Right", "C-Up", "Z", "L", "R", "D-Up", "D-Down", "D-Left", "D-Right",
          "Start", "Fairy", "Map" },
        { "A", "B", "Y", "Z", "X", "C-Up", "L", "Extra", "R", "D-Up", "D-Down", "D-Left", "D-Right", "Start",
          "Fairy", "Map" },
        { "A", "B", "X", "Y", "ZR", "C-Up", "ZL", "L", "R", "D-Up", "D-Down", "D-Left", "D-Right", "Start", "Fairy",
          "Map" },
        { "A", "X", "LB", "Y", "D-Right", "C-Up", "LT", "B", "RB", "D-Up", "D-Down", "D-Left", "D-Right", "Start",
          "RT", "Map" },
    };
    if (style < 0 || style > 4 || index < 0 || index >= TouchHud::BindingCount) {
        return nullptr;
    }
    return names[style][index];
}

// Name of the touch button currently bound to an action, or nullptr when touch
// controls are not in an integrated style or the action is unbound.
const char* TouchBindingLabel(int action) {
    // Auto off means static preset labels: do not follow the touch binding.
    if (CVarGetInteger(CVAR_ENHANCEMENT("HudIconsFollowBinding"), 1) == 0) {
        return nullptr;
    }
    const int style = CVarGetInteger(CVAR_SETTING("TouchControls.Style"), 0);
    if (style < 1 || style > 4) {
        return nullptr;
    }
    for (int i = 0; i < TouchHud::BindingCount; i++) {
        const int bound = CVarGetInteger(TouchHud::BindingCvar(style, i), TouchHud::DefaultAction(style, i));
        if (bound == action) {
            return TouchButtonName(style, i);
        }
    }
    return nullptr;
}

} // namespace

extern "C" const char* ItemAssign_TargetLabel(int target) {
    // Pinned D-pad targets and the focus follow the active touch binding.
    int action = -1;
    if (ItemAssign_IsFocusTarget(target)) {
        action = TouchHud::FirstPerson; // RT carrier: use focused item
    } else if (target == 4) {
        action = TouchHud::DpadDown;
    } else if (target == 5) {
        action = TouchHud::DpadLeft;
    } else if (target == 6) {
        action = TouchHud::DpadRight;
    }
    if (action >= 0) {
        if (const char* label = TouchBindingLabel(action)) {
            return label;
        }
    }
    // Gamepad/keyboard path: the chip shows the button really bound to
    // the target (focus = C-Up carrier, C slots, D-pad pins), in the
    // chosen glyph family. Auto off: static preset; unbound: "?".
    static char label[24];
    const int mask = ItemAssign_IsFocusTarget(target) ? BTN_CUP
                     : target == 0                    ? BTN_CLEFT
                     : target == 1                    ? BTN_CDOWN
                     : target == 2                    ? BTN_CRIGHT
                     : target == 3                    ? BTN_DUP
                     : target == 4                    ? BTN_DDOWN
                     : target == 5                    ? BTN_DLEFT
                     : target == 6                    ? BTN_DRIGHT
                                                      : 0;
    if (mask == 0) {
        return "";
    }
    snprintf(label, sizeof(label), "%s", RemakeHud_BindingLabel(mask, "RT"));
    return label;
}

extern "C" int ItemAssign_TargetForPress(unsigned int pressButton, int dpadAssignAllowed) {
    if (RemakeOn()) {
        // C-Up is the RT carrier and D-Pad Up is the same main item; in
        // pause both assign the focus. C-Left/C-Down/C-Right are
        // carousel/jump carriers and never assign.
        if (dpadAssignAllowed) {
            if (pressButton & BTN_DUP) {
                return 0;
            }
            if (pressButton & BTN_DDOWN) {
                return 4;
            }
            if (pressButton & BTN_DLEFT) {
                return 5;
            }
            if (pressButton & BTN_DRIGHT) {
                return 6;
            }
        }
        if (pressButton & BTN_CUP) {
            return 0;
        }
        return -1;
    }

    if (pressButton & BTN_CLEFT) {
        return 0;
    }
    if (pressButton & BTN_CDOWN) {
        return 1;
    }
    if (pressButton & BTN_CRIGHT) {
        return 2;
    }
    if (dpadAssignAllowed && ControllerHud_ThemedStyle() != 0) {
        // Only the style's assignable directions assign; the ocarina/Navi
        // directions keep navigating (or keep their saved item untouched).
        const unsigned int assignable = ControllerHud_AssignableDpadButtons();
        if ((pressButton & BTN_DUP) && (assignable & BTN_DUP)) {
            return 3;
        }
        if ((pressButton & BTN_DDOWN) && (assignable & BTN_DDOWN)) {
            return 4;
        }
        if ((pressButton & BTN_DLEFT) && (assignable & BTN_DLEFT)) {
            return 5;
        }
        if ((pressButton & BTN_DRIGHT) && (assignable & BTN_DRIGHT)) {
            return 6;
        }
        return -1;
    }
    if (dpadAssignAllowed && RemakeControls_DpadEquipsActive() != 0) {
        if (pressButton & BTN_DUP) {
            return 3;
        }
        if (pressButton & BTN_DDOWN) {
            return 4;
        }
        if (pressButton & BTN_DLEFT) {
            return 5;
        }
        if (pressButton & BTN_DRIGHT) {
            return 6;
        }
    }
    return -1;
}

extern "C" int ItemAssign_Validate(int slot, int item) {
    if (item < 0 || item == ITEM_NONE || item == ITEM_SOLD_OUT || slot < 0) {
        return 0;
    }
    if (slot < 24) {
        const int slotReq = gSlotAgeReqs[slot];
        if (slotReq != AGE_REQ_NONE && slotReq != gSaveContext.linkAge) {
            return 0;
        }
        if (item < 0x80) {
            const int itemReq = gItemAgeReqs[item];
            if (itemReq != AGE_REQ_NONE && itemReq != gSaveContext.linkAge) {
                return 0;
            }
        }
        // The slot must not be empty (magic-arrow variants equip from the bow slot).
        if (gSaveContext.inventory.items[slot] == ITEM_NONE && item != ITEM_BOW_ARROW_FIRE &&
            item != ITEM_BOW_ARROW_ICE && item != ITEM_BOW_ARROW_LIGHT) {
            return 0;
        }
    }
    return 1;
}

extern "C" void ItemAssign_NormalizeVariant(int* item, int* slot) {
    if (item == nullptr || slot == nullptr) {
        return;
    }
    int variant = -1;
    if (*item == ITEM_ARROW_FIRE) {
        variant = ITEM_BOW_ARROW_FIRE;
    } else if (*item == ITEM_ARROW_ICE) {
        variant = ITEM_BOW_ARROW_ICE;
    } else if (*item == ITEM_ARROW_LIGHT) {
        variant = ITEM_BOW_ARROW_LIGHT;
    }
    if (variant >= 0) {
        *item = variant;
        if (CVarGetInteger(CVAR_ENHANCEMENT("SeparateArrows"), 0) == 0) {
            *slot = SLOT_BOW;
        }
    }
}

extern "C" int ItemAssign_IsAssigned(int target, int slot, int item) {
    if (target < 0 || target >= 7) {
        return 0;
    }
    int normItem = item;
    int normSlot = slot;
    ItemAssign_NormalizeVariant(&normItem, &normSlot);
    return (gSaveContext.equips.cButtonSlots[target] == normSlot &&
            gSaveContext.equips.buttonItems[target + 1] == normItem)
               ? 1
               : 0;
}

extern "C" int ItemAssign_Assign(PlayState* play, int target, int item, int slot) {
    if (play == nullptr || target < 0 || target >= 7 || !ItemAssign_IsTargetActive(target)) {
        return 0;
    }
    if (!ItemAssign_Validate(slot, item)) {
        return 0;
    }

    int normItem = item;
    int normSlot = slot;
    ItemAssign_NormalizeVariant(&normItem, &normSlot);
    unsigned short commitItem = (unsigned short)normItem;
    unsigned short commitSlot = (unsigned short)normSlot;

    const int targetButton = target + 1;
    const bool bombArrowCommit = BombArrows_HandleEquipCommit(play, (unsigned short)targetButton, &commitItem,
                                                              &commitSlot) != 0;

    if (!bombArrowCommit) {
        // One item, one target: a duplicate on another active target swaps.
        int count = 0;
        const int* targets = SchemeTargets(&count);
        for (int i = 0; i < count; i++) {
            const int other = targets[i];
            if (other == target) {
                continue;
            }
            const bool sameSlot = gSaveContext.equips.cButtonSlots[other] == commitSlot;
            const bool bowDupe = commitItem == ITEM_BOW &&
                                 gSaveContext.equips.buttonItems[other + 1] >= ITEM_BOW_ARROW_FIRE &&
                                 gSaveContext.equips.buttonItems[other + 1] <= ITEM_BOW_ARROW_LIGHT &&
                                 CVarGetInteger(CVAR_ENHANCEMENT("SeparateArrows"), 0) == 0;
            if (sameSlot || bowDupe) {
                // Pinned <-> focus is the one allowed duplicate: assigning a
                // pinned item to the focus (or the focused item to a pin)
                // must not swap the other side's identity away. The pin
                // keeps its item; only the explicit target changes.
                const bool pinnedFocusPair = (ItemAssign_IsPinnedTarget(other) && ItemAssign_IsFocusTarget(target)) ||
                                             (ItemAssign_IsFocusTarget(other) && ItemAssign_IsPinnedTarget(target));
                if (pinnedFocusPair) {
                    continue;
                }
                if (gSaveContext.equips.buttonItems[targetButton] != ITEM_NONE) {
                    gSaveContext.equips.buttonItems[other + 1] = gSaveContext.equips.buttonItems[targetButton];
                    gSaveContext.equips.cButtonSlots[other] = gSaveContext.equips.cButtonSlots[target];
                    Interface_LoadItemIcon2(play, (unsigned short)(other + 1));
                } else {
                    ClearTarget(play, other);
                }
            }
        }
    }

    gSaveContext.equips.buttonItems[targetButton] = (u8)commitItem;
    gSaveContext.equips.cButtonSlots[target] = (u8)commitSlot;
    Interface_LoadItemIcon1(play, (unsigned short)targetButton);
    // A swap may have emptied the focus; it is never left empty.
    ItemAssign_EnsureFocus(play);
    return 1;
}

extern "C" void ItemAssign_Clear(PlayState* play, int target) {
    if (target < 0 || target >= 7) {
        return;
    }
    ClearTarget(play, target);
    ItemAssign_EnsureFocus(play);
}

extern "C" int ItemAssign_EnsureFocus(PlayState* play) {
    if (!RemakeOn()) {
        return 0;
    }
    const int focusSlot = gSaveContext.equips.cButtonSlots[0];
    if (gSaveContext.equips.buttonItems[1] != ITEM_NONE &&
        ((focusSlot < 24 && ItemAssign_Validate(focusSlot, gSaveContext.inventory.items[focusSlot])) ||
         focusSlot >= 24)) {
        return 1; // current focus is valid (assignable equipment counts)
    }

    // First valid item wins, preferring one that is not pinned to the D-pad.
    int fallback = -1;
    for (int slot = 0; slot < 24; slot++) {
        if (!ItemAssign_Validate(slot, gSaveContext.inventory.items[slot])) {
            continue;
        }
        bool pinned = false;
        for (int other = 4; other <= 6; other++) {
            if (gSaveContext.equips.cButtonSlots[other] == slot) {
                pinned = true;
            }
        }
        if (!pinned) {
            fallback = slot;
            break;
        }
        if (fallback < 0) {
            fallback = slot;
        }
    }
    if (fallback < 0) {
        ClearTarget(play, 0);
        return 0; // no valid item exists; focus stays empty
    }
    gSaveContext.equips.cButtonSlots[0] = (u8)fallback;
    gSaveContext.equips.buttonItems[1] = gSaveContext.inventory.items[fallback];
    if (play != nullptr) {
        Interface_LoadItemIcon1(play, 1);
    }
    osSyncPrintf("ItemAssign: auto-focus slot %d item %d (focused item is never empty)\n", fallback,
                 gSaveContext.inventory.items[fallback]);
    return 1;
}
