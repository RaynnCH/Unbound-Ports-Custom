// Carousel item strip (remake style): darkened background, square slots in a row with the selected one
// larger and gold, arrows, item name, position bar and a "Select" hint. Drawn with the foreground draw list,
// same as OcarinaSongMenu.
#include "RemakeControls.h"
#include "soh/Enhancements/controls/TouchHud.h"
#include "soh/Enhancements/controls/RemakeInputRouter.h"
#include "soh/Enhancements/controls/TouchHudBindings.h"
#include "soh/Enhancements/MicOcarina/MicOcarina.h"

#include <ship/Context.h>
#include <ship/controller/controldeck/ControlDeck.h>
#include <fast/Fast3dGui.h>
#include <fast/Fast3dWindow.h>
#include <fast/interpreter.h>
#include <imgui.h>
#include <SDL2/SDL.h>
#include <libultraship/bridge/consolevariablebridge.h>
#include "soh/cvar_prefixes.h"
#include "soh/OTRGlobals.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <chrono>
#include <mutex>
#include <vector>
#include <memory>

extern "C" {
#include "z64.h"
#include "macros.h"
#include "variables.h"
#include "functions.h"
extern PlayState* gPlayState;
int OcarinaSongMenu_IsOpen(void);
int OcarinaSongMenu_IsPerforming(void);
void OcarinaSongMenu_Toggle(void);
}


namespace {

float sFade = 0.0f;         // 0 = invisible, 1 = fully visible
float sScroll = 0.0f;       // position (in items) the strip is showing, animated
bool sScrollValid = false;  // false = next opening starts already at the current item, without sliding
bool sLastSortByType = false; // to detect the sort change and not slide through the reshuffled strip

// Navi icon on D-Pad up (filled by RemakeControls_SetNaviIcon, called by Interface_Draw)
int sNaviX = 0;            // slot center, in HUD units (320x240)
int sNaviY = 0;
int sNaviAlpha = 0;        // alpha do D-Pad (0-255)
bool sNaviCalling = false; // the game's naviCalling
float sNaviLit = 0.0f;     // 0 = off, 1 = on (smoothly animates between the two)

std::shared_ptr<Fast::Fast3dGui> GetFastGui() {
    return std::dynamic_pointer_cast<Fast::Fast3dGui>(Ship::Context::GetRawInstance()->GetWindow()->GetGui());
}

// Registers the item icon in ImGui the first time it is used (same table as the HUD: gItemIcons).
ImTextureID GetItemTexture(int item) {
    static bool sRegistered[256] = {};
    if (item < 0 || item >= ITEM_NONE) {
        return nullptr;
    }
    auto gui = GetFastGui();
    if (gui == nullptr) {
        return nullptr;
    }
    char name[32];
    snprintf(name, sizeof(name), "RemakeItem_%d", item);
    if (!sRegistered[item]) {
        const char* path = (const char*)gItemIcons[item];
        if (path == nullptr) {
            return nullptr;
        }
        gui->LoadGuiTexture(name, path, "", ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
        sRegistered[item] = true;
    }
    return gui->GetTextureByName(name);
}

// Same rule as the original HUD (Interface_DrawAmmoCount): which items show a quantity and when it is "full".
bool GetAmmoInfo(int item, int* outAmmo, bool* outFull) {
    int i = item;
    if (i >= ITEM_BOW_ARROW_FIRE && i <= ITEM_BOW_ARROW_LIGHT) {
        i = ITEM_BOW; // magic arrows show the bow's quantity
    }
    if (!(i == ITEM_STICK || i == ITEM_NUT || i == ITEM_BOMB || i == ITEM_BOW || i == ITEM_SLINGSHOT ||
          i == ITEM_BOMBCHU || i == ITEM_BEAN)) {
        return false;
    }
    const int ammo = AMMO(i);
    *outAmmo = ammo;
    *outFull = (i == ITEM_BOW && ammo == CUR_CAPACITY(UPG_QUIVER)) ||
               (i == ITEM_BOMB && ammo == CUR_CAPACITY(UPG_BOMB_BAG)) ||
               (i == ITEM_SLINGSHOT && ammo == CUR_CAPACITY(UPG_BULLET_BAG)) ||
               (i == ITEM_STICK && ammo == CUR_CAPACITY(UPG_STICKS)) ||
               (i == ITEM_NUT && ammo == CUR_CAPACITY(UPG_NUTS)) || (i == ITEM_BOMBCHU && ammo == 50) ||
               (i == ITEM_BEAN && ammo == 15);
    return true;
}

// Item name, by the game's inventory item numbering (same values as ITEM_*).
const char* GetItemName(int item) {
    switch (item) {
        case 0x00: return "Deku Stick";
        case 0x01: return "Deku Nut";
        case 0x02: return "Bomb";
        case 0x03: return "Fairy Bow";
        case 0x04: return "Fire Arrow";
        case 0x05: return "Din's Fire";
        case 0x06: return "Fairy Slingshot";
        case 0x07: return "Fairy Ocarina";
        case 0x08: return "Ocarina of Time";
        case 0x09: return "Bombchu";
        case 0x0A: return "Hookshot";
        case 0x0B: return "Longshot";
        case 0x0C: return "Ice Arrow";
        case 0x0D: return "Farore's Wind";
        case 0x0E: return "Boomerang";
        case 0x0F: return "Lens of Truth";
        case 0x10: return "Magic Beans";
        case 0x11: return "Megaton Hammer";
        case 0x12: return "Light Arrow";
        case 0x13: return "Nayru's Love";
        case 0x14: return "Empty Bottle";
        case 0x15: return "Red Potion";
        case 0x16: return "Green Potion";
        case 0x17: return "Blue Potion";
        case 0x18: return "Fairy";
        case 0x19: return "Fish";
        case 0x1A: return "Lon Lon Milk";
        case 0x1B: return "Ruto's Letter";
        case 0x1C: return "Blue Fire";
        case 0x1D: return "Bug";
        case 0x1E: return "Big Poe";
        case 0x1F: return "Lon Lon Milk (Half)";
        case 0x20: return "Poe";
        case 0x21: return "Weird Egg";
        case 0x22: return "Cucco";
        case 0x23: return "Zelda's Letter";
        case 0x24: return "Keaton Mask";
        case 0x25: return "Skull Mask";
        case 0x26: return "Spooky Mask";
        case 0x27: return "Bunny Hood";
        case 0x28: return "Goron Mask";
        case 0x29: return "Zora Mask";
        case 0x2A: return "Gerudo Mask";
        case 0x2B: return "Mask of Truth";
        case 0x2C: return "SOLD OUT";
        case 0x2D: return "Pocket Egg";
        case 0x2E: return "Pocket Cucco";
        case 0x2F: return "Cojiro";
        case 0x30: return "Odd Mushroom";
        case 0x31: return "Odd Potion";
        case 0x32: return "Poacher's Saw";
        case 0x33: return "Broken Goron's Sword";
        case 0x34: return "Prescription";
        case 0x35: return "Eyeball Frog";
        case 0x36: return "Eye Drops";
        case 0x37: return "Claim Check";
        default: return "";
    }
}

float TextWidth(const char* text, float fs) {
    return ImGui::CalcTextSize(text).x * fs / ImGui::GetFontSize();
}

// Text centered on 'center' (horizontal and vertical), with a dark shadow.
void DrawTextCentered(ImDrawList* dl, const char* text, ImVec2 center, float fs, ImU32 col) {
    const ImVec2 p(center.x - TextWidth(text, fs) * 0.5f, center.y - fs * 0.5f);
    const int lum = (int)(col & 0xFF) + (int)((col >> 8) & 0xFF) + (int)((col >> 16) & 0xFF);
    const ImU32 shadow = lum > 380 ? IM_COL32(0, 0, 0, (col >> IM_COL32_A_SHIFT) & 0xFF)
                                   : IM_COL32(255, 255, 255, ((col >> IM_COL32_A_SHIFT) & 0xFF) * 3 / 5);
    const float off = fmaxf(1.0f, fs * 0.05f);
    dl->AddText(ImGui::GetFont(), fs, ImVec2(p.x + off, p.y + off), shadow, text);
    dl->AddText(ImGui::GetFont(), fs, p, col, text);
}

// Controller glyph theme for the HUD/UI (not touch buttons): 0 = Black,
// 1 = White. One elegant design language in both, from the reference
// screenshot the user picked: translucent fill, a thin gold border with a
// fainter inner line, a soft shadow, bright green for the active/A button
// and muted gold for secondary glyphs. Black is dark translucent; White is the
// same drawing in warm parchment with olive-gold borders and dark ink, so
// it stays readable day and night. Every glyph is drawn procedurally in
// this palette; no screenshot artwork is copied. The D-pad keeps its
// original position either way.
bool HudIconsFollowBinding() {
    return CVarGetInteger(CVAR_ENHANCEMENT("HudIconsFollowBinding"), 1) != 0;
}
// Button icons are drawn for a chosen style, and also for Original (N64)
// while Auto is on: Original then keeps its N64 discs but the glyph on
// them follows the live binding instead of silently staying vanilla.
// Original with Auto off is fully vanilla, as before.
bool IconsActive() {
    return CVarGetInteger(CVAR_ENHANCEMENT("RemakeHudStyle"), 0) != 0 || HudIconsFollowBinding();
}
bool GlyphThemeWhite() {
    return CVarGetInteger(CVAR_ENHANCEMENT("HudRemakeGlyphTheme"), 0) == 1;
}
ImU32 ThemeDisc(float alpha) {
    return GlyphThemeWhite() ? IM_COL32(246, 240, 224, (int)(228.0f * alpha))
                             : IM_COL32(10, 14, 12, (int)(208.0f * alpha));
}
ImU32 ThemeInk(float alpha) {
    return GlyphThemeWhite() ? IM_COL32(38, 40, 32, (int)(255.0f * alpha))
                             : IM_COL32(246, 244, 236, (int)(255.0f * alpha));
}
ImU32 ThemeGold(float alpha) {
    return GlyphThemeWhite() ? IM_COL32(150, 124, 64, (int)(235.0f * alpha))
                             : IM_COL32(216, 184, 110, (int)(235.0f * alpha));
}
ImU32 ThemeRing(float alpha) {
    return ThemeGold(alpha);
}
ImU32 ThemeAccent(float alpha) { // active/A green
    return GlyphThemeWhite() ? IM_COL32(24, 128, 62, (int)(255.0f * alpha))
                             : IM_COL32(64, 224, 128, (int)(255.0f * alpha));
}
ImU32 ThemePill(float alpha, int a) {
    return GlyphThemeWhite() ? IM_COL32(246, 240, 224, (int)((float)a * alpha))
                             : IM_COL32(8, 11, 10, (int)((float)a * alpha));
}
// Soft shadow + translucent fill + thin gold border + faint inner line:
// the shared frame for discs, pills, the corner item and the minimap.
void DrawElegantDisc(ImDrawList* dl, ImVec2 c, float r, float alpha, ImU32 fill, ImU32 innerRing) {
    dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.10f), r, IM_COL32(0, 0, 0, (int)(90.0f * alpha)), 28);
    dl->AddCircleFilled(c, r, fill, 28);
    dl->AddCircle(c, r * 0.84f, innerRing, 28, fmaxf(0.8f, r * 0.055f));
    dl->AddCircle(c, r, ThemeGold(alpha), 28, fmaxf(1.0f, r * 0.075f));
}
void DrawElegantPill(ImDrawList* dl, ImVec2 mn, ImVec2 mx, float radius, float alpha, int fillAlpha) {
    const float sh = fmaxf(1.5f, (mx.y - mn.y) * 0.07f);
    dl->AddRectFilled(ImVec2(mn.x, mn.y + sh), ImVec2(mx.x, mx.y + sh), IM_COL32(0, 0, 0, (int)(85.0f * alpha)),
                      radius);
    dl->AddRectFilled(mn, mx, ThemePill(alpha, fillAlpha), radius);
    const float inset = fmaxf(2.0f, (mx.y - mn.y) * 0.09f);
    dl->AddRect(ImVec2(mn.x + inset, mn.y + inset), ImVec2(mx.x - inset, mx.y - inset),
                ThemeGold(alpha * 0.22f), fmaxf(1.0f, radius - inset), 0, 1.0f);
    dl->AddRect(mn, mx, ThemeGold(alpha * 0.72f), radius, 0, fmaxf(1.0f, (mx.y - mn.y) * 0.020f));
}

// ---- Button icons: one source of truth -------------------------------------
// Settings > Controls owns exactly three choices and every HUD/UI surface
// (diamond prompt, bottom strip, ocarina discs, corner item, pause/dialog
// icons, C-slot glyphs) resolves them through here, so a change is visible
// immediately everywhere, with no restart and no second setting to fight it:
//   RemakeHudStyle  0 Original (N64) / 1 Xbox / 2 PlayStation / 3 Switch /
//                   4 ReDemake
//   RemakeHudLayout only for ReDemake: 0 light keys (Xbox letters) /
//                   1 Xbox colours / 2 PlayStation shapes / 3 Switch letters
//   HudRemakeGlyphTheme 0 Black / 1 White: the disc/pill base colour.
//   HudIconsFollowBinding (Auto, default on): on = every surface shows the
//   physical button really bound to the action (B bound to X shows X,
//   C-Left bound to R1/RB shows R1/RB in the chosen family); off = the
//   static preset glyphs (HudFace A/B pair + static glyph per mask).
// The family accent colour/shape is always drawn, so Xbox, PlayStation,
// Switch, ReDemake light keys and Original never look identical. (Before
// this revamp every style was drawn as the same theme disc with the same
// ink and the family colours were computed then thrown away, which is why
// changing the setting appeared to do nothing.)
struct GlyphLookInfo {
    int family; // 0 Xbox, 1 PlayStation, 2 Switch
    int mode;   // 0 Original N64 discs, 1 family colours, 2 ReDemake light keys
};
GlyphLookInfo ResolveGlyphLook() {
    const int style = CVarGetInteger(CVAR_ENHANCEMENT("RemakeHudStyle"), 0);
    if (style == 4) {
        const int layout = CVarGetInteger(CVAR_ENHANCEMENT("RemakeHudLayout"), 0);
        if (layout == 0) return { 0, 2 };
        return { layout == 3 ? 2 : (layout == 2 ? 1 : 0), 1 };
    }
    if (style >= 1 && style <= 3) return { style - 1, 1 };
    return { 0, 0 };
}
ImU32 GlyphAccent(int face, float alpha) {
    // Face index: 0 bottom, 1 right, 2 left, 3 top.
    static const unsigned char kRgb[3][4][3] = {
        { { 0, 200, 80 }, { 255, 60, 60 }, { 60, 140, 255 }, { 255, 200, 0 } },   // Xbox A B X Y
        { { 110, 150, 255 }, { 255, 90, 90 }, { 240, 130, 200 }, { 70, 215, 170 } }, // PS cross circle square triangle
        { { 250, 200, 0 }, { 235, 35, 50 }, { 0, 185, 95 }, { 0, 160, 225 } },    // Switch B A Y X
    };
    const GlyphLookInfo look = ResolveGlyphLook();
    face = face < 0 ? 0 : (face > 3 ? 3 : face);
    const unsigned char* c = kRgb[look.family][face];
    return IM_COL32(c[0], c[1], c[2], (int)(255.0f * alpha));
}
// One face-button glyph in the chosen style. PlayStation draws real shapes,
// never text lookalikes. Alpha carries emphasis (faint diamond points).
void DrawFaceGlyph(ImDrawList* dl, ImVec2 c, float r, int face, float alpha) {
    const GlyphLookInfo look = ResolveGlyphLook();
    face = face < 0 ? 0 : (face > 3 ? 3 : face);
    static const char* kLetters[3][4] = { { "A", "B", "X", "Y" }, { "", "", "", "" }, { "B", "A", "Y", "X" } };
    ImU32 disc, ink, ring;
    if (look.mode == 0) { // Original: N64-coloured discs (A blue, B green, C yellow)
        static const unsigned char kN64[4][3] = { { 40, 90, 220 }, { 30, 170, 60 }, { 245, 200, 40 }, { 245, 200, 40 } };
        disc = IM_COL32(kN64[face][0], kN64[face][1], kN64[face][2], (int)(242.0f * alpha));
        ink = face >= 2 ? IM_COL32(30, 26, 10, (int)(255.0f * alpha)) : IM_COL32(255, 255, 255, (int)(255.0f * alpha));
        ring = IM_COL32(20, 20, 26, (int)(200.0f * alpha));
    } else if (look.mode == 2) { // ReDemake light keys: pale key, dark glyph, gold ring, green A
        disc = IM_COL32(248, 245, 236, (int)(240.0f * alpha));
        ink = face == 0 ? IM_COL32(18, 110, 54, (int)(255.0f * alpha))
                        : IM_COL32(34, 36, 30, (int)(255.0f * alpha));
        ring = IM_COL32(198, 158, 74, (int)(240.0f * alpha));
    } else { // Family colours on the Black/White theme disc
        disc = ThemeDisc(alpha);
        ink = GlyphAccent(face, alpha);
        ring = GlyphAccent(face, alpha * 0.9f);
    }
    (void)ring;
    DrawElegantDisc(dl, c, r, alpha, disc,
                    look.mode == 1 ? GlyphAccent(face, alpha * 0.85f)
                                   : (face == 0 ? ThemeAccent(alpha * 0.9f) : ThemeGold(alpha * 0.55f)));
    if (look.family == 1 && look.mode != 0) { // PlayStation shapes
        const float k = r * 0.48f;
        const float th = fmaxf(1.2f, r * 0.17f);
        switch (face) {
            case 0:
                dl->AddLine(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), ink, th);
                dl->AddLine(ImVec2(c.x - k, c.y + k), ImVec2(c.x + k, c.y - k), ink, th);
                break;
            case 1: dl->AddCircle(c, k * 1.05f, ink, 20, th); break;
            case 2: dl->AddRect(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), ink, 0.0f, 0, th); break;
            default:
                dl->AddTriangle(ImVec2(c.x, c.y - k * 1.1f), ImVec2(c.x + k * 1.05f, c.y + k * 0.8f),
                                ImVec2(c.x - k * 1.05f, c.y + k * 0.8f), ink, th);
                break;
        }
        return;
    }
    DrawTextCentered(dl, kLetters[look.family][face], c, r * 1.25f, ink);
}

// Procedural ocarina glyph: tilted oval body, mouthpiece and finger holes,
// drawn in the theme ink on a theme disc.
void DrawOcarinaGlyph(ImDrawList* dl, ImVec2 c, float r, float alpha) {
    DrawElegantDisc(dl, c, r, alpha, ThemeDisc(alpha), ThemeGold(alpha * 0.55f));
    const ImU32 ink = ThemeInk(alpha);
    const float rot = -0.38f;
    const float cr = cosf(rot), sr = sinf(rot);
    auto at = [&](float x, float y) { return ImVec2(c.x + x * cr - y * sr, c.y + x * sr + y * cr); };
    ImVec2 body[24];
    for (int i = 0; i < 24; i++) {
        const float t = 6.2831853f * (float)i / 24.0f;
        body[i] = at(r * 0.64f * cosf(t), r * 0.44f * sinf(t) + r * 0.10f);
    }
    dl->AddConvexPolyFilled(body, 24, ink);
    const ImVec2 mouth[4] = { at(r * 0.28f, -r * 0.18f), at(r * 0.78f, -r * 0.52f), at(r * 0.92f, -r * 0.30f),
                              at(r * 0.48f, r * 0.02f) };
    dl->AddConvexPolyFilled(mouth, 4, ink);
    const ImU32 hole = ThemeDisc(alpha);
    const float hx[4] = { -0.38f, -0.13f, 0.13f, 0.38f };
    for (int i = 0; i < 4; i++) {
        dl->AddCircleFilled(at(r * hx[i], r * (0.02f + (i % 2) * 0.16f)), r * 0.085f, hole, 12);
    }
}

// Procedural analogue-stick glyph (Move / Rotate Camera in the diagram):
// outer gate ring, inner cap and the L/R letter.
void DrawStickGlyph(ImDrawList* dl, ImVec2 c, float r, const char* label, float alpha) {
    DrawElegantDisc(dl, c, r, alpha, ThemeDisc(alpha), ThemeGold(alpha * 0.55f));
    dl->AddCircle(c, r * 0.72f, ThemeInk(alpha), 24, fmaxf(1.0f, r * 0.08f));
    dl->AddCircleFilled(c, r * 0.46f, ThemeInk(alpha), 20);
    DrawTextCentered(dl, label, c, r * 0.62f, ThemeDisc(alpha));
}

// Button names for the HUD: family 0 = Xbox, 1 = PlayStation, 2 = Nintendo. "Automatic" follows the first
// connected gamepad (Xbox names when there is none, e.g. touch controls).
int ButtonFamily() {
    // A chosen HUD style decides the names too, through the same resolver
    // every glyph surface uses. Original falls through to automatic
    // gamepad detection for shoulder/trigger names.
    if (CVarGetInteger(CVAR_ENHANCEMENT("RemakeHudStyle"), 0) > 0) {
        return ResolveGlyphLook().family;
    }
    const int mode = CVarGetInteger(CVAR_ENHANCEMENT("RemakeControlsLabels"), 0);
    if (mode > 0) {
        return mode - 1;
    }
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        if (!SDL_IsGameController(i)) {
            continue;
        }
        switch (SDL_GameControllerTypeForIndex(i)) {
            case SDL_CONTROLLER_TYPE_PS3:
            case SDL_CONTROLLER_TYPE_PS4:
            case SDL_CONTROLLER_TYPE_PS5:
                return 1;
            case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
            case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
            case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
            case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
                return 2;
            default:
                return 0;
        }
    }
    return 0;
}

// Focused item in the top-right corner, same as the original ReDemake: almost square dark frame with the icon, the
// quantity at the bottom right, a small shoulder button label above and the use-button label below.
// Follows the opacity of the original HUD's C-left (fades and darkens along with the HUD).
bool sMenuOpen = false;
const char* BindingLabel(int mask, int family, const char* fallback);
const char* LiveBindingLabel(int mask, int family, const char* fallback);
bool BindingIsBound(int mask);
int ButtonFamily();
// "Songs: L3" from the live Show Ocarina Songs binding (Auto HUD), with
// pause Quest named only when nothing is bound to the action.
void SongsHint(char* out, size_t size) {
    const char* label = HudIconsFollowBinding()
                            ? LiveBindingLabel(BTN_CUSTOM_SHOW_OCARINA_SONGS, ButtonFamily(), "")
                            : BindingLabel(BTN_CUSTOM_SHOW_OCARINA_SONGS, ButtonFamily(), "");
    if (label != nullptr && label[0] != '\0') {
        snprintf(out, size, "Songs %s", label);
    } else if (CVarGetInteger(CVAR_ENHANCEMENT("ShowOcarinaSongsTouch"), 1) != 0) {
        // The touch capsule is the L3 Songs button itself; naming the
        // pause Quest tab here was wrong while the capsule is on screen.
        snprintf(out, size, "Songs L3");
    } else {
        snprintf(out, size, "Songs: Quest");
    }
}
int LiveFaceButton(int mask);
void DrawCornerItem() {
    // Fine adjustment (fractions of screen height)
    const float kSize = 0.112f;        // side of the frame
    const float kMarginRight = 0.080f; // distance from the right edge
    const float kTop = 0.062f;         // distance from the top to the frame

    if ((!RemakeControls_IsEnabled() && !HudRemake_IsEnabled()) || gPlayState == nullptr ||
        RemakeControls_IsCornerHidden() || sMenuOpen) {
        return;
    }
    if (gSaveContext.gameMode != GAMEMODE_NORMAL) {
        return;
    }
    if (gPlayState->msgCtx.msgMode != MSGMODE_NONE) {
        return; // dialog / ocarina owns the screen; no corner clutter over it
    }
    // Pause menu (and debug menu) open: the corner item disappears, otherwise it covers the rupees.
    // The carousel does not use pauseCtx (it is just Play_Update's isPaused), so it is unaffected.
    if (gPlayState->pauseCtx.state != 0 || gPlayState->pauseCtx.debugState != 0) {
        return;
    }
    // With no focused item the frame still shows, empty (just frame and labels), as in the remake
    const int item = gSaveContext.equips.buttonItems[1];
    const bool hasItem = item < 0xF0;
    const float alpha = (float)gPlayState->interfaceCtx.cLeftAlpha / 255.0f;
    if (alpha <= 0.01f) {
        return;
    }

    static const char* kShoulder[3] = { "RB", "R1", "R" };
    static const char* kTrigger[3] = { "RT", "R2", "ZR" };
    const int family = ButtonFamily();
    const char* shoulderLabel = BindingLabel(BTN_CLEFT, family, kShoulder[family]);

    ImGuiViewport* vp = ImGui::GetMainViewport();
    // Foreground layer: the background list is covered by the game image (drawn on it); hidden while the menu is open
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float W = vp->Size.x;
    const float H = vp->Size.y;
    const float size = H * kSize;
    const ImVec2 mn(vp->Pos.x + W - H * kMarginRight - size, vp->Pos.y + H * kTop);
    const ImVec2 mx(mn.x + size, mn.y + size);
    const ImVec2 c((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f);
    const int a255 = (int)(255.0f * alpha);

    const float round = size * 0.16f;

    // Translucent frame, thin gold double border, soft shadow: the same
    // language as the prompt pill and minimap frame, in Black or White.
    DrawElegantPill(dl, mn, mx, round, alpha, GlyphThemeWhite() ? 150 : 118);

    // Item icon (large, almost the size of the frame)
    ImTextureID tex = hasItem ? GetItemTexture(item) : nullptr;
    if (tex) {
        const float is = size * 0.92f;
        dl->AddImage(tex, ImVec2(c.x - is * 0.5f, c.y - is * 0.5f), ImVec2(c.x + is * 0.5f, c.y + is * 0.5f),
                     ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, a255));
    }

    // Quantity in the bottom right corner (large number)
    int ammo = 0;
    bool full = false;
    if (hasItem && GetAmmoInfo(item, &ammo, &full)) {
        char buf[8];
        snprintf(buf, sizeof(buf), "%d", ammo);
        const float fs = size * 0.40f;
        ImU32 col = ThemeInk(alpha);
        if (ammo == 0) {
            col = IM_COL32(255, 90, 90, a255);
        } else if (full) {
            col = IM_COL32(120, 255, 120, a255);
        }
        const float tw = TextWidth(buf, fs);
        DrawTextCentered(dl, buf, ImVec2(mx.x - size * 0.10f - tw * 0.5f, mx.y - size * 0.08f - fs * 0.5f), fs, col);
    }

    // Small shoulder button label ABOVE the frame (does not touch the border)
    {
        const bool wide = strlen(shoulderLabel) > 1;
        const float bh = size * 0.18f;
        const float bw = size * (wide ? 0.30f : 0.24f);
        const float cy = mn.y - size * 0.08f - bh * 0.5f;
        const ImVec2 bmn(c.x - bw * 0.5f, cy - bh * 0.5f);
        const ImVec2 bmx(c.x + bw * 0.5f, cy + bh * 0.5f);
        DrawElegantPill(dl, bmn, bmx, bh * 0.5f, alpha, GlyphThemeWhite() ? 225 : 205);
        DrawTextCentered(dl, shoulderLabel, ImVec2(c.x, cy), bh * (wide ? 0.72f : 0.85f), ThemeInk(alpha));
    }

    // Use-button label in a small dark box with a border, BELOW the frame
    {
        // The ZR tag is a static-preset label: with Auto on the live
        // C-Up binding wins, so C-Up bound elsewhere never reads ZR.
        // Corner item is always RT / R2 / ZR by family, never RS (camera).
        const char* triggerLabel = kTrigger[family];
        const bool wide = strlen(triggerLabel) > 2;
        const float bw = size * (wide ? 0.34f : 0.28f);
        const float bh = size * 0.24f;
        const float cy = mx.y + size * 0.10f + bh * 0.5f;
        const ImVec2 bmn(c.x - bw * 0.5f, cy - bh * 0.5f);
        const ImVec2 bmx(c.x + bw * 0.5f, cy + bh * 0.5f);
        DrawElegantPill(dl, bmn, bmx, bh * 0.5f, alpha, GlyphThemeWhite() ? 225 : 205);
        DrawTextCentered(dl, triggerLabel, ImVec2(c.x, cy), bh * (wide ? 0.55f : 0.62f), ThemeInk(alpha));
    }
}

// Builds a polygon in the shape of a rotated ellipse (for Navi's wings).
void MakeEllipse(ImVec2* pts, int n, ImVec2 c, float rx, float ry, float rot) {
    const float cr = cosf(rot);
    const float sr = sinf(rot);
    for (int i = 0; i < n; i++) {
        const float t = 6.2831853f * (float)i / (float)n;
        const float x = rx * cosf(t);
        const float y = ry * sinf(t);
        pts[i] = ImVec2(c.x + x * cr - y * sr, c.y + x * sr + y * cr);
    }
}

// Navi icon on the D-Pad up slot: dimmed (bluish gray) when she is not calling, lit (bluish white, with
// glow) when she does "Hey, Listen". Follows the HUD's D-Pad position and its opacity.
void DrawNaviIcon() {
    // Fine tuning
    const float kSizeUnits = 16.0f; // side of the slot (same as the other D-Pad items), in HUD units
    const float kScale = 1.0f;      // drawing size multiplier
    const float kOffsetX = 0.0f;    // extra offset, in HUD units
    const float kOffsetY = 0.0f;

    if (!RemakeControls_IsEnabled() || gPlayState == nullptr) {
        return;
    }
    if (gSaveContext.gameMode != GAMEMODE_NORMAL) {
        return;
    }
    if (gPlayState->pauseCtx.state != 0 || gPlayState->pauseCtx.debugState != 0) {
        return; // pause menu open: the HUD's D-Pad also disappears
    }
    if (sNaviX < -1000) {
        return; // D-Pad escondido em Cosmetics
    }
    const float hudAlpha = (float)sNaviAlpha / 255.0f;
    if (hudAlpha <= 0.01f) {
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();
    const float dt = fminf(io.DeltaTime, 0.1f);
    const float target = sNaviCalling ? 1.0f : 0.0f;
    sNaviLit += (target - sNaviLit) * fminf(1.0f, dt * 14.0f);
    const float lit = sNaviLit;
    // Slight pulse while lit
    const float pulse = 1.0f - 0.12f * lit * (0.5f + 0.5f * sinf((float)ImGui::GetTime() * 9.0f));

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float W = vp->Size.x;
    const float H = vp->Size.y;
    // 1 HUD unit = H/240 pixels; x = 160 is the screen center
    const float unit = H / 240.0f;
    const float s = kSizeUnits * kScale * unit;
    const ImVec2 c(vp->Pos.x + W * 0.5f + ((float)sNaviX + kOffsetX - 160.0f) * unit,
                   vp->Pos.y + ((float)sNaviY + kOffsetY) * unit);

    auto mix = [&](int dim, int on) { return dim + (int)((float)(on - dim) * lit); };

    // Glow around it (only when lit)
    if (lit > 0.02f) {
        const float glowA = lit * pulse * hudAlpha;
        dl->AddCircleFilled(c, s * 0.62f, IM_COL32(110, 190, 255, (int)(22.0f * glowA)), 32);
        dl->AddCircleFilled(c, s * 0.46f, IM_COL32(130, 205, 255, (int)(40.0f * glowA)), 32);
        dl->AddCircleFilled(c, s * 0.33f, IM_COL32(170, 225, 255, (int)(70.0f * glowA)), 32);
    }

    // Four wings: a top pair (larger) and a bottom pair (smaller)
    const int wingA = (int)((float)mix(110, 215) * hudAlpha);
    const ImU32 wingCol = IM_COL32(mix(85, 215), mix(100, 240), mix(120, 255), wingA);
    ImVec2 pts[14];
    MakeEllipse(pts, 14, ImVec2(c.x - s * 0.36f, c.y - s * 0.12f), s * 0.30f, s * 0.13f, 0.46f);
    dl->AddConvexPolyFilled(pts, 14, wingCol);
    MakeEllipse(pts, 14, ImVec2(c.x + s * 0.36f, c.y - s * 0.12f), s * 0.30f, s * 0.13f, -0.46f);
    dl->AddConvexPolyFilled(pts, 14, wingCol);
    MakeEllipse(pts, 14, ImVec2(c.x - s * 0.30f, c.y + s * 0.10f), s * 0.20f, s * 0.09f, -0.40f);
    dl->AddConvexPolyFilled(pts, 14, wingCol);
    MakeEllipse(pts, 14, ImVec2(c.x + s * 0.30f, c.y + s * 0.10f), s * 0.20f, s * 0.09f, 0.40f);
    dl->AddConvexPolyFilled(pts, 14, wingCol);

    // Body: halo and core
    dl->AddCircleFilled(c, s * 0.26f, IM_COL32(mix(60, 130), mix(80, 200), mix(110, 255), (int)((float)mix(70, 170) * hudAlpha)), 24);
    dl->AddCircleFilled(c, s * 0.15f, IM_COL32(mix(110, 255), mix(130, 255), mix(160, 255), (int)(255.0f * hudAlpha)), 20);
}

} // namespace

// Called by Interface_Draw (z_parameter.c) every frame.
namespace {
void DrawHudButtons();
void DrawQueuedIcons();
void DrawFileSelectHd();

// Maps HUD units (320x240, x = 160 is the screen center) to screen pixels. The HUD is drawn over the game viewport,
// which is not always the whole window (it can be a bit shorter), so the real viewport height gives the scale.
struct HudMap {
    float ox, oy, unit;
    ImVec2 At(float hudX, float hudY) const {
        return ImVec2(ox + hudX * unit, oy + hudY * unit);
    }
};

HudMap GetHudMap() {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    float h = vp->Size.y;
    auto fastWnd = std::dynamic_pointer_cast<Fast::Fast3dWindow>(Ship::Context::GetRawInstance()->GetWindow());
    if (fastWnd) {
        auto interp = fastWnd->GetInterpreterWeak().lock();
        if (interp && interp->mGameWindowViewport.height > 0 && (float)interp->mGameWindowViewport.height <= h) {
            h = (float)interp->mGameWindowViewport.height;
        }
    }
    const float unit = h / 240.0f;
    return { vp->Pos.x + vp->Size.x * 0.5f - 160.0f * unit, vp->Pos.y + (vp->Size.y - h) * 0.5f, unit };
}
}

extern "C" void RemakeControls_SetNaviIcon(int x, int y, int alpha, int lit) {
    sNaviX = x;
    sNaviY = y;
    sNaviAlpha = alpha < 0 ? 0 : (alpha > 255 ? 255 : alpha);
    sNaviCalling = lit != 0;
}


void RemakeControlsOverlay_SetMenuOpen(bool open) {
    sMenuOpen = open;
}

bool RemakeControlsOverlay_IsMenuOpen() {
    return sMenuOpen;
}


// HUD Remake: small context prompt pill near Link, lower-right of centre, like
// the OoT remake reference. D-pad keeps its original position and drawing.
const char* DoActionName(int a) {
    switch (a) {
        case DO_ACTION_ATTACK: return "Attack";
        case DO_ACTION_CHECK: return "Check";
        case DO_ACTION_ENTER: return "Enter";
        case DO_ACTION_RETURN: return "Return";
        case DO_ACTION_OPEN: return "Open";
        case DO_ACTION_JUMP: return "Jump";
        case DO_ACTION_DECIDE: return "Decide";
        case DO_ACTION_DIVE: return "Dive";
        case DO_ACTION_THROW: return "Throw";
        case DO_ACTION_CLIMB: return "Climb";
        case DO_ACTION_DROP: return "Drop";
        case DO_ACTION_DOWN: return "Climb Down";
        case DO_ACTION_SPEAK: return "Speak";
        case DO_ACTION_GRAB: return "Grab";
        case DO_ACTION_STOP: return "Stop";
        case DO_ACTION_PUTAWAY: return "Put Away";
        default: return nullptr;
    }
}

// Reference prompt treatment (the user's three reference shots): the
// inactive diamond points are large dark translucent discs with faint
// glyphs and no gold ring, the active point is a solid white disc with a
// dark glyph (inverted in the White theme), and the label sits on a plain
// dark translucent pill. Family letters/shapes still come from the one
// resolver, so Button Icon Style keeps working; only the prompt's
// emphasis treatment follows the reference. No Attack label is ever drawn.
void DrawReferenceFaceGlyph(ImDrawList* dl, ImVec2 c, float r, int face, float alpha, bool active) {
    const GlyphLookInfo look = ResolveGlyphLook();
    face = face < 0 ? 0 : (face > 3 ? 3 : face);
    static const char* kLetters[3][4] = { { "A", "B", "X", "Y" }, { "", "", "", "" }, { "B", "A", "Y", "X" } };
    const bool white = GlyphThemeWhite();
    ImU32 disc, ink;
    if (active) {
        disc = white ? IM_COL32(22, 26, 22, (int)(245.0f * alpha)) : IM_COL32(250, 249, 244, (int)(250.0f * alpha));
        ink = white ? IM_COL32(250, 249, 244, (int)(255.0f * alpha)) : IM_COL32(18, 20, 18, (int)(255.0f * alpha));
        dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.08f), r, IM_COL32(0, 0, 0, (int)(95.0f * alpha)), 32);
        dl->AddCircleFilled(c, r, disc, 32);
        dl->AddCircle(c, r, ThemeGold(alpha * 0.55f), 32, fmaxf(1.0f, r * 0.05f));
    } else {
        disc = white ? IM_COL32(246, 240, 224, (int)(105.0f * alpha)) : IM_COL32(8, 10, 9, (int)(118.0f * alpha));
        ink = white ? IM_COL32(38, 40, 32, (int)(150.0f * alpha)) : IM_COL32(242, 240, 232, (int)(150.0f * alpha));
        dl->AddCircleFilled(c, r, disc, 32);
    }
    if (look.family == 1 && look.mode != 0) {
        const float k = r * 0.44f;
        const float th = fmaxf(1.2f, r * 0.15f);
        switch (face) {
            case 0:
                dl->AddLine(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), ink, th);
                dl->AddLine(ImVec2(c.x - k, c.y + k), ImVec2(c.x + k, c.y - k), ink, th);
                break;
            case 1: dl->AddCircle(c, k * 1.05f, ink, 20, th); break;
            case 2: dl->AddRect(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), ink, 0.0f, 0, th); break;
            default:
                dl->AddTriangle(ImVec2(c.x, c.y - k * 1.1f), ImVec2(c.x + k * 1.05f, c.y + k * 0.8f),
                                ImVec2(c.x - k * 1.05f, c.y + k * 0.8f), ink, th);
                break;
        }
        return;
    }
    DrawTextCentered(dl, kLetters[look.family][face], c, r * 1.12f, ink);
}
void DrawReferencePill(ImDrawList* dl, ImVec2 mn, ImVec2 mx, float alpha) {
    const float radius = (mx.y - mn.y) * 0.5f;
    dl->AddRectFilled(ImVec2(mn.x, mn.y + 2.0f), ImVec2(mx.x, mx.y + 2.0f),
                      IM_COL32(0, 0, 0, (int)(80.0f * alpha)), radius);
    dl->AddRectFilled(mn, mx, ThemePill(alpha, GlyphThemeWhite() ? 190 : 168), radius);
}

// Button-swap prompt, like the remake reference: the bright circle sits on
// whichever diamond point the action is really bound to (A Check at the
// bottom by default, B Check on the right after a swap), the other three
// points stay faint, and the action label sits beside the bright circle.
// No Attack label: the prompt only ever shows the interaction itself.
void DrawPromptPill(ImDrawList* dl, ImVec2 c, int activeMask, const char* label, float H, float alpha,
                    bool faintDiamond = false, const char* labelB = nullptr) {
    float fs = H * 0.029f;
    const float d = H * 0.056f; // diamond radius, reference proportions
    const float gap = H * 0.012f;
    const float h = H * 0.058f;
    const float btnR = H * 0.028f;
    const float labelW = TextWidth(label, fs);
    // Diamond centre; face index 0 bottom, 1 right, 2 left, 3 top.
    const ImVec2 dc(c.x - labelW * 0.5f, c.y);
    const ImVec2 offs[4] = { ImVec2(0.0f, d), ImVec2(d, 0.0f), ImVec2(-d, 0.0f), ImVec2(0.0f, -d) };
    const int liveFace = LiveFaceButton(activeMask);
    const bool activeIsFace = liveFace >= 0 && liveFace <= 3;
    const int activeFace = activeIsFace ? liveFace : (activeMask == BTN_B ? 1 : 0);
    // A non-face binding (e.g. B on RB) has no diamond point: the pill
    // sits at the bottom point and carries the binding label instead of
    // pretending the action is on the preset face button.
    const ImVec2 bc = (faintDiamond && activeIsFace)
                          ? ImVec2(dc.x + offs[activeFace].x, dc.y + offs[activeFace].y)
                          : ImVec2(dc.x, dc.y + d);
    const ImVec2 mn(bc.x - btnR - H * 0.004f, bc.y - h * 0.5f);
    const ImVec2 mx(bc.x + btnR + gap + labelW + H * 0.012f, bc.y + h * 0.5f);
    DrawReferencePill(dl, mn, mx, alpha);
    // Glyphs follow Button Icon Style / ReDemake Icon Layout through the
    // one resolver: Xbox letters in family colours, PlayStation shapes,
    // Switch letters, ReDemake light keys, or Original N64 discs.
    const int family = ButtonFamily();
    if (faintDiamond) {
        const float fr = H * 0.026f;
        for (int i = 0; i < 4; i++) {
            if (i == activeFace) {
                continue;
            }
            const ImVec2 pt(dc.x + offs[i].x, dc.y + offs[i].y);
            DrawReferenceFaceGlyph(dl, pt, fr, i, alpha, false);
        }
        if (labelB != nullptr) {
            // Return label beside the point B is really bound to (the bottom
            // point after an A/B swap), never a second pill below the diamond.
            const int returnFace = LiveFaceButton(BTN_B);
            if (returnFace < 0 || returnFace > 3 || returnFace == activeFace) {
                DrawTextCentered(dl, labelB, ImVec2(mx.x + gap + TextWidth(labelB, fs) * 0.5f, bc.y), fs,
                                 ThemeInk(alpha));
            } else {
                const ImVec2 pt(dc.x + offs[returnFace].x, dc.y + offs[returnFace].y);
                const float lx = returnFace == 2 ? pt.x - fr - gap - TextWidth(labelB, fs) * 0.5f
                                                 : pt.x + fr + gap + TextWidth(labelB, fs) * 0.5f;
                DrawTextCentered(dl, labelB, ImVec2(lx, pt.y), fs, ThemeInk(alpha));
            }
        }
    }
    if (activeIsFace) {
        // Reference active disc (white, dark glyph; inverted in White),
        // glyph from the one resolver, so button swap moves the letter.
        DrawReferenceFaceGlyph(dl, bc, btnR, activeFace, alpha, true);
    } else {
        // Non-diamond pill (kept for completeness): binding label on a
        // theme disc, ring in the family accent of the bound face button.
        dl->AddCircleFilled(bc, btnR, ThemeDisc(alpha), 28);
        dl->AddCircle(bc, btnR, GlyphAccent(activeFace, alpha), 28, fmaxf(1.0f, btnR * 0.11f));
        char btnLabel[16];
        float btnFs = fs;
        snprintf(btnLabel, sizeof(btnLabel), "%s",
                 BindingLabel(activeMask, family, activeMask == BTN_B ? "B" : "A"));
        if (TextWidth(btnLabel, btnFs) > btnR * 1.7f) {
            btnFs *= (btnR * 1.7f) / TextWidth(btnLabel, btnFs);
        }
        DrawTextCentered(dl, btnLabel, bc, btnFs, ThemeInk(alpha));
    }
    const float labelX = bc.x + btnR + gap;
    DrawTextCentered(dl, label, ImVec2(labelX + TextWidth(label, fs) * 0.5f, bc.y), fs, ThemeInk(alpha));
}
// Ocarina prompt, bottom-right like the reference: D-pad notes hint plus B Back.
// Only while ocarina input is actually active; the D-pad itself is not moved.
bool OcarinaPromptActive() {
    switch (gPlayState->msgCtx.msgMode) {
        case MSGMODE_OCARINA_STARTING:
        case MSGMODE_OCARINA_PLAYING:
        case MSGMODE_OCARINA_FAIL:
        case MSGMODE_OCARINA_NOTES_DROP:
        case MSGMODE_OCARINA_AWAIT_INPUT:
            return true;
        default:
            return false;
    }
}
// Parchment ocarina staff, like the remake reference: a parchment box at the
// bottom with "You played <song>!" and the entered notes as black/white
// glyph-theme discs on staff lines, lettered by their live binding.
// All artwork (parchment, corners, clef) is drawn procedurally here.
const char* OcarinaSongName(int song) {
    static const char* kNames[] = { "Minuet of Forest", "Bolero of Fire",   "Serenade of Water",
                                    "Requiem of Spirit", "Nocturne of Shadow", "Prelude of Light",
                                    "Saria's Song",      "Epona's Song",     "Zelda's Lullaby",
                                    "Sun's Song",        "Song of Time",     "Song of Storms",
                                    "Scarecrow's Song" };
    return (song >= 0 && song < 13) ? kNames[song] : nullptr;
}
bool OcarinaSongPlayedMode() {
    switch (gPlayState->msgCtx.msgMode) {
        case MSGMODE_OCARINA_CORRECT_PLAYBACK:
        case MSGMODE_SONG_PLAYED:
        case MSGMODE_SETUP_DISPLAY_SONG_PLAYED:
        case MSGMODE_DISPLAY_SONG_PLAYED:
        case MSGMODE_DISPLAY_SONG_PLAYED_TEXT_BEGIN:
        case MSGMODE_DISPLAY_SONG_PLAYED_TEXT:
            return true;
        default:
            return false;
    }
}
// Notes entered this session, tracked from the staff position the game
// publishes (the game's own note buffer is file-static in z_message).
int TrackOcarinaNotes(int* notes) {
    static int sNotes[8] = {};
    static int sCount = 0;
    const int mode = gPlayState->msgCtx.msgMode;
    if (mode == MSGMODE_OCARINA_STARTING || mode == MSGMODE_OCARINA_AWAIT_INPUT) {
        if (gPlayState->msgCtx.ocarinaStaff == nullptr || gPlayState->msgCtx.ocarinaStaff->pos == 0) {
            sCount = 0;
        }
    }
    if (mode == MSGMODE_OCARINA_PLAYING && gPlayState->msgCtx.ocarinaStaff != nullptr) {
        const int pos = gPlayState->msgCtx.ocarinaStaff->pos;
        if (pos < sCount) {
            sCount = pos;
        }
        while (sCount < pos && sCount < 8) {
            sNotes[sCount++] = gPlayState->msgCtx.ocarinaStaff->buttonIndex;
        }
    }
    for (int i = 0; i < sCount; i++) {
        notes[i] = sNotes[i];
    }
    return sCount;
}

// Pitch is the primary label on every ocarina disc (D4/F4/A4/B4/D5); the
// live binding is secondary, small under the pitch. Binding-first labels
// made Zelda's Lullaby (B4 D5 A4) read as an unrelated button sequence.
static const char* kPitchName[5] = { "D4", "F4", "A4", "B4", "D5" };
static const int kNoteMask[5] = { BTN_A, BTN_CDOWN, BTN_CRIGHT, BTN_CLEFT, BTN_CUP };
static const int kCustomNoteMask[5] = { BTN_CUSTOM_OCARINA_NOTE_D4, BTN_CUSTOM_OCARINA_NOTE_F4,
                                        BTN_CUSTOM_OCARINA_NOTE_A4, BTN_CUSTOM_OCARINA_NOTE_B4,
                                        BTN_CUSTOM_OCARINA_NOTE_D5 };
static const char* kNoteFallback[5] = { "A", "Y", "RB", "X", "RT" };
static const char* kCustomNoteFallback[5] = { "LB", "RB", "Y", "X", "A" };
// The disc glyph must follow the preset that is really active: standard
// ocarina reads the vanilla A/C bindings, Customize/ReDemake reads the
// custom note bindings. Reading vanilla masks in both cases drew the
// wrong button under every pitch in the ReDemake layout.
int NoteMask(int note) {
    return CVarGetInteger(CVAR_SETTING("CustomOcarina.Enabled"), 0) != 0 ? kCustomNoteMask[note]
                                                                         : kNoteMask[note];
}
const char* NoteFallback(int note) {
    return CVarGetInteger(CVAR_SETTING("CustomOcarina.Enabled"), 0) != 0 ? kCustomNoteFallback[note]
                                                                         : kNoteFallback[note];
}

const char* MicRejectText(int reason) {
    switch (reason) {
        case 0: return "accepted";
        case 1: return "too quiet";
        case 2: return "noise gate";
        case 3: return "low confidence";
        case 4: return "off pitch";
        default: return "no clear pitch";
    }
}
bool MicPracticeOn() {
    return CVarGetInteger(CVAR_SETTING("CustomOcarina.Microphone"), 0) != 0 &&
           CVarGetInteger(CVAR_SETTING("CustomOcarina.MicPractice"), 0) != 0;
}
// Practice guide: Zelda's Lullaby B4 D5 A4 x2, advanced only by stable-note
// transitions (practice never enters a note). Wrong note restarts (a B4
// counts as the new first note); completion holds until the next note.
static const int kPracticeTarget[6] = { 3, 4, 2, 3, 4, 2 };
int sPracticeStep = 0;
int sPracticePrevStable = -1;
int UpdatePracticeGuide() {
    if (!MicPracticeOn() || gPlayState->msgCtx.msgMode == MSGMODE_OCARINA_STARTING) {
        sPracticeStep = 0;
        sPracticePrevStable = -1;
        return sPracticeStep;
    }
    const int stable = MicOcarina_GetNote();
    if (stable >= 0 && stable != sPracticePrevStable) {
        if (sPracticeStep < 6 && stable == kPracticeTarget[sPracticeStep]) {
            sPracticeStep++;
        } else {
            sPracticeStep = stable == kPracticeTarget[0] ? 1 : 0;
        }
    }
    sPracticePrevStable = stable;
    return sPracticeStep;
}
// One staff disc: pitch large, binding glyph/label small below it.
void DrawPitchDisc(ImDrawList* dl, ImVec2 c, float r, int note, float alpha, bool candidate, bool latest = false) {
    if (candidate) {
        dl->AddCircleFilled(c, r, IM_COL32(246, 244, 236, (int)(235.0f * alpha)), 28);
        dl->AddCircle(c, r, ThemeAccent(alpha), 28, fmaxf(1.2f, r * 0.10f));
    } else {
        dl->AddCircleFilled(c, r, ThemeDisc(alpha), 28);
        dl->AddCircle(c, r, ThemeRing(alpha), 28, fmaxf(1.0f, r * 0.10f));
    }
    if (latest && !candidate) {
        dl->AddCircle(c, r * 1.14f, ThemeGold(alpha), 28, fmaxf(1.2f, r * 0.09f));
    }
    const ImU32 ink = candidate ? IM_COL32(24, 40, 28, (int)(255.0f * alpha)) : ThemeInk(alpha);
    DrawTextCentered(dl, kPitchName[note], ImVec2(c.x, c.y - r * 0.32f), r * 1.02f, ink);
    static const int kDpadMask[5] = { BTN_A, BTN_DDOWN, BTN_DRIGHT, BTN_DLEFT, BTN_DUP };
    static const char* kDpadLabel[5] = { nullptr, "D-Down", "D-Right", "D-Left", "D-Up" };
    const bool dpadNote = note > 0 && CVarGetInteger(CVAR_SETTING("CustomOcarina.Dpad"), 0) != 0;
    const int face = LiveFaceButton(dpadNote ? kDpadMask[note] : NoteMask(note));
    if (face >= 0) {
        DrawFaceGlyph(dl, ImVec2(c.x, c.y + r * 0.52f), r * 0.38f, face, alpha);
    } else {
        char label[16];
        snprintf(label, sizeof(label), "%s",
                 dpadNote ? BindingLabel(kDpadMask[note], ButtonFamily(), kDpadLabel[note])
                          : BindingLabel(NoteMask(note), ButtonFamily(), NoteFallback(note)));
        float fs = r * 0.62f;
        if (TextWidth(label, fs) > r * 1.25f) fs *= (r * 1.25f) / TextWidth(label, fs);
        DrawTextCentered(dl, label, ImVec2(c.x, c.y + r * 0.52f), fs, ink);
    }
}
// B Back glyph through the one resolver: face glyph when B is on a face
// button (X after a B->X rebind with Auto on), binding label disc when it
// is not, static preset face when Auto is off. Never a hardcoded B.
void DrawBackGlyph(ImDrawList* dl, ImVec2 c, float r, float alpha) {
    const int face = LiveFaceButton(RemakeInputRouter_BackMask());
    if (face >= 0) {
        DrawFaceGlyph(dl, c, r, face, alpha);
        return;
    }
    dl->AddCircleFilled(c, r, ThemeDisc(alpha), 24);
    dl->AddCircle(c, r, ThemeRing(alpha), 24, fmaxf(1.0f, r * 0.10f));
    char label[16];
    snprintf(label, sizeof(label), "%s", BindingLabel(RemakeInputRouter_BackMask(), ButtonFamily(), "B"));
    float fs = r * 1.05f;
    if (TextWidth(label, fs) > r * 1.7f) fs *= (r * 1.7f) / TextWidth(label, fs);
    DrawTextCentered(dl, label, c, fs, ThemeInk(alpha));
}
// Notes hint follows the options that are really on: D-pad ocarina and/or
// right-stick ocarina are only named when enabled.
void NotesHint(char* out, size_t size) {
    const bool dpad = CVarGetInteger(CVAR_SETTING("CustomOcarina.Dpad"), 0) != 0;
    const bool stick = CVarGetInteger(CVAR_SETTING("CustomOcarina.RightStick"), 0) != 0;
    char songsHint[40];
    SongsHint(songsHint, sizeof(songsHint));
    if (dpad && stick) {
        snprintf(out, size, "Notes D-pad/stick  |  %s", songsHint);
    } else if (dpad) {
        snprintf(out, size, "Notes D-pad  |  %s", songsHint);
    } else if (stick) {
        snprintf(out, size, "Notes stick  |  %s", songsHint);
    } else {
        snprintf(out, size, "Play a note  |  %s", songsHint);
    }
}
void DrawOcarinaStaff(ImDrawList* dl, ImGuiViewport* vp, float W, float H, float alpha) {
    const bool played = OcarinaSongPlayedMode();
    const int song = gPlayState->msgCtx.lastPlayedSong;
    int notes[8];
    int count;
    if (played && song >= 0 && song < OCARINA_SONG_MAX && gOcarinaSongButtons[song].numButtons > 0) {
        count = gOcarinaSongButtons[song].numButtons;
        if (count > 8) count = 8;
        for (int i = 0; i < count; i++) {
            notes[i] = gOcarinaSongButtons[song].buttonsIndex[i];
        }
    } else {
        count = TrackOcarinaNotes(notes);
    }
    const float bw = fminf(W * 0.52f, H * 1.05f);
    const float bh = H * 0.255f;
    // Touch layouts own the bottom bar (Back/Start): the parchment lifts
    // clear of it instead of stacking its guide line over those buttons.
    const float staffBottom = TouchHud_IsActive() ? 0.905f : 0.985f;
    const ImVec2 mn(vp->Pos.x + (W - bw) * 0.5f, vp->Pos.y + H * staffBottom - bh);
    const ImVec2 mx(mn.x + bw, mn.y + bh);
    const int a = (int)(255.0f * alpha);
    // Parchment: warm gradient, double border and corner flourishes.
    dl->AddRectFilled(ImVec2(mn.x, mn.y + H * 0.008f), ImVec2(mx.x, mx.y + H * 0.008f),
                      IM_COL32(0, 0, 0, (int)(90.0f * alpha)), H * 0.02f);
    dl->AddRectFilledMultiColor(mn, mx, IM_COL32(238, 222, 178, a), IM_COL32(232, 211, 162, a),
                                IM_COL32(214, 188, 132, a), IM_COL32(222, 198, 146, a));
    dl->AddRect(mn, mx, IM_COL32(150, 124, 64, a), H * 0.02f, 0, fmaxf(1.5f, H * 0.003f));
    const float inset = H * 0.012f;
    dl->AddRect(ImVec2(mn.x + inset, mn.y + inset), ImVec2(mx.x - inset, mx.y - inset),
                IM_COL32(146, 116, 66, (int)(190.0f * alpha)), 0.0f, 0, fmaxf(1.0f, H * 0.0018f));
    const ImU32 flourish = IM_COL32(122, 94, 52, (int)(210.0f * alpha));
    const float cr = H * 0.020f;
    const ImVec2 corners[4] = { ImVec2(mn.x + inset, mn.y + inset), ImVec2(mx.x - inset, mn.y + inset),
                                ImVec2(mx.x - inset, mx.y - inset), ImVec2(mn.x + inset, mx.y - inset) };
    for (int i = 0; i < 4; i++) {
        const float sx = (i == 0 || i == 3) ? 1.0f : -1.0f;
        const float sy = i < 2 ? 1.0f : -1.0f;
        dl->AddCircle(ImVec2(corners[i].x + sx * cr * 0.55f, corners[i].y + sy * cr * 0.55f), cr * 0.42f, flourish,
                      16, fmaxf(1.0f, H * 0.002f));
        dl->AddBezierCubic(corners[i], ImVec2(corners[i].x + sx * cr * 1.5f, corners[i].y),
                           ImVec2(corners[i].x + sx * cr * 1.5f, corners[i].y + sy * cr),
                           ImVec2(corners[i].x + sx * cr * 0.9f, corners[i].y + sy * cr * 1.15f), flourish,
                           fmaxf(1.0f, H * 0.002f), 12);
    }
    const ImU32 inkDark = IM_COL32(52, 40, 24, a);
    // Title: "You played <song>!" with the song name in red, as the reference.
    const float titleFs = H * 0.036f;
    const char* songName = played ? OcarinaSongName(song) : nullptr;
    if (songName != nullptr) {
        char tail[64];
        snprintf(tail, sizeof(tail), "%s!", songName);
        const float w1 = TextWidth("You played ", titleFs);
        const float w2 = TextWidth(tail, titleFs);
        const float x0 = (mn.x + mx.x) * 0.5f - (w1 + w2) * 0.5f;
        const float ty = mn.y + bh * 0.20f;
        DrawTextCentered(dl, "You played ", ImVec2(x0 + w1 * 0.5f, ty), titleFs, inkDark);
        DrawTextCentered(dl, tail, ImVec2(x0 + w1 + w2 * 0.5f, ty), titleFs, IM_COL32(178, 34, 34, a));
    } else if (!played && MicPracticeOn()) {
        const int step = UpdatePracticeGuide();
        DrawTextCentered(dl, step >= 6 ? "Practice: Zelda's Lullaby complete!" : "Practice: Zelda's Lullaby",
                         ImVec2((mn.x + mx.x) * 0.5f, mn.y + bh * 0.16f), titleFs, inkDark);
        // Target discs B4 D5 A4 B4 D5 A4: done filled, next ringed bright.
        const float pr = bh * 0.052f;
        const float pgap = pr * 2.7f;
        const float px0 = (mn.x + mx.x) * 0.5f - pgap * 2.5f;
        const float py = mn.y + bh * 0.305f;
        for (int i = 0; i < 6; i++) {
            const ImVec2 c(px0 + pgap * (float)i, py);
            if (i < step) {
                dl->AddCircleFilled(c, pr, IM_COL32(64, 160, 90, a), 24);
                DrawTextCentered(dl, kPitchName[kPracticeTarget[i]], c, pr * 0.95f, IM_COL32(255, 255, 255, a));
            } else if (i == step) {
                dl->AddCircle(c, pr * 1.22f, IM_COL32(255, 214, 120, a), 24, fmaxf(1.5f, pr * 0.14f));
                dl->AddCircleFilled(c, pr, IM_COL32(255, 252, 240, a), 24);
                DrawTextCentered(dl, kPitchName[kPracticeTarget[i]], c, pr * 0.95f, inkDark);
            } else {
                dl->AddCircle(c, pr, flourish, 24, fmaxf(1.0f, pr * 0.09f));
                DrawTextCentered(dl, kPitchName[kPracticeTarget[i]], c, pr * 0.95f, flourish);
            }
        }
    } else {
        DrawTextCentered(dl, "Play the ocarina", ImVec2((mn.x + mx.x) * 0.5f, mn.y + bh * 0.20f), titleFs, inkDark);
    }
    // Staff lines and a procedural treble clef.
    const float staffTop = mn.y + bh * 0.355f;
    const float lineGap = bh * 0.088f;
    const float staffLeft = mn.x + bw * 0.16f;
    const float staffRight = mx.x - bw * 0.07f;
    const ImU32 lineCol = IM_COL32(96, 76, 46, (int)(220.0f * alpha));
    for (int i = 0; i < 5; i++) {
        const float y = staffTop + lineGap * (float)i;
        dl->AddLine(ImVec2(staffLeft, y), ImVec2(staffRight, y), lineCol, fmaxf(1.0f, H * 0.0018f));
    }
    const float clefX = mn.x + bw * 0.085f;
    const float clefTop = staffTop - lineGap * 0.9f;
    const float clefBot = staffTop + lineGap * 4.6f;
    dl->AddBezierCubic(ImVec2(clefX, clefBot), ImVec2(clefX - bw * 0.035f, clefBot - lineGap * 1.2f),
                       ImVec2(clefX + bw * 0.035f, staffTop + lineGap * 2.2f),
                       ImVec2(clefX, staffTop + lineGap * 1.4f), flourish, fmaxf(1.5f, H * 0.0032f), 20);
    dl->AddBezierCubic(ImVec2(clefX, staffTop + lineGap * 1.4f), ImVec2(clefX - bw * 0.02f, clefTop + lineGap),
                       ImVec2(clefX + bw * 0.025f, clefTop), ImVec2(clefX, clefTop + lineGap * 0.7f), flourish,
                       fmaxf(1.5f, H * 0.0032f), 20);
    dl->AddCircle(ImVec2(clefX, staffTop + lineGap * 3.1f), lineGap * 0.62f, flourish, 20,
                  fmaxf(1.5f, H * 0.003f));
    // Entered notes: pitch-first discs, binding small below the pitch.
    // One staff mapping, treble-clef true and pitch-proportional:
    // D4 below the bottom line, F4 first space, A4 second space,
    // B4 middle line, D5 fourth line. Low pitch sits low on screen,
    // high pitch sits high; entered, candidate and song discs all
    // read this same table so they can never disagree.
    static const float kStaffSteps[5] = { 4.5f, 3.5f, 2.5f, 2.0f, 1.0f };
    auto staffNoteY = [&](int note) { return staffTop + lineGap * kStaffSteps[note]; };
    const float discR = lineGap * 0.84f;
    const float noteGap = (staffRight - staffLeft) / 8.5f;
    // Microphone candidate for the next slot, decided before layout so the
    // whole group (entered + candidate) stays centred. A candidate equal
    // to the note just entered is the same hum still sounding, not a new
    // note: hiding it stops the staff reading as a doubled disc. It
    // reappears after a gap, when a repeated note is really being played.
    int cand = -1;
    float candConf = 0.0f;
    bool candAccepted = false;
    if (!played && !OcarinaSongMenu_IsOpen() && CVarGetInteger(CVAR_SETTING("CustomOcarina.Microphone"), 0) != 0 &&
        count < 8) {
        cand = MicOcarina_GetRawCandidateNote();
        candConf = MicOcarina_GetConfidence();
        candAccepted = MicOcarina_GetRejectReason() == 0;
        if (candAccepted && count > 0 && cand == notes[count - 1]) {
            cand = -1;
        }
        if (MicOcarina_GetRejectReason() == 4) {
            cand = -1; // off pitch: guide text names it, no misleading disc
        }
    }
    const int slots = count + (cand >= 0 && cand <= 4 ? 1 : 0);
    const float noteStartX =
        (staffLeft + staffRight) * 0.5f - noteGap * (float)(slots > 0 ? slots - 1 : 0) * 0.5f;
    for (int i = 0; i < count; i++) {
        const int btn = notes[i];
        if (btn < 0 || btn > 4) {
            continue;
        }
        const ImVec2 c(noteStartX + noteGap * (float)i, staffNoteY(btn));
        DrawPitchDisc(dl, c, discR, btn, alpha, false, !played && i == count - 1);
    }
    if (cand >= 0 && cand <= 4) {
        const ImVec2 c(noteStartX + noteGap * (float)count, staffNoteY(cand));
        const float glow = discR * (1.25f + 0.35f * candConf);
        dl->AddCircle(c, glow,
                      IM_COL32(64, 224, 128, (int)(150.0f * alpha * candConf * (candAccepted ? 1.0f : 0.35f))),
                      32, fmaxf(1.5f, discR * 0.12f));
        DrawPitchDisc(dl, c, discR, cand, alpha * (candAccepted ? 1.0f : 0.75f), true);
    }
    // Wave: expanding rings + a rising note from the last entered disc,
    // retriggered whenever the entered-note count grows.
    {
        static int sWaveCount = 0;
        static double sWaveStart = -10.0;
        const double now = ImGui::GetTime();
        if (!played && count > sWaveCount) sWaveStart = now;
        sWaveCount = played ? 0 : count;
        const double age = now - sWaveStart;
        if (!played && count > 0 && age >= 0.0 && age < 0.9) {
            const int btn = notes[count - 1];
            if (btn >= 0 && btn <= 4) {
                const ImVec2 c(noteStartX + noteGap * (float)(count - 1), staffNoteY(btn));
                for (int ring = 0; ring < 3; ring++) {
                    const double t = age / 0.9 - ring * 0.18;
                    if (t < 0.0 || t > 1.0) continue;
                    dl->AddCircle(c, discR * (1.15f + 2.4f * (float)t),
                                  IM_COL32(255, 214, 120, (int)(170.0f * alpha * (1.0 - t))), 40,
                                  fmaxf(1.5f, discR * 0.10f * (1.0f - (float)t)));
                }
                const float rise = (float)(age / 0.9);
                const ImVec2 nc(c.x + discR * 0.9f, c.y - discR * (1.2f + 2.2f * rise));
                const ImU32 noteCol = IM_COL32(178, 120, 40, (int)(220.0f * alpha * (1.0f - rise)));
                dl->AddCircleFilled(nc, discR * 0.34f, noteCol, 20);
                dl->AddLine(ImVec2(nc.x + discR * 0.32f, nc.y), ImVec2(nc.x + discR * 0.32f, nc.y - discR * 1.15f),
                            noteCol, fmaxf(1.5f, discR * 0.10f));
                dl->AddLine(ImVec2(nc.x + discR * 0.32f, nc.y - discR * 1.15f),
                            ImVec2(nc.x + discR * 0.78f, nc.y - discR * 0.88f), noteCol,
                            fmaxf(1.5f, discR * 0.10f));
            }
        }
    }
    if (!played) {
        // Hint and B Back inside the parchment, replacing the old pill.
        const float fs = H * 0.026f;
        const float hy = mx.y - bh * 0.13f;
        DrawOcarinaGlyph(dl, ImVec2(mn.x + bw * 0.055f, hy), fs * 0.72f, alpha);
        // One short guide line only: "Mic D4 +1c 95%  |  Songs L3" on
        // the left, Back on the right. The long diagnostic sentence used
        // to run under the touch Start/Back buttons and read as clutter;
        // full diagnostics live in Mic calibration / Practice.
        char hint[96];
        char songsHint[40];
        SongsHint(songsHint, sizeof(songsHint));
        if (OcarinaSongMenu_IsPerforming()) {
            snprintf(hint, sizeof(hint), "Playing...  |  %s", songsHint);
        } else if (CVarGetInteger(CVAR_SETTING("CustomOcarina.Microphone"), 0) != 0) {
            const int st = MicOcarina_GetState();
            const int raw = MicOcarina_GetRawCandidateNote();
            if (st == 2) snprintf(hint, sizeof(hint), "Mic denied  |  %s", songsHint);
            else if (st == 3) snprintf(hint, sizeof(hint), "Mic failed  |  %s", songsHint);
            else if (MicPracticeOn())
                snprintf(hint, sizeof(hint), "Practice: notes not entered  |  %s", songsHint);
            else if (raw >= 0 && raw <= 4 && MicOcarina_GetRejectReason() == 0)
                snprintf(hint, sizeof(hint), "Mic %s %+dc %d%%  |  %s", kPitchName[raw],
                         (int)MicOcarina_GetCentsOffset(), (int)(MicOcarina_GetConfidence() * 100.0f),
                         songsHint);
            else if (raw >= 0 && raw <= 4)
                snprintf(hint, sizeof(hint), "Mic %s %s  |  %s", kPitchName[raw],
                         MicRejectText(MicOcarina_GetRejectReason()), songsHint);
            else if (MicOcarina_GetDebugHz() > 0.0f)
                snprintf(hint, sizeof(hint), "Mic %dHz %s  |  %s", (int)MicOcarina_GetDebugHz(),
                         MicRejectText(MicOcarina_GetRejectReason()), songsHint);
            else
                snprintf(hint, sizeof(hint), "Mic: hum a note  |  %s", songsHint);
        } else {
            NotesHint(hint, sizeof(hint));
        }
        const float r = fs * 0.72f;
        const float bx = mx.x - bw * 0.16f;
        const float hintLeft = mn.x + bw * 0.055f + fs * 1.15f;
        const float hintAvail = (bx - r - H * 0.020f) - hintLeft;
        float hintFs = fs;
        if (TextWidth(hint, hintFs) > hintAvail && TextWidth(hint, hintFs) > 0.0f) {
            hintFs *= hintAvail / TextWidth(hint, hintFs);
        }
        DrawTextCentered(dl, hint, ImVec2(hintLeft + TextWidth(hint, hintFs) * 0.5f, hy), hintFs, inkDark);
        DrawBackGlyph(dl, ImVec2(bx, hy), r, alpha);
        DrawTextCentered(dl, "Back", ImVec2(bx + r + H * 0.008f + TextWidth("Back", fs) * 0.5f, hy), fs, inkDark);
    }
}

// Idle ocarina: no big staff until the first note is actually played
// (user request). One small elegant pill, bottom centre, clear of the
// dialog prompt corner and of the user's own touch layout.
void DrawOcarinaIdleHint(ImDrawList* dl, ImGuiViewport* vp, float W, float H, float alpha) {
    // D-Pad Up is the D5 note when D-pad ocarina is on, so it cannot also
    // open the song menu; the pause Quest tab stays the song list there.
    const bool songs = CVarGetInteger(CVAR_ENHANCEMENT("OcarinaSongMenu"), 1) != 0 &&
                       CVarGetInteger(CVAR_ENHANCEMENT("HudRemakeOcarinaSongMenu"), 1) != 0;
    static char mainBuf[96];
    const char* main = "Play a note";
    if (CVarGetInteger(CVAR_SETTING("CustomOcarina.Microphone"), 0) != 0) {
        const int st = MicOcarina_GetState();
        const int raw = MicOcarina_GetRawCandidateNote();
        if (st == 2) main = "Mic denied";
        else if (st == 3) main = "Mic failed";
        else if (MicPracticeOn()) {
            const int step = UpdatePracticeGuide();
            if (step >= 6) {
                snprintf(mainBuf, sizeof(mainBuf), "Practice complete!");
            } else if (raw >= 0 && raw <= 4) {
                snprintf(mainBuf, sizeof(mainBuf), "Practice %s next | %s %+dc",
                         kPracticeTarget[step] >= 0 ? kPitchName[kPracticeTarget[step]] : "?",
                         kPitchName[raw], (int)MicOcarina_GetCentsOffset());
            } else {
                snprintf(mainBuf, sizeof(mainBuf), "Practice %s next",
                         kPitchName[kPracticeTarget[step]]);
            }
            main = mainBuf;
        } else if (raw >= 0 && raw <= 4 && MicOcarina_GetRejectReason() == 0) {
            snprintf(mainBuf, sizeof(mainBuf), "Mic %s %+dc %d%%", kPitchName[raw],
                     (int)MicOcarina_GetCentsOffset(), (int)(MicOcarina_GetConfidence() * 100.0f));
            main = mainBuf;
        } else if (raw >= 0 && raw <= 4) {
            snprintf(mainBuf, sizeof(mainBuf), "Mic %s %s", kPitchName[raw],
                     MicRejectText(MicOcarina_GetRejectReason()));
            main = mainBuf;
        } else if (MicOcarina_GetDebugHz() > 0.0f) {
            snprintf(mainBuf, sizeof(mainBuf), "Mic %dHz %s", (int)MicOcarina_GetDebugHz(),
                     MicRejectText(MicOcarina_GetRejectReason()));
            main = mainBuf;
        } else {
            main = "Mic: hum a note";
        }
    }
    char songsHint[40];
    SongsHint(songsHint, sizeof(songsHint));
    const char* sub = songs ? songsHint : "Songs: Quest";
    const float fs = H * 0.027f;
    const float h = H * 0.062f;
    const float r = h * 0.36f;
    const float pad = H * 0.024f;
    const float gap = H * 0.014f;
    const float w = pad * 2.0f + r * 2.0f + gap + TextWidth(main, fs) + gap * 1.6f + TextWidth(sub, fs * 0.86f) +
                    gap * 1.6f + r * 2.0f + gap + TextWidth("Back", fs);
    const float cx = vp->Pos.x + W * 0.5f;
    // Above every layout's Back/Start/Settings footer, never stacked over
    // it (Classic included: TouchHud_IsActive is false there, which used
    // to drop this pill right onto its Back/Start buttons).
    const float cy = vp->Pos.y + H * 0.852f;
    const ImVec2 mn(cx - w * 0.5f, cy - h * 0.5f), mx(cx + w * 0.5f, cy + h * 0.5f);
    DrawElegantPill(dl, mn, mx, h * 0.5f, alpha, GlyphThemeWhite() ? 225 : 200);
    const ImU32 ink = ThemeInk(alpha);
    float x = mn.x + pad + r;
    DrawOcarinaGlyph(dl, ImVec2(x, cy), r, alpha);
    x += r + gap + TextWidth(main, fs) * 0.5f;
    DrawTextCentered(dl, main, ImVec2(x, cy), fs, ink);
    x += TextWidth(main, fs) * 0.5f + gap * 1.6f + TextWidth(sub, fs * 0.86f) * 0.5f;
    DrawTextCentered(dl, sub, ImVec2(x, cy), fs * 0.86f, ThemeGold(alpha));
    x += TextWidth(sub, fs * 0.86f) * 0.5f + gap * 1.6f + r;
    DrawBackGlyph(dl, ImVec2(x, cy), r, alpha);
    x += r + gap + TextWidth("Back", fs) * 0.5f;
    DrawTextCentered(dl, "Back", ImVec2(x, cy), fs, ink);
}
void DrawOcarinaPrompt(ImDrawList* dl, ImGuiViewport* vp, float W, float H, float alpha) {
    char notesBuf[96];
    NotesHint(notesBuf, sizeof(notesBuf));
    const char* notes = notesBuf;
    const char* back = "Back";
    const float fs = H * 0.032f;
    const float h = H * 0.058f;
    const float r = h * 0.38f;
    const float pad = H * 0.022f;
    const float gap = H * 0.018f;
    const float w = pad * 2.0f + r * 2.0f + gap + TextWidth(notes, fs) + gap * 2.0f + r * 2.0f + gap +
                    TextWidth(back, fs);
    const float cy = vp->Pos.y + H * (TouchHud_IsActive() ? 0.852f : 0.93f);
    const ImVec2 mx(vp->Pos.x + W - H * 0.035f, cy + h * 0.5f);
    const ImVec2 mn(mx.x - w, cy - h * 0.5f);
    DrawElegantPill(dl, mn, mx, h * 0.5f, alpha, GlyphThemeWhite() ? 220 : 195);
    float x = mn.x + pad + r;
    // Procedural ocarina glyph (hint only; the real D-pad stays where it was).
    DrawOcarinaGlyph(dl, ImVec2(x, cy), r, alpha);
    const ImU32 ink = ThemeInk(alpha);
    x += r + gap + TextWidth(notes, fs) * 0.5f;
    DrawTextCentered(dl, notes, ImVec2(x, cy), fs, ink);
    x += TextWidth(notes, fs) * 0.5f + gap * 2.0f + r;
    DrawBackGlyph(dl, ImVec2(x, cy), r, alpha);
    x += r + gap + TextWidth(back, fs) * 0.5f;
    DrawTextCentered(dl, back, ImVec2(x, cy), fs, ink);
}
// Bottom-centre context hint bar, as in the remake reference: a translucent
// dark strip with two "label (button)" pairs, e.g. Move L / Change View R
// while exploring, context prompts while climbing.
void DrawBottomHint(ImDrawList* dl, ImGuiViewport* vp, float W, float H, float alpha, const char* label1,
                    const char* btn1, const char* label2, const char* btn2, int face1 = -1, int face2 = -1) {
    const float fs = H * 0.024f;
    const float h = H * 0.044f;
    const float r = h * 0.36f;
    const float pad = H * 0.026f;
    const float gap = H * 0.010f;
    const float pairGap = H * 0.040f;
    const float w = pad * 2.0f + TextWidth(label1, fs) + gap + r * 2.0f +
                    (label2 != nullptr ? pairGap + TextWidth(label2, fs) + gap + r * 2.0f : 0.0f);
    const float cx = vp->Pos.x + W * 0.5f;
    const float cy = vp->Pos.y + H * 0.945f;
    const ImVec2 mn(cx - w * 0.5f, cy - h * 0.5f), mx(cx + w * 0.5f, cy + h * 0.5f);
    DrawReferencePill(dl, mn, mx, alpha);
    const ImU32 white = ThemeInk(alpha);
    const ImU32 ink = ThemeInk(alpha);
    float x = mn.x + pad + TextWidth(label1, fs) * 0.5f;
    DrawTextCentered(dl, label1, ImVec2(x, cy), fs, white);
    x += TextWidth(label1, fs) * 0.5f + gap + r;
    if (face1 >= 0) {
        DrawReferenceFaceGlyph(dl, ImVec2(x, cy), r, face1, alpha, true);
    } else if ((btn1[0] == 'L' || btn1[0] == 'R') && (btn1[1] == '\0' || strcmp(btn1 + 1, "S") == 0)) {
        char stick[2] = { btn1[0], '\0' };
        DrawStickGlyph(dl, ImVec2(x, cy), r, stick, alpha);
    } else {
        dl->AddCircleFilled(ImVec2(x, cy), r, ThemeDisc(alpha), 24);
        dl->AddCircle(ImVec2(x, cy), r, ThemeRing(alpha), 24, fmaxf(1.0f, r * 0.09f));
        DrawTextCentered(dl, btn1, ImVec2(x, cy), fs * 0.82f, ink);
    }
    if (label2 == nullptr) {
        return;
    }
    x += r + pairGap + TextWidth(label2, fs) * 0.5f;
    DrawTextCentered(dl, label2, ImVec2(x, cy), fs, white);
    x += TextWidth(label2, fs) * 0.5f + gap + r;
    if (face2 >= 0) {
        DrawReferenceFaceGlyph(dl, ImVec2(x, cy), r, face2, alpha, true);
    } else if ((btn2[0] == 'L' || btn2[0] == 'R') && (btn2[1] == '\0' || strcmp(btn2 + 1, "S") == 0)) {
        char stick[2] = { btn2[0], '\0' };
        DrawStickGlyph(dl, ImVec2(x, cy), r, stick, alpha);
    } else {
        dl->AddCircleFilled(ImVec2(x, cy), r, ThemeDisc(alpha), 24);
        dl->AddCircle(ImVec2(x, cy), r, ThemeRing(alpha), 24, fmaxf(1.0f, r * 0.09f));
        DrawTextCentered(dl, btn2, ImVec2(x, cy), fs * 0.82f, ink);
    }
}

// Dedicated L3 Songs touch button: a labelled capsule (ocarina glyph +
// "L3 Songs" + music note; the glyph follows the live binding, so R3/RS
// shows when that is what is bound), big enough to find and tap,
// Black/White theme, adjustable in Settings > Touch Controls. Drawn for
// every touch layout (Classic/N64/GameCube/Modern/ReDemake) and with an
// external gamepad, not only while HUD Remake is on: hiding it behind the
// HUD Remake gate is why it vanished on the other layouts. Default
// right-middle, clear of the staff and face buttons; only while the
// ocarina is out unless Always is on. Tap toggles the panel (or cancels a
// performance), never plays a note. The hit rect is published for the
// Android touch view, which owns the fingers above the SDL surface.
bool DrawShowSongsTouchButton(ImDrawList* dl, ImGuiViewport* vp, float W, float H, float alpha, bool ocarina) {
    if (CVarGetInteger(CVAR_ENHANCEMENT("ShowOcarinaSongsTouch"), 1) == 0 ||
        CVarGetInteger(CVAR_ENHANCEMENT("OcarinaSongMenu"), 1) == 0 ||
        CVarGetInteger(CVAR_ENHANCEMENT("HudRemakeOcarinaSongMenu"), 1) == 0) {
        TouchHud_SetSongsTouchRect(0, 0, 0, 0, 0, OcarinaSongMenu_IsOpen());
        return false;
    }
    if (!ocarina && CVarGetInteger(CVAR_ENHANCEMENT("ShowOcarinaSongsTouchAlways"), 0) == 0) {
        TouchHud_SetSongsTouchRect(0, 0, 0, 0, 0, OcarinaSongMenu_IsOpen());
        return false;
    }
    const float opacity = CVarGetInteger(CVAR_ENHANCEMENT("ShowOcarinaSongsTouchOpacity"), 95) / 100.0f;
    const float sizeScale = CVarGetInteger(CVAR_ENHANCEMENT("ShowOcarinaSongsTouchSize"), 100) / 100.0f;
    float px = CVarGetInteger(CVAR_ENHANCEMENT("ShowOcarinaSongsTouchX"), 90) / 100.0f;
    float py = CVarGetInteger(CVAR_ENHANCEMENT("ShowOcarinaSongsTouchY"), 38) / 100.0f;
    // One fixed right-middle anchor collided with a different control in
    // every integrated layout (N64 C-up, Modern R, ReDemake RB, GameCube
    // look arrows). Until the user moves it (X/Y still at the legacy
    // 90/38 default, which Reset also restores), each layout gets its own
    // clear zone: Classic keeps right-middle, the integrated layouts use
    // top-centre, clear of hearts, triggers, D-pad and face clusters.
    if (px == 0.90f && py == 0.38f) {
        const int touchStyle = std::clamp(CVarGetInteger(CVAR_SETTING("TouchControls.Style"), 0), 0, 4);
        if (touchStyle >= 1 && touchStyle <= 4) {
            px = 0.50f;
            py = 0.145f;
        }
    }
    const float bh = H * 0.088f * sizeScale;
    char label[32];
    char bindLabel[16];
    snprintf(bindLabel, sizeof(bindLabel), "%s",
             LiveBindingLabel(BTN_CUSTOM_SHOW_OCARINA_SONGS, ButtonFamily(), "L3"));
    snprintf(label, sizeof(label), "%s Songs", bindLabel);
    const float fs = bh * 0.42f;
    // Width follows the label so "L3 Songs" is never clipped to "Song".
    const float bw = fmaxf(H * 0.205f * sizeScale, bh * 1.02f + TextWidth(label, fs) + bh * 0.85f);
    ImVec2 c(vp->Pos.x + W * px, vp->Pos.y + H * py);
    // Keep the whole capsule on screen whatever X/Y the user saved; the
    // user's own touch layout is never moved or resized by this button.
    c.x = fminf(fmaxf(c.x, vp->Pos.x + bw * 0.52f), vp->Pos.x + W - bw * 0.52f);
    c.y = fminf(fmaxf(c.y, vp->Pos.y + bh * 0.55f), vp->Pos.y + H - bh * 0.55f);
    const ImVec2 mn(c.x - bw * 0.5f, c.y - bh * 0.5f);
    const ImVec2 mx(c.x + bw * 0.5f, c.y + bh * 0.5f);
    const float a = alpha * opacity;
    dl->AddRectFilled(ImVec2(mn.x, mn.y + bh * 0.07f), ImVec2(mx.x, mx.y + bh * 0.07f),
                      IM_COL32(0, 0, 0, (int)(95.0f * a)), bh * 0.5f);
    DrawElegantPill(dl, mn, mx, bh * 0.5f, a, GlyphThemeWhite() ? 235 : 225);
    const float iconR = bh * 0.34f;
    DrawOcarinaGlyph(dl, ImVec2(mn.x + bh * 0.52f, c.y), iconR, a);
    const float labelX = mn.x + bh * 1.02f;
    DrawTextCentered(dl, label, ImVec2(labelX + TextWidth(label, fs) * 0.5f, c.y), fs, ThemeInk(a));
    // Small procedural music note after the label.
    const ImVec2 noteHead(mx.x - bh * 0.42f, c.y + bh * 0.16f);
    dl->AddCircleFilled(noteHead, bh * 0.11f, ThemeGold(a), 16);
    dl->AddLine(ImVec2(noteHead.x + bh * 0.10f, noteHead.y), ImVec2(noteHead.x + bh * 0.10f, c.y - bh * 0.24f),
                ThemeGold(a), fmaxf(1.5f, bh * 0.045f));
    dl->AddBezierCubic(ImVec2(noteHead.x + bh * 0.10f, c.y - bh * 0.24f),
                       ImVec2(noteHead.x + bh * 0.30f, c.y - bh * 0.20f),
                       ImVec2(noteHead.x + bh * 0.30f, c.y - bh * 0.02f),
                       ImVec2(noteHead.x + bh * 0.12f, c.y + bh * 0.02f), ThemeGold(a),
                       fmaxf(1.5f, bh * 0.045f), 10);
    const float hitPad = bh * 0.18f;
    TouchHud_SetSongsTouchRect((mn.x - hitPad - vp->Pos.x) / W, (mn.y - hitPad - vp->Pos.y) / H,
                               (bw + hitPad * 2.0f) / W, (bh + hitPad * 2.0f) / H, 1, OcarinaSongMenu_IsOpen());
    // Desktop/classic mouse path; on Android the Java bridge forwards the
    // tap instead (this click never fires there, so no double toggle).
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (ImGui::IsMouseClicked(0) && mouse.x >= mn.x - hitPad && mouse.x <= mx.x + hitPad &&
        mouse.y >= mn.y - hitPad && mouse.y <= mx.y + hitPad) {
        OcarinaSongMenu_Toggle();
    }
    return true;
}
// Every-layout entry: independent of HUD Remake mode and of the touch
// style, so SoH N64, GameCube, Modern, ReDemake and gamepad all get the
// same L3 Songs button while the ocarina is out.
void DrawSongsCapsuleEveryLayout() {
    if (gPlayState == nullptr || sMenuOpen || gSaveContext.gameMode != GAMEMODE_NORMAL ||
        gPlayState->pauseCtx.state != 0) {
        TouchHud_SetSongsTouchRect(0, 0, 0, 0, 0, OcarinaSongMenu_IsOpen());
        return;
    }
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    float alpha = (float)gPlayState->interfaceCtx.healthAlpha / 255.0f;
    if (alpha <= 0.01f) alpha = 1.0f;
    const bool ocarina = OcarinaPromptActive() || OcarinaSongPlayedMode() || OcarinaSongMenu_IsOpen();
    DrawShowSongsTouchButton(dl, vp, vp->Size.x, vp->Size.y, alpha, ocarina);
}
void DrawHudRemakeLayout() {
    if (!HudRemake_IsEnabled() || gPlayState == nullptr || sMenuOpen) return;
    if (gSaveContext.gameMode != GAMEMODE_NORMAL || gPlayState->pauseCtx.state != 0) return;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    float W = vp->Size.x, H = vp->Size.y;
    float alpha = (float)gPlayState->interfaceCtx.healthAlpha / 255.0f;
    if (alpha <= 0.01f) alpha = 1.0f;
    if (OcarinaPromptActive() || OcarinaSongPlayedMode()) {
        // Song menu panel owns the upper screen; staff/hint stay out of
        // its way so nothing stacks, except while a chosen song performs:
        // then the staff below receives the notes live. Fail keeps the
        // vanilla red-X box.
        if (OcarinaSongMenu_IsOpen() && !OcarinaSongMenu_IsPerforming()) {
            return;
        }
        if (OcarinaSongMenu_IsPerforming()) {
            DrawOcarinaStaff(dl, vp, W, H, alpha);
            return;
        }
        if (gPlayState->msgCtx.msgMode == MSGMODE_OCARINA_FAIL) {
            return;
        }
        // Staff only after the first note (default): idle ocarina shows
        // one small hint pill instead of the big parchment staff.
        int probe[8];
        const bool staffAfterFirst =
            CVarGetInteger(CVAR_ENHANCEMENT("HudRemakeOcarinaStaffAfterFirstNote"), 1) != 0;
        const bool micCandidate = CVarGetInteger(CVAR_SETTING("CustomOcarina.Microphone"), 0) != 0 &&
                                  MicOcarina_GetRawCandidateNote() >= 0;
        if (!OcarinaSongPlayedMode() && staffAfterFirst && !MicPracticeOn() && !micCandidate &&
            TrackOcarinaNotes(probe) == 0) {
            DrawOcarinaIdleHint(dl, vp, W, H, alpha);
        } else {
            DrawOcarinaStaff(dl, vp, W, H, alpha);
        }
        return; // no A/B context pills on top of the ocarina staff
    }
    // Dialog open: the gameplay diamond and hint bar disappear; the
    // textbox owns the bottom of the screen. The only prompt is one
    // readable pill at the bottom-right corner of the dialog box, clear
    // of the text and of the touch layout: "Next" while the message
    // waits for input, "Return" when the game asks for it. The disc
    // follows the live binding, button swap included. The user's touch
    // layout itself is never hidden or dimmed by HUD Remake.
    const int msgMode = gPlayState->msgCtx.msgMode;
    if (msgMode != MSGMODE_NONE) {
        const ImVec2 dialogPrompt(vp->Pos.x + W * 0.715f, vp->Pos.y + H * 0.885f);
        if (msgMode == MSGMODE_TEXT_AWAIT_INPUT || msgMode == MSGMODE_TEXT_AWAIT_NEXT) {
            DrawPromptPill(dl, dialogPrompt, BTN_A, "Next", H, alpha);
        } else if (gPlayState->interfaceCtx.unk_1FC == DO_ACTION_RETURN) {
            DrawPromptPill(dl, dialogPrompt, RemakeInputRouter_BackMask(), "Return", H, alpha);
        } else if (gPlayState->interfaceCtx.unk_1F0 == DO_ACTION_RETURN) {
            DrawPromptPill(dl, dialogPrompt, BTN_A, "Return", H, alpha);
        }
        return;
    }
    // Context prompt pill near Link, lower-right of centre, interaction only.
    int actionA = gPlayState->interfaceCtx.unk_1F0;
    int actionB = gPlayState->interfaceCtx.unk_1FC;
    const char* nameA = HudRemake_ShowContextPrompt(actionA) ? DoActionName(actionA) : nullptr;
    // B prompt only for a real Return/Back context (aiming, climbing). Put Away is
    // not an interaction, so it never raises a permanent prompt while walking.
    const char* nameB = (actionB == DO_ACTION_RETURN) ? DoActionName(actionB) : nullptr;
    const float cx = vp->Pos.x + W * 0.585f;
    const float cy = vp->Pos.y + H * 0.79f;
    Player* player = GET_PLAYER(gPlayState);
    const bool climbing =
        player != nullptr && (player->stateFlags1 & (PLAYER_STATE1_CLIMBING_LADDER | PLAYER_STATE1_CLIMBING_LEDGE));
    // Diamond only for walking / ground interaction. Special states
    // (climbing ladder/vine/ledge, hanging, swimming; ocarina returns
    // above) keep their prompts in the bottom strip, like the reference.
    const bool special = climbing || (player != nullptr && (player->stateFlags1 & (PLAYER_STATE1_HANGING_OFF_LEDGE |
                                                                                    PLAYER_STATE1_IN_WATER)));
    if (!special) {
        if (nameA && nameB) {
            DrawPromptPill(dl, ImVec2(cx, cy), BTN_A, nameA, H, alpha, true, nameB);
        } else if (nameA) {
            DrawPromptPill(dl, ImVec2(cx, cy), BTN_A, nameA, H, alpha, true);
        } else if (nameB) {
            DrawPromptPill(dl, ImVec2(cx, cy), BTN_B, nameB, H, alpha, true);
        }
    }
    // Bottom context hint: real A/B prompts in special states (climbing,
    // hanging, swimming), otherwise the Move / Change View tutorial hint
    // for the first seconds of a scene, fading out like the reference
    // instead of staying on screen.
    // Bottom strip labels follow the live binding too (button swap included).
    char btnA[16], btnB[16];
    snprintf(btnA, sizeof(btnA), "%s", BindingLabel(BTN_A, ButtonFamily(), "A"));
    snprintf(btnB, sizeof(btnB), "%s", BindingLabel(BTN_B, ButtonFamily(), "B"));
    const int faceA = LiveFaceButton(BTN_A);
    const int faceB = LiveFaceButton(BTN_B);
    if (special && (nameA != nullptr || nameB != nullptr)) {
        DrawBottomHint(dl, vp, W, H, alpha, nameA != nullptr ? nameA : nameB, nameA != nullptr ? btnA : btnB,
                       nameA != nullptr && nameB != nullptr ? nameB : nullptr,
                       nameA != nullptr && nameB != nullptr ? btnB : nullptr,
                       nameA != nullptr ? faceA : faceB,
                       nameA != nullptr && nameB != nullptr ? faceB : -1);
    } else if (player != nullptr &&
               !(player->stateFlags1 & (PLAYER_STATE1_INPUT_DISABLED | PLAYER_STATE1_IN_CUTSCENE))) {
        static int sHintScene = -1;
        static std::chrono::steady_clock::time_point sHintStart;
        if (gPlayState->sceneNum != sHintScene) {
            sHintScene = gPlayState->sceneNum;
            sHintStart = std::chrono::steady_clock::now();
        }
        const float elapsed =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - sHintStart)
                .count() /
            1000.0f;
        if (elapsed < 8.0f) {
            const float fade = elapsed > 6.5f ? (8.0f - elapsed) / 1.5f : 1.0f;
            // Move / Change View are the analogue sticks themselves (LS/RS),
            // not the L/R buttons, so no binding can rename them.
            DrawBottomHint(dl, vp, W, H, alpha * fade, "Move", "LS", "Change View", "RS");
        }
    }
}

// ---- Map Remake: minimap cluster + cinematic location name ------------------
// The native cyan minimap stays exactly where the game draws it (touch
// layout and D-pad untouched); this layer adds the remake dressing around
// it: a translucent Black/White panel with a gold hairline frame, a gold
// north triangle, a small sun/moon clock compass on the frame corner and
// the Navi story marker on the frame edge pointing toward the objective
// area. Interiors draw no native minimap, so no frame is drawn there
// either: no empty box floating over a shop or Link's house. Everything is
// procedural; no Nintendo artwork is copied.
void DrawMapClockCompass(ImDrawList* dl, ImVec2 c, float r, float alpha) {
    // Disc in the Black/White theme with a gold hairline ring.
    dl->AddCircleFilled(ImVec2(c.x, c.y + r * 0.08f), r, IM_COL32(0, 0, 0, (int)(80.0f * alpha)), 28);
    dl->AddCircleFilled(c, r, ThemePill(alpha, GlyphThemeWhite() ? 225 : 205), 28);
    dl->AddCircle(c, r, ThemeGold(alpha * 0.85f), 28, fmaxf(1.0f, r * 0.07f));
    // Cardinal ticks; north is the longer gold one.
    for (int i = 0; i < 4; i++) {
        const float a = (float)i * 1.5707963f;
        const float len = (i == 0) ? 0.30f : 0.18f;
        const ImVec2 p0(c.x + sinf(a) * r * (1.0f - len), c.y - cosf(a) * r * (1.0f - len));
        const ImVec2 p1(c.x + sinf(a) * r * 0.96f, c.y - cosf(a) * r * 0.96f);
        dl->AddLine(p0, p1, i == 0 ? ThemeGold(alpha) : ThemeGold(alpha * 0.45f), fmaxf(1.0f, r * 0.08f));
    }
    // Time of day: dayTime 0x0000 = midnight, 0x8000 = noon. The hand makes
    // one turn per day, pointing up at noon; sun by day, crescent by night.
    const float frac = (float)gSaveContext.dayTime / 65536.0f;
    const float ang = frac * 6.2831853f - 1.5707963f;
    const ImVec2 tip(c.x + cosf(ang) * r * 0.62f, c.y + sinf(ang) * r * 0.62f);
    dl->AddLine(c, tip, ThemeGold(alpha * 0.9f), fmaxf(1.0f, r * 0.09f));
    if (gSaveContext.nightFlag == 0) {
        // Sun: gold core with eight short rays.
        for (int i = 0; i < 8; i++) {
            const float a = (float)i * 0.7853981f;
            dl->AddLine(ImVec2(c.x + cosf(a) * r * 0.30f, c.y + sinf(a) * r * 0.30f),
                        ImVec2(c.x + cosf(a) * r * 0.44f, c.y + sinf(a) * r * 0.44f),
                        IM_COL32(240, 196, 84, (int)(255.0f * alpha)), fmaxf(1.0f, r * 0.08f));
        }
        dl->AddCircleFilled(c, r * 0.27f, IM_COL32(250, 214, 110, (int)(255.0f * alpha)), 20);
    } else {
        // Moon: pale disc with a theme-coloured bite taken out of it.
        dl->AddCircleFilled(c, r * 0.34f, IM_COL32(232, 238, 250, (int)(255.0f * alpha)), 20);
        dl->AddCircleFilled(ImVec2(c.x + r * 0.20f, c.y - r * 0.10f), r * 0.30f,
                            ThemePill(alpha, 255), 20);
    }
    // HH:MM under the disc, small enough to stay a compass, not a clock HUD.
    const int minutes = (int)(frac * 1440.0f);
    char buf[8];
    snprintf(buf, sizeof(buf), "%02d:%02d", minutes / 60, minutes % 60);
    DrawTextCentered(dl, buf, ImVec2(c.x, c.y + r * 1.28f), r * 0.72f, ThemeInk(alpha * 0.92f));
}

// Small lit Navi (wings + glow core) for the story marker.
void DrawNaviMarkerGlyph(ImDrawList* dl, ImVec2 c, float s, float alpha) {
    const float pulse = 0.85f + 0.15f * sinf((float)ImGui::GetTime() * 5.0f);
    dl->AddCircleFilled(c, s * 0.85f, IM_COL32(110, 190, 255, (int)(36.0f * alpha * pulse)), 24);
    dl->AddCircleFilled(c, s * 0.58f, IM_COL32(140, 210, 255, (int)(58.0f * alpha * pulse)), 24);
    ImVec2 pts[14];
    MakeEllipse(pts, 14, ImVec2(c.x - s * 0.42f, c.y - s * 0.14f), s * 0.36f, s * 0.15f, 0.46f);
    dl->AddConvexPolyFilled(pts, 14, IM_COL32(215, 240, 255, (int)(225.0f * alpha)));
    MakeEllipse(pts, 14, ImVec2(c.x + s * 0.42f, c.y - s * 0.14f), s * 0.36f, s * 0.15f, -0.46f);
    dl->AddConvexPolyFilled(pts, 14, IM_COL32(215, 240, 255, (int)(225.0f * alpha)));
    dl->AddCircleFilled(c, s * 0.24f, IM_COL32(190, 230, 255, (int)(235.0f * alpha)), 20);
    dl->AddCircleFilled(c, s * 0.13f, IM_COL32(255, 255, 255, (int)(255.0f * alpha)), 16);
}

void DrawParchmentMinimap() {
    if (!MapRemake_MinimapOn() || gPlayState == nullptr || sMenuOpen) {
        return;
    }
    if (gSaveContext.gameMode != GAMEMODE_NORMAL || gPlayState->pauseCtx.state != 0) {
        return;
    }
    const float baseAlpha = (float)gPlayState->interfaceCtx.minimapAlpha / 255.0f;
    if (baseAlpha <= 0.01f) {
        return;
    }
    if (gPlayState->msgCtx.msgMode != MSGMODE_NONE) {
        return; // dialog / ocarina: no frame floating over the textbox
    }
    // A minimap the player toggled off (or hid in Cosmetics) gets no frame.
    const int posType = CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosType"), 0);
    if (posType == 4 || MapRemake_MinimapDisabled()) { // HIDDEN / toggled off with L
        return;
    }
    // Only frame a minimap the game actually draws. Minimap_Draw covers
    // the overworld scenes below and dungeons with the dungeon map item;
    // interiors (Link's house, shops, ...) draw no minimap at all, and
    // framing the default bounds there left a big empty gold box with a
    // north triangle floating over the room.
    const int mapIndex = gSaveContext.mapIndex;
    bool overworldMap = false;
    bool dungeonMap = false;
    switch (gPlayState->sceneNum) {
        case SCENE_HYRULE_FIELD:
        case SCENE_KAKARIKO_VILLAGE:
        case SCENE_GRAVEYARD:
        case SCENE_ZORAS_RIVER:
        case SCENE_KOKIRI_FOREST:
        case SCENE_SACRED_FOREST_MEADOW:
        case SCENE_LAKE_HYLIA:
        case SCENE_ZORAS_DOMAIN:
        case SCENE_ZORAS_FOUNTAIN:
        case SCENE_GERUDO_VALLEY:
        case SCENE_LOST_WOODS:
        case SCENE_DESERT_COLOSSUS:
        case SCENE_GERUDOS_FORTRESS:
        case SCENE_HAUNTED_WASTELAND:
        case SCENE_HYRULE_CASTLE:
        case SCENE_DEATH_MOUNTAIN_TRAIL:
        case SCENE_DEATH_MOUNTAIN_CRATER:
        case SCENE_GORON_CITY:
        case SCENE_LON_LON_RANCH:
        case SCENE_OUTSIDE_GANONS_CASTLE:
            overworldMap = gMapData != nullptr && mapIndex >= 0 && mapIndex < 24 &&
                           gMapData->owMinimapWidth[mapIndex] > 0 && gMapData->owMinimapHeight[mapIndex] > 0;
            break;
        case SCENE_DEKU_TREE:
        case SCENE_DODONGOS_CAVERN:
        case SCENE_JABU_JABU:
        case SCENE_FOREST_TEMPLE:
        case SCENE_FIRE_TEMPLE:
        case SCENE_WATER_TEMPLE:
        case SCENE_SPIRIT_TEMPLE:
        case SCENE_SHADOW_TEMPLE:
        case SCENE_BOTTOM_OF_THE_WELL:
        case SCENE_ICE_CAVERN:
            dungeonMap = mapIndex >= 0 && mapIndex < 20 && CHECK_DUNGEON_ITEM(DUNGEON_MAP, mapIndex);
            break;
        default:
            break;
    }
    if (!overworldMap && !dungeonMap) {
        return;
    }
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float W = vp->Size.x;
    const float H = vp->Size.y;
    // Opacity setting scales the frame/cluster here and the native cyan
    // map + arrows in Minimap_Draw (MapRemake_MinimapAlpha), so the whole
    // minimap fades as one piece.
    int opacity = CVarGetInteger(CVAR_ENHANCEMENT("MapRemakeMinimapOpacity"), 85);
    opacity = opacity < 20 ? 20 : (opacity > 100 ? 100 : opacity);
    const float alpha = baseAlpha * (float)opacity / 100.0f;
    // Frame follows the minimap's actual bounds for this scene (HUD units,
    // right-anchored like Minimap_Draw), with a small even padding, instead
    // of one fixed box that sat mostly empty beside the real map. Dungeon
    // bounds are R_DGN_MINIMAP_X/Y (204/140) + 96x85; the old 216/150
    // frame sat shifted right/down off the native dungeon map.
    const HudMap map = GetHudMap();
    float mmX = 204.0f, mmY = 140.0f, mmW = 96.0f, mmH = 85.0f; // dungeon minimap bounds
    if (overworldMap) {
        mmX = (float)gMapData->owMinimapPosX[mapIndex];
        mmY = (float)gMapData->owMinimapPosY[mapIndex];
        mmW = (float)gMapData->owMinimapWidth[mapIndex];
        mmH = (float)gMapData->owMinimapHeight[mapIndex];
    }
    // Cosmetics position offsets move the native map; follow them so the
    // frame never sits beside the map it frames. (Margins are not tracked:
    // with UseMargins on, the frame can sit a few units off the map.)
    if (posType != 0) { // not ORIGINAL_LOCATION
        mmX += (float)CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosX"), 0);
        mmY += (float)CVarGetInteger(CVAR_COSMETIC("HUD.Minimap.PosY"), 0);
    }
    const float pad = 5.0f * map.unit;
    // Size setting scales the panel/cluster around the map's bottom-right
    // anchor: the native cyan map itself is not rescaled (its compass
    // arrows and chest marks are placed in native coordinates), so a
    // bigger panel grows up/left as glass around the map and carries the
    // clock compass and Navi marker with it.
    int sizePct = CVarGetInteger(CVAR_ENHANCEMENT("MapRemakeMinimapSize"), 100);
    sizePct = sizePct < 80 ? 80 : (sizePct > 130 ? 130 : sizePct);
    const float size = (float)sizePct / 100.0f;
    float right, bottom;
    if (posType == 1) { // ANCHOR_LEFT: map hangs from the left edge instead
        right = map.ox + (mmX + mmW) * map.unit + pad;
    } else {
        right = vp->Pos.x + W - (320.0f - (mmX + mmW)) * map.unit + pad;
    }
    bottom = map.oy + (mmY + mmH) * map.unit + pad;
    const ImVec2 mx(right, bottom);
    const ImVec2 mn(right - (mmW * map.unit + pad * 2.0f) * size,
                    bottom - (mmH * map.unit + pad * 2.0f) * size);
    // Translucent panel + gold hairline frame (outer line + faint inner
    // line), soft shadow: Black dark translucent, White parchment. The fill is
    // deliberately light so the cyan map stays readable through it.
    const float radius = H * 0.018f * size;
    dl->AddRectFilled(ImVec2(mn.x, mn.y + pad * 0.5f), ImVec2(mx.x, mx.y + pad * 0.5f),
                      IM_COL32(0, 0, 0, (int)(70.0f * alpha)), radius);
    dl->AddRectFilled(mn, mx, ThemePill(alpha, GlyphThemeWhite() ? 52 : 34), radius);
    const float inset = fmaxf(2.0f, 2.2f * map.unit * size);
    dl->AddRect(ImVec2(mn.x + inset, mn.y + inset), ImVec2(mx.x - inset, mx.y - inset),
                ThemeGold(alpha * 0.20f), fmaxf(1.0f, radius - inset), 0, 1.0f);
    dl->AddRect(mn, mx, ThemeGold(alpha * 0.80f), radius, 0, fmaxf(1.0f, H * 0.0016f * size));
    // Gold north triangle on the top edge, centred over the map itself.
    const float mapCx = mx.x - pad - mmW * map.unit * 0.5f;
    const float tri = H * 0.013f * size;
    dl->AddTriangleFilled(ImVec2(mapCx, mn.y - tri), ImVec2(mapCx - tri * 0.78f, mn.y + tri * 0.35f),
                          ImVec2(mapCx + tri * 0.78f, mn.y + tri * 0.35f), ThemeGold(alpha));
    dl->AddTriangle(ImVec2(mapCx, mn.y - tri), ImVec2(mapCx - tri * 0.78f, mn.y + tri * 0.35f),
                    ImVec2(mapCx + tri * 0.78f, mn.y + tri * 0.35f),
                    IM_COL32(70, 52, 20, (int)(200.0f * alpha)), fmaxf(1.0f, H * 0.0012f));
    // Sun/moon clock compass on the frame's top-left corner.
    if (CVarGetInteger(CVAR_ENHANCEMENT("MapRemakeClockCompass"), 1) != 0) {
        const float r = H * 0.030f * size;
        DrawMapClockCompass(dl, ImVec2(mn.x + r * 0.55f, mn.y + r * 0.55f), r, alpha);
    }
    // Navi story marker: a lit Navi on the frame edge in the direction of
    // the objective area (world-map area centres, same table the pause map
    // pins use), with a small gold chevron pointing that way. Inside the
    // objective area she sits on the top-right corner instead. This is a
    // direction hint, not a route: it never claims a path through walls.
    if (MapRemake_NaviMarkerOn()) {
        static const s16 kAreaCx[22] = { 7, 35, 60, 64, 73, 67, -25, 99, 96, -51, 58,
                                         -93, -60, -78, 6, 10, 35, 40, 27, -1, 45, 10 };
        static const s16 kAreaCy[22] = { 1, 27, 29, 17, -12, 3, -50, 22, 32, 10, -6,
                                         29, 27, 24, 29, 42, 44, 52, 43, 4, 28, 42 };
        const int target = MapRemake_NaviTargetArea();
        const int here = gSaveContext.worldMapArea;
        if (target >= 0 && target < 22 && here >= 0 && here < 22) {
            const float s = H * 0.020f * size;
            ImVec2 c;
            float dirX = 0.0f, dirY = -1.0f;
            if (target == here) {
                c = ImVec2(mx.x - s * 0.7f, mn.y + s * 0.7f);
            } else {
                dirX = (float)(kAreaCx[target] - kAreaCx[here]);
                dirY = -(float)(kAreaCy[target] - kAreaCy[here]); // map Y grows north
                const float len = sqrtf(dirX * dirX + dirY * dirY);
                if (len > 0.01f) {
                    dirX /= len;
                    dirY /= len;
                }
                // Project the direction onto the frame rectangle.
                const ImVec2 fc((mn.x + mx.x) * 0.5f, (mn.y + mx.y) * 0.5f);
                const float hw = (mx.x - mn.x) * 0.5f;
                const float hh = (mx.y - mn.y) * 0.5f;
                float t = 1e9f;
                if (fabsf(dirX) > 0.001f) t = fminf(t, hw / fabsf(dirX));
                if (fabsf(dirY) > 0.001f) t = fminf(t, hh / fabsf(dirY));
                c = ImVec2(fc.x + dirX * t, fc.y + dirY * t);
            }
            // Keep Navi and her chevron on screen even when the objective
            // is due east of a right-anchored minimap.
            c.x = fminf(fmaxf(c.x, vp->Pos.x + s), vp->Pos.x + W - s * 1.8f);
            c.y = fminf(fmaxf(c.y, vp->Pos.y + s), vp->Pos.y + H - s);
            DrawNaviMarkerGlyph(dl, c, s, alpha);
            // Gold chevron just outside Navi, pointing toward the objective.
            const ImVec2 tip(c.x + dirX * s * 1.55f, c.y + dirY * s * 1.55f);
            const ImVec2 side(-dirY, dirX);
            dl->AddTriangleFilled(tip, ImVec2(c.x + dirX * s * 0.95f + side.x * s * 0.42f,
                                              c.y + dirY * s * 0.95f + side.y * s * 0.42f),
                                  ImVec2(c.x + dirX * s * 0.95f - side.x * s * 0.42f,
                                         c.y + dirY * s * 0.95f - side.y * s * 0.42f),
                                  ThemeGold(alpha));
        }
    }
}

// Cinematic location name: letter-spaced title with gold rules, fading in
// and out when a new scene is entered. Replaces the vanilla place title
// card while on (z_actor.c suppresses it); boss name cards are untouched.
const char* MapLocationName(int scene) {
    const bool id = CVarGetInteger(CVAR_SETTING("Languages"), 0) == LANGUAGE_INDONESIAN_SETTING;
    switch (scene) {
        case SCENE_DEKU_TREE:
        case SCENE_DEKU_TREE_BOSS: return "Inside the Deku Tree";
        case SCENE_DODONGOS_CAVERN:
        case SCENE_DODONGOS_CAVERN_BOSS: return "Dodongo's Cavern";
        case SCENE_JABU_JABU:
        case SCENE_JABU_JABU_BOSS: return "Inside Jabu-Jabu's Belly";
        case SCENE_FOREST_TEMPLE:
        case SCENE_FOREST_TEMPLE_BOSS: return "Forest Temple";
        case SCENE_FIRE_TEMPLE:
        case SCENE_FIRE_TEMPLE_BOSS: return "Fire Temple";
        case SCENE_WATER_TEMPLE:
        case SCENE_WATER_TEMPLE_BOSS: return "Water Temple";
        case SCENE_SPIRIT_TEMPLE:
        case SCENE_SPIRIT_TEMPLE_BOSS: return "Spirit Temple";
        case SCENE_SHADOW_TEMPLE:
        case SCENE_SHADOW_TEMPLE_BOSS: return "Shadow Temple";
        case SCENE_BOTTOM_OF_THE_WELL: return "Bottom of the Well";
        case SCENE_ICE_CAVERN: return "Ice Cavern";
        case SCENE_GANONS_TOWER:
        case SCENE_INSIDE_GANONS_CASTLE:
        case SCENE_GANONDORF_BOSS:
        case SCENE_GANON_BOSS: return "Ganon's Castle";
        case SCENE_GERUDO_TRAINING_GROUND: return "Gerudo Training Ground";
        case SCENE_THIEVES_HIDEOUT: return "Thieves' Hideout";
        case SCENE_TREASURE_BOX_SHOP: return id ? "Toko Peti Harta" : "Treasure Box Shop";
        case SCENE_MARKET_ENTRANCE_DAY:
        case SCENE_MARKET_ENTRANCE_NIGHT:
        case SCENE_MARKET_ENTRANCE_RUINS:
        case SCENE_MARKET_DAY:
        case SCENE_MARKET_NIGHT:
        case SCENE_MARKET_RUINS: return "Hyrule Castle Town";
        case SCENE_BACK_ALLEY_DAY:
        case SCENE_BACK_ALLEY_NIGHT: return id ? "Gang Belakang" : "Back Alley";
        case SCENE_TEMPLE_OF_TIME_EXTERIOR_DAY:
        case SCENE_TEMPLE_OF_TIME_EXTERIOR_NIGHT:
        case SCENE_TEMPLE_OF_TIME_EXTERIOR_RUINS:
        case SCENE_TEMPLE_OF_TIME: return "Temple of Time";
        case SCENE_CHAMBER_OF_THE_SAGES: return "Chamber of the Sages";
        case SCENE_KNOW_IT_ALL_BROS_HOUSE: return id ? "Rumah Know-It-All Bros" : "Know-It-All Bros' House";
        case SCENE_TWINS_HOUSE: return id ? "Rumah si Kembar" : "Twins' House";
        case SCENE_MIDOS_HOUSE: return id ? "Rumah Mido" : "Mido's House";
        case SCENE_SARIAS_HOUSE: return id ? "Rumah Saria" : "Saria's House";
        case SCENE_LINKS_HOUSE: return id ? "Rumah Link" : "Link's House";
        case SCENE_BAZAAR: return "Bazaar";
        case SCENE_KOKIRI_SHOP: return id ? "Toko Kokiri" : "Kokiri Shop";
        case SCENE_GORON_SHOP: return id ? "Toko Goron" : "Goron Shop";
        case SCENE_ZORA_SHOP: return id ? "Toko Zora" : "Zora Shop";
        case SCENE_POTION_SHOP_KAKARIKO:
        case SCENE_POTION_SHOP_MARKET:
        case SCENE_POTION_SHOP_GRANNY: return id ? "Toko Ramuan" : "Potion Shop";
        case SCENE_BOMBCHU_SHOP: return id ? "Toko Bombchu" : "Bombchu Shop";
        case SCENE_HAPPY_MASK_SHOP: return id ? "Toko Topeng Bahagia" : "Happy Mask Shop";
        case SCENE_STABLE: return id ? "Kandang" : "Stable";
        case SCENE_LAKESIDE_LABORATORY: return id ? "Laboratorium Danau" : "Lakeside Laboratory";
        case SCENE_CARPENTERS_TENT: return id ? "Tenda Tukang Kayu" : "Carpenters' Tent";
        case SCENE_GRAVEKEEPERS_HUT: return id ? "Pondok Penjaga Makam" : "Gravekeeper's Hut";
        case SCENE_GREAT_FAIRYS_FOUNTAIN_MAGIC:
        case SCENE_GREAT_FAIRYS_FOUNTAIN_SPELLS: return "Great Fairy's Fountain";
        case SCENE_FAIRYS_FOUNTAIN: return "Fairy's Fountain";
        case SCENE_ROYAL_FAMILYS_TOMB: return id ? "Makam Keluarga Kerajaan" : "Royal Family's Tomb";
        case SCENE_SHOOTING_GALLERY: return id ? "Galeri Tembak" : "Shooting Gallery";
        case SCENE_CASTLE_COURTYARD_GUARDS_DAY:
        case SCENE_CASTLE_COURTYARD_GUARDS_NIGHT:
        case SCENE_CASTLE_COURTYARD_ZELDA: return id ? "Halaman Kastil" : "Castle Courtyard";
        case SCENE_WINDMILL_AND_DAMPES_GRAVE: return id ? "Kincir Angin" : "Windmill";
        case SCENE_FISHING_POND: return id ? "Kolam Pancing" : "Fishing Pond";
        case SCENE_BOMBCHU_BOWLING_ALLEY: return "Bombchu Bowling Alley";
        case SCENE_HOUSE_OF_SKULLTULA: return id ? "Rumah Skulltula" : "House of Skulltula";
        case SCENE_HYRULE_FIELD: return "Hyrule Field";
        case SCENE_KAKARIKO_VILLAGE: return "Kakariko Village";
        case SCENE_GRAVEYARD: return id ? "Pemakaman" : "Graveyard";
        case SCENE_ZORAS_RIVER: return "Zora's River";
        case SCENE_KOKIRI_FOREST: return "Kokiri Forest";
        case SCENE_SACRED_FOREST_MEADOW: return "Sacred Forest Meadow";
        case SCENE_LAKE_HYLIA: return "Lake Hylia";
        case SCENE_ZORAS_DOMAIN: return "Zora's Domain";
        case SCENE_ZORAS_FOUNTAIN: return "Zora's Fountain";
        case SCENE_GERUDO_VALLEY: return "Gerudo Valley";
        case SCENE_LOST_WOODS: return "Lost Woods";
        case SCENE_DESERT_COLOSSUS: return "Desert Colossus";
        case SCENE_GERUDOS_FORTRESS: return "Gerudo's Fortress";
        case SCENE_HAUNTED_WASTELAND: return "Haunted Wasteland";
        case SCENE_HYRULE_CASTLE: return "Hyrule Castle";
        case SCENE_DEATH_MOUNTAIN_TRAIL: return "Death Mountain Trail";
        case SCENE_DEATH_MOUNTAIN_CRATER: return "Death Mountain Crater";
        case SCENE_GORON_CITY: return "Goron City";
        case SCENE_LON_LON_RANCH: return "Lon Lon Ranch";
        case SCENE_OUTSIDE_GANONS_CASTLE: return "Outside Ganon's Castle";
        default: return nullptr; // grottos, graves, debug and cutscene maps stay quiet
    }
}

void DrawLocationName() {
    static int sScene = -1;
    static std::chrono::steady_clock::time_point sStart;
    if (!MapRemake_LocationNameOn() || gPlayState == nullptr || sMenuOpen) {
        sScene = -1;
        return;
    }
    if (gSaveContext.gameMode != GAMEMODE_NORMAL || gPlayState->pauseCtx.state != 0) {
        return;
    }
    if (gPlayState->sceneNum != sScene) {
        sScene = gPlayState->sceneNum;
        sStart = std::chrono::steady_clock::now();
    }
    const char* name = MapLocationName(sScene);
    if (name == nullptr || gPlayState->msgCtx.msgMode != MSGMODE_NONE) {
        return;
    }
    Player* player = GET_PLAYER(gPlayState);
    if (player != nullptr && (player->stateFlags1 & PLAYER_STATE1_IN_CUTSCENE)) {
        return; // cutscenes keep their own staging; the timer still runs out
    }
    const float elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - sStart).count() /
        1000.0f;
    // Short delay first: the scene number flips while the screen is still
    // fading in from the transition, and the title should land on the room.
    const float kDelay = 0.8f, kIn = 1.5f, kHoldEnd = 4.1f, kOut = 5.1f;
    if (elapsed < kDelay || elapsed > kOut) {
        return;
    }
    float fade = 1.0f;
    if (elapsed < kIn) {
        fade = (elapsed - kDelay) / (kIn - kDelay);
    } else if (elapsed > kHoldEnd) {
        fade = (kOut - elapsed) / (kOut - kHoldEnd);
    }
    fade = fade * fade * (3.0f - 2.0f * fade); // smoothstep
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float W = vp->Size.x;
    const float H = vp->Size.y;
    const float cx = vp->Pos.x + W * 0.5f;
    const float cy = vp->Pos.y + H * 0.30f + (1.0f - fade) * H * 0.012f;
    // Letter-spaced title, drawn glyph by glyph (ImGui has no tracking).
    float fs = H * 0.052f;
    const float tracking = fs * 0.16f;
    float totalW = 0.0f;
    for (const char* p = name; *p; p++) {
        char ch[2] = { *p, '\0' };
        totalW += TextWidth(ch, fs) + tracking;
    }
    totalW -= tracking;
    if (totalW > W * 0.86f) { // long names shrink to fit instead of clipping
        const float k = W * 0.86f / totalW;
        fs *= k;
        totalW = W * 0.86f;
    }
    const float track = fs * 0.16f;
    // Soft dark backing so the title reads over bright sky and snow alike;
    // in the White theme it stays a translucent parchment band.
    const float bandH = fs * 1.9f;
    dl->AddRectFilled(ImVec2(cx - totalW * 0.5f - fs * 1.4f, cy - bandH * 0.5f),
                      ImVec2(cx + totalW * 0.5f + fs * 1.4f, cy + bandH * 0.5f),
                      ThemePill(fade, GlyphThemeWhite() ? 120 : 105), bandH * 0.5f);
    float x = cx - totalW * 0.5f;
    const ImU32 ink = ThemeInk(fade);
    for (const char* p = name; *p; p++) {
        char ch[2] = { *p, '\0' };
        const float w = TextWidth(ch, fs);
        DrawTextCentered(dl, ch, ImVec2(x + w * 0.5f, cy), fs, ink);
        x += w + track;
    }
    // Gold rules with a centre diamond under the title.
    const float ruleY = cy + fs * 0.72f;
    const float ruleHalf = totalW * 0.32f;
    const float gap = fs * 0.34f;
    dl->AddLine(ImVec2(cx - ruleHalf, ruleY), ImVec2(cx - gap, ruleY), ThemeGold(fade * 0.9f),
                fmaxf(1.0f, H * 0.0016f));
    dl->AddLine(ImVec2(cx + gap, ruleY), ImVec2(cx + ruleHalf, ruleY), ThemeGold(fade * 0.9f),
                fmaxf(1.0f, H * 0.0016f));
    const float d = fs * 0.14f;
    dl->AddQuadFilled(ImVec2(cx, ruleY - d), ImVec2(cx + d, ruleY), ImVec2(cx, ruleY + d),
                      ImVec2(cx - d, ruleY), ThemeGold(fade));
}

// ---- Quick-select size slider -------------------------------------------------
// Shown at the top centre of the HUD while the quick select is open (touch style
// only: it is dragged with a second finger while LB stays held, see
// IntegratedTouchView). The chosen scale enlarges / shrinks the strip and the
// ring live and is persisted in the CVar on release; there is deliberately no
// menu setting for it. Keep the range and the slider geometry in sync with
// RemakeControls.cpp (clamp) and IntegratedTouchView.java (touch hit zone).
namespace {
constexpr float kQuickSizeMin = 0.70f;
constexpr float kQuickSizeMax = 1.80f;
constexpr float kQuickSizeDefault = 1.25f;

// Current scale. Also consumes a pending slider value from the touch overlay:
// applied to the CVar immediately (so this very frame already draws at the new
// size) and saved to disk only on commit (finger released), not per drag step.
float QuickSelectScale() {
    int percent = 0;
    bool commit = false;
    if (RemakeControls_TouchSizePoll(&percent, &commit)) {
        CVarSetFloat(CVAR_ENHANCEMENT("RemakeQuickSelectSize"), percent / 100.0f);
        if (commit) {
            auto context = Ship::Context::GetRawInstance();
            if (context && context->GetWindow() && context->GetWindow()->GetGui()) {
                context->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
            }
        }
    }
    const float scale = CVarGetFloat(CVAR_ENHANCEMENT("RemakeQuickSelectSize"), kQuickSizeDefault);
    return fminf(kQuickSizeMax, fmaxf(kQuickSizeMin, scale));
}

// Distance between strip slot centres at this scale. Capped so the two slots
// either side of the centre (plus half a slot) stay on screen on narrower
// displays; the slot itself always uses the full scale. Same formula in
// IntegratedTouchView.stripSpacing.
float QuickStripSpacing(float W, float H, float scale) {
    const float cap = fmaxf(0.18f, W / (4.0f * H) - 0.042f * scale);
    return H * fminf(0.266f * scale, cap);
}

// Ring radius at this scale: grows with the slider but stops at 0.34H so the
// top slot stays below the slider pill as much as possible. Same formula in
// IntegratedTouchView.ringIndexAt.
float QuickRingRadius(float H, float scale) {
    return H * fminf(0.30f * scale, 0.34f);
}

// The slider pill: "Size  -  [track]  +  125%". Geometry (fractions of H,
// centre x = W/2, centre y = 0.0825H) is mirrored by the touch hit zone in
// IntegratedTouchView (sliderBegin / sliderApply): track from -0.21H to +0.21H
// maps to kQuickSizeMin..kQuickSizeMax, the - / + buttons step by 5%.
void DrawQuickSizeSlider(ImDrawList* dl, ImVec2 vpPos, float W, float H, float scale) {
    if (!RemakeControls_TouchQuickActive()) {
        return; // gamepad / keyboard carousel: no finger to drag it with
    }
    const float cx = vpPos.x + W * 0.5f;
    const float cy = vpPos.y + H * 0.0825f;
    const float halfW = H * 0.42f;
    const float halfH = H * 0.0425f;
    const ImVec2 mn(cx - halfW, cy - halfH);
    const ImVec2 mx(cx + halfW, cy + halfH);
    const int a = (int)(255.0f * sFade);
    dl->AddRectFilled(mn, mx, IM_COL32(13, 16, 24, (int)(225.0f * sFade)), halfH);
    dl->AddRect(mn, mx, IM_COL32(230, 201, 122, (int)(230.0f * sFade)), halfH, 0, fmaxf(1.2f, H * 0.003f));

    const float fs = H * 0.034f;
    DrawTextCentered(dl, "Size", ImVec2(cx - H * 0.345f, cy), fs, IM_COL32(255, 244, 214, a));
    DrawTextCentered(dl, "-", ImVec2(cx - H * 0.265f, cy), H * 0.044f, IM_COL32(255, 255, 255, a));
    DrawTextCentered(dl, "+", ImVec2(cx + H * 0.265f, cy), H * 0.044f, IM_COL32(255, 255, 255, a));
    char buf[8];
    snprintf(buf, sizeof(buf), "%d%%", (int)(scale * 100.0f + 0.5f));
    DrawTextCentered(dl, buf, ImVec2(cx + H * 0.345f, cy), fs, IM_COL32(255, 244, 214, a));

    // Track with the filled part and the knob at the current value.
    const float trackL = cx - H * 0.21f;
    const float trackR = cx + H * 0.21f;
    const float trackH = fmaxf(2.0f, H * 0.010f);
    const float t = (scale - kQuickSizeMin) / (kQuickSizeMax - kQuickSizeMin);
    const float knobX = trackL + t * (trackR - trackL);
    dl->AddRectFilled(ImVec2(trackL, cy - trackH * 0.5f), ImVec2(trackR, cy + trackH * 0.5f),
                      IM_COL32(255, 255, 255, (int)(60.0f * sFade)), trackH * 0.5f);
    dl->AddRectFilled(ImVec2(trackL, cy - trackH * 0.5f), ImVec2(knobX, cy + trackH * 0.5f),
                      IM_COL32(240, 200, 110, a), trackH * 0.5f);
    const float knobR = H * 0.026f;
    dl->AddCircleFilled(ImVec2(knobX, cy), knobR, IM_COL32(255, 244, 214, a), 24);
    dl->AddCircle(ImVec2(knobX, cy), knobR, IM_COL32(150, 118, 66, a), 24, fmaxf(1.0f, H * 0.003f));
}
} // namespace

void RemakeControlsOverlay_Draw() {
    DrawHudRemakeLayout();
    DrawSongsCapsuleEveryLayout();
    DrawParchmentMinimap();
    DrawLocationName();
    DrawCornerItem(); // drawn before the carousel: the carousel's darkening passes over it
    DrawNaviIcon();
    DrawHudButtons();
    DrawQueuedIcons();
    DrawFileSelectHd();
    const ImGuiIO& io = ImGui::GetIO();
    const float dt = fminf(io.DeltaTime, 0.1f);

    // Fade in and out (smoothed, independent of game speed, which is paused)
    const bool open = RemakeControls_IsCarouselOpen();
    sFade += ((open ? 1.0f : 0.0f) - sFade) * fminf(1.0f, dt * 18.0f);
    if (!open && sFade < 0.02f) {
        sFade = 0.0f;
        sScrollValid = false;
        return;
    }

    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float W = vp->Size.x;
    const float H = vp->Size.y;
    const float quickScale = QuickSelectScale(); // HUD size slider value (also applies a pending drag)

    // Darkened background (the blur comes in a separate step)
    dl->AddRectFilled(vp->Pos, ImVec2(vp->Pos.x + W, vp->Pos.y + H), IM_COL32(0, 0, 0, (int)(165.0f * sFade)));

    // Inventory items usable at the current age, in the chosen order (slots or by type)
    int slots[ARRAY_COUNT(gSaveContext.inventory.items)];
    const int count = RemakeControls_GetCarouselSlots(slots, (int)ARRAY_COUNT(slots));
    int sel = -1;
    const int equipped = gSaveContext.equips.cButtonSlots[0];
    for (int i = 0; i < count; i++) {
        if (slots[i] == equipped) {
            sel = i;
            break;
        }
    }
    if (count == 0) {
        // No usable item: shows an empty slot in the center instead of just darkening the screen
        const float ecx = vp->Pos.x + W * 0.5f;
        const float ecy = vp->Pos.y + H * 0.47f;
        const float esize = H * 0.168f * 1.12f * quickScale;
        const float ehalf = esize * 0.5f;
        const ImVec2 emn(ecx - ehalf, ecy - ehalf);
        const ImVec2 emx(ecx + ehalf, ecy + ehalf);
        const float eround = esize * 0.05f;
        const float einset = esize * 0.04f;
        const int ea = (int)(255.0f * sFade);
        dl->AddRectFilled(emn, emx, IM_COL32(46, 36, 24, (int)(235.0f * sFade)), eround);
        dl->AddRect(emn, emx, IM_COL32(18, 13, 8, ea), eround, 0, 2.0f);
        dl->AddRect(ImVec2(emn.x + einset, emn.y + einset), ImVec2(emx.x - einset, emx.y - einset),
                    IM_COL32(96, 78, 50, (int)(170.0f * sFade)), eround, 0, 1.0f);
        dl->AddRect(emn, emx, IM_COL32(255, 255, 255, ea), eround, 0, 3.0f);
        DrawQuickSizeSlider(dl, vp->Pos, W, H, quickScale);
        return;
    }
    if (sel < 0) {
        sel = 0; // only for an instant, until automatic focus takes effect
    }

    if (RemakeControls_TouchRingActive()) {
        // Touch quick-select ring (Android ReDemake touch style). Fixed ring: item i sits at angle
        // -90 deg + 360 deg * i / count (clockwise from the top). Keep the geometry in sync with
        // IntegratedTouchView.ringIndexAt (centre = screen centre, radius from QuickRingRadius,
        // i.e. 0.30 * H at 100% size, capped at 0.34 * H).
        const float rcx = vp->Pos.x + W * 0.5f;
        const float rcy = vp->Pos.y + H * 0.5f;
        const float R = QuickRingRadius(H, quickScale);
        const float kTwoPi = 6.2831853f;
        // Slot grows with the slider, still capped so neighbouring slots do not overlap.
        const float slotSize = fminf(H * 0.169f * quickScale, kTwoPi * R / (float)count * 0.98f);
        const int fadeR = (int)(255.0f * sFade);
        dl->AddCircle(ImVec2(rcx, rcy), R, IM_COL32(230, 201, 122, (int)(120.0f * sFade)), 96, 2.0f);
        auto ringPos = [&](int i) {
            const float a = -1.5707963f + kTwoPi * (float)i / (float)count;
            return ImVec2(rcx + cosf(a) * R, rcy + sinf(a) * R);
        };
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < count; i++) {
                const bool isSel = (i == sel);
                if ((pass == 1) != isSel) {
                    continue;
                }
                const int item = gSaveContext.inventory.items[slots[i]];
                const float size = slotSize * (isSel ? 1.28f : 1.0f);
                const ImVec2 c = ringPos(i);
                const float rad = size * 0.5f;
                const int a = (int)((isSel ? 255.0f : 215.0f) * sFade);
                if (isSel) {
                    for (int g = 3; g >= 1; g--) {
                        dl->AddCircle(c, rad + (float)g * size * 0.04f, IM_COL32(255, 235, 170, (int)(40.0f * sFade)), 40, 2.0f);
                    }
                }
                dl->AddCircleFilled(c, rad, isSel ? IM_COL32(176, 138, 66, a) : IM_COL32(46, 36, 24, a), 40);
                dl->AddCircle(c, rad, isSel ? IM_COL32(255, 255, 255, fadeR) : IM_COL32(18, 13, 8, fadeR), 40, isSel ? 3.0f : 2.0f);
                dl->AddCircle(c, rad - size * 0.05f, IM_COL32(230, 201, 122, (int)((isSel ? 200.0f : 110.0f) * sFade)), 40, 1.2f);
                ImTextureID tex = GetItemTexture(item);
                if (tex) {
                    const float is = size * 0.70f;
                    dl->AddImage(tex, ImVec2(c.x - is * 0.5f, c.y - is * 0.5f), ImVec2(c.x + is * 0.5f, c.y + is * 0.5f),
                                 ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, fadeR));
                }
                int ammo = 0;
                bool full = false;
                if (GetAmmoInfo(item, &ammo, &full)) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "%d", ammo);
                    const float fs = size * 0.27f;
                    ImU32 col = IM_COL32(255, 255, 255, fadeR);
                    if (ammo == 0) {
                        col = IM_COL32(255, 90, 90, fadeR);
                    } else if (full) {
                        col = IM_COL32(120, 255, 120, fadeR);
                    }
                    DrawTextCentered(dl, buf, ImVec2(c.x + rad * 0.62f, c.y + rad * 0.72f), fs, col);
                }
            }
        }
        // Centre: name of the selected item and a hint
        const char* rname = GetItemName(gSaveContext.inventory.items[slots[sel]]);
        if (rname[0] != '\0') {
            DrawTextCentered(dl, rname, ImVec2(rcx, rcy - H * 0.01f), H * 0.056f, IM_COL32(255, 255, 255, fadeR));
        }
        DrawTextCentered(dl, "Tap item to use  |  Slide to select", ImVec2(rcx, rcy + H * 0.06f), H * 0.03f,
                         IM_COL32(230, 215, 170, (int)(210.0f * sFade)));
        DrawQuickSizeSlider(dl, vp->Pos, W, H, quickScale);
        return;
    }

    // Sort changed: the strip jumps straight to the item's new position, without sliding
    const bool sortByType = RemakeControls_IsSortByType();
    if (sortByType != sLastSortByType) {
        sLastSortByType = sortByType;
        sScrollValid = false;
    }

    // Slides to the selected item by the shortest path (the list wraps around, like L/R)
    if (!sScrollValid) {
        sScroll = (float)sel;
        sScrollValid = true;
    }
    float delta = (float)sel - sScroll;
    const float halfCount = 0.5f * (float)count;
    while (delta > halfCount) {
        delta -= (float)count;
    }
    while (delta < -halfCount) {
        delta += (float)count;
    }
    sScroll += delta * fminf(1.0f, dt * 16.0f);
    if (sScroll < 0.0f) {
        sScroll += (float)count;
    }
    if (sScroll >= (float)count) {
        sScroll -= (float)count;
    }

    // Proportional measures relative to screen height (values taken from the reference image, 1080p)
    const float cx = vp->Pos.x + W * 0.5f;
    const float cy = vp->Pos.y + H * 0.47f;
    const float slotBase = H * 0.168f * quickScale; // side of a regular slot (HUD size slider)
    const float spacing = QuickStripSpacing(W, H, quickScale); // distance between slot centers
                                       // (keep in sync with IntegratedTouchView.stripSpacing)

    auto drawSlot = [&](int pos) {
        const int idx = ((pos % count) + count) % count;
        const int item = gSaveContext.inventory.items[slots[idx]];
        const float d = fabsf((float)pos - sScroll);
        const float focus = fmaxf(0.0f, 1.0f - d); // 1 = at the center, 0 = one item or more away
        float alpha = 0.55f + 0.45f * focus;
        if (d > 2.0f) {
            alpha *= fmaxf(0.0f, 3.0f - d); // fades out at the ends of the strip
        }
        alpha *= sFade;
        if (alpha <= 0.01f) {
            return;
        }

        const float size = slotBase * (1.0f + 0.12f * focus);
        const float half = size * 0.5f;
        const ImVec2 c(cx + ((float)pos - sScroll) * spacing, cy);
        const ImVec2 mn(c.x - half, c.y - half);
        const ImVec2 mx(c.x + half, c.y + half);
        const float round = size * 0.05f;

        // Fill: dark brown on a regular slot, light gold on the selected one
        const int fr = (int)(46.0f + 130.0f * focus);
        const int fg = (int)(36.0f + 102.0f * focus);
        const int fb = (int)(24.0f + 42.0f * focus);
        dl->AddRectFilled(mn, mx, IM_COL32(fr, fg, fb, (int)(235.0f * alpha)), round);

        // Glow around the selected one
        if (focus > 0.01f) {
            for (int g = 3; g >= 1; g--) {
                const float o = (float)g * size * 0.025f;
                dl->AddRect(ImVec2(mn.x - o, mn.y - o), ImVec2(mx.x + o, mx.y + o),
                            IM_COL32(255, 255, 255, (int)(34.0f * focus * sFade)), round + o, 0, 2.0f);
            }
        }

        // Frame: dark border, inner fillet and ornamented corners
        const float inset = size * 0.04f;
        dl->AddRect(mn, mx, IM_COL32(18, 13, 8, (int)(255.0f * alpha)), round, 0, 2.0f);
        dl->AddRect(ImVec2(mn.x + inset, mn.y + inset), ImVec2(mx.x - inset, mx.y - inset),
                    IM_COL32(96, 78, 50, (int)(170.0f * alpha)), round, 0, 1.0f);
        const float cs = size * 0.07f;
        const ImU32 cornerCol = IM_COL32(120, 98, 62, (int)(220.0f * alpha));
        dl->AddRectFilled(ImVec2(mn.x + inset, mn.y + inset), ImVec2(mn.x + inset + cs, mn.y + inset + cs), cornerCol);
        dl->AddRectFilled(ImVec2(mx.x - inset - cs, mn.y + inset), ImVec2(mx.x - inset, mn.y + inset + cs), cornerCol);
        dl->AddRectFilled(ImVec2(mn.x + inset, mx.y - inset - cs), ImVec2(mn.x + inset + cs, mx.y - inset), cornerCol);
        dl->AddRectFilled(ImVec2(mx.x - inset - cs, mx.y - inset - cs), ImVec2(mx.x - inset, mx.y - inset), cornerCol);
        if (focus > 0.01f) {
            dl->AddRect(mn, mx, IM_COL32(255, 255, 255, (int)(255.0f * focus * sFade)), round, 0, 3.0f);
        }

        // Item icon
        ImTextureID tex = GetItemTexture(item);
        if (tex) {
            const float is = size * 0.74f;
            dl->AddImage(tex, ImVec2(c.x - is * 0.5f, c.y - is * 0.5f), ImVec2(c.x + is * 0.5f, c.y + is * 0.5f),
                         ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, (int)(255.0f * alpha)));
        }

        // Amount in the bottom-right corner of the slot
        int ammo = 0;
        bool full = false;
        if (GetAmmoInfo(item, &ammo, &full)) {
            char buf[8];
            snprintf(buf, sizeof(buf), "%d", ammo);
            const float fs = size * 0.27f;
            const int a = (int)(255.0f * alpha);
            ImU32 col = IM_COL32(255, 255, 255, a);
            if (ammo == 0) {
                col = IM_COL32(255, 90, 90, a);
            } else if (full) {
                col = IM_COL32(120, 255, 120, a);
            }
            const float tw = TextWidth(buf, fs);
            DrawTextCentered(dl, buf, ImVec2(mx.x - size * 0.07f - tw * 0.5f, mx.y - size * 0.07f - fs * 0.5f), fs, col);
        }
    };

    // Up to 7 visible slots (fewer if the inventory has fewer); the center one is drawn last
    const int base = (int)roundf(sScroll);
    int lo = -3;
    int hi = 3;
    if (count < 7) {
        lo = -((count - 1) / 2);
        hi = lo + count - 1;
    }
    for (int k = lo; k <= hi; k++) {
        if (fabsf((float)(base + k) - sScroll) >= 0.5f) {
            drawSlot(base + k);
        }
    }
    for (int k = lo; k <= hi; k++) {
        if (fabsf((float)(base + k) - sScroll) < 0.5f) {
            drawSlot(base + k);
        }
    }

    const int fadeA = (int)(255.0f * sFade);

    // Arrows on both sides of the selected slot
    {
        // Capped by the spacing so the arrows stay clear of the neighbouring
        // slots when the size slider is near its maximum.
        const float ax = fminf(slotBase * 0.80f, spacing * 0.62f);
        const float aw = slotBase * 0.08f;
        const float ah = slotBase * 0.20f;
        const ImU32 col = IM_COL32(255, 255, 255, fadeA);
        dl->AddTriangleFilled(ImVec2(cx - ax - aw, cy), ImVec2(cx - ax, cy - ah * 0.5f), ImVec2(cx - ax, cy + ah * 0.5f),
                              col);
        dl->AddTriangleFilled(ImVec2(cx + ax + aw, cy), ImVec2(cx + ax, cy - ah * 0.5f), ImVec2(cx + ax, cy + ah * 0.5f),
                              col);
    }

    // Name of the selected item
    const char* name = GetItemName(gSaveContext.inventory.items[slots[sel]]);
    if (name[0] != '\0') {
        DrawTextCentered(dl, name, ImVec2(cx, cy + H * 0.206f), H * 0.052f, IM_COL32(255, 255, 255, fadeA));
    }

    // Position bar: track with a marker that moves with the selected item
    {
        const float bw = H * 0.14f;
        const float bh = H * 0.008f;
        const float by = cy + H * 0.262f;
        const float left = cx - bw * 0.5f;
        dl->AddRectFilled(ImVec2(left, by - bh * 0.5f), ImVec2(left + bw, by + bh * 0.5f),
                          IM_COL32(255, 255, 255, (int)(45.0f * sFade)), bh * 0.5f);
        const float tw = bw * 0.2f;
        float t = 0.5f;
        if (count > 1) {
            t = fminf(1.0f, fmaxf(0.0f, sScroll / (float)(count - 1)));
        }
        const float tx = left + t * (bw - tw);
        dl->AddRectFilled(ImVec2(tx, by - bh * 0.5f), ImVec2(tx + tw, by + bh * 0.5f), IM_COL32(240, 200, 110, fadeA),
                          bh * 0.5f);
    }

    // Hint "Select" with prev/next arrows and the buttons bound to the
    // C-Left/C-Right carriers that pick the item (LB/RB by default).
    {
        const char* label = "Stick / Select";
        const float fs = H * 0.028f;
        const float r = H * 0.014f;
        const float gap = H * 0.012f;
        const float between = H * 0.006f;
        char prevKey[16], nextKey[16];
        snprintf(prevKey, sizeof(prevKey), "%s", BindingLabel(BTN_CLEFT, ButtonFamily(), "LB"));
        snprintf(nextKey, sizeof(nextKey), "%s", BindingLabel(BTN_CRIGHT, ButtonFamily(), "RB"));
        const float prevW = TextWidth(prevKey, fs * 0.85f);
        const float nextW = TextWidth(nextKey, fs * 0.85f);
        const float tw = TextWidth(label, fs);
        const float total = tw + gap + prevW + between + 4.0f * r + between + nextW;
        const float y = cy + H * 0.308f;
        const float startX = cx - total * 0.5f;
        DrawTextCentered(dl, label, ImVec2(startX + tw * 0.5f, y), fs, IM_COL32(255, 255, 255, fadeA));
        DrawTextCentered(dl, prevKey, ImVec2(startX + tw + gap + prevW * 0.5f, y), fs * 0.85f,
                         IM_COL32(255, 255, 255, fadeA));
        for (int i = 0; i < 2; i++) {
            const ImVec2 kc(startX + tw + gap + prevW + between + r + (float)i * (2.0f * r + between), y);
            dl->AddCircleFilled(kc, r, IM_COL32(255, 255, 255, (int)(235.0f * sFade)), 24);
            const float t = r * 0.5f;
            const float d = i == 0 ? -1.0f : 1.0f;
            dl->AddTriangleFilled(ImVec2(kc.x + d * t, kc.y), ImVec2(kc.x - d * t * 0.6f, kc.y - t),
                                  ImVec2(kc.x - d * t * 0.6f, kc.y + t), IM_COL32(30, 30, 30, fadeA));
        }
        DrawTextCentered(dl, nextKey,
                         ImVec2(startX + tw + gap + prevW + between + 4.0f * r + between + nextW * 0.5f, y),
                         fs * 0.85f, IM_COL32(255, 255, 255, fadeA));
    }

    // Sort: dots (one per mode, current one lit), mode name and a "Sort" hint with the Y key.
    // Position and sizes are H fractions, easy to adjust here.
    {
        const char* modeNames[2] = { "Default", "By Type" };
        const char* label = modeNames[sortByType ? 1 : 0];
        char hintBuf[64]; char useKey[16], cancelKey[16];
        snprintf(useKey, sizeof(useKey), "%s", BindingLabel(BTN_CUP, ButtonFamily(), "ZR"));
        snprintf(cancelKey, sizeof(cancelKey), "%s", BindingLabel(RemakeInputRouter_BackMask(), ButtonFamily(), "B"));
        snprintf(hintBuf, sizeof(hintBuf), "%s Use | %s Cancel | Sort", useKey, cancelKey);
        const char* hint = hintBuf;
        const float fs = H * 0.028f;
        const float r = H * 0.014f;
        const float dotR = H * 0.0045f;
        const float dotGap = H * 0.010f;
        const float gap = H * 0.012f;
        const float bigGap = H * 0.030f;
        const float y = cy + H * 0.352f;
        // Fixed width for the mode name: the line does not shift when the text changes
        const float labelW = fmaxf(TextWidth(modeNames[0], fs), TextWidth(modeNames[1], fs));
        const float hintW = TextWidth(hint, fs);
        const float dotsW = 4.0f * dotR + dotGap;
        const float total = dotsW + gap + labelW + bigGap + hintW + gap + 2.0f * r;
        float x = cx - total * 0.5f;

        for (int i = 0; i < 2; i++) {
            const bool on = (i == (sortByType ? 1 : 0));
            dl->AddCircleFilled(ImVec2(x + dotR + (float)i * (2.0f * dotR + dotGap), y), dotR,
                                IM_COL32(255, 255, 255, (int)((on ? 255.0f : 70.0f) * sFade)), 12);
        }
        x += dotsW + gap;
        DrawTextCentered(dl, label, ImVec2(x + labelW * 0.5f, y), fs, IM_COL32(255, 255, 255, fadeA));
        x += labelW + bigGap;
        DrawTextCentered(dl, hint, ImVec2(x + hintW * 0.5f, y), fs, IM_COL32(255, 255, 255, fadeA));
        x += hintW + gap;
        const ImVec2 kc(x + r, y);
        dl->AddCircleFilled(kc, r, IM_COL32(255, 255, 255, (int)(235.0f * sFade)), 24);
        // Sort is triggered by the jump carrier, so its key follows that
        // binding: the touch slot carrying SwordB on touch, the live
        // gamepad/keyboard binding otherwise, static preset with Auto off.
        char sortKey[16];
        snprintf(sortKey, sizeof(sortKey), "%s", BindingLabel(BTN_CDOWN, ButtonFamily(), "Y"));
        if (HudIconsFollowBinding() && TouchHud_IsActive()) {
            const int touchStyle = std::clamp(CVarGetInteger(CVAR_SETTING("TouchControls.Style"), 0), 0, 4);
            static const char* names[TouchHud::BindingCount] = { "A", "X", "LB", "Y", "D-Right", "C-Up", "LT", "B",
                                                                 "RB", "D-Up", "D-Down", "D-Left", "D-Right",
                                                                 "Start", "RT", "Map" };
            if (touchStyle == 4) {
                for (int i = 0; i < TouchHud::BindingCount; i++) {
                    if (CVarGetInteger(TouchHud::BindingCvar(touchStyle, i),
                                       TouchHud::DefaultAction(touchStyle, i)) == TouchHud::SwordB) {
                        snprintf(sortKey, sizeof(sortKey), "%s", names[i]);
                        break;
                    }
                }
            }
        }
        float sortFs = r * (sortKey[1] != '\0' ? 0.95f : 1.45f);
        if (TextWidth(sortKey, sortFs) > r * 1.8f) sortFs *= (r * 1.8f) / TextWidth(sortKey, sortFs);
        DrawTextCentered(dl, sortKey, kc, sortFs, IM_COL32(30, 30, 30, fadeA));
    }

    DrawQuickSizeSlider(dl, vp->Pos, W, H, quickScale);
}

// ---------------------------------------------------------------------------------------------------------------
// HUD button style: the controller symbol (Xbox / PlayStation / Switch) on the B (attack) and A (action) circles.
// The HUD tells us where the circles are (RemakeHud_SetB / SetA); the symbol is the gamepad button that is really
// bound to that N64 button right now, so it is always correct, even if the layout was changed.
// ---------------------------------------------------------------------------------------------------------------
namespace {
struct HudSlot {
    int x = -9999;
    int y = 0;
    int radius = 15;
    int alpha = 0;
    int stamp = -100;
};
HudSlot sHudB;
HudSlot sHudA;
HudSlot sHudStart;
HudSlot sHudC[3];
int sHudFrame = 0;

// Face index: 0 bottom, 1 right, 2 left, 3 top. With Auto
// (HudIconsFollowBinding, default on) every glyph follows the physical
// binding, A/B included; with Auto off the static preset glyphs apply
// (HudFace pair rule for A/B, static glyph per mask). One resolver,
// ResolveGlyph, decides for every surface.

// SDL button index of the first gamepad binding of an N64 button (SDL2 numbering: 9 LB, 10 RB, 11-14 D-pad
// up / down / left / right), or -1 when there is none.
int LiveSdlButton(CONTROLLERBUTTONS_T bitmask) {
    auto deck = Ship::Context::GetRawInstance()->GetControlDeck();
    auto controller = deck ? deck->GetControllerByPort(0) : nullptr;
    auto button = controller ? controller->GetButton(bitmask) : nullptr;
    if (!button) {
        return -1;
    }
    for (const auto& entry : button->GetAllButtonMappings()) {
        if (entry.second == nullptr || entry.second->GetMappingType() != MAPPING_TYPE_GAMEPAD) {
            continue;
        }
        int port = 0;
        int bit = 0;
        int sdlButton = 0;
        if (sscanf(entry.first.c_str(), "P%d-B%d-SDLB%d", &port, &bit, &sdlButton) == 3 && sdlButton >= 0) {
            return sdlButton;
        }
    }
    return -1;
}


struct Glyph {
    int face = -1;
    int dpad = -1;
    const char* text[3] = { nullptr, nullptr, nullptr }; // Xbox / PlayStation / Switch
    char custom[24] = {}; // keyboard / mouse physical name, when that is the binding
};

Glyph TextGlyph(const char* xbox, const char* play, const char* nintendo) {
    Glyph g;
    g.text[0] = xbox;
    g.text[1] = play;
    g.text[2] = nintendo;
    return g;
}

// Physical identity of a touch slot (key index in TouchHud::Keys) per touch style:
// the slot is the physical button, its bound action decides which HUD slot shows this glyph.
Glyph TouchSlotGlyph(int touchStyle, int index) {
    Glyph g;
    auto face = [&](int f) { g.face = f; return g; };
    auto dpad = [&](int d) { g.dpad = d; return g; };
    if (touchStyle == 4) { // ReDemake: a=A, b=X, cd=Y, l=B, cl=LB, z=LT, r=RB, fairy=RT, cr=right
        switch (index) {
            case 0: return face(0);
            case 1: return face(2);
            case 2: return TextGlyph("LB", "L1", "L");
            case 3: return face(3);
            case 4: return dpad(3);
            case 6: return TextGlyph("LT", "L2", "ZL");
            case 7: return face(1);
            case 8: return TextGlyph("RB", "R1", "R");
            case 14: return TextGlyph("RT", "R2", "ZR");
        }
    } else if (touchStyle == 2) { // GameCube: a=A, b=B, cl=Y, cr=X, cd=Z, z=L, r=R
        switch (index) {
            case 0: return face(0);
            case 1: return face(1);
            case 2: return face(3);
            case 3: return TextGlyph("RT", "R2", "ZR");
            case 4: return face(2);
            case 6: return TextGlyph("LB", "L1", "L");
            case 8: return TextGlyph("RB", "R1", "R");
        }
    } else if (touchStyle == 1) { // N64: C arrows are the physical buttons
        switch (index) {
            case 0: return face(0);
            case 1: return face(1);
            case 2: return dpad(2);
            case 3: return dpad(1);
            case 4: return dpad(3);
            case 5: return dpad(0);
            case 6: return TextGlyph("LT", "L2", "ZL");
            case 7: return TextGlyph("LB", "L1", "L");
            case 8: return TextGlyph("RB", "R1", "R");
        }
    } else { // Modern / default: a=A, b=B, cl=X, cd=Y, cr=ZR, z=ZL, l=L, r=R
        switch (index) {
            case 0: return face(0);
            case 1: return face(1);
            case 2: return face(2);
            case 3: return face(3);
            case 4: return TextGlyph("RT", "R2", "ZR");
            case 6: return TextGlyph("LT", "L2", "ZL");
            case 7: return TextGlyph("LB", "L1", "L");
            case 8: return TextGlyph("RB", "R1", "R");
        }
    }
    if (index >= 9 && index <= 12) {
        return dpad(index - 9);
    }
    if (index == 13) {
        return TextGlyph("Menu", "Opts", "+");
    }
    return g;
}

int HudFace(int which); // static A/B pair rule, defined below

// Glyph for an N64 button from the binding that is really used: gamepad first
// (SDL button or trigger/stick axis), then the touch slot bound to that action.
// Empty when nothing is bound (callers then show their fallback / "not bound").
Glyph ResolveLiveGlyph(CONTROLLERBUTTONS_T mask) {
    auto deck = Ship::Context::GetRawInstance()->GetControlDeck();
    auto controller = deck ? deck->GetControllerByPort(0) : nullptr;
    auto button = controller ? controller->GetButton(mask) : nullptr;
    if (button) {
        for (const auto& entry : button->GetAllButtonMappings()) {
            if (entry.second == nullptr || entry.second->GetMappingType() != MAPPING_TYPE_GAMEPAD) {
                continue;
            }
            int port = 0, bit = 0, sdl = 0;
            Glyph g;
            if (sscanf(entry.first.c_str(), "P%d-B%d-SDLB%d", &port, &bit, &sdl) == 3 && sdl >= 0) {
                if (sdl <= 3) { g.face = sdl; return g; }
                if (sdl >= 11 && sdl <= 14) { g.dpad = sdl - 11; return g; }
                switch (sdl) {
                    case 4: return TextGlyph("View", "Share", "-");
                    case 5: return TextGlyph("Guide", "PS", "Home");
                    case 6: return TextGlyph("Menu", "Opts", "+");
                    case 7: return TextGlyph("L3", "L3", "LS");
                    case 8: return TextGlyph("R3", "R3", "RS");
                    case 9: return TextGlyph("LB", "L1", "L");
                    case 10: return TextGlyph("RB", "R1", "R");
                    default: break;
                }
            }
            if (sscanf(entry.first.c_str(), "P%d-B%d-SDLA%d", &port, &bit, &sdl) == 3 && sdl >= 0) {
                switch (sdl) {
                    case 0: case 1: return TextGlyph("LS", "LS", "LS");
                    case 2: case 3: return TextGlyph("RS", "RS", "RS");
                    case 4: return TextGlyph("LT", "L2", "ZL");
                    case 5: return TextGlyph("RT", "R2", "ZR");
                    default: break;
                }
            }
        }
    }
    if (TouchHud_IsActive()) {
        const int touchStyle = std::clamp(CVarGetInteger(CVAR_SETTING("TouchControls.Style"), 0), 0, 4);
        // Manual Jump touch assignment is dynamic (JumpButton choice), not
        // a BindingCvar slot, so the loop below never found it and Jump
        // read "?" in the preview/strip even while touch jump worked.
        if (mask == BTN_CUSTOM_JUMP && CVarGetInteger(CVAR_ENHANCEMENT("ManualJump"), 0) != 0 &&
            touchStyle >= 1 && touchStyle <= 4) {
            const int jumpIndex =
                TouchHud::JumpIndex(touchStyle, CVarGetInteger(TouchHud::JumpCvar(touchStyle), 0));
            if (jumpIndex >= 0) {
                Glyph g = TouchSlotGlyph(touchStyle, jumpIndex);
                if (g.face >= 0 || g.dpad >= 0 || g.text[0] != nullptr) return g;
            }
        }
        for (int i = 0; i < TouchHud::BindingCount; i++) {
            const int action = CVarGetInteger(TouchHud::BindingCvar(touchStyle, i),
                                              TouchHud::DefaultAction(touchStyle, i));
            const uint32_t actionMask = TouchHud::ActionMask(action);
            const bool navi = mask == BTN_CUP && action == TouchHud::Navi;
            if (actionMask == (uint32_t)mask || navi) {
                Glyph g = TouchSlotGlyph(touchStyle, i);
                if (g.face >= 0 || g.dpad >= 0 || g.text[0] != nullptr) {
                    return g;
                }
            }
        }
    }
    // Keyboard / mouse bindings are real bindings too: a keyboard-only
    // player sees the key name instead of a fake gamepad glyph or "?".
    if (button) {
        for (const auto& entry : button->GetAllButtonMappings()) {
            if (entry.second == nullptr ||
                (entry.second->GetMappingType() != MAPPING_TYPE_KEYBOARD &&
                 entry.second->GetMappingType() != MAPPING_TYPE_MOUSE)) {
                continue;
            }
            const std::string name = entry.second->GetPhysicalInputName();
            if (!name.empty()) {
                Glyph g;
                snprintf(g.custom, sizeof(g.custom), "%s", name.c_str());
                return g;
            }
        }
    }
    return Glyph();
}


// Static preset glyph per mask, used when Auto is off: the HudFace pair
// for A/B (A/X in ReDemake, A/B elsewhere) and the preset names the HUD
// always fell back to for the rest. Custom ocarina notes use the
// Customize/ReDemake preset buttons.
Glyph StaticGlyph(CONTROLLERBUTTONS_T mask) {
    Glyph g;
    switch (mask) {
        case BTN_A: g.face = HudFace(1); return g;
        case BTN_B: g.face = HudFace(0); return g;
        case BTN_CDOWN: g.face = 3; return g;  // Y
        case BTN_CLEFT: g.face = 2; return g;  // X
        case BTN_CUP: return TextGlyph("RT", "R2", "ZR");
        case BTN_CRIGHT: return TextGlyph("RB", "R1", "R");
        case BTN_L: return TextGlyph("LB", "L1", "L");
        case BTN_R: return TextGlyph("RB", "R1", "R");
        case BTN_Z: return TextGlyph("LT", "L2", "ZL");
        case BTN_START: return TextGlyph("Menu", "Opts", "+");
        case BTN_CUSTOM_OCARINA_NOTE_D4: return TextGlyph("LB", "L1", "L");
        case BTN_CUSTOM_OCARINA_NOTE_F4: return TextGlyph("RB", "R1", "R");
        case BTN_CUSTOM_OCARINA_NOTE_A4: g.face = 3; return g; // Y
        case BTN_CUSTOM_OCARINA_NOTE_B4: g.face = 2; return g; // X
        case BTN_CUSTOM_OCARINA_NOTE_D5: g.face = 0; return g; // A
        case BTN_CUSTOM_SHOW_OCARINA_SONGS: return TextGlyph("L3", "L3", "LS");
        case BTN_DUP: g.dpad = 0; return g;
        case BTN_DDOWN: g.dpad = 1; return g;
        case BTN_DLEFT: g.dpad = 2; return g;
        case BTN_DRIGHT: g.dpad = 3; return g;
        case BTN_CUSTOM_JUMP: g.face = 3; return g; // Y
        default: return g;
    }
}

// The one resolver every HUD/UI surface goes through: Auto on = live
// binding, Auto off = static preset glyph.
Glyph ResolveGlyph(CONTROLLERBUTTONS_T mask) {
    return HudIconsFollowBinding() ? ResolveLiveGlyph(mask) : StaticGlyph(mask);
}

bool GlyphIsBound(const Glyph& g) {
    return g.face >= 0 || g.dpad >= 0 || g.text[0] != nullptr || g.custom[0] != '\0';
}

bool BindingIsBound(int mask) {
    return GlyphIsBound(ResolveLiveGlyph((CONTROLLERBUTTONS_T)mask));
}

// Face position (0 bottom, 1 right, 2 left, 3 top) the HUD shows for a
// mask through the resolver, or -1 when it is not a face button.
int LiveFaceButton(int mask) {
    return ResolveGlyph((CONTROLLERBUTTONS_T)mask).face;
}

const char* GlyphLabel(const Glyph& g, int family, const char* fallback) {
    static char buf[24];
    if (g.custom[0] != '\0') {
        snprintf(buf, sizeof(buf), "%s", g.custom);
        return buf;
    }
    if (g.face >= 0) {
        if (family == 1) {
            return g.face == 0 ? "Cross" : (g.face == 1 ? "Circle" : (g.face == 2 ? "Square" : "Triangle"));
        }
        if (family == 2) {
            return g.face == 0 ? "B" : (g.face == 1 ? "A" : (g.face == 2 ? "Y" : "X"));
        }
        return g.face == 0 ? "A" : (g.face == 1 ? "B" : (g.face == 2 ? "X" : "Y"));
    }
    if (g.dpad >= 0) {
        snprintf(buf, sizeof(buf), "D-%s", g.dpad == 0 ? "Up" : (g.dpad == 1 ? "Down" : (g.dpad == 2 ? "Left" : "Right")));
        return buf;
    }
    const char* text = g.text[family < 0 ? 0 : (family > 2 ? 2 : family)];
    return text != nullptr ? text : fallback;
}

// Label the HUD shows for a mask (live with Auto on, static preset with
// Auto off), in the chosen glyph family. With Auto on an unbound action
// reads "?" instead of pretending the fallback button works.
const char* BindingLabel(int mask, int family, const char* fallback) {
    const Glyph g = ResolveGlyph((CONTROLLERBUTTONS_T)mask);
    if (HudIconsFollowBinding() && !GlyphIsBound(g)) {
        return "?";
    }
    return GlyphLabel(g, family, fallback);
}

// Label of the physical binding itself, whatever Auto says; fallback
// (use "not bound") when nothing is bound. For the settings preview.
const char* LiveBindingLabel(int mask, int family, const char* fallback) {
    const Glyph g = ResolveLiveGlyph((CONTROLLERBUTTONS_T)mask);
    return GlyphIsBound(g) ? GlyphLabel(g, family, fallback) : fallback;
}

// Physical buttons bound to a mask, for the preview's conflict check:
// every gamepad button/axis mapping (per port, so two pads never clash)
// plus the touch slot bound to the action. Two important actions sharing
// one physical button is a real conflict the player should see, not a
// silent double-trigger.
struct PhysicalKey {
    char id[40];
    char name[20];
};
int CollectPhysicalKeys(CONTROLLERBUTTONS_T mask, int family, PhysicalKey* out, int maxOut) {
    int count = 0;
    auto add = [&](const char* id, const char* name) {
        for (int i = 0; i < count; i++) {
            if (strcmp(out[i].id, id) == 0) return;
        }
        if (count < maxOut) {
            snprintf(out[count].id, sizeof(out[count].id), "%s", id);
            snprintf(out[count].name, sizeof(out[count].name), "%s", name);
            count++;
        }
    };
    auto deck = Ship::Context::GetRawInstance()->GetControlDeck();
    auto controller = deck ? deck->GetControllerByPort(0) : nullptr;
    auto button = controller ? controller->GetButton(mask) : nullptr;
    if (button) {
        for (const auto& entry : button->GetAllButtonMappings()) {
            if (entry.second == nullptr || entry.second->GetMappingType() != MAPPING_TYPE_GAMEPAD) {
                continue;
            }
            int port = 0, bit = 0, sdl = 0;
            char id[40];
            if (sscanf(entry.first.c_str(), "P%d-B%d-SDLB%d", &port, &bit, &sdl) == 3 && sdl >= 0) {
                snprintf(id, sizeof(id), "pad%d-button%d", port, sdl);
                // Name through the same glyph the HUD would draw for it.
                Glyph g;
                if (sdl <= 3) g.face = sdl;
                else if (sdl >= 11 && sdl <= 14) g.dpad = sdl - 11;
                else if (sdl == 9) g = TextGlyph("LB", "L1", "L");
                else if (sdl == 10) g = TextGlyph("RB", "R1", "R");
                else if (sdl == 6) g = TextGlyph("Menu", "Opts", "+");
                else if (sdl == 4) g = TextGlyph("View", "Share", "-");
                else if (sdl == 7) g = TextGlyph("L3", "L3", "LS");
                else if (sdl == 8) g = TextGlyph("R3", "R3", "RS");
                add(id, GlyphIsBound(g) ? GlyphLabel(g, family, "button") : "button");
            } else if (sscanf(entry.first.c_str(), "P%d-B%d-SDLA%d", &port, &bit, &sdl) == 3 && sdl >= 0) {
                snprintf(id, sizeof(id), "pad%d-axis%d", port, sdl);
                const char* name = sdl == 4 ? (family == 1 ? "L2" : (family == 2 ? "ZL" : "LT"))
                                   : sdl == 5 ? (family == 1 ? "R2" : (family == 2 ? "ZR" : "RT"))
                                              : (sdl <= 1 ? "LS" : "RS");
                add(id, name);
            }
        }
    }
    if (button) {
        for (const auto& entry : button->GetAllButtonMappings()) {
            if (entry.second == nullptr ||
                (entry.second->GetMappingType() != MAPPING_TYPE_KEYBOARD &&
                 entry.second->GetMappingType() != MAPPING_TYPE_MOUSE)) {
                continue;
            }
            const std::string name = entry.second->GetPhysicalInputName();
            if (!name.empty()) {
                char id[40];
                snprintf(id, sizeof(id), "%s-%s",
                         entry.second->GetMappingType() == MAPPING_TYPE_KEYBOARD ? "key" : "mouse", name.c_str());
                add(id, name.c_str());
            }
        }
    }
    if (TouchHud_IsActive()) {
        const int touchStyle = std::clamp(CVarGetInteger(CVAR_SETTING("TouchControls.Style"), 0), 0, 4);
        for (int i = 0; i < TouchHud::BindingCount; i++) {
            const int action = CVarGetInteger(TouchHud::BindingCvar(touchStyle, i),
                                              TouchHud::DefaultAction(touchStyle, i));
            const bool navi = mask == BTN_CUP && action == TouchHud::Navi;
            if ((uint32_t)TouchHud::ActionMask(action) == (uint32_t)mask || navi) {
                char id[40];
                snprintf(id, sizeof(id), "touch-slot%d", i);
                const Glyph g = TouchSlotGlyph(touchStyle, i);
                add(id, GlyphIsBound(g) ? GlyphLabel(g, family, "touch button") : "touch button");
            }
        }
    }
    return count;
}

// Resolves the chosen style into the look to draw: which controller (1 Xbox, 2 PlayStation, 3 Switch) and whether
// the ReDemake light keys are used. ReDemake has its own layout option: Default (light keys), Xbox, Switch.
void ResolveLook(int style, int& look, bool& lightKeys) {
    (void)style; // the resolver reads the same CVars; one source of truth
    const GlyphLookInfo info = ResolveGlyphLook();
    look = info.family + 1; // 1 Xbox, 2 PlayStation, 3 Switch
    lightKeys = info.mode == 2;
}

int HudFace(int which) {
    // Static pair rule (Auto off, and the unbound fallback): ReDemake is
    // A/X, every other preset is A/B. With Auto on the live binding wins
    // instead, so B bound to X shows X in every preset.
    if (which != 0) {
        return 0; // A
    }
    return CVarGetInteger(CVAR_ENHANCEMENT("RemakeHudStyle"), 0) == 4 ? 2 : 1; // X in ReDemake, B elsewhere
}

struct FaceLook {
    const char* label; // nullptr = draw a PlayStation shape
    int shape;         // 0 = cross, 1 = circle, 2 = square, 3 = triangle
    unsigned char r, g, b;
};

FaceLook GetFaceLook(int style, int face) {
    static const FaceLook kXbox[4] = { { "A", 0, 0, 200, 50 },
                                       { "B", 0, 255, 40, 40 },
                                       { "X", 0, 40, 120, 255 },
                                       { "Y", 0, 255, 200, 0 } };
    static const FaceLook kPlay[4] = { { nullptr, 0, 110, 150, 255 },
                                       { nullptr, 1, 255, 90, 90 },
                                       { nullptr, 2, 240, 130, 200 },
                                       { nullptr, 3, 70, 215, 170 } };
    // The Switch pad has the same positions with different letters: bottom B, right A, left Y, top X.
    static const FaceLook kSwitch[4] = { { "B", 0, 250, 200, 0 },
                                         { "A", 0, 235, 35, 50 },
                                         { "Y", 0, 0, 185, 95 },
                                         { "X", 0, 0, 160, 225 } };
    face = face < 0 ? 0 : (face > 3 ? 3 : face);
    return style == 2 ? kPlay[face] : (style == 3 ? kSwitch[face] : kXbox[face]); // style 4 (ReDemake) = Xbox letters
}

void DrawFaceSymbol(ImDrawList* dl, ImVec2 c, float r, const FaceLook& look, float alpha, bool redemake = false,
                    int face = 0) {
    (void)look;
    (void)redemake;
    // Pause/dialog/C-slot icons use the exact same glyph as the diamond,
    // bottom strip and ocarina discs: family colours/shapes always show.
    DrawFaceGlyph(dl, c, r, face, alpha);
}

bool DrawKeyIcon(ImDrawList* dl, ImVec2 c, float r, int style, int kind, float alpha, bool ocarina = false);
void DrawHudSlot(const HudSlot& slot, int which, int style, bool pauseMode);
void DrawHudSlotImpl(const HudSlot& slot, int which, int style, bool pauseMode);
void DrawHudSlot(const HudSlot& slot, int which, int style, bool pauseMode) {
    DrawHudSlotImpl(slot, which, style, pauseMode);
}
void DrawHudSlotImpl(const HudSlot& slot, int which, int style, bool pauseMode) {
    if (slot.x < -1000 || slot.alpha <= 2 || sHudFrame - slot.stamp > 3) {
        return;
    }
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const HudMap map = GetHudMap();
    const ImVec2 c = map.At((float)slot.x, (float)slot.y);
    const float r = (float)slot.radius * map.unit;
    // The glyph replaces the vanilla circle at the same centre and size;
    // it is never an extra badge beside the button.
    const int kind = which == 0 ? 1 : (which == 1 ? 0 : 10);
    DrawKeyIcon(dl, c, r * 0.92f, style, kind, (float)slot.alpha / 255.0f);
    (void)pauseMode;
}

// Icon kinds, in the order of the message font glyphs 0x9F.. ([A] [B] [C] [L] [R] [Z] [C-Up] [C-Down] [C-Left] [C-Right])
// IK_BACK is appended after the message-font kinds so their numbering is
// unchanged: it is the contextual Back button (physical B), resolved through
// the input router's carrier, never the LB/L glyph IK_L would draw.
enum IconKind { IK_A, IK_B, IK_C, IK_L, IK_R, IK_Z, IK_CUP, IK_CDOWN, IK_CLEFT, IK_CRIGHT, IK_START, IK_BACK,
                IK_COUNT };

// Draws the controller symbol for an N64 button through the one resolver
// (live binding with Auto on, static preset with Auto off). Returns false
// for kinds that have no symbol (the original is kept).
// D-pad badge: a plus-shaped pad with one arm lit. dir: 0 up, 1 down, 2 left, 3 right.
void DrawDpadSymbol(ImDrawList* dl, ImVec2 c, float r, int dir, float alpha, bool redemake) {
    (void)redemake;
    dl->AddCircleFilled(c, r, ThemeDisc(alpha), 24);
    dl->AddCircle(c, r, ThemeRing(alpha), 24, fmaxf(1.0f, r * 0.13f));
    const ImU32 base = GlyphThemeWhite() ? IM_COL32(175, 175, 175, (int)(255.0f * alpha))
                                         : IM_COL32(105, 105, 112, (int)(255.0f * alpha));
    const ImU32 lit = ThemeInk(alpha);
    const float k = r * 0.66f; // arm length
    const float w = r * 0.21f; // half width
    const ImVec2 mn[4] = { ImVec2(c.x - w, c.y - k), ImVec2(c.x - w, c.y), ImVec2(c.x - k, c.y - w), ImVec2(c.x, c.y - w) };
    const ImVec2 mx[4] = { ImVec2(c.x + w, c.y), ImVec2(c.x + w, c.y + k), ImVec2(c.x, c.y + w), ImVec2(c.x + k, c.y + w) };
    for (int i = 0; i < 4; i++) {
        dl->AddRectFilled(mn[i], mx[i], i == dir ? lit : base, w * 0.35f);
    }
}

bool DrawKeyIcon(ImDrawList* dl, ImVec2 c, float r, int style, int kind, float alpha, bool ocarina) {
    static const CONTROLLERBUTTONS_T kMask[IK_COUNT] = { BTN_A,     BTN_B,     0,         BTN_L,  BTN_R,    BTN_Z,
                                                         BTN_CUP,   BTN_CDOWN, BTN_CLEFT, BTN_CRIGHT, BTN_START, 0 };
    if (kind < 0 || kind >= IK_COUNT || kind == IK_C) {
        return false;
    }
    int look;
    bool redemake;
    ResolveLook(style, look, redemake);
    const int family = look - 1; // 0 Xbox, 1 PlayStation, 2 Switch
    Glyph glyph;
    if (ocarina && (kind == IK_CUP || kind == IK_CDOWN || kind == IK_CLEFT || kind == IK_CRIGHT) &&
        CVarGetInteger(CVAR_SETTING("CustomOcarina.Dpad"), 0) != 0) {
        // D-pad ocarina notes read the D-pad bindings themselves, so a
        // rebound direction shows its real button, not a forced D-pad arm.
        static const CONTROLLERBUTTONS_T kDpadMask[4] = { BTN_DUP, BTN_DDOWN, BTN_DLEFT, BTN_DRIGHT };
        glyph = ResolveGlyph(kDpadMask[kind == IK_CUP ? 0 : (kind == IK_CDOWN ? 1 : (kind == IK_CLEFT ? 2 : 3))]);
    } else if (kind == IK_BACK) {
        // Back rides the BTN_L carrier while the router is active, but the
        // physical button is B: resolve that carrier's live binding, and
        // with Auto off fall back to the B face, never LB/L.
        glyph = ResolveGlyph((CONTROLLERBUTTONS_T)RemakeInputRouter_BackMask());
        if (!HudIconsFollowBinding() && RemakeInputRouter_Active()) {
            glyph = Glyph();
            glyph.face = 1; // physical B (right face)
        }
    } else if (kMask[kind] != 0) {
        // A/B included: Auto on shows the bound button (B->X shows X in
        // pause, dialog and C slots too), Auto off the static pair.
        glyph = ResolveGlyph(kMask[kind]);
    }
    if (glyph.face >= 0) {
        DrawFaceSymbol(dl, c, r, GetFaceLook(look, glyph.face), alpha, redemake, glyph.face);
        return true;
    }
    if (glyph.dpad >= 0) {
        DrawDpadSymbol(dl, c, r, glyph.dpad, alpha, redemake);
        return true;
    }
    const char* text = glyph.custom[0] != '\0' ? glyph.custom
                                                 : glyph.text[family < 0 ? 0 : (family > 2 ? 2 : family)];
    if (text == nullptr && HudIconsFollowBinding()) {
        text = "?"; // unbound: say so instead of showing a button that does nothing
    }
    if (text == nullptr) {
        // Auto off: neutral static default for this N64 button.
        static const char* kNames[IK_COUNT][3] = {
            { "A", "A", "A" },       { "B", "B", "B" },       { "", "", "" },      { "LB", "L1", "L" },
            { "RB", "R1", "R" },     { "LT", "L2", "ZL" },    { "RT", "R2", "ZR" }, { "Y", "Y", "Y" },
            { "X", "X", "X" },       { "RB", "R1", "R" },     { "Menu", "Opts", "+" }, { "B", "B", "B" },
        };
        text = kNames[kind][family < 0 ? 0 : (family > 2 ? 2 : family)];
    }
    if (text[0] == 0) {
        return false;
    }
    ImFont* font = ImGui::GetFont();
    float fs = r * 1.05f;
    ImVec2 ts = font->CalcTextSizeA(fs, 1000.0f, 0.0f, text);
    if (ts.x > r * 2.7f) {
        fs *= (r * 2.7f) / ts.x;
        ts = font->CalcTextSizeA(fs, 1000.0f, 0.0f, text);
    }
    const float hw = fmaxf(r, ts.x * 0.5f + r * 0.35f);
    const ImVec2 mn(c.x - hw, c.y - r * 0.85f);
    const ImVec2 mx(c.x + hw, c.y + r * 0.85f);
    const int a = (int)(255.0f * alpha);
    (void)redemake;
    dl->AddRectFilled(mn, mx, ThemeDisc(alpha), r * 0.85f);
    dl->AddRect(mn, mx, redemake ? ThemeRing(alpha) : GlyphAccent(3, alpha), r * 0.85f, 0, fmaxf(1.0f, r * 0.13f));
    dl->AddText(font, fs, ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), ThemeInk(alpha), text);
    return true;
}

void DrawHudButtons() {
    const int style = CVarGetInteger(CVAR_ENHANCEMENT("RemakeHudStyle"), 0);
    sHudFrame++;
    if (TouchMenu_PauseActive()) {
        return; // native touch pause: Back/OK chrome replaces the pause HUD badges
    }
    if (!IconsActive() || sMenuOpen || gPlayState == nullptr) {
        return;
    }
    const bool paused = gPlayState->pauseCtx.state != 0 || gPlayState->pauseCtx.debugState != 0;
    if (!paused && RemakeControls_IsCornerHidden()) {
        return;
    }
    if (gSaveContext.gameMode != GAMEMODE_NORMAL) {
        return;
    }
    // One guide owner in pause: Tabbed/TabbedRemake footers own A/B/Start there,
    // so the HUD badges stay off instead of doubling the same verbs.
    const bool pauseOwnsGuide =
        paused && CVarGetInteger(CVAR_ENHANCEMENT("TabbedPauseMenu"), 0) != 0;
    if (!pauseOwnsGuide && (paused || !HudRemake_HideAB())) {
        DrawHudSlot(sHudB, 0, style, paused);
        DrawHudSlot(sHudA, 1, style, paused);
    }
    if (!paused) {
        // C item slots keep their item icon; the bound glyph sits inside the
        // same slot (top centre), never as a separate button outside it.
        const int cKind[3] = { IK_CLEFT, IK_CDOWN, IK_CRIGHT };
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        const HudMap map = GetHudMap();
        for (int i = 0; i < 3; i++) {
            const HudSlot& slot = sHudC[i];
            if (slot.x < -1000 || slot.alpha <= 2 || sHudFrame - slot.stamp > 3) {
                continue;
            }
            const ImVec2 c = map.At((float)slot.x, (float)slot.y);
            const float r = (float)slot.radius * map.unit;
            DrawKeyIcon(dl, ImVec2(c.x, c.y - r * 0.58f), r * 0.36f, style, cKind[i],
                        (float)slot.alpha / 255.0f);
        }
    }
    if (paused && !pauseOwnsGuide) {
        DrawHudSlot(sHudStart, 2, style, true);
    }
}
} // namespace

extern "C" int RemakeHud_Style(void) {
    return CVarGetInteger(CVAR_ENHANCEMENT("RemakeHudStyle"), 0);
}

// 1 when button icons are drawn at all: a chosen style, or Original with
// Auto on (N64 discs, live glyph). Game code uses this instead of
// RemakeHud_Style() != 0 so Original + Auto is not silently vanilla.
extern "C" int RemakeHud_IconsActive(void) {
    return IconsActive() ? 1 : 0;
}

// Label for an N64/custom mask through the one resolver, for pause and
// other C surfaces (TabbedRemake/tabbed chips and footers, assign chips, song
// menu). Auto on: live binding, "?" when unbound. Auto off: static
// preset. The returned pointer may be a shared buffer: copy it at once.
struct BindingConflictLine { char text[96]; };

// --- File select HD layer (vector, native resolution) ----------------------------------------------------
// The remake file select is queued as vector primitives in 320x240 units and
// rasterized here at the real window resolution (ImGui draw list), so text,
// logo, mode artwork and portraits stay sharp on HD screens instead of the
// N64 font texture scaled up. Game code only queues; drawing is GUI-pass.
namespace {
struct FsPrim {
    int kind; // 0 rect, 1 border, 2 text, 3 triangle, 4 circle fill, 5 circle border, 6 line
    float x0, y0, x1, y1, x2, y2, radius, size;
    int r, g, b, a, align;
    char text[96];
};
std::mutex sFsMutex;
std::vector<FsPrim> sFsBack;
std::vector<FsPrim> sFsFront;
std::chrono::steady_clock::time_point sFsPublished;
bool sFsActive = false;
void FsPush(const FsPrim& prim) {
    std::lock_guard<std::mutex> lock(sFsMutex);
    if (sFsBack.size() < 4096) {
        sFsBack.push_back(prim);
    }
}
} // namespace

extern "C" void RemakeFs_Begin(void) {
    std::lock_guard<std::mutex> lock(sFsMutex);
    sFsBack.clear();
    sFsActive = true;
}
extern "C" void RemakeFs_Rect(float x0, float y0, float x1, float y1, float radius, int r, int g, int b, int a) {
    if (a > 2 && x1 > x0 && y1 > y0) FsPush({ 0, x0, y0, x1, y1, 0, 0, radius, 0, r, g, b, a, 0, {} });
}
extern "C" void RemakeFs_Border(float x0, float y0, float x1, float y1, float radius, int r, int g, int b, int a) {
    if (a > 2 && x1 > x0 && y1 > y0) FsPush({ 1, x0, y0, x1, y1, 0, 0, radius, 0, r, g, b, a, 0, {} });
}
extern "C" void RemakeFs_Tri(float x0, float y0, float x1, float y1, float x2, float y2, int r, int g, int b, int a) {
    if (a > 2) FsPush({ 3, x0, y0, x1, y1, x2, y2, 0, 0, r, g, b, a, 0, {} });
}
extern "C" void RemakeFs_Circle(float cx, float cy, float radius, int filled, int r, int g, int b, int a) {
    if (a > 2 && radius > 0) FsPush({ filled ? 4 : 5, cx, cy, 0, 0, 0, 0, radius, 0, r, g, b, a, 0, {} });
}
extern "C" void RemakeFs_Line(float x0, float y0, float x1, float y1, float width, int r, int g, int b, int a) {
    if (a > 2) FsPush({ 6, x0, y0, x1, y1, 0, 0, width, 0, r, g, b, a, 0, {} });
}
extern "C" void RemakeFs_Text(const char* text, float x, float y, float height, int align, int r, int g, int b, int a) {
    if (text == nullptr || a <= 2) return;
    FsPrim prim = { 2, x, y, 0, 0, 0, 0, 0, height, r, g, b, a, align, {} };
    snprintf(prim.text, sizeof(prim.text), "%s", text);
    FsPush(prim);
}
extern "C" float RemakeFs_TextWidth(const char* text, float height) {
    if (text == nullptr || ImGui::GetCurrentContext() == nullptr) return 0.0f;
    ImFont* font = ImGui::GetFont();
    if (font == nullptr || ImGui::GetFontSize() <= 0) return 0.0f;
    const float unit = GetHudMap().unit;
    if (unit <= 0) return 0.0f;
    return ImGui::CalcTextSize(text).x * (height * unit) / ImGui::GetFontSize() / unit;
}
namespace {
void PublishFileSelectHd() {
    std::lock_guard<std::mutex> lock(sFsMutex);
    if (sFsActive) {
        sFsFront.swap(sFsBack);
        sFsBack.clear();
        sFsPublished = std::chrono::steady_clock::now();
        sFsActive = false;
    }
}
void DrawFileSelectHd() {
    std::vector<FsPrim> prims;
    {
        std::lock_guard<std::mutex> lock(sFsMutex);
        if (std::chrono::steady_clock::now() - sFsPublished > std::chrono::milliseconds(150)) return;
        prims = sFsFront;
    }
    if (prims.empty() || sMenuOpen) return;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    if (vp == nullptr || vp->Size.y <= 1.0f) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const HudMap map = GetHudMap();
    const float unit = map.unit;
    for (const FsPrim& p : prims) {
        const ImU32 col = IM_COL32(p.r, p.g, p.b, p.a > 255 ? 255 : p.a);
        switch (p.kind) {
            case 0:
                dl->AddRectFilled(map.At(p.x0, p.y0), map.At(p.x1, p.y1), col, p.radius * unit);
                break;
            case 1:
                dl->AddRect(map.At(p.x0, p.y0), map.At(p.x1, p.y1), col, p.radius * unit, 0,
                            fmaxf(1.0f, unit * 0.55f));
                break;
            case 2: {
                ImFont* font = ImGui::GetFont();
                const float fs = p.size * unit;
                float w = ImGui::CalcTextSize(p.text).x * fs / ImGui::GetFontSize();
                ImVec2 pos = map.At(p.x0, p.y0);
                if (p.align == 1) pos.x -= w * 0.5f;
                else if (p.align == 2) pos.x -= w;
                dl->AddText(font, fs, ImVec2(pos.x + unit * 0.35f, pos.y + unit * 0.35f),
                            IM_COL32(0, 0, 0, p.a > 200 ? 200 : p.a), p.text);
                dl->AddText(font, fs, pos, col, p.text);
                break;
            }
            case 3:
                dl->AddTriangleFilled(map.At(p.x0, p.y0), map.At(p.x1, p.y1), map.At(p.x2, p.y2), col);
                break;
            case 4:
                dl->AddCircleFilled(map.At(p.x0, p.y0), p.radius * unit, col, 32);
                break;
            case 5:
                dl->AddCircle(map.At(p.x0, p.y0), p.radius * unit, col, 32, fmaxf(1.0f, unit * 0.6f));
                break;
            case 6:
                dl->AddLine(map.At(p.x0, p.y0), map.At(p.x1, p.y1), col, fmaxf(1.0f, p.radius * unit));
                break;
        }
    }
}
} // namespace

int CollectBindingConflicts(BindingConflictLine* conflicts, int maxConflicts);
extern "C" const char* RemakeHud_BindingLabel(int mask, const char* fallback) {
    return BindingLabel(mask, ButtonFamily(), fallback);
}

extern "C" int RemakeHud_BindingConflictSummary(char* buf, int bufSize) {
    BindingConflictLine conflicts[8];
    const int count = CollectBindingConflicts(conflicts, 8);
    if (buf != nullptr && bufSize > 0) {
        if (count == 0) {
            snprintf(buf, (size_t)bufSize, "Auto HUD %s | no conflicts", HudIconsFollowBinding() ? "ON" : "OFF");
        } else if (count == 1) {
            snprintf(buf, (size_t)bufSize, "%s", conflicts[0].text);
        } else {
            snprintf(buf, (size_t)bufSize, "%s (+%d)", conflicts[0].text, count - 1);
        }
    }
    return count;
}

// Label for an ocarina note (0 D4 .. 4 D5) in the preset that is really
// active: D-pad ocarina reads the D-pad bindings, Customize/ReDemake the
// custom note bindings, Standard the A/C bindings.
extern "C" const char* RemakeHud_NoteLabel(int note, const char* fallback) {
    if (note < 0 || note > 4) {
        return fallback;
    }
    static const int kDpadMask[5] = { BTN_A, BTN_DDOWN, BTN_DRIGHT, BTN_DLEFT, BTN_DUP };
    if (note > 0 && CVarGetInteger(CVAR_SETTING("CustomOcarina.Dpad"), 0) != 0) {
        return BindingLabel(kDpadMask[note], ButtonFamily(), fallback);
    }
    return BindingLabel(NoteMask(note), ButtonFamily(), fallback != nullptr ? fallback : NoteFallback(note));
}

// 0 = Xbox, 1 = PlayStation, 2 = Nintendo (see ButtonFamily above).
extern "C" int RemakeHud_ButtonFamily(void) {
    return ButtonFamily();
}

extern "C" int RemakeHud_ButtonColor(int which, unsigned char* rgb) {
    const int style = RemakeHud_Style();
    if (style <= 0 || style == 4 || rgb == nullptr) {
        return 0;
    }
    const int face = LiveFaceButton(which == 0 ? BTN_B : BTN_A);
    if (face < 0) {
        return 0; // bound to a non-face button: no face colour to tint with
    }
    const FaceLook look = GetFaceLook(style, face);
    rgb[0] = look.r;
    rgb[1] = look.g;
    rgb[2] = look.b;
    return 1;
}

extern "C" void RemakeHud_SetB(int cx, int cy, int radius, int alpha) {
    sHudB = { cx, cy, radius, alpha, sHudFrame };
}

extern "C" void RemakeHud_SetA(int cx, int cy, int radius, int alpha) {
    sHudA = { cx, cy, radius, alpha, sHudFrame };
}

extern "C" void RemakeHud_SetStart(int cx, int cy, int radius, int alpha) {
    sHudStart = { cx, cy, radius, alpha, sHudFrame };
}

extern "C" void RemakeHud_SetC(int slot, int cx, int cy, int radius, int alpha) {
    if (slot >= 0 && slot < 3) {
        sHudC[slot] = { cx, cy, radius, alpha, sHudFrame };
    }
}

// Icons asked for by the game code (dialog text, ocarina notes). The game code must NOT touch ImGui, so it only queues
// them here; RemakeControlsOverlay_Draw draws them from the GUI pass. The queue is double buffered: the game fills the
// back list during Play_Draw, RemakeHud_BeginFrame (start of Play_DrawOverlayElements) publishes it.
namespace {
struct QueuedIcon {
    int kind, x, y, size, alpha;
    char text[32]; // kind -1 = plain text (height = size)
    unsigned char r, g, b;
};
std::mutex sIconMutex;
std::vector<QueuedIcon> sIconBack;
std::vector<QueuedIcon> sIconFront;
std::chrono::steady_clock::time_point sIconPublished;

void DrawQueuedIcons() {
    const int style = RemakeHud_Style();
    std::vector<QueuedIcon> icons;
    {
        std::lock_guard<std::mutex> lock(sIconMutex);
        // Stale after 150 ms (dialog closed, game paused, no more Play_Draw): draw nothing.
        if (std::chrono::steady_clock::now() - sIconPublished > std::chrono::milliseconds(150)) {
            return;
        }
        icons = sIconFront;
    }
    if (!IconsActive() || sMenuOpen || icons.empty()) {
        return;
    }
    ImGuiViewport* vp = ImGui::GetMainViewport();
    if (vp == nullptr || vp->Size.y <= 1.0f) {
        return;
    }
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const HudMap map = GetHudMap();
    const float unit = map.unit;
    for (const QueuedIcon& ic : icons) {
        if (ic.kind >= 0x100 && ic.kind < 0x200) {
            // Page arrow of the pause screen: cover the N64 letter with a disc, then the key on top
            const float rr = (float)ic.size * 0.5f * 0.92f * unit;
            const ImVec2 cc = map.At((float)ic.x + (float)ic.size * 0.5f, (float)ic.y + (float)ic.size * 0.5f);
            dl->AddCircleFilled(cc, rr * 1.18f, IM_COL32(70, 82, 115, ic.alpha), 20);
            DrawKeyIcon(dl, cc, rr, style, ic.kind - 0x100, (float)ic.alpha / 255.0f);
            continue;
        }
        if (ic.kind < 0) {
            ImFont* font = ImGui::GetFont();
            const float fs = (float)ic.size * unit;
            const ImVec2 p = map.At((float)ic.x, (float)ic.y);
            const int a = ic.alpha;
            dl->AddText(font, fs, ImVec2(p.x + 1.5f, p.y + 1.5f), IM_COL32(0, 0, 0, a), ic.text);
            dl->AddText(font, fs, p, IM_COL32(ic.r, ic.g, ic.b, a), ic.text);
            continue;
        }
        const float r = (float)ic.size * 0.5f * 0.92f * unit;
        const ImVec2 c = map.At((float)ic.x + (float)ic.size * 0.5f, (float)ic.y + (float)ic.size * 0.5f);
        DrawKeyIcon(dl, c, r, style, ic.kind & 0xFF, (float)ic.alpha / 255.0f, ic.kind >= 0x200);
    }
}
} // namespace

// Called by the game code to place the symbol of an N64 button at a HUD position (320x240 units, top-left x/y and
// size). Returns 1 when the symbol will be drawn by the overlay (the caller skips the original glyph).
extern "C" int RemakeHud_Icon(int kind, int x, int y, int size, int alpha) {
    if (!IconsActive() || (kind & 0xFF) < 0 || (kind & 0xFF) >= IK_COUNT || (kind & 0xFF) == IK_C || alpha <= 2) {
        return 0;
    }
    std::lock_guard<std::mutex> lock(sIconMutex);
    if (sIconBack.size() < 256) {
        QueuedIcon ic = {};
        ic.kind = kind;
        ic.x = x;
        ic.y = y;
        ic.size = size;
        ic.alpha = alpha;
        sIconBack.push_back(ic);
    }
    return 1;
}

// Plain text next to the icons (file select prompts). Returns 1 when the style is on.
extern "C" int RemakeHud_Text(const char* text, int x, int y, int height, int alpha, int r, int g, int b) {
    if (!IconsActive() || text == nullptr || alpha <= 2) {
        return 0;
    }
    std::lock_guard<std::mutex> lock(sIconMutex);
    if (sIconBack.size() < 256) {
        QueuedIcon ic = {};
        ic.kind = -1;
        ic.x = x;
        ic.y = y;
        ic.size = height;
        ic.alpha = alpha;
        ic.r = (unsigned char)r;
        ic.g = (unsigned char)g;
        ic.b = (unsigned char)b;
        snprintf(ic.text, sizeof(ic.text), "%s", text);
        sIconBack.push_back(ic);
    }
    return 1;
}

namespace { void PublishFileSelectHd(); }
extern "C" void RemakeHud_BeginFrame(void) {
    std::lock_guard<std::mutex> lock(sIconMutex);
    sIconFront.swap(sIconBack);
    sIconBack.clear();
    sIconPublished = std::chrono::steady_clock::now();
    PublishFileSelectHd();
}

int CollectBindingConflicts(BindingConflictLine* conflicts, int maxConflicts) {
    static const struct { int mask; const char* name; } kActions[] = {
        { BTN_A, "A" }, { BTN_B, "B" }, { BTN_CLEFT, "C-Left" }, { BTN_CRIGHT, "C-Right" },
        { BTN_CUP, "C-Up" }, { BTN_CDOWN, "C-Down" }, { BTN_L, "L" }, { BTN_R, "R" },
        { BTN_Z, "Z" }, { BTN_START, "Start" },
        { BTN_DUP, "D-Up" }, { BTN_DDOWN, "D-Down" }, { BTN_DLEFT, "D-Left" }, { BTN_DRIGHT, "D-Right" },
        { BTN_CUSTOM_SHOW_OCARINA_SONGS, "Show Ocarina Songs" },
        { BTN_CUSTOM_JUMP, "Manual Jump" }, { BTN_CUSTOM_MAP, "Map" },
    };
    constexpr int kActionCount = (int)(sizeof(kActions) / sizeof(kActions[0]));
    PhysicalKey keys[kActionCount][8];
    int keyCounts[kActionCount];
    const int family = ButtonFamily();
    for (int i = 0; i < kActionCount; i++) {
        keyCounts[i] = CollectPhysicalKeys((CONTROLLERBUTTONS_T)kActions[i].mask, family, keys[i], 8);
    }
    int conflictCount = 0;
    for (int i = 0; i < kActionCount && conflictCount < maxConflicts; i++) {
        for (int j = i + 1; j < kActionCount && conflictCount < maxConflicts; j++) {
            for (int a = 0; a < keyCounts[i]; a++) {
                bool shared = false;
                for (int b = 0; b < keyCounts[j]; b++) {
                    if (strcmp(keys[i][a].id, keys[j][b].id) == 0) shared = true;
                }
                if (shared) {
                    snprintf(conflicts[conflictCount].text, sizeof(conflicts[0].text),
                             "Conflict: %s and %s both use %s", kActions[i].name, kActions[j].name,
                             keys[i][a].name);
                    conflictCount++;
                }
            }
        }
    }
    return conflictCount;
}

// Live preview for Settings > Controls > Button Icons. Deliberately
// short: diamond + three readable lines (style/theme, B and C-Left as
// they resolve now, Auto state/conflicts). The old preview stacked
// every button in fixed-pixel rows that overlapped at menu font scale.
// Full detail lives in the collapsed "All buttons" section below.
void RemakeHud_DrawIconPreview() {
    const int family = ButtonFamily();
    const bool follow = HudIconsFollowBinding();
    BindingConflictLine conflicts[8];
    const int conflictCount = CollectBindingConflicts(conflicts, 8);
    const float lineH = ImGui::GetTextLineHeightWithSpacing();
    float avail = ImGui::GetContentRegionAvail().x;
    if (avail < 220.0f) avail = 220.0f;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(avail, lineH * 3.0f));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 textCol = ImGui::GetColorU32(ImGuiCol_Text);
    const ImU32 dimCol = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    // Diamond with the point A really resolves to highlighted.
    const float d = fminf(19.0f, lineH * 0.82f);
    const float r = d * 0.55f;
    const ImVec2 dc(origin.x + d + r + 4.0f, origin.y + lineH * 1.5f);
    const ImVec2 offs[4] = { ImVec2(0.0f, d), ImVec2(d, 0.0f), ImVec2(-d, 0.0f), ImVec2(0.0f, -d) };
    const int aFace = LiveFaceButton(BTN_A);
    const int active = (aFace >= 0 && aFace <= 3) ? aFace : 0;
    const ImVec2 bc(dc.x + offs[active].x, dc.y + offs[active].y);
    DrawReferencePill(dl, ImVec2(bc.x - r - 3.0f, bc.y - r - 3.0f), ImVec2(bc.x + r + 52.0f, bc.y + r + 3.0f), 1.0f);
    for (int i = 0; i < 4; i++) {
        DrawReferenceFaceGlyph(dl, ImVec2(dc.x + offs[i].x, dc.y + offs[i].y), i == active ? r + 2.0f : r, i, 1.0f,
                               i == active);
    }
    DrawTextCentered(dl, "Check", ImVec2(bc.x + r + 27.0f, bc.y), 13.0f, ThemeInk(1.0f));
    const int style = CVarGetInteger(CVAR_ENHANCEMENT("RemakeHudStyle"), 0);
    const int layout = CVarGetInteger(CVAR_ENHANCEMENT("RemakeHudLayout"), 0);
    const char* name = style == 0   ? "Original (N64)"
                       : style == 1 ? "Xbox"
                       : style == 2 ? "PlayStation"
                       : style == 3 ? "Switch"
                       : layout == 0 ? "ReDemake"
                       : layout == 1 ? "ReDemake Xbox"
                       : layout == 2 ? "ReDemake PlayStation"
                                     : "ReDemake Switch";
    char line1[96], line2[96], line3[96];
    snprintf(line1, sizeof(line1), "%s | %s theme", name, GlyphThemeWhite() ? "White" : "Black");
    char bLab[24], cLab[24];
    snprintf(bLab, sizeof(bLab), "%s",
             follow ? LiveBindingLabel(BTN_B, family, "not bound") : BindingLabel(BTN_B, family, "B"));
    snprintf(cLab, sizeof(cLab), "%s",
             follow ? LiveBindingLabel(BTN_CLEFT, family, "not bound") : BindingLabel(BTN_CLEFT, family, "X"));
    snprintf(line2, sizeof(line2), "B -> %s  |  C-Left -> %s", bLab, cLab);
    if (conflictCount == 0) {
        snprintf(line3, sizeof(line3), "Auto %s | No conflicts", follow ? "ON" : "OFF");
    } else {
        snprintf(line3, sizeof(line3), "Auto %s | %d conflict%s (see All buttons)", follow ? "ON" : "OFF",
                 conflictCount, conflictCount == 1 ? "" : "s");
    }
    const float tx = origin.x + d * 2.0f + r * 2.0f + 64.0f;
    dl->AddText(ImVec2(tx, origin.y), textCol, line1);
    dl->AddText(ImVec2(tx, origin.y + lineH), textCol, line2);
    dl->AddText(ImVec2(tx, origin.y + lineH * 2.0f),
                conflictCount == 0 ? dimCol : IM_COL32(255, 170, 60, 255), line3);
    if (ImGui::CollapsingHeader("All buttons")) {
        // Copy each label first: GlyphLabel reuses a static buffer for
        // D-pad/custom names, so passing calls straight into snprintf
        // would repeat the last one.
        char lab[16][24];
        const int masks[16] = { BTN_A, BTN_B, BTN_CUP, BTN_CDOWN, BTN_CLEFT, BTN_CRIGHT, BTN_L, BTN_R,
                                BTN_Z, BTN_START, BTN_CUSTOM_SHOW_OCARINA_SONGS, BTN_CUSTOM_JUMP,
                                BTN_DUP, BTN_DDOWN, BTN_DLEFT, BTN_DRIGHT };
        const char* fallbacks[16] = { "A", "B", "RT", "Y", "X", "RB", "LB", "RB",
                                      "LT", "Menu", "L3", "Y", "D-Up", "D-Down", "D-Left", "D-Right" };
        for (int i = 0; i < 16; i++) {
            snprintf(lab[i], sizeof(lab[i]), "%s", BindingLabel(masks[i], family, fallbacks[i]));
        }
        char detail[320];
        snprintf(detail, sizeof(detail),
                 "A %s | B %s | C-Up %s | C-Down %s | C-Left %s | C-Right %s\n"
                 "L %s | R %s | Z %s | Start %s | Songs %s | Jump %s\n"
                 "D-Up %s | D-Down %s | D-Left %s | D-Right %s",
                 lab[0], lab[1], lab[2], lab[3], lab[4], lab[5], lab[6], lab[7], lab[8], lab[9], lab[10],
                 lab[11], lab[12], lab[13], lab[14], lab[15]);
        ImGui::TextWrapped("%s", detail);
        for (int i = 0; i < conflictCount; i++) {
            ImGui::TextColored(ImVec4(1.0f, 0.67f, 0.24f, 1.0f), "%s", conflicts[i].text);
        }
    }
}

// Live ocarina preset preview for the input editor: the five pitch discs
// exactly as the staff draws them for the preset that is active now
// (standard A/C bindings, or Customize/ReDemake custom note bindings),
// in the current Button Icon Style and Black/White theme.
void RemakeHud_DrawOcarinaPreview() {
    const float h = 58.0f;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(320.0f, h));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool custom = CVarGetInteger(CVAR_SETTING("CustomOcarina.Enabled"), 0) != 0;
    dl->AddText(ImVec2(origin.x, origin.y), ImGui::GetColorU32(ImGuiCol_Text),
                custom ? "Ocarina preset: Customize / ReDemake (pitch + bound button)"
                       : "Ocarina preset: Standard (pitch + bound button)");
    for (int i = 0; i < 5; i++) {
        DrawPitchDisc(dl, ImVec2(origin.x + 26.0f + (float)i * 58.0f, origin.y + 38.0f), 17.0f, i, 1.0f, false);
    }
}
