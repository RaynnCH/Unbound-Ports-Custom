/*
 * hud_journal.c -- ReDemake HUD / Quest Journal / Third-person Aim for redemake.o2r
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
 *   - OnPlayerFilterInput: quick-select carrier scheme (C-Left/C-Right open
 *     and cycle, C-Up uses the focused item), mirroring
 *     RemakeControls_ModifyPlayerInput/UpdateCarousel.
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
#define CVAR_HUD "gMods.ReDemake.HudRemake"                 /* 933 HudRemakeMode, default 0 */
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
#define CVAR_AIM "gMods.ReDemake.ThirdPersonAim"            /* 933 default 1 */
#define CVAR_AIM_RETICLE "gMods.ReDemake.AimReticle"        /* default 1 */
#define CVAR_AIM_AMMO "gMods.ReDemake.AimAmmo"              /* default 1 */
#define CVAR_AIM_SIZE "gMods.ReDemake.AimReticleSize"       /* percent of screen height x10 */
#define CVAR_AIM_OPACITY "gMods.ReDemake.AimReticleOpacity" /* percent 10..100 */
#define CVAR_AIM_GALLERY "gMods.ReDemake.AimInGallery"      /* 933 default 0 */

static const SOHModApi* sApi;

const char* const kRedemakeHudJournalHooks[] = {
    "OnInterfaceDrawEnd", "OnPlayerFilterInput", "OnPlayerUpdate", "OnKaleidoInput", "OnCameraResolveView",
};
const uint32_t kRedemakeHudJournalHookCount =
    (uint32_t)(sizeof(kRedemakeHudJournalHooks) / sizeof(kRedemakeHudJournalHooks[0]));

static bool On(const char* cvar, int32_t def) {
    return CVarGetInteger(CVAR_MASTER, 1) != 0 && CVarGetInteger(cvar, def) != 0;
}
static bool HudOn(void) {
    return On(CVAR_HUD, 0);
}
static bool JournalOn(void) {
    return On(CVAR_JOURNAL, 0);
}
static bool AimOn(void) {
    return On(CVAR_AIM, 1);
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

static void DrawJournalPanel(PlayState* play) {
    if (!sJournalOpen || !JournalUsable() || play->pauseCtx.state != 6) {
        sJournalOpen = false;
        return;
    }
    RefreshObjective();
    bool id = JournalIndonesian();
    Panel(play, 20, 16, 280, 208, 255);
    DrawText(play, id ? "JURNAL" : "JOURNAL", 30, 22, 2, kAccent);
    const char* tabs[3] = { id ? "UTAMA" : "MAIN", id ? "SAMPINGAN" : "SIDE", id ? "LAGU" : "SONGS" };
    int16_t tx = 110;
    for (int i = 0; i < 3; i++) {
        int16_t tw = (int16_t)(TextWidth(tabs[i], 1) + 8);
        if (i == sJournalTab) {
            Rect(play, tx, 21, (int16_t)(tx + tw), 31, (Rgba){ 70, 58, 30, 255 });
        }
        DrawText(play, tabs[i], (int16_t)(tx + 4), 23, 1, i == sJournalTab ? kAccent : kTextDim);
        tx = (int16_t)(tx + tw + 4);
    }

    int rows = JournalRowCount();
    if (sJournalSel >= rows) {
        sJournalSel = rows - 1;
    }
    int first = sJournalSel > 6 ? sJournalSel - 6 : 0;
    for (int r = first; r < rows && r < first + 7; r++) {
        int16_t y = (int16_t)(40 + (r - first) * 13);
        const char* title;
        bool done;
        bool current = false;
        char prog[24] = "";
        if (sJournalTab == 0) {
            title = StepTitle(&kSteps[r]);
            done = kSteps[r].done();
            current = (r == sCurrentStep);
        } else if (sJournalTab == 1) {
            title = id ? kSide[r].titleId : kSide[r].titleEn;
            done = kSide[r].done();
            if (kSide[r].progressKind == 1) {
                snprintf(prog, sizeof(prog), "%d/100", gSaveContext.inventory.gsTokens);
            } else if (kSide[r].progressKind == 2) {
                snprintf(prog, sizeof(prog), "%d/4", (int)((gSaveContext.inventory.questItems & 0xF0000000u) >> 28));
            } else if (kSide[r].progressKind == 3) {
                snprintf(prog, sizeof(prog), "%d/12", SongCount());
            }
        } else {
            title = kSongNames[r];
            done = JQuest(QUEST_SONG_MINUET + r);
        }
        if (r == sJournalSel) {
            Rect(play, 28, (int16_t)(y - 2), 292, (int16_t)(y + 10), (Rgba){ 45, 50, 66, 255 });
        }
        DrawText(play, done ? "X" : (current ? ">" : "-"), 32, y, 1, done ? kAccent : kTextDim);
        DrawText(play, title, 44, y, 1, done ? kTextDim : kText);
        if (prog[0] != '\0') {
            DrawText(play, prog, (int16_t)(288 - TextWidth(prog, 1)), y, 1, kTextDim);
        }
    }

    /* Selected row hint */
    const char* hint = NULL;
    if (sJournalTab == 0) {
        hint = StepHint(&kSteps[sJournalSel]);
    } else if (sJournalTab == 1) {
        hint = id ? kSide[sJournalSel].hintId : kSide[sJournalSel].hintEn;
    }
    Rect(play, 28, 136, 292, 137, kPanelEdge);
    if (hint != NULL) {
        DrawWrapped(play, hint, 32, 142, 1, 64, 6, kText);
    }
    DrawText(play, id ? "KIRI/KANAN TAB  ATAS/BAWAH PILIH  B TUTUP" : "LEFT/RIGHT TAB  UP/DOWN SELECT  B CLOSE", 32,
             212, 1, kTextDim);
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
        sApi->GetBindingLabel(button == 'A' ? BTN_A : BTN_B, SOH_BINDING_FAMILY_AUTO, binding, sizeof(binding)) &&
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
}

/* Focused item in the top-right corner (933 DrawCornerItem). Vanilla
 * C-button icons still draw underneath: hiding them needs an interface
 * draw-suppression hook (debt list), same for HideAB/ZrTag/minimap-always. */
static void DrawCornerItem(PlayState* play) {
    if (!On(CVAR_QUICK, 1) || !On(CVAR_HUD_CORNER, 1) || gSaveContext.gameMode != GAMEMODE_NORMAL ||
        play->pauseCtx.state != 0) {
        return;
    }
    int slot = gSaveContext.equips.cButtonSlots[0];
    if (slot < 0 || slot >= (int)ARRAY_COUNT(gSaveContext.inventory.items)) {
        return;
    }
    int item = gSaveContext.inventory.items[slot];
    if (item == ITEM_NONE || item >= 158) {
        return;
    }
    Panel(play, 282, 14, 30, 30, 200);
    DrawIcon(play, gItemIcons[item], 285, 17, 24, 255);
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
/* ------------------------------------------------------------------ */
static bool sCarouselOpen = false;
static int sCarouselOpenSlot = -1;
static bool sCarouselCancelSuppress = false;
static int sStickDir = 0;
static uint32_t sStickNextFrame = 0;

static bool SlotUsableForAge(int slot) {
    int item = gSaveContext.inventory.items[slot];
    if (item == ITEM_NONE) {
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
    return count;
}

/* Equip without host ItemAssign (933-only): write the C-Left slot directly,
 * swapping with whichever C slot held the item, like kaleido equip does. */
static bool FocusSlot(PlayState* play, int slot) {
    (void)play;
    if (slot < 0 || slot == SLOT_NONE || gSaveContext.equips.cButtonSlots[0] == slot) {
        return false;
    }
    for (int i = 1; i < 4; i++) {
        if (gSaveContext.equips.cButtonSlots[i] == slot) {
            gSaveContext.equips.cButtonSlots[i] = gSaveContext.equips.cButtonSlots[0];
            gSaveContext.equips.buttonItems[i + 1] =
                gSaveContext.equips.cButtonSlots[i] != SLOT_NONE
                    ? gSaveContext.inventory.items[gSaveContext.equips.cButtonSlots[i]]
                    : ITEM_NONE;
        }
    }
    gSaveContext.equips.cButtonSlots[0] = (uint8_t)slot;
    gSaveContext.equips.buttonItems[1] = gSaveContext.inventory.items[slot];
    return true;
}

static bool CycleFocused(PlayState* play, int dir) {
    int slots[24];
    int count = CarouselSlots(slots, 24);
    if (count == 0) {
        return false;
    }
    int current = gSaveContext.equips.cButtonSlots[0];
    int idx = dir > 0 ? -1 : count;
    for (int i = 0; i < count; i++) {
        if (slots[i] == current) {
            idx = i;
            break;
        }
    }
    idx = ((idx + dir) % count + count) % count;
    return FocusSlot(play, slots[idx]);
}

static void CarouselSfx(void) {
    Audio_PlaySfxGeneral(NA_SE_SY_CURSOR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                         &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
}

static bool CanUseCarousel(PlayState* play) {
    return gSaveContext.gameMode == GAMEMODE_NORMAL && play->msgCtx.msgMode == MSGMODE_NONE &&
           play->pauseCtx.state == 0 && play->transitionMode == TRANS_MODE_OFF &&
           play->transitionTrigger == TRANS_TRIGGER_OFF;
}

/* Runs in OnPlayerFilterInput: raw pad in, carrier rewrite out.
 * 933 freezes the world while the carousel is open (z_play isPaused);
 * a mod approximates with RequestTimeControl(0) -- actors stop but Link
 * and projectiles do not, so this is not exact parity (debt list). */
static void QuickSelectFilterInput(Player* player, Input* input) {
    (void)player;
    PlayState* play = gPlayState;
    if (play == NULL || !On(CVAR_QUICK, 1) || !CanUseCarousel(play)) {
        if (sCarouselOpen && sApi != NULL && SOH_MOD_API_HAS(sApi, ReleaseTimeControl)) {
            sApi->ReleaseTimeControl("raynnch.redemake.quickselect");
        }
        sCarouselOpen = false;
        return;
    }
    bool prevPress = CHECK_BTN_ANY(input->press.button, BTN_CLEFT) ||
                     (sCarouselOpen && CHECK_BTN_ANY(input->press.button, BTN_DLEFT));
    bool nextPress = CHECK_BTN_ANY(input->press.button, BTN_CRIGHT) ||
                     (sCarouselOpen && CHECK_BTN_ANY(input->press.button, BTN_DRIGHT));
    bool held = CHECK_BTN_ANY(input->cur.button, BTN_CLEFT | BTN_CRIGHT);
    if (sCarouselCancelSuppress) {
        if (!held) {
            sCarouselCancelSuppress = false;
        }
    } else if (!sCarouselOpen) {
        if (prevPress || nextPress) {
            sCarouselOpen = true;
            sCarouselOpenSlot = gSaveContext.equips.cButtonSlots[0];
            if (SOH_MOD_API_HAS(sApi, RequestTimeControl)) {
                sApi->RequestTimeControl("raynnch.redemake.quickselect", 900, 0.0f, true);
            }
        }
    } else if (!held) {
        sCarouselOpen = false;
        if (SOH_MOD_API_HAS(sApi, ReleaseTimeControl)) {
            sApi->ReleaseTimeControl("raynnch.redemake.quickselect");
        }
    } else if (CHECK_BTN_ANY(input->press.button, BTN_B)) {
        if (sCarouselOpenSlot >= 0) {
            FocusSlot(play, sCarouselOpenSlot);
        }
        sCarouselOpen = false;
        sCarouselCancelSuppress = true;
        if (SOH_MOD_API_HAS(sApi, ReleaseTimeControl)) {
            sApi->ReleaseTimeControl("raynnch.redemake.quickselect");
        }
        CarouselSfx();
    } else if (prevPress || nextPress) {
        if (CycleFocused(play, nextPress ? 1 : -1)) {
            CarouselSfx();
        }
    } else {
        int dir = input->cur.stick_x < -42 ? -1 : (input->cur.stick_x > 42 ? 1 : 0);
        if (dir != 0 && (dir != sStickDir || play->gameplayFrames >= sStickNextFrame)) {
            if (CycleFocused(play, dir)) {
                CarouselSfx();
            }
            sStickNextFrame = play->gameplayFrames + 10;
        }
        sStickDir = dir;
    }

    /* Carrier rewrite (933 RemakeControls_ModifyPlayerInput, item part):
     * C-Up uses the focused item; C-Left/Right/Down and D-Up are consumed
     * by the carousel/Navi scheme and hidden from vanilla Link. Jump
     * (C-Down in 933) is host ManualJump here, not reimplemented. */
    bool useHeld = CHECK_BTN_ANY(input->cur.button, BTN_CUP);
    bool usePress = CHECK_BTN_ANY(input->press.button, BTN_CUP);
    input->cur.button &= ~(BTN_CUP | BTN_CLEFT | BTN_CRIGHT | BTN_CDOWN);
    input->press.button &= ~(BTN_CUP | BTN_CLEFT | BTN_CRIGHT | BTN_CDOWN);
    if (useHeld) {
        input->cur.button |= BTN_CLEFT;
    }
    if (usePress) {
        input->press.button |= BTN_CLEFT;
    }
}

static void DrawQuickSelectStrip(PlayState* play) {
    if (!sCarouselOpen || !On(CVAR_QUICK, 1)) {
        return;
    }
    int slots[24];
    int count = CarouselSlots(slots, 24);
    if (count == 0) {
        return;
    }
    int32_t sizePct = CVarGetInteger(CVAR_QUICK_SIZE, 125);
    sizePct = sizePct < 70 ? 70 : (sizePct > 180 ? 180 : sizePct);
    int16_t icon = (int16_t)(20 * sizePct / 100);
    int16_t spacing = (int16_t)(icon + 6);
    int focusIdx = 0;
    for (int i = 0; i < count; i++) {
        if (slots[i] == gSaveContext.equips.cButtonSlots[0]) {
            focusIdx = i;
        }
    }
    /* Window of at most 7 around the focus, centred (933 strip). */
    int first = focusIdx - 3;
    if (first < 0) {
        first = 0;
    }
    if (first > count - 7 && count > 7) {
        first = count - 7;
    }
    int shown = count - first > 7 ? 7 : count - first;
    int16_t totalW = (int16_t)(shown * spacing);
    int16_t x0 = (int16_t)((320 - totalW) / 2);
    int16_t y = 196;
    Panel(play, (int16_t)(x0 - 6), (int16_t)(y - 6), (int16_t)(totalW + 12), (int16_t)(icon + 12), 220);
    for (int i = 0; i < shown; i++) {
        int slot = slots[first + i];
        int item = gSaveContext.inventory.items[slot];
        int16_t x = (int16_t)(x0 + i * spacing);
        if (first + i == focusIdx) {
            Rect(play, (int16_t)(x - 2), (int16_t)(y - 2), (int16_t)(x + icon + 2), (int16_t)(y + icon + 2),
                 (Rgba){ 70, 58, 30, 255 });
        }
        if (item != ITEM_NONE && item < 158) {
            DrawIcon(play, gItemIcons[item], x, y, icon, first + i == focusIdx ? 255 : 170);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Third-person aim (933: z_player.c + z_camera.c + reticle)           */
/* Mod path: VB_CHANGE_AIMING_CAMERA swaps the aim camera mode to      */
/* CAM_MODE_TARGET (parallel), OnCameraResolveView applies the         */
/* over-shoulder offset + zoom pull-in, OnPlayerUpdate converges the   */
/* shot onto the reticle point. FOV narrowing (933: 60) and aim-move   */
/* speed (933: 0.5x) have no mod hook today (debt list).                */
/* ------------------------------------------------------------------ */
static bool IsRangedAction(int action) {
    return action == PLAYER_IA_BOW || action == PLAYER_IA_BOW_FIRE || action == PLAYER_IA_BOW_ICE ||
           action == PLAYER_IA_BOW_LIGHT || action == PLAYER_IA_SLINGSHOT || action == PLAYER_IA_HOOKSHOT;
}

static bool UseThirdPersonAim(Player* player) {
    if (!AimOn() || player == NULL || gPlayState == NULL) {
        return false;
    }
    if (gPlayState->shootingGalleryStatus != 0 && !On(CVAR_AIM_GALLERY, 0)) {
        return false; /* 933: gallery keeps vanilla aim, camera locks up there */
    }
    return IsRangedAction(player->heldItemAction) && !(player->stateFlags1 & PLAYER_STATE1_ON_HORSE);
}

static bool IsAimingNow(Player* player) {
    return UseThirdPersonAim(player) && player->unk_6AD == 2 && player->csAction == 0 &&
           gPlayState->pauseCtx.state == 0;
}

/* VB_CHANGE_AIMING_CAMERA: args (s32 heldItemAction, s32* camMode). */
static void AimCameraVB(bool* should, va_list args) {
    int32_t heldItemAction = va_arg(args, int32_t);
    int32_t* camMode = va_arg(args, int32_t*);
    (void)should;
    Player* player = gPlayState != NULL ? GET_PLAYER(gPlayState) : NULL;
    if (UseThirdPersonAim(player) && IsRangedAction(heldItemAction)) {
        *camMode = CAM_MODE_TARGET;
    }
}

/* Shoulder offset state, eased like 933's camera transition. */
static float sAimBlend = 0.0f;

static void AimResolveView(Camera* camera, Vec3f* eye, Vec3f* at, Vec3f* up) {
    (void)camera;
    (void)up;
    Player* player = gPlayState != NULL ? GET_PLAYER(gPlayState) : NULL;
    float target = IsAimingNow(player) ? 1.0f : 0.0f;
    sAimBlend += (target - sAimBlend) * 0.18f;
    if (sAimBlend < 0.01f) {
        sAimBlend = 0.0f;
        return;
    }
    /* Forward/right from the resolved view; shift eye+at right and up so
     * Link sits left of the reticle, and pull eye toward at (933 zoom
     * 0.6x distance, shoulder 0.35x Link height). */
    Vec3f fwd = { at->x - eye->x, at->y - eye->y, at->z - eye->z };
    float len = sqrtf(fwd.x * fwd.x + fwd.y * fwd.y + fwd.z * fwd.z);
    if (len < 1.0f) {
        return;
    }
    fwd.x /= len;
    fwd.y /= len;
    fwd.z /= len;
    Vec3f right = { -fwd.z, 0.0f, fwd.x };
    float rightLen = sqrtf(right.x * right.x + right.z * right.z);
    if (rightLen < 0.01f) {
        return;
    }
    right.x /= rightLen;
    right.z /= rightLen;
    float shoulder = 22.0f * sAimBlend;
    float lift = 10.0f * sAimBlend;
    float pull = len * 0.4f * sAimBlend; /* toward 0.6x distance */
    eye->x += right.x * shoulder + fwd.x * pull;
    eye->y += lift + fwd.y * pull;
    eye->z += right.z * shoulder + fwd.z * pull;
    at->x += right.x * shoulder;
    at->y += lift;
    at->z += right.z * shoulder;
}

/* Shot convergence: ray from camera through screen centre, aim focus.rot
 * from the shot origin to the hit point, clamped to ~34 degrees from the
 * camera direction (933 Player_AimConvergeAngles, geometry part; the
 * actor-proximity part needs the same actor walk and is included). */
static void AimConverge(Player* player) {
    PlayState* play = gPlayState;
    Camera* cam = Play_GetCamera(play, CAM_ID_MAIN);
    if (cam == NULL) {
        return;
    }
    Vec3f eye = cam->eye;
    Vec3f dir = { cam->at.x - eye.x, cam->at.y - eye.y, cam->at.z - eye.z };
    float len = sqrtf(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    if (len < 1.0f) {
        return;
    }
    dir.x /= len;
    dir.y /= len;
    dir.z /= len;
    Vec3f origin = player->heldActor != NULL ? player->heldActor->world.pos
                                              : player->bodyPartsPos[PLAYER_BODYPART_R_HAND];
    const float range = 3000.0f;
    float tMin = (origin.x - eye.x) * dir.x + (origin.y - eye.y) * dir.y + (origin.z - eye.z) * dir.z + 30.0f;
    if (tMin < 0.0f) {
        tMin = 0.0f;
    }
    if (tMin >= range) {
        return;
    }
    float tBest = range;
    Vec3f rayStart = { eye.x + dir.x * tMin, eye.y + dir.y * tMin, eye.z + dir.z * tMin };
    Vec3f rayEnd = { eye.x + dir.x * range, eye.y + dir.y * range, eye.z + dir.z * range };
    Vec3f hit;
    CollisionPoly* poly;
    int32_t bgId;
    if (BgCheck_ProjectileLineTest(&play->colCtx, &rayStart, &rayEnd, &hit, &poly, true, true, true, true, &bgId)) {
        float dx = hit.x - eye.x, dy = hit.y - eye.y, dz = hit.z - eye.z;
        tBest = sqrtf(dx * dx + dy * dy + dz * dz);
    }
    static const uint8_t kCategories[] = { ACTORCAT_ENEMY, ACTORCAT_BOSS, ACTORCAT_PROP, ACTORCAT_NPC, ACTORCAT_MISC };
    for (size_t i = 0; i < sizeof(kCategories); i++) {
        for (Actor* actor = play->actorCtx.actorLists[kCategories[i]].head; actor != NULL; actor = actor->next) {
            if (actor == &player->actor || actor == player->heldActor || actor->update == NULL) {
                continue;
            }
            if (i >= 2 && !(actor->flags & ACTOR_FLAG_ATTENTION_ENABLED)) {
                continue;
            }
            float dx = actor->focus.pos.x - eye.x;
            float dy = actor->focus.pos.y - eye.y;
            float dz = actor->focus.pos.z - eye.z;
            float t = dx * dir.x + dy * dir.y + dz * dir.z;
            if (t < tMin || t >= tBest) {
                continue;
            }
            float distSq = dx * dx + dy * dy + dz * dz - t * t;
            if (distSq < 30.0f * 30.0f) {
                tBest = t;
            }
        }
    }
    Vec3f target = { eye.x + dir.x * tBest, eye.y + dir.y * tBest, eye.z + dir.z * tBest };
    int16_t camYaw = Camera_GetCamDirYaw(cam);
    int16_t camPitch = Math_Vec3f_Pitch(&eye, &cam->at);
    int16_t yaw = Math_Vec3f_Yaw(&origin, &target);
    int16_t pitch = Math_Vec3f_Pitch(&origin, &target);
    const int16_t maxDev = 0x1800;
    int16_t dyaw = (int16_t)(yaw - camYaw);
    int16_t dpitch = (int16_t)(pitch - camPitch);
    dyaw = dyaw > maxDev ? maxDev : (dyaw < -maxDev ? -maxDev : dyaw);
    dpitch = dpitch > maxDev ? maxDev : (dpitch < -maxDev ? -maxDev : dpitch);
    player->actor.focus.rot.y = (int16_t)(camYaw + dyaw);
    int16_t newPitch = (int16_t)(camPitch + dpitch);
    player->actor.focus.rot.x = newPitch > 14000 ? 14000 : (newPitch < -14000 ? -14000 : newPitch);
    player->unk_6AE_rotFlags |= UNK6AE_ROT_FOCUS_X | UNK6AE_ROT_FOCUS_Y;
}

static float sReticleFade = 0.0f;
static int sReticleAmmo = -1;

static int AimAmmo(Player* player) {
    if (player->heldItemAction == PLAYER_IA_BOW || player->heldItemAction == PLAYER_IA_BOW_FIRE ||
        player->heldItemAction == PLAYER_IA_BOW_ICE || player->heldItemAction == PLAYER_IA_BOW_LIGHT) {
        if (gSaveContext.minigameState != 1 && gPlayState->shootingGalleryStatus > 0) {
            return gPlayState->shootingGalleryStatus > 1 ? gPlayState->shootingGalleryStatus - 1 : 0;
        }
        return AMMO(ITEM_BOW);
    }
    if (player->heldItemAction == PLAYER_IA_SLINGSHOT) {
        return AMMO(ITEM_SLINGSHOT);
    }
    return -1;
}

static void DrawAimReticle(PlayState* play) {
    Player* player = GET_PLAYER(play);
    bool aiming = AimOn() && On(CVAR_AIM_RETICLE, 1) && IsAimingNow(player);
    if (aiming && On(CVAR_AIM_AMMO, 1)) {
        sReticleAmmo = AimAmmo(player);
    }
    float target = aiming ? 1.0f : 0.0f;
    sReticleFade += (target - sReticleFade) * 0.35f;
    if (sReticleFade < 0.01f) {
        sReticleFade = 0.0f;
        return;
    }
    int32_t opacityPct = CVarGetInteger(CVAR_AIM_OPACITY, 90);
    opacityPct = opacityPct < 10 ? 10 : (opacityPct > 100 ? 100 : opacityPct);
    uint8_t alpha = (uint8_t)(255.0f * sReticleFade * opacityPct / 100.0f);
    int32_t sizeX10 = CVarGetInteger(CVAR_AIM_SIZE, 16); /* 1.6% of screen height */
    int16_t r = (int16_t)(240 * sizeX10 / 1000);
    if (r < 3) {
        r = 3;
    }
    const int16_t cx = 160, cy = 120;
    Rgba shadow = { 0, 0, 0, (uint8_t)(alpha * 3 / 4) };
    Rgba white = { 255, 255, 255, alpha };
    /* Ring as short spans, shadow pass then white pass (933 reticle). */
    for (int pass = 0; pass < 2; pass++) {
        Rgba c = pass == 0 ? shadow : white;
        int16_t thick = pass == 0 ? 2 : 1;
        for (int i = 0; i < 40; i++) {
            float a = (float)i / 40.0f * 6.2831853f;
            int16_t x = (int16_t)(cx + cosf(a) * r);
            int16_t y = (int16_t)(cy + sinf(a) * r);
            Rect(play, x, y, (int16_t)(x + thick), (int16_t)(y + thick), c);
        }
        Rect(play, (int16_t)(cx - thick), (int16_t)(cy - thick), (int16_t)(cx + thick + 1),
             (int16_t)(cy + thick + 1), c);
    }
    if (sReticleAmmo >= 0) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%d", sReticleAmmo);
        Rgba ammoColor = sReticleAmmo == 0 ? (Rgba){ 255, 90, 90, alpha } : white;
        DrawText(play, buf, (int16_t)(cx + r + 6), (int16_t)(cy - 5), 2, ammoColor);
    }
}

/* ------------------------------------------------------------------ */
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
    DrawAimReticle(play);
}

static void OnPlayerUpdate_HudJournal(void) {
    Player* player = gPlayState != NULL ? GET_PLAYER(gPlayState) : NULL;
    if (IsAimingNow(player)) {
        AimConverge(player);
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
    if (!JournalOn() || !JournalUsable() || play->pauseCtx.state != 6) {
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
    if (!JournalOn() || !JournalUsable()) {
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
    w.section = "Enhancements";
    w.sidebar = "ReDemake";
    w.type = SOH_MOD_MENU_CHECKBOX;
    w.label = label;
    w.cvar = cvar;
    w.tooltip = tooltip;
    w.defaultInt = def;
    sApi->RegisterMenuWidget(&w);
}

static void AddSlider(const char* label, const char* cvar, const char* tooltip, int32_t def, int32_t min,
                      int32_t max) {
    SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
    w.section = "Enhancements";
    w.sidebar = "ReDemake";
    w.type = SOH_MOD_MENU_INT_SLIDER;
    w.label = label;
    w.cvar = cvar;
    w.tooltip = tooltip;
    w.defaultInt = def;
    w.minInt = min;
    w.maxInt = max;
    sApi->RegisterMenuWidget(&w);
}

void RedemakeHudJournal_Init(const SOHModApi* api) {
    sApi = api;
    if (sApi == NULL || !SOH_MOD_API_HAS(sApi, RegisterMenuWidget) || !SOH_MOD_API_HAS(sApi, RegisterHookByName)) {
        return;
    }
    AddCheckbox("HUD Remake", CVAR_HUD, "Context prompt pill and clean HUD prompts, like the remake.", 0);
    AddCheckbox("HUD Context Prompt", CVAR_HUD_CONTEXT, "Show the interaction prompt (Check, Open, Speak...).", 1);
    AddCheckbox("Focused Item Corner", CVAR_HUD_CORNER, "Show the focused quick-select item in the top-right corner.",
                1);
    AddCheckbox("Songs Capsule", CVAR_SONGS, "Show the Songs capsule hint while you carry an ocarina.", 1);
    AddCheckbox("Quick Select", CVAR_QUICK,
                "Hold C-Left/C-Right to cycle items, C-Up uses the focused item. Changes C-button behaviour.", 1);
    AddSlider("Quick Select Size", CVAR_QUICK_SIZE, "Quick-select strip size in percent.", 125, 70, 180);
    AddCheckbox("Quest Journal", CVAR_JOURNAL, "Objective guide from story progress. Off in randomizer saves.", 0);
    AddCheckbox("Journal Objective Toast", CVAR_JOURNAL_TOAST, "Show the new objective when it changes.", 1);
    AddCheckbox("Journal Pause Card", CVAR_JOURNAL_CARD, "Objective card on the pause Map page.", 1);
    {
        static const char* const kLangValues[] = { "English", "Indonesian", "Follow game" };
        SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
        w.section = "Enhancements";
        w.sidebar = "ReDemake";
        w.type = SOH_MOD_MENU_COMBOBOX;
        w.label = "Journal Language";
        w.cvar = CVAR_JOURNAL_LANG;
        w.tooltip = "Language of the Journal and objective toast.";
        w.defaultInt = 2;
        w.values = kLangValues;
        w.valueCount = 3;
        sApi->RegisterMenuWidget(&w);
    }
    AddCheckbox("Third-Person Aim", CVAR_AIM, "Over-the-shoulder aiming for bow, slingshot and hookshot.", 1);
    AddCheckbox("Aim Reticle", CVAR_AIM_RETICLE, "Show the centre reticle while aiming.", 1);
    AddCheckbox("Aim Ammo", CVAR_AIM_AMMO, "Show ammo next to the reticle.", 1);
    AddSlider("Aim Reticle Size", CVAR_AIM_SIZE, "Reticle radius, tenths of a percent of screen height.", 16, 6, 40);
    AddSlider("Aim Reticle Opacity", CVAR_AIM_OPACITY, "Reticle opacity in percent.", 90, 10, 100);
    AddCheckbox("Aim In Shooting Gallery", CVAR_AIM_GALLERY,
                "Force third-person aim in the shooting gallery (can lock up there).", 0);

    SOH_REGISTER_HOOK(sApi, OnInterfaceDrawEnd, OnInterfaceDrawEnd_HudJournal);
    SOH_REGISTER_HOOK(sApi, OnPlayerFilterInput, QuickSelectFilterInput);
    SOH_REGISTER_HOOK(sApi, OnPlayerUpdate, OnPlayerUpdate_HudJournal);
    SOH_REGISTER_HOOK(sApi, OnKaleidoInput, OnKaleidoInput_HudJournal);
    SOH_REGISTER_HOOK(sApi, OnCameraResolveView, AimResolveView);
    if (SOH_MOD_API_HAS(sApi, RegisterVB)) {
        sApi->RegisterVB(VB_CHANGE_AIMING_CAMERA, AimCameraVB);
    }
    if (SOH_MOD_API_HAS(sApi, Log)) {
        sApi->Log("[ReDemake] HUD/Journal/Aim module registered");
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
/* 4. Touch rects for capsule/journal/quick-select ring + size slider  */
/*    drag. The generic RegisterTouchStyle/RegisterTouchAction host    */
/*    hook now exists (touch.c registers the ReDemake style, Edit      */
/*    Layout and Aim/Map/Journal/Navi utility actions through it);     */
/*    what remains is reading back live control rects for overlays.    */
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
/* 8. World-freeze for carousel: RequestTimeControl(0) stops actors    */
/*    except Link/projectiles; 933 freezes the whole play update.      */
/*    Shape: RequestWorldFreeze(owner) honoured by Play_Update.        */
/* 9. Item assign/age service: host ItemAssign_Assign/EnsureFocus and  */
/*    the item-age usability table (933 RemakeControls). Mod writes    */
/*    cButtonSlots/buttonItems directly and approximates age rules.    */
/* 10. (Resolved) Language query + selectable Indonesian: the host     */
/*     RegisterLanguage/GetSelectedLanguageKey services; see           */
/*     redemake.c and JournalIndonesian above.                         */
/* ------------------------------------------------------------------ */
