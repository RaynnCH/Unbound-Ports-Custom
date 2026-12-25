#pragma once

// C-linked functions: also called by z_parameter.c (uses int instead of s32 on purpose).
extern "C" {
// Is the remake controls system on (CVar)?
int RemakeControls_IsEnabled(void);
// Should D-Pad equip items? (modern mode on OR the "D-Pad equips items" option on)
int RemakeControls_DpadEquipsActive(void);
// 1 = the original HUD should not draw the C buttons (the focused item moves to the corner of the screen)
int RemakeControls_HideOriginalCButtons(void);
// HUD Remake mode (context prompt): clean-room behaviour, no third-party code.
int HudRemake_IsEnabled(void);
int HudRemake_HideAB(void);
int HudRemake_ZrTag(void);
int HudRemake_MinimapAlways(void);
// Map Remake (OoT remake map package): master + per-feature toggles, all
// default on under HUD Remake / ReDemake style; off anywhere = vanilla map.
int MapRemake_IsEnabled(void);
int MapRemake_MinimapOn(void);
int MapRemake_LocationNameOn(void);
int MapRemake_PauseIconsOn(void);
int MapRemake_UnexploredDarkOn(void);
int MapRemake_NaviMarkerOn(void);
// Minimap draw alpha (0-255) scaled by the Map Remake opacity setting.
int MapRemake_MinimapAlpha(int baseAlpha);
// 1 when the player toggled the minimap off (R_MINIMAP_DISABLED): no frame.
int MapRemake_MinimapDisabled(void);
// Story objective as a worldMapArea index for the Navi marker, -1 = none
// (randomizer saves never get a story marker).
int MapRemake_NaviTargetArea(void);
// 1 when the A context prompt should show for this DoAction value (interaction only, not Attack).
int HudRemake_ShowContextPrompt(int action);
// Called by Interface_Draw every frame: is the HUD hiding the C buttons right now (Quest/Map tab)?
void RemakeControls_SetCornerHidden(int hidden);
// Called by Interface_Draw every frame (modern mode): position of the D-Pad up slot, in HUD units
// (N64 320x240, already with the D-Pad position chosen in Cosmetics), the D-Pad alpha (0-255) and whether Navi is
// calling (interfaceCtx->naviCalling). The Navi icon is drawn in RemakeControlsOverlay.cpp.
void RemakeControls_SetNaviIcon(int x, int y, int alpha, int lit);

// HUD button style: 0 = original (N64), 1 = Xbox, 2 = PlayStation, 3 = Switch, 4 = ReDemake light keys.
// The preset only picks the glyph family; the glyph itself follows the physical binding.
int RemakeHud_Style(void);
// 1 when button icons draw: chosen style, or Original with Auto on.
int RemakeHud_IconsActive(void);
// Binding label through the one resolver (copy at once; shared buffer).
const char* RemakeHud_BindingLabel(int mask, const char* fallback);
// Short Auto HUD conflict summary for pause; returns the conflict count.
int RemakeHud_BindingConflictSummary(char* buf, int bufSize);
// Quick item sort shared with pause: 1 = by type, toggle returns new state.
int RemakeControls_SortByType(void);
int RemakeControls_ToggleSortByType(void);
// Ocarina note label (0 D4 .. 4 D5) for the active preset.
const char* RemakeHud_NoteLabel(int note, const char* fallback);
int RemakeHud_Icon(int kind, int x, int y, int size, int alpha);
void RemakeHud_BeginFrame(void);
int RemakeHud_Text(const char* text, int x, int y, int height, int alpha, int r, int g, int b);
// Colour of the circle behind the attack (which = 0, the game's B button) or the action (which = 1, A button) button
// in the chosen style. Returns 1 and fills rgb[3] when the style wants to override the colour.
int RemakeHud_ButtonColor(int which, unsigned char* rgb);
// Called by the HUD every frame: where the B (attack) and A (action) circles are, in HUD units (N64 320x240):
// centre x / y, radius and alpha (0-255). The overlay draws the controller button symbol on them.
void RemakeHud_SetB(int cx, int cy, int radius, int alpha);
void RemakeHud_SetA(int cx, int cy, int radius, int alpha);
void RemakeHud_SetStart(int cx, int cy, int radius, int alpha);
void RemakeHud_SetC(int slot, int cx, int cy, int radius, int alpha);
}
bool RemakeControls_IsCornerHidden();

// Carousel item state (RemakeControls.cpp)
bool RemakeControls_IsCarouselOpen();
// Touch quick-select ring: item count / selected index (ring order = carousel order), and picking an index.
// RemakeControls_TouchSelect is applied on the next carousel update while it is open.
void RemakeControls_GetRingInfo(int* count, int* sel);
void RemakeControls_TouchSelect(int index);
void RemakeControls_TouchUseFocused();
// Is the touch ring (Android ReDemake touch style) replacing the item strip?
bool RemakeControls_TouchRingActive();
// Quick-select size slider (drawn on the HUD while the quick select is open, touch style only):
// the Android overlay sends the chosen size in percent (70..180) while the slider is dragged
// (commit=false, applied live) and once more on release (commit=true, persisted to the CVar).
void RemakeControls_TouchSetSizePercent(int percent, bool commit);
// Current size in percent: the pending slider value if one is waiting, else the persisted CVar.
int RemakeControls_QuickSelectSizePercent();
// Overlay side: takes a pending slider value (false when none). The overlay applies it to the
// CVar and saves the console variables when commit is true.
bool RemakeControls_TouchSizePoll(int* percent, bool* commit);
// Is the ReDemake touch style on (quick select is touch-operated, ring or slide)?
bool RemakeControls_TouchQuickActive();
// Does the item in this inventory slot apply to Link's current age?
bool RemakeControls_IsSlotUsable(int slot);
// Inventory slots shown in the carousel, already in the current order (default = slot order, or "by type").
// Fills outSlots (up to maxSlots) and returns how many there are. L/R and the on-screen strip use this same list.
int RemakeControls_GetCarouselSlots(int* outSlots, int maxSlots);
// Is "by type" sorting on? (toggled with Y while the carousel is open)
bool RemakeControls_IsSortByType();

// Carousel item strip (RemakeControlsOverlay.cpp).
// Call once per frame, from inside Draw() of a host window WITHOUT a frame (no ImGui::Begin).
// Draws directly on a screen layer: there is no window, title or X for the player to close it.
// Also draws the focused item in the top-right corner (replaces the C buttons on the HUD).
void RemakeControlsOverlay_Draw();
void RemakeControlsOverlay_SetMenuOpen(bool open);
bool RemakeControlsOverlay_IsMenuOpen();
