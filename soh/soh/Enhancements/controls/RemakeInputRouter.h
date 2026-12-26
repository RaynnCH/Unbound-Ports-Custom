#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// UI/gameplay button router for the ReDemake layout (touch style 4 or the
// Remake gamepad preset): A = OK, B = Back in menus/dialogs, X = attack in
// gameplay only. The physical B button rides the BTN_L carrier and the
// physical X button rides BTN_B; in a UI context BTN_L is presented as
// BTN_B (Back) and the BTN_B carrier is suppressed. Gameplay is untouched.
uint32_t RemakeInputRouter_Route(uint32_t buttons);
// 1 when the layout gate is on (touch style 4, or preset marker + live
// X->BTN_B / B->BTN_L / A->BTN_A bindings), regardless of UI context.
int RemakeInputRouter_Active(void);
// Carrier mask whose binding label is the physical B button for Back
// prompts: BTN_L while the router is active, BTN_B otherwise.
int RemakeInputRouter_BackMask(void);
#ifdef __cplusplus
}
#endif
