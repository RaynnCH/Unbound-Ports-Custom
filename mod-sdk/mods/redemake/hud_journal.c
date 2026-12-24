/*
 * hud_journal.c -- ReDemake HUD / Quest Journal for redemake.o2r
 *
 * Merge contract (redemake.c):
 *   - Call RedemakeHudJournal_Init(sApi) once from ModInit, after the master
 *     "Enable ReDemake" widget is registered (sidebar Enhancements > ReDemake
 *     must already exist; this module only adds widgets under it).
 *   - Add every name in kRedemakeHudJournalHooks[] to ModGetRequirements.
 *   - This file is compiled as part of the mod (mod-sdk compiles every .c in
 *     the mod folder); it exports no Mod* entry points of its own.
 *
 * Behaviour source of truth: build/gameplay-overhaul-933
 *   RemakeControls.cpp / RemakeControlsOverlay.cpp (HUD Remake, quick-select
 *   carousel), QuestLog.cpp (Journal + objective toast), z_player.c +
 *   z_camera.c + ThirdPersonAimReticle.cpp (third-person aim), and the
 *   redemake-feature archive (tabbed pause run #19, Journal stage 1 #17).
 *
 * What this module does with the hooks that exist today:
 *   - OnInterfaceDrawEnd (320x240 ortho, after the vanilla HUD): context
 *     prompt pill / dialog Next-Return pill, focused-item corner icon,
 *     quick-select strip, Songs capsule hint, objective toast, pause Map
 *     objective card, Journal panel, aim reticle + ammo.
 *   - OnPlayerFilterInput: quick-select carrier scheme (C-Left/C-Right and
 *     raw gamepad LB/RB open and cycle, C-Up/RT uses the focused item),
 *     mirroring RemakeControls_ModifyPlayerInput/UpdateCarousel.
 *   - RegisterOverlay pointer: strip tap/slide, size-slider drag,
 *     corner-tap latched open, contextual Back while the strip is up.
 *   - OnKaleidoInput: Journal open/close/tab/select inside pause; consuming
 *     the input (handled=true) keeps vanilla pause navigation out.
 *   - VB_CHANGE_AIMING_CAMERA + OnCameraResolveView + OnPlayerUpdate:
 *     third-person aim camera (CAM_MODE_TARGET + shoulder offset + zoom
 *     pull-in) and shot convergence onto the reticle point.
 *   - RegisterMenuWidget: one toggle/slider/combobox per feature below.
 *   - RegisterLayoutPage is deliberately NOT used for the Journal: a layout
 *     page is an item grid, it cannot render the Journal panel. See the
 *     host-hook debt list at the bottom of this file.
 *
 * Known visual gap vs 933 (host debt, not a design choice): 933 draws this
 * UI with ImGui's foreground draw list at screen resolution (smooth discs,
 * pills, real font, blur). A mod only gets the 320x240 GBI overlay, so this
 * module draws procedural rects + a built-in 3x5 bitmap font. Layout and
 * behaviour follow 933; pixels do not. Closing that gap needs a generic
 * host overlay-draw service (see debt list), after which only the Draw*
 * helpers here change.
 *
 * Every callback re-checks its CVar, so toggles apply live without restart.
 * Master toggle: gMods.ReDemake.Enabled (registered by redemake.c).
 */
#include "soh/ModApi/ModApi.h"
#include "redemake_menu.h"
#include "soh/ModApi/ModMenu/ModUI.h"

#include <libultraship/bridge/consolevariablebridge.h>

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "functions.h"
#include "macros.h"
#include "variables.h"

/* ------------------------------------------------------------------ */
/* CVars (one per feature; defaults mirror 933 unless noted)           */
/* ------------------------------------------------------------------ */
#define CVAR_MASTER "gMods.ReDemake.Enabled"
#define CVAR_HUD "gMods.ReDemake.HudRemake"                 /* 933 HudRemakeMode; 933 preset turns it on, so default 1 here */
#define CVAR_HUD_MINIMAP "gMods.ReDemake.HudMinimapAlways" /* 933 HudRemakeMinimapAlways, default 1 */
#define CVAR_HUD_CONTEXT "gMods.ReDemake.HudContextPrompt"  /* default 1 */
#define CVAR_HUD_CORNER "gMods.ReDemake.HudCornerItem"      /* focused item corner, default 1 */
#define CVAR_QUICK "gMods.ReDemake.QuickSelect"             /* 933 RemakeControls, default 1 */
#define CVAR_QUICK_SIZE "gMods.ReDemake.QuickSelectSize"    /* percent 70..180, default 125 */
#define CVAR_QUICK_SORT "gMods.ReDemake.QuickSelectSortByType"
#define CVAR_SONGS "gMods.ReDemake.SongsCapsule"            /* hint only, see debt list */
#define CVAR_JOURNAL "gMods.ReDemake.Journal"               /* 933 QuestLog.Enabled, default 0 */
#define CVAR_JOURNAL_TOAST "gMods.ReDemake.JournalToast"    /* default 1 */
#define CVAR_JOURNAL_CARD "gMods.ReDemake.JournalPauseCard" /* 933 QuestLog.PauseMap, default 1 */
#define CVAR_JOURNAL_LANG "gMods.ReDemake.JournalLanguage"  /* 0 EN, 1 ID, 2 follow game */
/* Auto HUD (933): same CVars as source so host and mod share one truth. */
#define CVAR_AUTO_HUD "gEnhancements.HudIconsFollowBinding" /* default 1 */
#define CVAR_ICON_STYLE "gEnhancements.RemakeHudStyle"      /* 0 N64 1 Xbox 2 PS 3 Switch 4 ReDemake */
#define CVAR_ICON_LAYOUT "gEnhancements.RemakeHudLayout"    /* ReDemake: 0 light 1 Xbox 2 PS 3 Switch */
#define CVAR_GLYPH_THEME "gEnhancements.HudRemakeGlyphTheme" /* 0 black 1 white */

static const SOHModApi* sApi;

const char* const kRedemakeHudJournalHooks[] = {
    "OnInterfaceDrawEnd", "OnPlayerFilterInput", "OnPlayerUpdate",
    "OnKaleidoInput",     "OnCameraResolveView", "OnGameFrameUpdate",
};
const uint32_t kRedemakeHudJournalHookCount =
    (uint32_t)(sizeof(kRedemakeHudJournalHooks) / sizeof(kRedemakeHudJournalHooks[0]));

static bool On(const char* cvar, int32_t def) {
    return CVarGetInteger(CVAR_MASTER, 1) != 0 && CVarGetInteger(cvar, def) != 0;
}
static bool HudOn(void) {
    return On(CVAR_HUD, 1);
}
static int32_t GlyphFamily(void) {
    int32_t style = CVarGetInteger(CVAR_ICON_STYLE, 0);
    int32_t layout = CVarGetInteger(CVAR_ICON_LAYOUT, 0);
    if (style == 1) return SOH_BINDING_FAMILY_XBOX;
    if (style == 2) return SOH_BINDING_FAMILY_PLAYSTATION;
    if (style == 3) return SOH_BINDING_FAMILY_NINTENDO;
    if (style == 4) {
        if (layout == 1) return SOH_BINDING_FAMILY_XBOX;
        if (layout == 2) return SOH_BINDING_FAMILY_PLAYSTATION;
        if (layout == 3) return SOH_BINDING_FAMILY_NINTENDO;
    }
    return SOH_BINDING_FAMILY_AUTO;
}
static const char* BindingGlyph(uint32_t mask, const char* fallback, char* buf, uint32_t cap) {
    if (CVarGetInteger(CVAR_AUTO_HUD, 1) == 0) {
        /* Static preset: ReDemake style pairs A/X, others A/B (933). */
        if (mask == BTN_B && CVarGetInteger(CVAR_ICON_STYLE, 0) == 4) return "X";
        return fallback;
    }
    if (sApi != NULL && SOH_MOD_API_HAS(sApi, GetBindingLabel) &&
        sApi->GetBindingLabel(mask, GlyphFamily(), buf, cap) && buf[0] != '\0') {
        return buf;
    }
    return "?";
}
static bool JournalOn(void) {
    return On(CVAR_JOURNAL, 0);
}
/* ------------------------------------------------------------------ */
/* GBI drawing helpers (320x240 overlay space)                         */
/* Pattern follows mod-sdk z64wheel.h: solid rects via prim colour +   */
/* wide texture rectangle with dsdx/dtdy 0, icons via texture block.   */
/* ------------------------------------------------------------------ */
typedef struct {
    uint8_t r, g, b, a;
} Rgba;

static const Rgba kPanel = { 12, 14, 20, 205 };
static const Rgba kPanelEdge = { 201, 162, 75, 255 }; /* gold hairline */
static const Rgba kText = { 245, 240, 225, 255 };
static const Rgba kTextDim = { 190, 180, 155, 255 };
static const Rgba kAccent = { 255, 225, 150, 255 };

static void SetupSolid(PlayState* play) {
    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(OVERLAY_DISP++);
    gSPClearGeometryMode(OVERLAY_DISP++, G_ZBUFFER | G_SHADE | G_CULL_BOTH | G_FOG | G_LIGHTING | G_TEXTURE_GEN |
                                             G_TEXTURE_GEN_LINEAR | G_SHADING_SMOOTH | G_LOD);
    gDPSetCycleType(OVERLAY_DISP++, G_CYC_1CYCLE);
    gDPSetCombineMode(OVERLAY_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPSetOtherMode(OVERLAY_DISP++,
                    G_AD_DISABLE | G_CD_DISABLE | G_CK_NONE | G_TC_FILT | G_TF_BILERP | G_TT_NONE | G_TL_TILE |
                        G_TD_CLAMP | G_TP_NONE | G_CYC_1CYCLE | G_PM_NPRIMITIVE,
                    G_AC_NONE | G_ZS_PRIM | G_RM_CLD_SURF | G_RM_CLD_SURF2);
    CLOSE_DISPS(play->state.gfxCtx);
}

static void Rect(PlayState* play, int16_t x1, int16_t y1, int16_t x2, int16_t y2, Rgba c) {
    if (x2 <= x1 || y2 <= y1 || c.a == 0) {
        return;
    }
    OPEN_DISPS(play->state.gfxCtx);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, c.r, c.g, c.b, c.a);
    gSPWideTextureRectangle(OVERLAY_DISP++, x1 << 2, y1 << 2, x2 << 2, y2 << 2, G_TX_RENDERTILE, 0, 0, 0, 0);
    CLOSE_DISPS(play->state.gfxCtx);
}

/* Panel with 1px gold hairline, the closest GBI analogue of 933's pill/disc. */
static void Panel(PlayState* play, int16_t x, int16_t y, int16_t w, int16_t h, uint8_t alphaScale) {
    Rgba fill = kPanel;
    Rgba edge = kPanelEdge;
    fill.a = (uint8_t)(fill.a * alphaScale / 255);
    edge.a = (uint8_t)(edge.a * alphaScale / 255);
    Rect(play, x, y, (int16_t)(x + w), (int16_t)(y + h), fill);
    Rect(play, x, y, (int16_t)(x + w), (int16_t)(y + 1), edge);
    Rect(play, x, (int16_t)(y + h - 1), (int16_t)(x + w), (int16_t)(y + h), edge);
    Rect(play, x, y, (int16_t)(x + 1), (int16_t)(y + h), edge);
    Rect(play, (int16_t)(x + w - 1), y, (int16_t)(x + w), (int16_t)(y + h), edge);
}

/* Disc approximated by horizontal spans (button glyph background). */
static void Disc(PlayState* play, int16_t cx, int16_t cy, int16_t r, Rgba c) {
    for (int16_t dy = -r; dy <= r; dy++) {
        int16_t dx = (int16_t)sqrtf((float)(r * r - dy * dy));
        Rect(play, (int16_t)(cx - dx), (int16_t)(cy + dy), (int16_t)(cx + dx + 1), (int16_t)(cy + dy + 1), c);
    }
}

static void DrawIcon(PlayState* play, const void* iconPath, int16_t x, int16_t y, int16_t size, uint8_t alpha) {
    if (iconPath == NULL || size <= 0) {
        return;
    }
    int16_t step = (int16_t)((32 << 10) / size);
    OPEN_DISPS(play->state.gfxCtx);
    Gfx_SetupDL_39Overlay(play->state.gfxCtx);
    gDPSetCombineMode(OVERLAY_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 255, 255, 255, alpha);
    gDPLoadTextureBlock(OVERLAY_DISP++, iconPath, G_IM_FMT_RGBA, G_IM_SIZ_32b, 32, 32, 0, G_TX_NOMIRROR | G_TX_WRAP,
                        G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
    gSPWideTextureRectangle(OVERLAY_DISP++, x << 2, y << 2, (x + size) << 2, (y + size) << 2, G_TX_RENDERTILE, 0, 0,
                            step, step);
    CLOSE_DISPS(play->state.gfxCtx);
    SetupSolid(play); /* restore prim-rect state for following draws */
}

/* ------------------------------------------------------------------ */
/* 3x5 bitmap font (uppercase; lowercase folds up). Each glyph is      */
/* 5 rows of 3 bits, row-major, in the low 15 bits.                   */
/* ------------------------------------------------------------------ */
static uint16_t Glyph(char ch) {
    if (ch >= 'a' && ch <= 'z') {
        ch = (char)(ch - 'a' + 'A');
    }
    switch (ch) {
        case 'A': return 0b010101111101101;
        case 'B': return 0b110101110101110;
        case 'C': return 0b011100100100011;
        case 'D': return 0b110101101101110;
        case 'E': return 0b111100110100111;
        case 'F': return 0b111100110100100;
        case 'G': return 0b011100101101011;
        case 'H': return 0b101101111101101;
        case 'I': return 0b111010010010111;
        case 'J': return 0b001001001101010;
        case 'K': return 0b101101110101101;
        case 'L': return 0b100100100100111;
        case 'M': return 0b101111111101101;
        case 'N': return 0b101111111111101;
        case 'O': return 0b010101101101010;
        case 'P': return 0b110101110100100;
        case 'Q': return 0b010101101010001;
        case 'R': return 0b110101110101101;
        case 'S': return 0b011100010001110;
        case 'T': return 0b111010010010010;
        case 'U': return 0b101101101101111;
        case 'V': return 0b101101101101010;
        case 'W': return 0b101101111111101;
        case 'X': return 0b101101010101101;
        case 'Y': return 0b101101010010010;
        case 'Z': return 0b111001010100111;
        case '0': return 0b111101101101111;
        case '1': return 0b010110010010111;
        case '2': return 0b110001010100111;
        case '3': return 0b110001010001110;
        case '4': return 0b101101111001001;
        case '5': return 0b111100110001110;
        case '6': return 0b011100110101010;
        case '7': return 0b111001010010010;
        case '8': return 0b010101010101010;
        case '9': return 0b010101011001110;
        case '.': return 0b000000000000010;
        case ',': return 0b000000000010100;
        case '!': return 0b010010010000010;
        case '?': return 0b110001010000010;
        case '\'': return 0b010010000000000;
        case '-': return 0b000000111000000;
        case '/': return 0b001001010100100;
        case ':': return 0b000010000010000;
        case '(': return 0b001010010010001;
        case ')': return 0b100010010010100;
        case '+': return 0b000010111010000;
        case '>': return 0b100010001010100;
        case '<': return 0b001010100010001;
        default: return 0;
    }
}

static int16_t TextWidth(const char* text, int16_t scale) {
    return (int16_t)(strlen(text) * 4 * scale - scale);
}

static void DrawText(PlayState* play, const char* text, int16_t x, int16_t y, int16_t scale, Rgba c) {
    for (const char* p = text; *p != '\0'; p++, x = (int16_t)(x + 4 * scale)) {
        uint16_t bits = Glyph(*p);
        for (int row = 0; row < 5; row++) {
            for (int col = 0; col < 3; col++) {
                if (bits & (1u << (14 - (row * 3 + col)))) {
                    Rect(play, (int16_t)(x + col * scale), (int16_t)(y + row * scale),
                         (int16_t)(x + (col + 1) * scale), (int16_t)(y + (row + 1) * scale), c);
                }
            }
        }
    }
}

/* Word-wrap into at most maxLines lines of maxChars; returns lines drawn. */
static int DrawWrapped(PlayState* play, const char* text, int16_t x, int16_t y, int16_t scale, int maxChars,
                       int maxLines, Rgba c) {
    char line[96];
    int lines = 0;
    const char* p = text;
    while (*p != '\0' && lines < maxLines) {
        int len = 0;
        int lastSpace = -1;
        while (p[len] != '\0' && len < maxChars && len < (int)sizeof(line) - 1) {
            if (p[len] == ' ') {
                lastSpace = len;
            }
            len++;
        }
        if (p[len] != '\0' && lastSpace > 0) {
            len = lastSpace;
        }
        memcpy(line, p, (size_t)len);
        line[len] = '\0';
        DrawText(play, line, x, (int16_t)(y + lines * 7 * scale), scale, c);
        lines++;
        p += len;
        while (*p == ' ') {
            p++;
        }
    }
    return lines;
}

/* ------------------------------------------------------------------ */
/* Quest Journal (port of QuestLog.cpp data + objective engine)        */
/* ------------------------------------------------------------------ */
typedef struct {
    const char* titleEn;
    const char* titleId;
    const char* hintEn;
    const char* hintId;
    bool (*done)(void);
    int group; /* >0: steps in the same group can be done in any order */
} JournalStep;

static bool JQuest(int q) {
    return CHECK_QUEST_ITEM(q) != 0;
}
static bool JHasItem(int item) {
    for (size_t i = 0; i < ARRAY_COUNT(gSaveContext.inventory.items); i++) {
        if (gSaveContext.inventory.items[i] == item) {
            return true;
        }
    }
    return false;
}
static bool JEvent(int flag) {
    return Flags_GetEventChkInf(flag) != 0;
}
static bool JAdult(void) {
    return JEvent(EVENTCHKINF_PULLED_MASTER_SWORD_FROM_PEDESTAL) || LINK_IS_ADULT;
}
static bool JAllStones(void) {
    return JQuest(QUEST_KOKIRI_EMERALD) && JQuest(QUEST_GORON_RUBY) && JQuest(QUEST_ZORA_SAPPHIRE);
}
/* Each "done" also turns true once a later milestone is reached (933 rule). */
static bool DoneSword(void) {
    return CHECK_OWNED_EQUIP(EQUIP_TYPE_SWORD, EQUIP_INV_SWORD_KOKIRI) || JQuest(QUEST_KOKIRI_EMERALD) || JAdult();
}
static bool DoneShield(void) {
    return CHECK_OWNED_EQUIP(EQUIP_TYPE_SHIELD, EQUIP_INV_SHIELD_DEKU) || JQuest(QUEST_KOKIRI_EMERALD) || JAdult();
}
static bool DoneDekuTree(void) {
    return JQuest(QUEST_KOKIRI_EMERALD) || JAdult();
}
static bool DoneOcarina(void) {
    return JHasItem(ITEM_OCARINA_FAIRY) || JHasItem(ITEM_OCARINA_TIME) || JAdult();
}
static bool DoneLullaby(void) {
    return JQuest(QUEST_SONG_LULLABY) || JAllStones() || JAdult();
}
static bool DoneGoron(void) {
    return JQuest(QUEST_GORON_RUBY) || JAdult();
}
static bool DoneZora(void) {
    return JQuest(QUEST_ZORA_SAPPHIRE) || JAdult();
}
static bool DoneSongTime(void) {
    return JQuest(QUEST_SONG_TIME) || JAdult();
}
static bool DoneMasterSword(void) {
    return JAdult();
}
static bool DoneForest(void) {
    return JQuest(QUEST_MEDALLION_FOREST);
}
static bool DoneFire(void) {
    return JQuest(QUEST_MEDALLION_FIRE);
}
static bool DoneWater(void) {
    return JQuest(QUEST_MEDALLION_WATER);
}
static bool DoneShadow(void) {
    return JQuest(QUEST_MEDALLION_SHADOW);
}
static bool DoneSpirit(void) {
    return JQuest(QUEST_MEDALLION_SPIRIT);
}
static bool DoneLight(void) {
    return JQuest(QUEST_MEDALLION_LIGHT) ||
           (JQuest(QUEST_MEDALLION_SHADOW) && JQuest(QUEST_MEDALLION_SPIRIT) &&
            JEvent(EVENTCHKINF_RAINBOW_BRIDGE_BUILT));
}
static bool DoneFinal(void) {
    return false;
}

static const JournalStep kSteps[] = {
    { "Find the Kokiri Sword", "Cari Kokiri Sword",
      "Explore Kokiri Forest. The sword is in a chest on a high ledge you reach by climbing. Mido will not let you "
      "pass without a sword and shield.",
      "Jelajahi Kokiri Forest. Pedangnya di peti di tebing tinggi yang dicapai dengan memanjat. Mido tidak "
      "mengizinkanmu lewat tanpa pedang dan perisai.",
      DoneSword, 0 },
    { "Get the Deku Shield", "Ambil Deku Shield", "Buy a Deku Shield at the Kokiri Shop (40 rupees).",
      "Beli Deku Shield di Kokiri Shop (40 rupee).", DoneShield, 0 },
    { "Enter the Great Deku Tree", "Masuk ke Great Deku Tree",
      "Show sword and shield to Mido, go north to the Great Deku Tree, enter and finish the dungeon for the Kokiri "
      "Emerald.",
      "Tunjukkan pedang dan perisai ke Mido, pergi ke utara ke Great Deku Tree, masuk dan selesaikan dungeon untuk "
      "Kokiri Emerald.",
      DoneDekuTree, 0 },
    { "Meet Saria, get the Fairy Ocarina", "Temui Saria, ambil Fairy Ocarina",
      "Leave Kokiri Forest through the Lost Woods bridge on the east side. Saria waits there.",
      "Tinggalkan Kokiri Forest lewat jembatan Lost Woods di sisi timur. Saria menunggumu di sana.", DoneOcarina, 0 },
    { "Meet Princess Zelda", "Temui Putri Zelda",
      "Cross Hyrule Field north to Hyrule Castle Town, then to the castle courtyard to meet Zelda and learn Zelda's "
      "Lullaby.",
      "Seberangi Hyrule Field ke utara ke Hyrule Castle Town, lalu ke halaman kastil untuk bertemu Zelda dan "
      "mempelajari Zelda's Lullaby.",
      DoneLullaby, 0 },
    { "Get the Goron's Ruby", "Ambil Goron's Ruby",
      "Kakariko Village, then up Death Mountain trail (show Zelda's Letter to the guard). Beat Dodongo's Cavern.",
      "Kakariko Village, lalu naik jalur Death Mountain (tunjukkan Zelda's Letter ke penjaga). Kalahkan Dodongo's "
      "Cavern.",
      DoneGoron, 1 },
    { "Get the Zora's Sapphire", "Ambil Zora's Sapphire",
      "Follow the river to Zora's Domain. Play Zelda's Lullaby for Ruto's Letter and finish Jabu-Jabu's Belly.",
      "Ikuti sungai ke Zora's Domain. Mainkan Zelda's Lullaby untuk Ruto's Letter dan selesaikan Jabu-Jabu's Belly.",
      DoneZora, 1 },
    { "Open the Door of Time", "Buka Door of Time",
      "With all three Spiritual Stones, return to Hyrule Castle Town. Zelda gives the Ocarina of Time and Song of "
      "Time. Then go to the Temple of Time.",
      "Dengan ketiga Spiritual Stone, kembali ke Hyrule Castle Town. Zelda memberi Ocarina of Time dan Song of Time. "
      "Lalu ke Temple of Time.",
      DoneSongTime, 0 },
    { "Pull the Master Sword", "Cabut Master Sword",
      "In the Temple of Time, place the stones on the altar, play the Song of Time and pull the Master Sword.",
      "Di Temple of Time, letakkan batu di altar, mainkan Song of Time dan cabut Master Sword.", DoneMasterSword, 0 },
    { "Forest Temple", "Forest Temple",
      "As adult, go to Sacred Forest Meadow through the Lost Woods. Sheik teaches the Minuet of Forest.",
      "Sebagai dewasa, ke Sacred Forest Meadow lewat Lost Woods. Sheik mengajarkan Minuet of Forest.", DoneForest, 2 },
    { "Fire Temple", "Fire Temple", "Climb Death Mountain to the crater. Sheik teaches the Bolero of Fire.",
      "Naik Death Mountain ke kawah. Sheik mengajarkan Bolero of Fire.", DoneFire, 2 },
    { "Water Temple", "Water Temple", "Go to Lake Hylia. The Water Temple is at the bottom of the lake.",
      "Pergi ke Lake Hylia. Water Temple ada di dasar danau.", DoneWater, 2 },
    { "Shadow Temple", "Shadow Temple",
      "Needs Forest, Fire and Water Medallions. Kakariko graveyard for the Nocturne of Shadow; you need the Lens of "
      "Truth from the well.",
      "Butuh Medallion Forest, Fire, Water. Kuburan Kakariko untuk Nocturne of Shadow; butuh Lens of Truth dari sumur.",
      DoneShadow, 3 },
    { "Spirit Temple", "Spirit Temple",
      "Through Gerudo Valley and the Gerudo Fortress to the Desert Colossus. Learn the Requiem of Spirit.",
      "Lewati Gerudo Valley dan Gerudo Fortress ke Desert Colossus. Pelajari Requiem of Spirit.", DoneSpirit, 3 },
    { "Light Medallion", "Light Medallion",
      "Return to the Temple of Time once Shadow and Spirit Medallions are yours.",
      "Kembali ke Temple of Time setelah Medallion Shadow dan Spirit kamu miliki.", DoneLight, 0 },
    { "Ganon's Castle", "Ganon's Castle", "Clear the six trials over the rainbow bridge and face Ganondorf.",
      "Selesaikan enam cobaan di seberang jembatan pelangi dan hadapi Ganondorf.", DoneFinal, 0 },
};
#define STEP_COUNT ((int)(sizeof(kSteps) / sizeof(kSteps[0])))

typedef struct {
    const char* titleEn;
    const char* titleId;
    const char* hintEn;
    const char* hintId;
    bool (*done)(void);
    int progressKind; /* 0 none, 1 skulltulas, 2 heart pieces, 3 songs */
} SideQuest;

static int SongCount(void) {
    int n = 0;
    for (int q = QUEST_SONG_MINUET; q <= QUEST_SONG_STORMS; q++) {
        n += JQuest(q) ? 1 : 0;
    }
    return n;
}
static bool SideEpona(void) {
    return JEvent(EVENTCHKINF_EPONA_OBTAINED);
}
static bool SideSkulltulas(void) {
    return gSaveContext.inventory.gsTokens >= 100;
}
static bool SideHearts(void) {
    return false;
}
static bool SideSongs(void) {
    return SongCount() >= 12;
}
static bool SideMasks(void) {
    return JEvent(EVENTCHKINF_PAID_BACK_BUNNY_HOOD_FEE);
}
static bool SideGerudoCard(void) {
    return JQuest(QUEST_GERUDO_CARD);
}
static bool SideBiggoron(void) {
    return gSaveContext.bgsFlag != 0 || CHECK_OWNED_EQUIP(EQUIP_TYPE_SWORD, EQUIP_INV_SWORD_BIGGORON);
}

static const SideQuest kSide[] = {
    { "Get Epona", "Dapatkan Epona",
      "Lon Lon Ranch: learn Epona's Song as a child, beat Ingo in the race as an adult.",
      "Lon Lon Ranch: pelajari Epona's Song saat kecil, kalahkan Ingo dalam balapan saat dewasa.", SideEpona, 0 },
    { "Gold Skulltulas", "Gold Skulltula",
      "Mostly on walls at night. Rewards at 10, 20, 30, 40, 50 and 100 tokens in Kakariko.",
      "Kebanyakan di dinding malam hari. Hadiah di 10, 20, 30, 40, 50 dan 100 token di Kakariko.", SideSkulltulas, 1 },
    { "Heart Pieces", "Heart Piece", "Four Heart Pieces make one heart. Hidden everywhere; recheck areas with new items.",
      "Empat Heart Piece menjadi satu hati. Tersembunyi di mana-mana; periksa lagi area dengan item baru.", SideHearts,
      2 },
    { "Learn all songs", "Pelajari semua lagu", "Twelve ocarina songs in total, from Saria, Zelda, Sheik and more.",
      "Total dua belas lagu ocarina, dari Saria, Zelda, Sheik dan lainnya.", SideSongs, 3 },
    { "Mask Trading", "Tukar Topeng",
      "Happy Mask Shop after Zelda's Letter. Sell masks around Hyrule; the last is the Bunny Hood.",
      "Happy Mask Shop setelah Zelda's Letter. Jual topeng keliling Hyrule; yang terakhir Bunny Hood.", SideMasks, 0 },
    { "Gerudo Card", "Gerudo Card", "As an adult, free the four carpenters in the Gerudo Fortress.",
      "Saat dewasa, bebaskan empat tukang kayu di Gerudo Fortress.", SideGerudoCard, 0 },
    { "Biggoron's Sword", "Biggoron's Sword",
      "Adult trading sequence from the Pocket Egg to Biggoron on Death Mountain Trail. Trade in time.",
      "Rantai tukar-menukar dewasa dari Pocket Egg ke Biggoron di Death Mountain Trail. Tukar tepat waktu.",
      SideBiggoron, 0 },
};
#define SIDE_COUNT ((int)(sizeof(kSide) / sizeof(kSide[0])))

static bool JournalIndonesian(void) {
    int32_t mode = CVarGetInteger(CVAR_JOURNAL_LANG, 2);
    if (mode == 2) {
        /* Follow the game language: Indonesian is a registered mod
         * language (redemake.c), asked for by key, never by setting
         * value. On a host without the query, follow means English. */
        if (sApi != NULL && SOH_MOD_API_HAS(sApi, GetSelectedLanguageKey)) {
            const char* key = sApi->GetSelectedLanguageKey();
            return key != NULL && strcmp(key, "ind") == 0;
        }
        return false;
    }
    return mode == 1;
}

static bool JournalUsable(void) {
    return gPlayState != NULL && !IS_RANDO && gSaveContext.gameMode == GAMEMODE_NORMAL;
}

static int sCurrentStep = -1;
static void RefreshObjective(void) {
    sCurrentStep = -1;
    for (int i = 0; i < STEP_COUNT; i++) {
        if (!kSteps[i].done()) {
            sCurrentStep = i;
            break;
        }
    }
}

static const char* StepTitle(const JournalStep* s) {
    return JournalIndonesian() ? s->titleId : s->titleEn;
}
static const char* StepHint(const JournalStep* s) {
    return JournalIndonesian() ? s->hintId : s->hintEn;
}

/* Objective toast: shows when the current objective changes. */
static int sToastStep = -2;
static int sToastFrames = 0;
#define TOAST_FRAMES 240 /* ~12s at 20Hz logic, matches 933's lingering toast */

static void DrawObjectiveToast(PlayState* play) {
    if (!JournalOn() || !On(CVAR_JOURNAL_TOAST, 1) || !JournalUsable() || play->pauseCtx.state != 0) {
        return;
    }
    RefreshObjective();
    if (sCurrentStep != sToastStep) {
        sToastStep = sCurrentStep;
        sToastFrames = (sCurrentStep >= 0) ? TOAST_FRAMES : 0;
    }
    if (sToastFrames <= 0 || sCurrentStep < 0) {
        return;
    }
    sToastFrames--;
    const char* title = StepTitle(&kSteps[sCurrentStep]);
    int16_t w = (int16_t)(TextWidth(title, 2) + 24);
    if (w > 300) {
        w = 300;
    }
    int16_t x = (int16_t)((320 - w) / 2);
    Panel(play, x, 18, w, 26, 255);
    DrawText(play, JournalIndonesian() ? "TUJUAN" : "OBJECTIVE", (int16_t)(x + 8), 22, 1, kAccent);
    DrawText(play, title, (int16_t)(x + 8), 30, 2, kText);
}

/* Pause Map page objective card (933 stage 1). */
static void DrawPauseCard(PlayState* play) {
    if (!JournalOn() || !On(CVAR_JOURNAL_CARD, 1) || !JournalUsable()) {
        return;
    }
    if (play->pauseCtx.state != 6 || play->pauseCtx.pageIndex != PAUSE_MAP) {
        return;
    }
    RefreshObjective();
    if (sCurrentStep < 0) {
        return;
    }
    Panel(play, 30, 188, 260, 44, 255);
    DrawText(play, JournalIndonesian() ? "JURNAL - TUJUAN" : "JOURNAL - OBJECTIVE", 38, 192, 1, kAccent);
    DrawText(play, StepTitle(&kSteps[sCurrentStep]), 38, 200, 2, kText);
    DrawWrapped(play, StepHint(&kSteps[sCurrentStep]), 38, 214, 1, 62, 2, kTextDim);
}

/* Full Journal panel. Opened from pause with D-Up (see OnKaleidoInput);
 * 933 opens it from the tab bar / sidebar / touch utility button, which a
 * mod cannot add today (debt list). */
static bool sJournalOpen = false;
static int sJournalTab = 0; /* 0 main, 1 side, 2 songs */
static int sJournalSel = 0;

static const char* const kSongNames[] = {
    "Minuet of Forest", "Bolero of Fire",   "Serenade of Water", "Requiem of Spirit",
    "Nocturne of Shadow", "Prelude of Light", "Zelda's Lullaby",  "Epona's Song",
    "Saria's Song",       "Sun's Song",      "Song of Time",      "Song of Storms",
};

static int JournalRowCount(void) {
    return sJournalTab == 0 ? STEP_COUNT : (sJournalTab == 1 ? SIDE_COUNT : 12);
}

void RedemakePause_Text(PlayState* play, const char* str, int x, int y, int sc, uint32_t rgba);
void RedemakePause_Wrapped(PlayState* play, const char* str, int x, int y, int width, int sc, uint32_t rgba);
int16_t OTRGetRectDimensionFromLeftEdge(float v);
int16_t OTRGetRectDimensionFromRightEdge(float v);

#define J_ROWS 10
#define J_ROW_Y 47
#define J_ROW_H 15
static const int16_t kChipX[4] = { 6, 62, 130, 182 }; /* relative to panel left */

static int sJournalFirst = 0;

static void JournalBounds(int16_t* l, int16_t* r) {
    int left = OTRGetRectDimensionFromLeftEdge(0) + 40;
    int right = OTRGetRectDimensionFromRightEdge(320) - 40;
    *l = (int16_t)(left > 4 ? 4 : left);
    *r = (int16_t)(right < 316 ? 316 : right);
}

static void Box(PlayState* play, int x1, int y1, int x2, int y2, Rgba c) {
    SetupSolid(play);
    Rect(play, (int16_t)x1, (int16_t)y1, (int16_t)x2, (int16_t)y2, c);
}

/* Two column quest panel, as in the Shipwright-Android Journal. */
static void DrawJournalPanel(PlayState* play) {
    if (!sJournalOpen || !JournalUsable() || play->pauseCtx.state != 6) {
        sJournalOpen = false;
        return;
    }
    RefreshObjective();
    bool id = JournalIndonesian();
    int16_t l, r;
    JournalBounds(&l, &r);
    int split = l + (r - l) * 2 / 5 + 4;
    Rgba gold = { 232, 196, 116, 255 };

    Box(play, l - 200, 23, r + 200, 219, (Rgba){ 0, 0, 0, 120 });
    Box(play, l, 22, r, 214, gold);
    Box(play, l + 1, 23, r - 1, 213, (Rgba){ 20, 22, 30, 245 });

    const char* tabs[3] = { id ? "Misi Utama" : "Main Quest", id ? "Misi Sampingan" : "Side Quests",
                            id ? "Lagu Ocarina" : "Ocarina Songs" };
    for (int i = 0; i < 3; i++) {
        bool on = i == sJournalTab;
        Box(play, l + kChipX[i], 27, l + kChipX[i + 1] - 4, 40,
            on ? (Rgba){ 255, 214, 112, 255 } : (Rgba){ 58, 62, 78, 255 });
        RedemakePause_Text(play, tabs[i], l + kChipX[i] + 4, 30, 68, on ? 0x2A1C08FFu : 0xE8E6F0FFu);
    }
    Box(play, r - 36, 27, r - 6, 40, gold);
    Box(play, r - 35, 28, r - 7, 39, (Rgba){ 20, 22, 30, 255 });
    RedemakePause_Text(play, id ? "Tutup" : "Close", r - 31, 30, 68, 0xFFF4D6FFu);

    int rows = JournalRowCount();
    if (sJournalSel >= rows) {
        sJournalSel = rows - 1;
    }
    sJournalFirst = sJournalSel >= J_ROWS ? sJournalSel - J_ROWS + 1 : 0;
    const char* selTitle = "";
    bool selDone = false;
    for (int i = sJournalFirst; i < rows && i < sJournalFirst + J_ROWS; i++) {
        int y = J_ROW_Y + (i - sJournalFirst) * J_ROW_H;
        const char* title;
        bool done;
        if (sJournalTab == 0) {
            title = StepTitle(&kSteps[i]);
            done = kSteps[i].done();
        } else if (sJournalTab == 1) {
            title = id ? kSide[i].titleId : kSide[i].titleEn;
            done = kSide[i].done();
        } else {
            title = kSongNames[i];
            done = JQuest(QUEST_SONG_MINUET + i);
        }
        if (i == sJournalSel) {
            selTitle = title;
            selDone = done;
            Box(play, l + 6, y, split, y + J_ROW_H - 2, gold);
            Box(play, l + 7, y + 1, split - 1, y + J_ROW_H - 3, (Rgba){ 84, 72, 44, 255 });
        } else {
            Box(play, l + 6, y, split, y + J_ROW_H - 2, (Rgba){ 34, 37, 50, 255 });
        }
        if (done) { /* check mark */
            for (int k = 0; k < 6; k++) {
                int cy = k < 2 ? y + 6 + k : y + 7 - (k - 1);
                Box(play, l + 11 + k, cy, l + 12 + k, cy + 2, (Rgba){ 126, 214, 120, 255 });
            }
        }
        RedemakePause_Text(play, title, l + 21, y + 3, 72, done ? 0x9ED69AFFu : 0xF0ECDCFFu);
    }

    int px = split + 8;
    RedemakePause_Text(play, selTitle, px, 48, 96, 0xFFF4D6FFu);
    RedemakePause_Text(play, selDone ? (id ? "Selesai" : "Done") : (id ? "Belum selesai" : "In progress"), px, 62, 68,
                       selDone ? 0x7ED678FFu : 0xFFD670FFu);
    const char* hint = NULL;
    if (sJournalTab == 0) {
        hint = StepHint(&kSteps[sJournalSel]);
    } else if (sJournalTab == 1) {
        hint = id ? kSide[sJournalSel].hintId : kSide[sJournalSel].hintEn;
    }
    if (hint != NULL) {
        RedemakePause_Wrapped(play, hint, px, 75, r - px - 6, 70, 0xDED6C6FFu);
    }
}

/* 0..2 tab chip, 3 close, 10+n visible row; -1 none. */
int RedemakeJournal_HitTest(float x, float y) {
    int16_t l, r;
    JournalBounds(&l, &r);
    if (y >= 24.0f && y < 43.0f) {
        for (int i = 0; i < 3; i++) {
            if (x >= l + kChipX[i] && x < l + kChipX[i + 1] - 4) {
                return i;
            }
        }
        return x >= r - 40 && x < r ? 3 : -1;
    }
    int split = l + (r - l) * 2 / 5 + 4;
    if (x >= l + 6 && x < split && y >= J_ROW_Y && y < J_ROW_Y + J_ROWS * J_ROW_H) {
        return 10 + (int)((y - J_ROW_Y) / J_ROW_H);
    }
    return -1;
}

void RedemakeJournal_Tap(int code) {
    if (code >= 0 && code < 3) {
        sJournalTab = code;
        sJournalSel = 0;
    } else if (code >= 10) {
        int row = sJournalFirst + code - 10;
        if (row < JournalRowCount()) {
            sJournalSel = row;
        }
    }
}

bool RedemakeJournal_Indonesian(void) {
    return JournalIndonesian();
}

/* ------------------------------------------------------------------ */
/* HUD Remake: context prompt, corner item, Songs capsule hint         */
/* ------------------------------------------------------------------ */
static const char* DoActionName(int action) {
    switch (action) {
        case DO_ACTION_CHECK: return "Check";
        case DO_ACTION_ENTER: return "Enter";
        case DO_ACTION_RETURN: return "Return";
        case DO_ACTION_OPEN: return "Open";
        case DO_ACTION_JUMP: return "Jump";
        case DO_ACTION_DECIDE: return "Decide";
        case DO_ACTION_DIVE: return "Dive";
        case DO_ACTION_FASTER: return "Faster";
        case DO_ACTION_THROW: return "Throw";
        case DO_ACTION_CLIMB: return "Climb";
        case DO_ACTION_DROP: return "Drop";
        case DO_ACTION_DOWN: return "Down";
        case DO_ACTION_SAVE: return "Save";
        case DO_ACTION_SPEAK: return "Speak";
        case DO_ACTION_NEXT: return "Next";
        case DO_ACTION_GRAB: return "Grab";
        case DO_ACTION_STOP: return "Stop";
        case DO_ACTION_PUTAWAY: return "Put Away";
        case DO_ACTION_REEL: return "Reel";
        default: return NULL;
    }
}

/* 933 HudRemake_ShowContextPrompt: interaction only, never Attack/None. */
static bool ShowContextPrompt(int action) {
    return On(CVAR_HUD_CONTEXT, 1) && action != DO_ACTION_NONE && action != DO_ACTION_ATTACK &&
           action != DO_ACTION_PUTAWAY && action < DO_ACTION_MAX;
}

/* Prompt pill: button disc + label. The glyph follows the live physical
 * binding (933 Auto HUD) through the host binding-label read; on a host
 * without it, or with nothing bound, it falls back to the N64 button. */
static void DrawPromptPill(PlayState* play, int16_t cx, int16_t cy, char button, const char* label, uint8_t alpha) {
    char btn[2] = { button, '\0' };
    char binding[24];
    const char* glyph = btn;
    if (sApi != NULL && SOH_MOD_API_HAS(sApi, GetBindingLabel) &&
        sApi->GetBindingLabel(button == 'A' ? BTN_A : BTN_B, GlyphFamily(), binding, sizeof(binding)) &&
        binding[0] != '\0') {
        glyph = binding;
    }
    int16_t glyphW = TextWidth(glyph, 2);
    int16_t discR = (int16_t)(glyphW / 2 + 3);
    if (discR < 6) {
        discR = 6;
    }
    int16_t labelW = TextWidth(label, 2);
    int16_t w = (int16_t)(labelW + discR * 2 + 18);
    int16_t x = (int16_t)(cx - w / 2);
    int16_t y = (int16_t)(cy - 9);
    Panel(play, x, y, w, 18, alpha);
    Rgba disc = (button == 'A') ? (Rgba){ 60, 140, 220, alpha } : (Rgba){ 90, 180, 90, alpha };
    Disc(play, (int16_t)(x + 5 + discR), cy, discR, disc);
    Rgba tc = kText;
    tc.a = alpha;
    DrawText(play, glyph, (int16_t)(x + 5 + discR - glyphW / 2), (int16_t)(cy - 5), 2, tc);
    DrawText(play, label, (int16_t)(x + 10 + discR * 2), (int16_t)(cy - 5), 2, tc);
}

/* 933 DrawBottomHint tutorial strip: "Move (LS)  Change View (RS)" for the
 * first seconds of a scene, fading out instead of staying on screen. The
 * sticks are the analogue sticks themselves, so no binding renames them. */
static void DrawBottomHint(PlayState* play, uint8_t alpha) {
    static int sHintScene = -1;
    static u32 sHintStartFrame = 0;
    if (play->sceneNum != sHintScene) {
        sHintScene = play->sceneNum;
        sHintStartFrame = play->state.frames;
    }
    u32 elapsed = play->state.frames - sHintStartFrame; /* ~20 fps gameplay */
    if (elapsed >= 160) {                                /* 8 s, like 933 */
        return;
    }
    if (elapsed > 130) { /* fade over the last 1.5 s */
        alpha = (uint8_t)(alpha * (160 - elapsed) / 30);
    }
    const char* label = "MOVE LS   CHANGE VIEW RS";
    int16_t w = (int16_t)(TextWidth(label, 1) + 16);
    Panel(play, (int16_t)(160 - w / 2), 222, w, 13, alpha);
    Rgba tc = kText;
    tc.a = alpha;
    DrawText(play, label, (int16_t)(160 - TextWidth(label, 1) / 2), 226, 1, tc);
}

static void DrawHudRemake(PlayState* play) {
    if (!HudOn() || gSaveContext.gameMode != GAMEMODE_NORMAL || play->pauseCtx.state != 0) {
        return;
    }
    uint8_t alpha = (uint8_t)MIN(play->interfaceCtx.healthAlpha, 255);
    if (alpha < 8) {
        alpha = 255;
    }
    int msgMode = play->msgCtx.msgMode;
    if (msgMode != MSGMODE_NONE) {
        /* Dialog owns the bottom; one pill at its lower-right (933). */
        if (msgMode == MSGMODE_TEXT_AWAIT_INPUT || msgMode == MSGMODE_TEXT_AWAIT_NEXT) {
            DrawPromptPill(play, 246, 212, 'A', "Next", alpha);
        } else if (play->interfaceCtx.unk_1FC == DO_ACTION_RETURN) {
            DrawPromptPill(play, 246, 212, 'B', "Return", alpha);
        } else if (play->interfaceCtx.unk_1F0 == DO_ACTION_RETURN) {
            DrawPromptPill(play, 246, 212, 'A', "Return", alpha);
        }
        return;
    }
    int actionA = play->interfaceCtx.unk_1F0;
    int actionB = play->interfaceCtx.unk_1FC;
    const char* nameA = ShowContextPrompt(actionA) ? DoActionName(actionA) : NULL;
    const char* nameB = (actionB == DO_ACTION_RETURN && On(CVAR_HUD_CONTEXT, 1)) ? DoActionName(actionB) : NULL;
    Player* player = GET_PLAYER(play);
    bool special = player != NULL && (player->stateFlags1 & (PLAYER_STATE1_CLIMBING_LADDER | PLAYER_STATE1_CLIMBING_LEDGE |
                                                             PLAYER_STATE1_HANGING_OFF_LEDGE | PLAYER_STATE1_IN_WATER));
    /* Diamond position in 933: lower-right of centre (0.585W, 0.79H). */
    if (!special) {
        if (nameA != NULL) {
            DrawPromptPill(play, 187, 190, 'A', nameA, alpha);
        } else if (nameB != NULL) {
            DrawPromptPill(play, 187, 190, 'B', nameB, alpha);
        }
    } else if (nameA != NULL || nameB != NULL) {
        /* Special states keep prompts in the bottom strip (933). */
        if (nameA != NULL) {
            DrawPromptPill(play, 110, 224, 'A', nameA, alpha);
        }
        if (nameB != NULL) {
            DrawPromptPill(play, 220, 224, 'B', nameB, alpha);
        }
    }
    if (!special && player != NULL &&
        !(player->stateFlags1 & (PLAYER_STATE1_INPUT_DISABLED | PLAYER_STATE1_IN_CUTSCENE))) {
        DrawBottomHint(play, alpha);
    }
}

/* Focused item in the top-right corner (933 DrawCornerItem): frame with
 * the shoulder label above and the use label below, shown empty when no
 * item is focused yet, and tappable to open the strip (overlay pointer).
 * Vanilla C-button icons still draw underneath: hiding them needs an
 * interface draw-suppression hook (debt list), same for HideAB/ZrTag. */
static void DrawCornerItem(PlayState* play) {
    if (!On(CVAR_QUICK, 1) || !On(CVAR_HUD_CORNER, 1) || gSaveContext.gameMode != GAMEMODE_NORMAL ||
        play->pauseCtx.state != 0 || play->msgCtx.msgMode != MSGMODE_NONE) {
        return;
    }
    char shoulder[24] = "RB";
    char trigger[24] = "RT";
    if (sApi != NULL && SOH_MOD_API_HAS(sApi, GetBindingLabel)) {
        char buf[24];
        if (sApi->GetBindingLabel(BTN_CLEFT, GlyphFamily(), buf, sizeof(buf)) && buf[0] != '\0') {
            snprintf(shoulder, sizeof(shoulder), "%s", buf);
        }
        if (sApi->GetBindingLabel(BTN_CUP, GlyphFamily(), buf, sizeof(buf)) && buf[0] != '\0') {
            snprintf(trigger, sizeof(trigger), "%s", buf);
        }
    }
    DrawText(play, shoulder, (int16_t)(297 - TextWidth(shoulder, 1) / 2), 9, 1, kAccent);
    Panel(play, 282, 18, 30, 30, 215);
    int slot = gSaveContext.equips.cButtonSlots[0];
    if (slot >= 0 && slot < (int)ARRAY_COUNT(gSaveContext.inventory.items)) {
        int item = gSaveContext.inventory.items[slot];
        if (item != ITEM_NONE && item < 158) {
            DrawIcon(play, gItemIcons[item], 285, 21, 24, 255);
        }
    }
    DrawText(play, trigger, (int16_t)(297 - TextWidth(trigger, 1) / 2), 50, 1, kTextDim);
}

/* Songs capsule: 933 draws a tappable capsule that opens the song menu.
 * The host has OcarinaSongMenu but no ModApi entry to open it or to read
 * its state, and no touch rect registration for mods, so this is a hint
 * capsule only until that host service exists (debt list). */
static void DrawSongsCapsule(PlayState* play) {
    if (!HudOn() || !On(CVAR_SONGS, 1) || gSaveContext.gameMode != GAMEMODE_NORMAL || play->pauseCtx.state != 0 ||
        play->msgCtx.msgMode != MSGMODE_NONE) {
        return;
    }
    if (!JHasItem(ITEM_OCARINA_FAIRY) && !JHasItem(ITEM_OCARINA_TIME)) {
        return;
    }
    Panel(play, 8, 196, 64, 18, 200);
    DrawText(play, "SONGS", 22, 202, 1, kText);
}

/* ------------------------------------------------------------------ */
/* Quick-select carousel (933 RemakeControls carrier scheme)           */
/* Focused item lives in C-Left slot (cButtonSlots[0]/buttonItems[1]) */
/* so HUD/ammo/disabled rules keep working unchanged.                  */
/*                                                                     */
/* Triggers (all merged, edge-detected once):                          */
/*   - N64 carriers C-Left/C-Right: touch LB/R in the ReDemake style, */
/*     keyboard, and gamepad LB/RB once the Remake preset is applied.  */
/*   - Raw physical gamepad LB/RB (GetGamepadButtons, past the        */
/*     mapper): without the preset LB/RB map to N64 L/R, so the       */
/*     carousel never opened for a default gamepad. While a raw       */
/*     shoulder is held its mapped L/R is suppressed below.           */
/*   - Tap the focused-item corner (overlay pointer): opens latched,  */
/*     tap an item to equip, tap the centre item to use it, tap       */
/*     outside / B / Android Back to close.                            */
/* Use focused: C-Up carrier, raw RT, or tap centre. B cancels and     */
/* restores the item focused on open. Y/C-Down toggles sort while      */
/* open, D-Up/D-Down resize, the top slider drags with a second        */
/* finger while a shoulder stays held (933 geometry).                  */
/* The strip stays up briefly after release (linger + fade) so a tap   */
/* is visible instead of a one-frame flash.                            */
/* ------------------------------------------------------------------ */
void func_80083108(PlayState* play); /* z_parameter.c: recalc button states */

static bool sCarouselOpen = false;
static bool sCarouselLatched = false; /* opened by corner tap, no hold needed */
static int sCarouselOpenSlot = -1;
static bool sCarouselCancelSuppress = false;
static int sCarouselLinger = 0; /* frames the strip stays after release */
static float sCarouselFade = 0.0f;
static float sCarouselScroll = 0.0f;
static bool sCarouselScrollValid = false;
static bool sCarouselLastSort = false;
static int sStickDir = 0;
static uint32_t sStickNextFrame = 0;
static uint32_t sRawPadPrev = 0;

/* Pointer thread -> game thread requests, and game thread -> pointer
 * thread published strip state. Only these volatiles cross threads. */
#define TOUCH_PICK_NONE INT32_MIN
static volatile int32_t sTouchPick = TOUCH_PICK_NONE; /* carousel index, wrapped on use */
static volatile int32_t sTouchSizePct = -1; /* slider value waiting for CVar */
static volatile bool sTouchUse = false;
static volatile bool sTouchOpen = false;
static volatile bool sTouchClose = false;
static volatile bool sPubVisible = false;
static volatile bool sPubLatched = false;
static volatile bool sPubUsable = false;
static volatile int32_t sPubCount = 0;
static volatile int32_t sPubSel = -1;
static volatile int32_t sPubSizePct = 125;
static volatile float sPubAspect = 1.777f;

static int32_t QuickSizePct(void) {
    int32_t pct = CVarGetInteger(CVAR_QUICK_SIZE, 125);
    return pct < 70 ? 70 : (pct > 180 ? 180 : pct);
}

static bool SlotUsableForAge(int slot) {
    int item = gSaveContext.inventory.items[slot];
    if (item == ITEM_NONE || item == ITEM_SOLD_OUT) {
        return false;
    }
    /* Age restriction mirrors vanilla pause greying for the common cases;
     * exact parity needs the host item-age table (debt list). */
    if (LINK_IS_ADULT) {
        return item != ITEM_SLINGSHOT && item != ITEM_BOOMERANG && item != ITEM_STICK && item != ITEM_NUT &&
               item != ITEM_MASK_KEATON && item != ITEM_MASK_SKULL && item != ITEM_MASK_SPOOKY &&
               item != ITEM_MASK_BUNNY;
    }
    return item != ITEM_BOW && item != ITEM_BOW_ARROW_FIRE && item != ITEM_BOW_ARROW_ICE &&
           item != ITEM_BOW_ARROW_LIGHT && item != ITEM_HOOKSHOT && item != ITEM_LONGSHOT && item != ITEM_HAMMER &&
           item != ITEM_LENS && item != ITEM_BEAN;
}

/* Item position in the "by type" sort (933 GetItemTypeRank). */
static int ItemTypeRank(int item) {
    static const uint8_t kTypeOrder[] = { 0x03, 0x04, 0x0C, 0x12, 0x06, 0x0A, 0x0B, 0x0E, 0x11, 0x02, 0x09,
                                          0x00, 0x01, 0x10, 0x05, 0x0D, 0x13, 0x0F, 0x07, 0x08, 0x14 };
    if (item >= 0x14 && item <= 0x20) {
        item = 0x14; /* bottles count as one group */
    }
    for (int i = 0; i < (int)ARRAY_COUNT(kTypeOrder); i++) {
        if (kTypeOrder[i] == item) {
            return i;
        }
    }
    return 100 + item;
}

static int CarouselSlots(int* out, int maxOut) {
    int count = 0;
    Player* player = gPlayState != NULL ? GET_PLAYER(gPlayState) : NULL;
    bool onHorse = player != NULL && (player->stateFlags1 & PLAYER_STATE1_ON_HORSE) != 0;
    for (int s = 0; s < (int)ARRAY_COUNT(gSaveContext.inventory.items) && count < maxOut; s++) {
        bool pinned = false;
        for (int target = 4; target <= 6; target++) {
            if (gSaveContext.equips.cButtonSlots[target] == s) {
                pinned = true;
            }
        }
        int item = gSaveContext.inventory.items[s];
        bool horseItem = item == ITEM_BOW || item == ITEM_BOW_ARROW_FIRE || item == ITEM_BOW_ARROW_ICE ||
                         item == ITEM_BOW_ARROW_LIGHT;
        if (!pinned && SlotUsableForAge(s) && (!onHorse || horseItem)) {
            out[count++] = s;
        }
    }
    if (CVarGetInteger(CVAR_QUICK_SORT, 0) != 0) {
        for (int i = 1; i < count; i++) {
            int slot = out[i];
            int rank = ItemTypeRank(gSaveContext.inventory.items[slot]);
            int j = i - 1;
            while (j >= 0 && ItemTypeRank(gSaveContext.inventory.items[out[j]]) > rank) {
                out[j + 1] = out[j];
                j--;
            }
            out[j + 1] = slot;
        }
    }
    return count;
}

static int CarouselSel(const int* slots, int count) {
    for (int i = 0; i < count; i++) {
        if (slots[i] == gSaveContext.equips.cButtonSlots[0]) {
            return i;
        }
    }
    return -1;
}

/* Equip without host ItemAssign (933-only): write the C-Left slot directly,
 * swapping with whichever C slot held the item, like kaleido equip does,
 * then reload the HUD icons and button states the way kaleido/933 do.
 * Without the reload the vanilla HUD kept showing the old item. */
static bool FocusSlot(PlayState* play, int slot) {
    if (slot < 0 || slot == SLOT_NONE || gSaveContext.equips.cButtonSlots[0] == slot) {
        return false;
    }
    int oldSlot = gSaveContext.equips.cButtonSlots[0];
    for (int i = 1; i < 4; i++) {
        if (gSaveContext.equips.cButtonSlots[i] == slot) {
            gSaveContext.equips.cButtonSlots[i] = (uint8_t)oldSlot;
            gSaveContext.equips.buttonItems[i + 1] =
                oldSlot != SLOT_NONE ? gSaveContext.inventory.items[oldSlot] : ITEM_NONE;
            if (gSaveContext.equips.buttonItems[i + 1] != ITEM_NONE) {
                Interface_LoadItemIcon2(play, (uint16_t)(i + 1));
            }
        }
    }
    gSaveContext.equips.cButtonSlots[0] = (uint8_t)slot;
    gSaveContext.equips.buttonItems[1] = gSaveContext.inventory.items[slot];
    Interface_LoadItemIcon1(play, 1);
    func_80083108(play);
    return true;
}

/* 933 ValidateFocusedItem: the focused item is never empty/invalid while
 * a usable item exists (fresh save, age change, old save). */
static void ValidateFocusedItem(PlayState* play) {
    int slots[24];
    int count = CarouselSlots(slots, 24);
    if (count > 0 && CarouselSel(slots, count) < 0) {
        FocusSlot(play, slots[0]);
    }
}

static bool FocusCarouselIndex(PlayState* play, int idx) {
    int slots[24];
    int count = CarouselSlots(slots, 24);
    if (count == 0) {
        return false;
    }
    idx = ((idx % count) + count) % count;
    return FocusSlot(play, slots[idx]);
}

static bool CycleFocused(PlayState* play, int dir) {
    int slots[24];
    int count = CarouselSlots(slots, 24);
    if (count == 0) {
        return false;
    }
    int idx = CarouselSel(slots, count);
    if (idx < 0) {
        idx = dir > 0 ? -1 : count;
    }
    return FocusSlot(play, slots[((idx + dir) % count + count) % count]);
}

static void CarouselSfx(void) {
    Audio_PlaySfxGeneral(NA_SE_SY_CURSOR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                         &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
}

static bool CanUseCarousel(PlayState* play) {
    /* 933 CanUseCarousel, plus the pause state its caller passed in:
     * no carousel (and no world freeze) in a cutscene, dialog, pause,
     * game over or transition. Player_InCsMode was missing here, so a
     * latched strip could freeze actors through a cutscene. */
    return gSaveContext.gameMode == GAMEMODE_NORMAL && play->msgCtx.msgMode == MSGMODE_NONE &&
           play->pauseCtx.state == 0 && play->pauseCtx.debugState == 0 &&
           play->gameOverCtx.state == GAMEOVER_INACTIVE && play->transitionMode == TRANS_MODE_OFF &&
           play->transitionTrigger == TRANS_TRIGGER_OFF && !Player_InCsMode(play);
}

static void CarouselRequestFreeze(bool freeze) {
    if (sApi == NULL) {
        return;
    }
    if (freeze && SOH_MOD_API_HAS(sApi, RequestTimeControl)) {
        /* 933 stops the world outright while picking, so this claim must
         * win over slow-motion claims: 5000 is the documented stasis
         * priority, above the item-wheel header's 1000 and below the
         * host form transform's 10000 (also speed 0). It was 900, so any
         * higher slow-mo claim silently overrode the freeze. */
        sApi->RequestTimeControl("raynnch.redemake.quickselect", 5000, 0.0f, true);
    } else if (!freeze && SOH_MOD_API_HAS(sApi, ReleaseTimeControl)) {
        sApi->ReleaseTimeControl("raynnch.redemake.quickselect");
    }
}

static void CarouselOpen(bool latched) {
    sCarouselOpen = true;
    sCarouselLatched = latched;
    sCarouselOpenSlot = gSaveContext.equips.cButtonSlots[0];
    sCarouselLinger = 0;
    sCarouselScrollValid = false;
    sStickDir = 0;
    CarouselRequestFreeze(true);
}

static void CarouselClose(bool suppress, int linger) {
    sCarouselOpen = false;
    sCarouselLatched = false;
    sCarouselCancelSuppress = suppress;
    sCarouselLinger = linger;
    CarouselRequestFreeze(false);
}

/* Freeze watchdog, on OnGameFrameUpdate (runs every frame, pause and
 * cutscene included). QuickSelectFilterInput alone cannot own the claim:
 * it only runs inside Player_Update with input enabled, so a cutscene,
 * dialog or pause starting mid-pick left the world frozen with nobody
 * able to close the strip, and the host drops all time claims on scene
 * change while sCarouselOpen stayed true, leaving the strip open over a
 * running world. 933 has neither hole: UpdateCarousel runs in Play_Update
 * before the isPaused gate. Here: close when picking is no longer valid,
 * otherwise re-assert the claim so it self-heals. */
static void OnGameFrameUpdate_QuickSelect(void) {
    if (!sCarouselOpen) {
        return;
    }
    PlayState* play = gPlayState;
    if (play == NULL || !On(CVAR_QUICK, 1) || !CanUseCarousel(play)) {
        CarouselClose(false, 0);
        sCarouselCancelSuppress = false;
        sTouchPick = TOUCH_PICK_NONE;
        sTouchUse = sTouchOpen = sTouchClose = false;
        sPubVisible = sPubLatched = sPubUsable = false;
        return;
    }
    CarouselRequestFreeze(true);
}

/* Runs in OnPlayerFilterInput: raw pad in, carrier rewrite out.
 * 933 freezes the whole play update while the carousel is open (z_play
 * isPaused + remakeFrozen: actors incl. Link and projectiles, collision,
 * effects, camera, Interface_Update timers, Environment_Update). A mod
 * approximates with RequestTimeControl(0) -- every actor category except
 * PLAYER/ITEMACTION and Link's children, day clock held -- plus zeroing
 * Link's stick/buttons below. Link's own physics/animation, projectiles,
 * effects, camera, HUD timers and weather still run, so this is not
 * exact parity (debt list #8). The claim is owned by CarouselOpen/Close
 * and re-asserted by OnGameFrameUpdate_QuickSelect. */
static void QuickSelectFilterInput(Player* player, Input* input) {
    (void)player;
    PlayState* play = gPlayState;
    uint32_t raw = (sApi != NULL && SOH_MOD_API_HAS(sApi, GetGamepadButtons)) ? sApi->GetGamepadButtons(0) : 0;
    uint32_t rawPress = raw & ~sRawPadPrev;
    sRawPadPrev = raw;

    if (play == NULL || !On(CVAR_QUICK, 1) || !CanUseCarousel(play)) {
        if (sCarouselOpen) {
            CarouselClose(false, 0);
        }
        sCarouselLinger = 0;
        sCarouselCancelSuppress = false;
        sTouchPick = TOUCH_PICK_NONE;
        sTouchUse = sTouchOpen = sTouchClose = false;
        sPubVisible = sPubLatched = sPubUsable = false;
        return;
    }
    sPubUsable = true;
    ValidateFocusedItem(play);

    if (sTouchSizePct >= 0) {
        int32_t pct = sTouchSizePct;
        sTouchSizePct = -1;
        CVarSetInteger(CVAR_QUICK_SIZE, pct < 70 ? 70 : (pct > 180 ? 180 : pct));
    }

    bool prevPress = CHECK_BTN_ANY(input->press.button, BTN_CLEFT) || (rawPress & SOH_GAMEPAD_LB) != 0 ||
                     (sCarouselOpen && CHECK_BTN_ANY(input->press.button, BTN_DLEFT));
    bool nextPress = CHECK_BTN_ANY(input->press.button, BTN_CRIGHT) || (rawPress & SOH_GAMEPAD_RB) != 0 ||
                     (sCarouselOpen && CHECK_BTN_ANY(input->press.button, BTN_DRIGHT));
    bool held = CHECK_BTN_ANY(input->cur.button, BTN_CLEFT | BTN_CRIGHT) ||
                (raw & (SOH_GAMEPAD_LB | SOH_GAMEPAD_RB)) != 0;
    bool justOpened = false;
    bool consumedCancel = false;

    if (sTouchOpen) {
        sTouchOpen = false;
        if (!sCarouselOpen) {
            CarouselOpen(true);
            justOpened = true;
        }
    }
    if (sTouchClose) {
        sTouchClose = false;
        if (sCarouselOpen) {
            CarouselClose(true, 0);
        }
        sCarouselLinger = 0;
    }

    if (sCarouselCancelSuppress) {
        if (!held) {
            sCarouselCancelSuppress = false;
        }
    } else if (!sCarouselOpen) {
        /* The press that opens only opens: the focused item stays (933). */
        if (prevPress || nextPress) {
            CarouselOpen(false);
            justOpened = true;
        }
    } else if (!held && !sCarouselLatched) {
        CarouselClose(false, 18); /* linger ~0.9s so a tap is seen */
    } else if (!justOpened && CHECK_BTN_ANY(input->press.button, BTN_B)) {
        if (sCarouselOpenSlot >= 0 && sCarouselOpenSlot != SLOT_NONE) {
            FocusSlot(play, sCarouselOpenSlot);
        }
        CarouselClose(true, 6);
        consumedCancel = true;
        CarouselSfx();
    } else if (!justOpened) {
        if (CHECK_BTN_ANY(input->press.button, BTN_CDOWN) || (rawPress & SOH_GAMEPAD_Y) != 0) {
            CVarSetInteger(CVAR_QUICK_SORT, CVarGetInteger(CVAR_QUICK_SORT, 0) != 0 ? 0 : 1);
            CarouselSfx();
        } else if (CHECK_BTN_ANY(input->press.button, BTN_DUP)) {
            int32_t pct = QuickSizePct() + 5;
            CVarSetInteger(CVAR_QUICK_SIZE, pct > 180 ? 180 : pct);
            CarouselSfx();
        } else if (CHECK_BTN_ANY(input->press.button, BTN_DDOWN)) {
            int32_t pct = QuickSizePct() - 5;
            CVarSetInteger(CVAR_QUICK_SIZE, pct < 70 ? 70 : pct);
            CarouselSfx();
        }
        if (prevPress) {
            if (CycleFocused(play, -1)) {
                CarouselSfx();
            }
        } else if (nextPress) {
            if (CycleFocused(play, 1)) {
                CarouselSfx();
            }
        } else {
            int dir = input->cur.stick_x < -42 ? -1 : (input->cur.stick_x > 42 ? 1 : 0);
            if (dir == 0) {
                sStickDir = 0;
            } else if (dir != sStickDir || play->gameplayFrames >= sStickNextFrame) {
                if (CycleFocused(play, dir)) {
                    CarouselSfx();
                }
                sStickNextFrame = play->gameplayFrames + (dir != sStickDir ? 18 : 7);
                sStickDir = dir;
            }
        }
    }

    /* Touch tap/slide pick, also during the linger after release. */
    if (sTouchPick != TOUCH_PICK_NONE) {
        int32_t pick = sTouchPick;
        sTouchPick = TOUCH_PICK_NONE;
        if ((sCarouselOpen || sCarouselLinger > 0) && FocusCarouselIndex(play, pick)) {
            CarouselSfx();
        }
    }
    if (!sCarouselOpen && sCarouselLinger > 0) {
        sCarouselLinger--;
    }

    /* Publish strip state for the pointer thread. */
    {
        int slots[24];
        int count = CarouselSlots(slots, 24);
        sPubCount = count;
        sPubSel = CarouselSel(slots, count);
        sPubSizePct = QuickSizePct();
        sPubVisible = sCarouselOpen || sCarouselLinger > 0;
        sPubLatched = sCarouselLatched;
    }

    /* Carrier rewrite (933 RemakeControls_ModifyPlayerInput, item part):
     * C-Up / raw RT uses the focused item; C-Left/Right/Down are consumed
     * by the carousel and hidden from vanilla Link. Jump (C-Down in 933)
     * is host ManualJump here, not reimplemented. Z also raises the
     * shield (933), so claiming RT for item use loses no shield. */
    bool useHeld = CHECK_BTN_ANY(input->cur.button, BTN_CUP) || (raw & SOH_GAMEPAD_RT) != 0;
    bool usePress = CHECK_BTN_ANY(input->press.button, BTN_CUP) || (rawPress & SOH_GAMEPAD_RT) != 0;
    if (sTouchUse) {
        sTouchUse = false;
        useHeld = usePress = true;
    }
    input->cur.button &= ~(BTN_CUP | BTN_CLEFT | BTN_CRIGHT | BTN_CDOWN);
    input->press.button &= ~(BTN_CUP | BTN_CLEFT | BTN_CRIGHT | BTN_CDOWN);
    if ((raw & (SOH_GAMEPAD_LB | SOH_GAMEPAD_RB)) != 0) {
        input->cur.button &= ~(BTN_L | BTN_R); /* mapped put-away/shield */
        input->press.button &= ~(BTN_L | BTN_R);
    }
    if ((raw & SOH_GAMEPAD_RT) != 0) {
        input->cur.button &= ~BTN_R;
        input->press.button &= ~BTN_R;
    }
    if (sCarouselOpen) {
        /* Link stands still while picking (933 world freeze). */
        input->cur.button &= ~(BTN_A | BTN_B | BTN_DUP | BTN_DDOWN | BTN_DLEFT | BTN_DRIGHT);
        input->press.button &= ~(BTN_A | BTN_B | BTN_DUP | BTN_DDOWN | BTN_DLEFT | BTN_DRIGHT);
        input->cur.stick_x = 0;
        input->cur.stick_y = 0;
    }
    if (consumedCancel) {
        input->press.button &= ~BTN_B;
        input->cur.button &= ~BTN_B;
    }
    if (CHECK_BTN_ANY(input->cur.button, BTN_Z)) {
        input->cur.button |= BTN_R;
    }
    if (CHECK_BTN_ANY(input->press.button, BTN_Z)) {
        input->press.button |= BTN_R;
    }
    if (useHeld) {
        input->cur.button |= BTN_CLEFT;
    }
    if (usePress) {
        input->press.button |= BTN_CLEFT;
    }
}

/* Item name by inventory numbering (933 GetItemName). */
static const char* QuickItemName(int item) {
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

/* 933 GetAmmoInfo: which items show a quantity, and when it is full. */
static bool QuickAmmoInfo(int item, int* outAmmo, bool* outFull) {
    int i = item;
    if (i >= ITEM_BOW_ARROW_FIRE && i <= ITEM_BOW_ARROW_LIGHT) {
        i = ITEM_BOW;
    }
    if (!(i == ITEM_STICK || i == ITEM_NUT || i == ITEM_BOMB || i == ITEM_BOW || i == ITEM_SLINGSHOT ||
          i == ITEM_BOMBCHU || i == ITEM_BEAN)) {
        return false;
    }
    int ammo = AMMO(i);
    *outAmmo = ammo;
    *outFull = (i == ITEM_BOW && ammo == CUR_CAPACITY(UPG_QUIVER)) ||
               (i == ITEM_BOMB && ammo == CUR_CAPACITY(UPG_BOMB_BAG)) ||
               (i == ITEM_SLINGSHOT && ammo == CUR_CAPACITY(UPG_BULLET_BAG)) ||
               (i == ITEM_STICK && ammo == CUR_CAPACITY(UPG_STICKS)) ||
               (i == ITEM_NUT && ammo == CUR_CAPACITY(UPG_NUTS)) || (i == ITEM_BOMBCHU && ammo == 50) ||
               (i == ITEM_BEAN && ammo == 15);
    return true;
}

static Rgba Col(int r, int g, int b, float a) {
    Rgba c = { (uint8_t)r, (uint8_t)g, (uint8_t)b, (uint8_t)(a < 0.0f ? 0 : (a > 255.0f ? 255 : a)) };
    return c;
}

static void BorderRect(PlayState* play, int16_t x, int16_t y, int16_t w, int16_t h, int16_t t, Rgba c) {
    Rect(play, x, y, (int16_t)(x + w), (int16_t)(y + t), c);
    Rect(play, x, (int16_t)(y + h - t), (int16_t)(x + w), (int16_t)(y + h), c);
    Rect(play, x, y, (int16_t)(x + t), (int16_t)(y + h), c);
    Rect(play, (int16_t)(x + w - t), y, (int16_t)(x + w), (int16_t)(y + h), c);
}

static void DrawArrow(PlayState* play, int16_t cx, int16_t cy, int dir, int16_t aw, int16_t ah, Rgba c) {
    for (int16_t i = 0; i < aw; i++) {
        int16_t half = (int16_t)(ah / 2 - (ah / 2) * i / (aw > 0 ? aw : 1));
        int16_t x = (int16_t)(cx + dir * (aw - i));
        Rect(play, x, (int16_t)(cy - half), (int16_t)(x + 1), (int16_t)(cy + half + 1), c);
    }
}

/* Size slider pill, 933 geometry: centre (W/2, 0.0825H), track +-0.21H
 * maps 70..180%, - / + at +-0.265H step 5%. Drawn in GBI units
 * (240 = screen height); the pointer hit zone mirrors these fractions. */
static void DrawQuickSizeSlider(PlayState* play, int32_t pct) {
    float fade = sCarouselFade;
    int16_t cx = 160, cy = 20, halfW = 101, halfH = 10;
    Rect(play, (int16_t)(cx - halfW), (int16_t)(cy - halfH), (int16_t)(cx + halfW), (int16_t)(cy + halfH),
         Col(13, 16, 24, 225.0f * fade));
    BorderRect(play, (int16_t)(cx - halfW), (int16_t)(cy - halfH), (int16_t)(halfW * 2), (int16_t)(halfH * 2), 1,
               Col(230, 201, 122, 230.0f * fade));
    Rgba ink = Col(255, 244, 214, 255.0f * fade);
    DrawText(play, "SIZE", (int16_t)(cx - 96), (int16_t)(cy - 3), 1, ink);
    DrawText(play, "-", (int16_t)(cx - 66), (int16_t)(cy - 3), 1, ink);
    DrawText(play, "+", (int16_t)(cx + 62), (int16_t)(cy - 3), 1, ink);
    char buf[8];
    snprintf(buf, sizeof(buf), "%d%%", (int)pct);
    DrawText(play, buf, (int16_t)(cx + 74), (int16_t)(cy - 3), 1, ink);
    int16_t trackL = (int16_t)(cx - 50), trackR = (int16_t)(cx + 50);
    Rect(play, trackL, (int16_t)(cy - 1), trackR, (int16_t)(cy + 2), Col(255, 255, 255, 60.0f * fade));
    float t = (float)(pct - 70) / 110.0f;
    int16_t knobX = (int16_t)(trackL + t * (float)(trackR - trackL));
    Rect(play, trackL, (int16_t)(cy - 1), knobX, (int16_t)(cy + 2), Col(240, 200, 110, 255.0f * fade));
    Disc(play, knobX, cy, 6, Col(255, 244, 214, 255.0f * fade));
}

/* Centre strip, 933 proportions: centre (W/2, 0.47H), slot 0.168H,
 * spacing 0.266H capped for narrow screens, both scaled by the size
 * slider; darkened background, name, position bar, hints. */
static void DrawQuickSelectStrip(PlayState* play) {
    if (gSaveContext.gameMode != GAMEMODE_NORMAL || play->pauseCtx.state != 0 ||
        play->msgCtx.msgMode != MSGMODE_NONE) {
        sCarouselFade = 0.0f; /* never fade out over pause/dialog */
        sCarouselScrollValid = false;
        return;
    }
    bool visible = On(CVAR_QUICK, 1) && (sCarouselOpen || sCarouselLinger > 0);
    sCarouselFade += ((visible ? 1.0f : 0.0f) - sCarouselFade) * 0.35f;
    if (!visible && sCarouselFade < 0.02f) {
        sCarouselFade = 0.0f;
        sCarouselScrollValid = false;
        return;
    }
    float fade = sCarouselFade;
    int32_t pct = QuickSizePct();
    float scale = (float)pct / 100.0f;
    float aspect = sPubAspect > 0.5f ? sPubAspect : 1.777f;
    float spacingCap = aspect / 4.0f - 0.042f * scale;
    if (spacingCap < 0.18f) {
        spacingCap = 0.18f;
    }
    float spacing = 240.0f * fminf(0.266f * scale, spacingCap);
    float slotBase = 240.0f * 0.168f * scale;
    const int16_t cx = 160, cy = 113; /* 0.47H */

    Rect(play, -200, 0, 520, 240, Col(0, 0, 0, 165.0f * fade));

    int slots[24];
    int count = CarouselSlots(slots, 24);
    if (count == 0) {
        int16_t size = (int16_t)(slotBase * 1.12f);
        int16_t x = (int16_t)(cx - size / 2), y = (int16_t)(cy - size / 2);
        Rect(play, x, y, (int16_t)(x + size), (int16_t)(y + size), Col(46, 36, 24, 235.0f * fade));
        BorderRect(play, x, y, size, size, 2, Col(255, 255, 255, 255.0f * fade));
        const char* label = "NO ITEMS";
        DrawText(play, label, (int16_t)(cx - TextWidth(label, 2) / 2), (int16_t)(cy + 49), 2,
                 Col(255, 255, 255, 255.0f * fade));
        DrawQuickSizeSlider(play, pct);
        return;
    }
    int sel = CarouselSel(slots, count);
    if (sel < 0) {
        sel = 0;
    }
    bool sortByType = CVarGetInteger(CVAR_QUICK_SORT, 0) != 0;
    if (!sCarouselScrollValid || sortByType != sCarouselLastSort) {
        sCarouselScroll = (float)sel;
        sCarouselScrollValid = true;
        sCarouselLastSort = sortByType;
    }
    float delta = (float)sel - sCarouselScroll;
    float halfCount = 0.5f * (float)count;
    while (delta > halfCount) {
        delta -= (float)count;
    }
    while (delta < -halfCount) {
        delta += (float)count;
    }
    sCarouselScroll += delta * 0.4f;
    if (sCarouselScroll < 0.0f) {
        sCarouselScroll += (float)count;
    }
    if (sCarouselScroll >= (float)count) {
        sCarouselScroll -= (float)count;
    }

    int base = (int)lroundf(sCarouselScroll);
    int lo = -3, hi = 3;
    if (count < 7) {
        lo = -((count - 1) / 2);
        hi = lo + count - 1;
    }
    /* Neighbours first, centre slot last (933 draw order). */
    for (int pass = 0; pass < 2; pass++) {
        for (int k = lo; k <= hi; k++) {
            int pos = base + k;
            float d = fabsf((float)pos - sCarouselScroll);
            if ((pass == 1) != (d < 0.5f)) {
                continue;
            }
            float focus = fmaxf(0.0f, 1.0f - d);
            float alpha = 0.55f + 0.45f * focus;
            if (d > 2.0f) {
                alpha *= fmaxf(0.0f, 3.0f - d);
            }
            alpha *= fade;
            if (alpha <= 0.01f) {
                continue;
            }
            int idx = ((pos % count) + count) % count;
            int item = gSaveContext.inventory.items[slots[idx]];
            float size = slotBase * (1.0f + 0.12f * focus);
            int16_t scx = (int16_t)(cx + ((float)pos - sCarouselScroll) * spacing);
            int16_t half = (int16_t)(size * 0.5f);
            int16_t x = (int16_t)(scx - half), y = (int16_t)(cy - half);
            int16_t side = (int16_t)(half * 2);
            if (focus > 0.01f) {
                BorderRect(play, (int16_t)(x - 3), (int16_t)(y - 3), (int16_t)(side + 6), (int16_t)(side + 6), 2,
                           Col(255, 235, 170, 60.0f * focus * fade));
            }
            Rect(play, x, y, (int16_t)(x + side), (int16_t)(y + side),
                 Col((int)(46.0f + 130.0f * focus), (int)(36.0f + 102.0f * focus), (int)(24.0f + 42.0f * focus),
                     235.0f * alpha));
            BorderRect(play, x, y, side, side, 2, Col(18, 13, 8, 255.0f * alpha));
            int16_t inset = (int16_t)(size * 0.04f);
            if (inset < 2) {
                inset = 2;
            }
            BorderRect(play, (int16_t)(x + inset), (int16_t)(y + inset), (int16_t)(side - inset * 2),
                       (int16_t)(side - inset * 2), 1, Col(96, 78, 50, 170.0f * alpha));
            if (focus > 0.01f) {
                BorderRect(play, x, y, side, side, 2, Col(255, 255, 255, 255.0f * focus * fade));
            }
            if (item != ITEM_NONE && item < 158) {
                int16_t icon = (int16_t)(size * 0.74f);
                DrawIcon(play, gItemIcons[item], (int16_t)(scx - icon / 2), (int16_t)(cy - icon / 2), icon,
                         (uint8_t)(255.0f * alpha));
            }
            int ammo;
            bool full;
            if (QuickAmmoInfo(item, &ammo, &full)) {
                char buf[8];
                snprintf(buf, sizeof(buf), "%d", ammo);
                Rgba ammoCol = ammo == 0 ? Col(255, 90, 90, 255.0f * alpha)
                               : full    ? Col(120, 255, 120, 255.0f * alpha)
                                         : Col(255, 255, 255, 255.0f * alpha);
                DrawText(play, buf, (int16_t)(x + side - TextWidth(buf, 2) - 3), (int16_t)(y + side - 13), 2,
                         ammoCol);
            }
        }
    }

    /* Arrows beside the selected slot. */
    {
        float ax = fminf(slotBase * 0.80f, spacing * 0.62f);
        DrawArrow(play, (int16_t)(cx - ax), cy, -1, (int16_t)(slotBase * 0.08f), (int16_t)(slotBase * 0.20f),
                  Col(255, 255, 255, 255.0f * fade));
        DrawArrow(play, (int16_t)(cx + ax), cy, 1, (int16_t)(slotBase * 0.08f), (int16_t)(slotBase * 0.20f),
                  Col(255, 255, 255, 255.0f * fade));
    }

    const char* name = QuickItemName(gSaveContext.inventory.items[slots[sel]]);
    if (name[0] != '\0') {
        DrawText(play, name, (int16_t)(cx - TextWidth(name, 2) / 2), (int16_t)(cy + 44), 2,
                 Col(255, 255, 255, 255.0f * fade));
    }
    /* Position bar. */
    {
        int16_t bw = 34, by = (int16_t)(cy + 63);
        Rect(play, (int16_t)(cx - bw / 2), by, (int16_t)(cx + bw / 2), (int16_t)(by + 2),
             Col(255, 255, 255, 45.0f * fade));
        float t = count > 1 ? fminf(1.0f, fmaxf(0.0f, sCarouselScroll / (float)(count - 1))) : 0.5f;
        int16_t tw = 7;
        int16_t tx = (int16_t)(cx - bw / 2 + t * (float)(bw - tw));
        Rect(play, tx, by, (int16_t)(tx + tw), (int16_t)(by + 2), Col(240, 200, 110, 255.0f * fade));
    }
    const char* hint = "LB/RB OR STICK SELECT - RT USE - B CANCEL";
    DrawText(play, hint, (int16_t)(cx - TextWidth(hint, 1) / 2), (int16_t)(cy + 72), 1,
             Col(255, 255, 255, 255.0f * fade));
    char sortLine[64];
    snprintf(sortLine, sizeof(sortLine), "SORT: %s (Y)   SIZE: D-UP/D-DOWN", sortByType ? "BY TYPE" : "DEFAULT");
    DrawText(play, sortLine, (int16_t)(cx - TextWidth(sortLine, 1) / 2), (int16_t)(cy + 82), 1,
             Col(230, 215, 170, 230.0f * fade));

    DrawQuickSizeSlider(play, pct);
}

/* ------------------------------------------------------------------ */
/* Overlay pointer: strip tap/slide, size slider, corner-tap open.     */
/* Runs on the platform UI thread; touches only the volatiles above.   */
/* Geometry mirrors DrawQuickSelectStrip (fractions of screen height). */
/* ------------------------------------------------------------------ */
static int32_t sPtrId = -1;
static int sPtrMode = 0; /* 1 strip, 2 slider */
static float sPtrStartDxH = 0.0f;
static int32_t sPtrBaseSel = 0;
static int32_t sPtrTapOffset = 0;
static bool sPtrMoved = false;
static bool sPtrSliderStep = false;

static float QuickSpacingH(float scale) {
    float aspect = sPubAspect > 0.5f ? sPubAspect : 1.777f;
    float cap = aspect / 4.0f - 0.042f * scale;
    if (cap < 0.18f) {
        cap = 0.18f;
    }
    return fminf(0.266f * scale, cap);
}

static void SliderApply(float dxH, bool initial) {
    if (initial && fabsf(fabsf(dxH) - 0.265f) < 0.04f) {
        int32_t pct = sPubSizePct + (dxH < 0.0f ? -5 : 5);
        sTouchSizePct = pct < 70 ? 70 : (pct > 180 ? 180 : pct);
        sPtrSliderStep = true;
        return;
    }
    if (sPtrSliderStep) {
        return;
    }
    float t = (dxH + 0.21f) / 0.42f;
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    sTouchSizePct = 70 + (int32_t)lroundf(t * 110.0f);
}

static bool OverlayPointer_Quick(float x, float y, int32_t phase, int32_t pointerId) {
    float aspect = sPubAspect > 0.5f ? sPubAspect : 1.777f;
    float dxH = (x - 0.5f) * aspect; /* offset from centre, height units */
    float scale = (float)sPubSizePct / 100.0f;

    if (phase == SOH_POINTER_DOWN) {
        if (sPubVisible) {
            if (fabsf(y - 0.0825f) <= 0.06f && fabsf(dxH) <= 0.44f) {
                sPtrId = pointerId;
                sPtrMode = 2;
                sPtrSliderStep = false;
                SliderApply(dxH, true);
                return true;
            }
            float spacing = QuickSpacingH(scale);
            float halfTouch = 0.168f * scale * 0.6f;
            if (fabsf(y - 0.47f) <= halfTouch && sPubCount > 0) {
                int32_t k = (int32_t)lroundf(dxH / spacing);
                if (k >= -3 && k <= 3 && fabsf(dxH - (float)k * spacing) <= spacing * 0.5f) {
                    sPtrId = pointerId;
                    sPtrMode = 1;
                    sPtrStartDxH = dxH;
                    sPtrBaseSel = sPubSel > 0 ? sPubSel : 0;
                    sPtrTapOffset = k;
                    sPtrMoved = false;
                    return true;
                }
            }
            if (sPubLatched) {
                sTouchClose = true; /* tap outside closes the latched strip */
                return true;
            }
            return false;
        }
        if (sPubUsable && x > 0.74f && y < 0.24f) {
            sTouchOpen = true; /* tap the focused-item corner */
            return true;
        }
        return false;
    }

    if (pointerId != sPtrId || sPtrMode == 0) {
        return false;
    }
    if (phase == SOH_POINTER_MOVE) {
        if (sPtrMode == 2) {
            SliderApply(dxH, false);
        } else if (sPubCount > 0) {
            float spacing = QuickSpacingH(scale);
            if (!sPtrMoved && fabsf(dxH - sPtrStartDxH) < 0.04f) {
                return true;
            }
            sPtrMoved = true;
            /* Dragging left slides towards the next item (933). */
            sTouchPick = sPtrBaseSel - (int32_t)lroundf((dxH - sPtrStartDxH) / spacing);
        }
        return true;
    }
    /* Up / cancel. */
    if (phase == SOH_POINTER_UP && sPtrMode == 1 && !sPtrMoved && sPubCount > 0) {
        int32_t sel = sPubSel > 0 ? sPubSel : 0;
        if (sPtrTapOffset == 0) {
            sTouchUse = true; /* tap centre item: use it and close */
            sTouchClose = true;
        } else {
            sTouchPick = sel + sPtrTapOffset;
        }
    }
    sPtrId = -1;
    sPtrMode = 0;
    return true;
}

static void OverlayDraw_Quick(float width, float height) {
    /* The strip itself is GBI (item icons); the overlay only learns the
     * aspect for pointer geometry. Render thread: one volatile write. */
    if (height > 0.0f) {
        sPubAspect = width / height;
    }
}

static bool OverlayBack_Quick(void) {
    if (!sPubVisible) {
        return false;
    }
    sTouchClose = true;
    return true;
}

/* Hook glue                                                           */
/* ------------------------------------------------------------------ */
static void OnInterfaceDrawEnd_HudJournal(PlayState* play) {
    if (play == NULL || CVarGetInteger(CVAR_MASTER, 1) == 0) {
        return;
    }
    SetupSolid(play);
    DrawHudRemake(play);
    DrawCornerItem(play);
    DrawSongsCapsule(play);
    DrawQuickSelectStrip(play);
    DrawObjectiveToast(play);
    DrawPauseCard(play);
    DrawJournalPanel(play);
}

static void OnPlayerUpdate_HudJournal(void) {
    if (gPlayState != NULL && gPlayState->pauseCtx.state == 0 && HudOn() && On(CVAR_HUD_MINIMAP, 1)) {
        R_MINIMAP_DISABLED = 0;
    }
}

/* Journal navigation inside pause. D-Up opens (933: tab bar / sidebar /
 * touch utility -- none reachable from a mod today); while open, D-Pad
 * navigates and B closes, consuming the input so vanilla pause stays put. */
static void OnKaleidoInput_HudJournal(PlayState* play, Input* input, bool* handled) {
    if (CVarGetInteger("gMods.ReDemake.TabbedPause", 0) != 0 &&
        CVarGetInteger(CVAR_MASTER, 1) != 0) {
        return; /* pause_map.c drives the Journal tab through the wrappers below */
    }
    // Explicit opens (sidebar/utility/D-Up) work with the Quest Journal
    // toggle off, like 933: the toggle only gates the objective card/toast.
    // Gating here also closed a sidebar-opened Journal on the next frame.
    if (!JournalUsable() || play->pauseCtx.state != 6) {
        sJournalOpen = false;
        return;
    }
    if (!sJournalOpen) {
        if (CHECK_BTN_ANY(input->press.button, BTN_DUP)) {
            sJournalOpen = true;
            sJournalSel = 0;
            *handled = true;
            CarouselSfx();
        }
        return;
    }
    *handled = true;
    if (CHECK_BTN_ANY(input->press.button, BTN_B) || CHECK_BTN_ANY(input->press.button, BTN_DUP)) {
        sJournalOpen = false;
        CarouselSfx();
    } else if (CHECK_BTN_ANY(input->press.button, BTN_DLEFT)) {
        sJournalTab = (sJournalTab + 2) % 3;
        sJournalSel = 0;
        CarouselSfx();
    } else if (CHECK_BTN_ANY(input->press.button, BTN_DRIGHT)) {
        sJournalTab = (sJournalTab + 1) % 3;
        sJournalSel = 0;
        CarouselSfx();
    } else if (CHECK_BTN_ANY(input->press.button, BTN_DDOWN)) {
        if (sJournalSel < JournalRowCount() - 1) {
            sJournalSel++;
        }
        CarouselSfx();
    } else if (CHECK_BTN_ANY(input->press.button, BTN_DUP)) {
        if (sJournalSel > 0) {
            sJournalSel--;
        }
        CarouselSfx();
    }
}

/* Touch utility bar (touch.c) opens the Journal directly, like 933.
 * Returns false when the Journal feature is off/unusable so the caller
 * can fall back to the pause Map page instead of a dead button. */
bool RedemakeJournal_OpenFromUtility(void) {
    if (!JournalUsable()) {
        return false;
    }
    sJournalOpen = true;
    sJournalSel = 0;
    return true;
}
/* Wrappers for the tabbed pause (pause_map.c): the Journal is its fifth
 * tab there instead of the D-Up overlay above. */
bool RedemakeJournal_IsEnabled(void) {
    return JournalOn() && JournalUsable();
}
void RedemakeJournal_SetOpen(bool open) {
    sJournalOpen = open && RedemakeJournal_IsEnabled();
    if (open) {
        sJournalSel = 0;
    }
}
bool RedemakeJournal_IsOpen(void) {
    return sJournalOpen;
}
/* D-Pad navigation while the Journal tab is shown; true = consumed.
 * B is left to the caller (it leaves the tab / opens the save prompt). */
bool RedemakeJournal_HandleNav(PlayState* play, Input* input) {
    (void)play;
    if (!sJournalOpen) {
        return false;
    }
    if (CHECK_BTN_ANY(input->press.button, BTN_DLEFT)) {
        sJournalTab = (sJournalTab + 2) % 3;
        sJournalSel = 0;
    } else if (CHECK_BTN_ANY(input->press.button, BTN_DRIGHT)) {
        sJournalTab = (sJournalTab + 1) % 3;
        sJournalSel = 0;
    } else if (CHECK_BTN_ANY(input->press.button, BTN_DDOWN)) {
        if (sJournalSel < JournalRowCount() - 1) {
            sJournalSel++;
        }
    } else if (CHECK_BTN_ANY(input->press.button, BTN_DUP)) {
        if (sJournalSel > 0) {
            sJournalSel--;
        }
    } else {
        return false;
    }
    CarouselSfx();
    return true;
}
void RedemakeJournal_DrawPanel(PlayState* play) {
    DrawJournalPanel(play);
}

/* ------------------------------------------------------------------ */
/* Menu widgets (Enhancements > ReDemake, sidebar owned by redemake.c) */
/* ------------------------------------------------------------------ */
static void AddCheckbox(const char* label, const char* cvar, const char* tooltip, int32_t def) {
    SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
    w.section = RM_SECTION;
    w.sidebar = sRmSidebar;
    w.column = sRmColumn;
    w.type = SOH_MOD_MENU_CHECKBOX;
    w.label = label;
    w.cvar = cvar;
    w.tooltip = tooltip;
    w.defaultInt = def;
    sApi->RegisterMenuWidget(&w);
}


static void AddText(const char* label) {
    SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
    w.section = RM_SECTION;
    w.sidebar = sRmSidebar;
    w.column = sRmColumn;
    w.type = SOH_MOD_MENU_TEXT;
    w.label = label;
    sApi->RegisterMenuWidget(&w);
}

static void AddGroup(const char* label) {
    SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
    w.section = RM_SECTION;
    w.sidebar = sRmSidebar;
    w.column = sRmColumn;
    w.type = SOH_MOD_MENU_SEPARATOR_TEXT;
    w.label = label;
    sApi->RegisterMenuWidget(&w);
}

static void AddSlider(const char* label, const char* cvar, const char* tooltip, int32_t def, int32_t min,
                      int32_t max) {
    SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
    w.section = RM_SECTION;
    w.sidebar = sRmSidebar;
    w.column = sRmColumn;
    w.type = SOH_MOD_MENU_INT_SLIDER;
    w.label = label;
    w.cvar = cvar;
    w.tooltip = tooltip;
    w.defaultInt = def;
    w.minInt = min;
    w.maxInt = max;
    sApi->RegisterMenuWidget(&w);
}

static void DrawAutoHudPreview(void) {
    static const char* const kStyles[] = { "Original (N64)", "Xbox", "PlayStation", "Switch", "ReDemake" };
    static const char* const kLayouts[] = { "Light Keys", "Xbox", "PlayStation", "Switch" };
    static const struct { const char* name; uint32_t mask; const char* fb; } kActs[] = {
        { "A", BTN_A, "A" }, { "B", BTN_B, "B" }, { "C-Up", BTN_CUP, "RT" },
        { "C-Down", BTN_CDOWN, "Y" }, { "C-Left", BTN_CLEFT, "RB" }, { "C-Right", BTN_CRIGHT, "LB" },
        { "L", BTN_L, "LB" }, { "R", BTN_R, "RB" }, { "Z", BTN_Z, "LT" }, { "Start", BTN_START, "Start" },
        { "D-Up", BTN_DUP, "D-Up" }, { "D-Down", BTN_DDOWN, "D-Down" },
        { "D-Left", BTN_DLEFT, "D-Left" }, { "D-Right", BTN_DRIGHT, "D-Right" },
    };
    int32_t style = CVarGetInteger(CVAR_ICON_STYLE, 0);
    int32_t layout = CVarGetInteger(CVAR_ICON_LAYOUT, 0);
    char buf[192], b1[24], b2[24];
    if (style < 0 || style > 4) style = 0;
    if (layout < 0 || layout > 3) layout = 0;
    snprintf(buf, sizeof(buf), "%s%s%s | %s theme", kStyles[style], style == 4 ? " " : "",
             style == 4 ? kLayouts[layout] : "", CVarGetInteger(CVAR_GLYPH_THEME, 0) ? "White" : "Black");
    ModUI_Text(buf);
    snprintf(buf, sizeof(buf), "B -> %s | C-Left -> %s", BindingGlyph(BTN_B, "B", b1, sizeof(b1)),
             BindingGlyph(BTN_CLEFT, "RB", b2, sizeof(b2)));
    ModUI_Text(buf);
    int conflicts = 0;
    if (sApi != NULL && SOH_MOD_API_HAS(sApi, GetBindingConflicts)) {
        for (size_t i = 0; i < sizeof(kActs) / sizeof(kActs[0]); i++) {
            uint32_t others[8];
            uint32_t n = sApi->GetBindingConflicts(kActs[i].mask, others, 8);
            for (uint32_t j = 0; j < n && j < 8; j++) {
                for (size_t k = i + 1; k < sizeof(kActs) / sizeof(kActs[0]); k++) {
                    if (others[j] == kActs[k].mask) conflicts++;
                }
            }
        }
    }
    snprintf(buf, sizeof(buf), "Auto %s | %s", CVarGetInteger(CVAR_AUTO_HUD, 1) ? "ON" : "OFF",
             conflicts == 0 ? "No conflicts" : "Conflicts found (see below)");
    if (conflicts == 0) ModUI_Text(buf); else { static const float kOrange[4] = { 1.0f, 0.6f, 0.2f, 1.0f }; ModUI_TextColored(kOrange, buf); };
    if (ModUI_CollapsingHeader("All buttons", 0)) {
        for (size_t i = 0; i < sizeof(kActs) / sizeof(kActs[0]); i++) {
            char g[24];
            snprintf(buf, sizeof(buf), "%s -> %s", kActs[i].name,
                     BindingGlyph(kActs[i].mask, kActs[i].fb, g, sizeof(g)));
            ModUI_Text(buf);
        }
        if (sApi != NULL && SOH_MOD_API_HAS(sApi, GetBindingConflicts)) {
            for (size_t i = 0; i < sizeof(kActs) / sizeof(kActs[0]); i++) {
                uint32_t others[8];
                uint32_t n = sApi->GetBindingConflicts(kActs[i].mask, others, 8);
                for (uint32_t j = 0; j < n && j < 8; j++) {
                    for (size_t k = i + 1; k < sizeof(kActs) / sizeof(kActs[0]); k++) {
                        if (others[j] == kActs[k].mask) {
                            char g[24];
                            snprintf(buf, sizeof(buf), "Conflict: %s and %s both use %s", kActs[i].name,
                                     kActs[k].name, BindingGlyph(kActs[i].mask, kActs[i].fb, g, sizeof(g)));
                            { static const float kOrange[4] = { 1.0f, 0.6f, 0.2f, 1.0f }; ModUI_TextColored(kOrange, buf); };
                        }
                    }
                }
            }
        }
    }
}
static void AddCombo(const char* label, const char* cvar, const char* tooltip, int32_t def,
                     const char* const* values, uint32_t count) {
    SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
    w.section = RM_SECTION; w.sidebar = sRmSidebar; w.column = sRmColumn;
    w.type = SOH_MOD_MENU_COMBOBOX; w.label = label; w.cvar = cvar; w.tooltip = tooltip;
    w.defaultInt = def; w.values = values; w.valueCount = count;
    sApi->RegisterMenuWidget(&w);
}
void RedemakeHudJournal_Init(const SOHModApi* api) {
    sApi = api;
    if (sApi == NULL || !SOH_MOD_API_HAS(sApi, RegisterMenuWidget) || !SOH_MOD_API_HAS(sApi, RegisterHookByName)) {
        return;
    }
    ReDemakeMenu_Place(RM_HUD, 0);
    AddGroup("HUD Remake");
    AddCheckbox("HUD Remake", CVAR_HUD, "Context prompt pill and clean HUD prompts, like the remake.", 1);
    AddCheckbox("HUD Context Prompt", CVAR_HUD_CONTEXT, "Show the interaction prompt (Check, Open, Speak...).", 1);
    AddCheckbox("Focused Item Corner", CVAR_HUD_CORNER, "Show the focused quick-select item in the top-right corner.",
                1);
    AddCheckbox("Songs Capsule", CVAR_SONGS, "Show the Songs capsule hint while you carry an ocarina.", 1);
    AddCheckbox("Minimap Always Visible", CVAR_HUD_MINIMAP,
                "With HUD Remake on, keeps the minimap on screen during gameplay instead of letting it toggle off.",
                1);
    AddGroup("Auto HUD");
    AddCheckbox("Auto HUD - Icons Follow Binding", CVAR_AUTO_HUD,
                "HUD icons follow your live controller binding. Off uses the static preset.", 1);
    {
        static const char* const kStyles[] = { "Original (N64)", "Xbox", "PlayStation", "Switch", "ReDemake" };
        static const char* const kLayouts[] = { "Light Keys", "Xbox", "PlayStation", "Switch" };
        static const char* const kThemes[] = { "Black", "White" };
        AddCombo("Button Icon Style", CVAR_ICON_STYLE, "Icon family for HUD button glyphs.", 0, kStyles, 5);
        AddCombo("ReDemake Icon Layout", CVAR_ICON_LAYOUT, "Only for the ReDemake icon style.", 0, kLayouts, 4);
        AddCombo("Glyph Theme", CVAR_GLYPH_THEME, "Black or white glyph discs.", 0, kThemes, 2);
    }
    {
        SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
        w.section = RM_SECTION; w.sidebar = sRmSidebar; w.column = sRmColumn;
        w.type = SOH_MOD_MENU_CUSTOM; w.label = "Auto HUD Preview"; w.onChange = DrawAutoHudPreview;
        sApi->RegisterMenuWidget(&w);
    }
    ReDemakeMenu_Place(RM_CONTROLS, 0);
    AddGroup("Item Controls");
    AddCheckbox("Modern Item Switching", CVAR_QUICK,
                "Hold LB/RB (or C-Left/C-Right) to open the item strip, stick/D-Pad or tap to select, RT/C-Up uses "
                "the focused item, B cancels. Tap the top-right item to open it on touch. Changes C-button "
                "behaviour.",
                1);
    AddSlider("Quick Select Size", CVAR_QUICK_SIZE,
              "Quick-select strip size in percent. Also draggable on the strip itself while it is open.", 125, 70,
              180);
    AddCheckbox("Sort Carousel By Type", CVAR_QUICK_SORT,
                "Groups the item carousel by item type instead of inventory order.", 0);
    AddGroup("How To Use");
    AddText("Hold LB or RB (C-Left / C-Right): open the item strip.");
    AddText("Stick, D-Pad or tap: pick an item. B: cancel.");
    AddText("RT (C-Up): use the focused item, shown top-right.");
    ReDemakeMenu_Place(RM_HUD, 1);
    AddGroup("Quest Journal");
    AddCheckbox("Quest Journal", CVAR_JOURNAL, "Objective guide from story progress. Off in randomizer saves.", 0);
    AddCheckbox("Journal Objective Toast", CVAR_JOURNAL_TOAST, "Show the new objective when it changes.", 1);
    AddCheckbox("Journal Pause Card", CVAR_JOURNAL_CARD, "Objective card on the pause Map page.", 1);
    {
        static const char* const kLangValues[] = { "English", "Indonesian", "Follow game" };
        SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
        w.section = RM_SECTION;
        w.sidebar = sRmSidebar;
        w.column = sRmColumn;
        w.type = SOH_MOD_MENU_COMBOBOX;
        w.label = "Journal Language";
        w.cvar = CVAR_JOURNAL_LANG;
        w.tooltip = "Language of the Journal and objective toast.";
        w.defaultInt = 2;
        w.values = kLangValues;
        w.valueCount = 3;
        sApi->RegisterMenuWidget(&w);
    }
    SOH_REGISTER_HOOK(sApi, OnInterfaceDrawEnd, OnInterfaceDrawEnd_HudJournal);
    SOH_REGISTER_HOOK(sApi, OnPlayerFilterInput, QuickSelectFilterInput);
    SOH_REGISTER_HOOK(sApi, OnGameFrameUpdate, OnGameFrameUpdate_QuickSelect);
    SOH_REGISTER_HOOK(sApi, OnPlayerUpdate, OnPlayerUpdate_HudJournal);
    SOH_REGISTER_HOOK(sApi, OnKaleidoInput, OnKaleidoInput_HudJournal);
    if (SOH_MOD_API_HAS(sApi, RegisterOverlay)) {
        /* Pointer for the strip (tap/slide, size slider, corner-tap open)
         * and contextual Back while it is up. Above the mic overlay (10):
         * the strip owns Back/taps while visible. */
        SOHModOverlay overlay = { sizeof(SOHModOverlay) };
        overlay.key = "redemake.quick-select";
        overlay.priority = 20;
        overlay.flags = 0;
        overlay.draw = OverlayDraw_Quick;
        overlay.onPointer = OverlayPointer_Quick;
        overlay.onBack = OverlayBack_Quick;
        overlay.onConfirm = NULL;
        sApi->RegisterOverlay(&overlay);
    }
    if (SOH_MOD_API_HAS(sApi, Log)) {
        sApi->Log("[ReDemake] HUD/Journal module registered");
    }
}

/* ------------------------------------------------------------------ */
/* HOST HOOK DEBT -- generic hooks still missing for 100% parity       */
/* (each blocks the named 933 behaviour; none is ReDemake-specific)    */
/*                                                                     */
/* 1. Overlay draw service at screen resolution (ImGui foreground or   */
/*    equivalent: disc/pill/rounded rect, real font text with wrap,    */
/*    alpha, screen-size query). Today: 320x240 GBI only, so HUD       */
/*    Remake/Journal/reticle pixels, blur and typography cannot match  */
/*    933. This is the single biggest visual gap.                      */
/* 2. Interface suppression hook (per-element: C buttons, A/B, Start,  */
/*    minimap force-on, vanilla ocarina staff): 933 HideOriginalC-     */
/*    Buttons/HideAB/ZrTag/MinimapAlways/HideVanillaOcarina patch      */
/*    z_parameter.c/z_message_PAL.c. A mod can only draw over them.    */
/*    Shape: VB_INTERFACE_DRAW_ELEMENT(element, bool* draw) or         */
/*    OnInterfaceResolveElementVisibility.                             */
/* 3. Binding read API: DONE in host (GetBindingLabel(mask, family,    */
/*    buf, capacity) + GetBindingConflicts; gamepad, then touch slot,  */
/*    then keyboard/mouse). The prompt pill above uses it; the rest    */
/*    of the HUD still draws static glyphs until it is rewired.        */
/* 4. Touch layout/input hook: register a touch style (ReDemake =      */
/*    GameCube base + Aim/Map/Journal/Navi utility buttons), Edit      */
/*    Layout add/remove/resize/drag + persistence, utility-button      */
/*    events into the mod, touch rects for capsule/journal/quick-      */
/*    select ring + size slider drag. Today touch is host Java/C++     */
/*    with styles 0-3 only; a mod gets no touch events at all.         */
/* 3. Binding read API: physical button/key bound to an N64 mask,      */
/*    button-family/look, conflict detection (933 Auto HUD follows     */
/*    live bindings incl. swaps). GetGamepadButtons reads raw pads     */
/*    only, past the mapper, and says nothing about touch/keyboard.    */
/*    Shape: GetBindingLabel(mask, family, buf) + GetBindingConflicts. */
/* 4. Touch rects for capsule/journal. RegisterTouchStyle/Action exist */
/*    (touch.c) and RegisterOverlay pointer now drives the quick-      */
/*    select strip tap/slide + size slider + corner-tap open; what     */
/*    remains is reading back live control rects for overlays and a    */
/*    C-Up (use item) control in the ReDemake touch layout itself.     */
/* 5. Pause replacement/theme hook: tabbed pause utuh (Collection/     */
/*    Equipment/Items/Map/Journal tab bar, page request like           */
/*    KaleidoScope_RequestPage, tap-to-equip hit zones, OK/Back        */
/*    contextual prompts, Save/Load surface). RegisterLayoutPage only  */
/*    adds an item-grid page; OnKaleidoInput can consume input but     */
/*    there is no OnKaleidoDrawEnd, so Journal draw order vs kaleido   */
/*    pages is not guaranteed. Minimum: OnKaleidoDrawEnd(play) +       */
/*    RequestPausePage(page) + pause tab/sidebar entry registration.   */
/* 6. Song menu service: open/close/is-open for the host               */
/*    OcarinaSongMenu so the Songs capsule is tappable, plus ocarina   */
/*    state (playing/performing/notes) for the staff overlay.          */
/* 7. Camera FOV + aim-move hooks: DONE in host for the QoL module     */
/*    (OnCameraResolveFreeAim carries shoulder/distScale/fov/          */
/*    transitionSpeed; OnPlayerResolveAimDirection rewrites the aim;   */
/*    walk-while-aiming rides the first-person VBs). This module's     */
/*    own aim still uses OnCameraResolveView until the two aim         */
/*    implementations are merged into one.                              */
/* 8. World-freeze for carousel: RequestTimeControl(0) now stops every */
/*    actor category except PLAYER/ITEMACTION (PROP/DOOR/CHEST were    */
/*    missing host-side) and holds the day clock; the mod re-asserts   */
/*    the claim per frame and closes on cutscene/dialog/pause, which   */
/*    OnPlayerFilterInput alone could not. Still not 933: Link's own   */
/*    physics/animation (held only by zeroing his filtered input),     */
/*    projectiles, collision, effects, camera, Interface_Update       */
/*    timers and Environment_Update weather keep running, and the      */
/*    post-release linger strip is pickable over a running world.      */
/*    Shape: RequestWorldFreeze(owner) honoured by Play_Update like    */
/*    933 isPaused/remakeFrozen, PLUS a pre-gate per-frame callback    */
/*    for the owner -- freezing Player_Update starves                  */
/*    OnPlayerFilterInput, so without it the strip could never close.  */
/* 9. Item assign/age service: host ItemAssign_Assign/EnsureFocus and  */
/*    the item-age usability table (933 RemakeControls). Mod writes    */
/*    cButtonSlots/buttonItems directly (with kaleido icon reload +    */
/*    button-state recalc) and approximates age rules.                 */
/* 10. (Resolved) Language query + selectable Indonesian: the host     */
/*     RegisterLanguage/GetSelectedLanguageKey services; see           */
/*     redemake.c and JournalIndonesian above.                         */
/* ------------------------------------------------------------------ */
