/*
 * pause_map.c -- ReDemake tabbed pause + Map Remake + save panel for redemake.o2r
 *
 * Merge contract (redemake.c):
 *   - Call RedemakePauseMap_Init(sApi) once from ModInit, after the master
 *     "Enable ReDemake" widget is registered.
 *   - "OnSavePromptInput" is deliberately NOT in ModGetRequirements: on a
 *     host without it the B-button behaviour is absent but the mod loads.
 *   - hud_journal.c provides RedemakeJournal_* wrappers (fifth tab).
 *
 * Behaviour source of truth: build/gameplay-overhaul-933 tabbed pause
 * (z_kaleido_scope_PAL.c tab bar: Collection/Equipment/Items/Map, L/R cycle,
 * brown/gold bar, HUD shifted below it, C buttons hidden on Collection,
 * save panel replacing the Better Save textbox) + MapView
 * (z_kaleido_map_PAL.c: zoom levels 1/1.5/2.25/3, stick/D-pad pan, C-Up/
 * C-Down zoom, C-Left area/floor list, C-Right centre on Link, A marker,
 * area names EN/ID, Gold Skulltula counts) + the redemake-feature archive
 * (Journal as fifth tab replacing Options).
 *
 * Host surface: RegisterPauseReplacement + Pause* services
 * (soh/soh/ModApi/Pause/ModPause.h). The host keeps open/close/save/
 * game-over, vanilla page content/cursor/equip and save transitions; this
 * module owns tab order, tab bar, map transform/pins/list and the save
 * panel. On a host without the pause services the module registers only
 * its toggles and the B-button save-prompt behaviour, and vanilla pause
 * stays in charge (no half-applied tabbed pause).
 *
 * Tab bar geometry/colours/text follow the 933 Bluetufie bar (height 22,
 * brown 30,22,16, gold line, active 92,68,40 + 236,200,116 underline,
 * L/R chips 74,56,34, Lora atlas labels at scale 84 shrinking to fit,
 * ink 255,244,214 / dim 190,176,146, pause-alpha fade, brown grain
 * backdrop, footer Select/Save badges). Five tabs instead of 933's four
 * (Journal is the fifth, redemake-feature), so tabs are 48 wide from x=40
 * with chips at 18..32 and 288..302 instead of 56 wide from x=48.
 * Default OFF, as in Shipwright-Android (TabbedPauseMenu); 933
 * itself defaults off and enables it via the ReDemake profile.
 * Tap zones (generic overlay pointer): tabs, L/R chips and save-panel
 * rows, hit-tested in 320x240 units like wt-delta's kaleido touch test
 * (bar hit height TAB_BAR_H+4, slack around the chips).
 *
 * Known gaps vs 933 (host debt, see docs/PAUSE.md): page content is still
 * the vanilla flat page (no custom item/equipment/quest/map layouts,
 * detail panel, map sidebar or assignment badges), no white/parchment
 * glyph-theme variant, no rupees in the tab bar, no item/equipment/
 * quest slot tap zones (vanilla slot geometry is not exposed to mods),
 * minimap style/location-name suppression needs minimap/title-card
 * hooks, dungeon floor list selection relies on the vanilla sync.
 */
#include "soh/ModApi/ModApi.h"
#include "redemake_menu.h"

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

#include "pause_tabfont.h" /* Lora atlas copied from 933 z_kaleido_tabfont.h */

/* Widescreen bar/footer edges, as in 933 KaleidoScope_DrawTabBar. */
int16_t OTRGetRectDimensionFromLeftEdge(float v);
int16_t OTRGetRectDimensionFromRightEdge(float v);

#define CVAR_MASTER "gMods.ReDemake.Enabled"
#define CVAR_TABBED "gMods.ReDemake.TabbedPause"   /* 933 TabbedPauseMenu, default 0 */
#define CVAR_MAP "gMods.ReDemake.MapRemake"        /* 933 MapRemakeMode, default 1 */
#define CVAR_JOURNAL_LANG "gMods.ReDemake.JournalLanguage"
#define CVAR_BETTER_SAVE "gEnhancements.BetterSaveMenu" /* host toggle, not a copy */

static const SOHModApi* sApi;

bool RedemakeJournal_IsEnabled(void);
int RedemakeJournal_HitTest(float x, float y);
void RedemakeJournal_Tap(int code);
void RedemakeJournal_SetOpen(bool open);
bool RedemakeJournal_IsOpen(void);
bool RedemakeJournal_HandleNav(PlayState* play, Input* input);
void RedemakeJournal_DrawPanel(PlayState* play);

static bool MasterOn(void) {
    return CVarGetInteger(CVAR_MASTER, 1) != 0;
}
static bool TabbedOn(void) {
    return MasterOn() && CVarGetInteger(CVAR_TABBED, 0) != 0;
}
static bool MapOn(void) {
    return MasterOn() && CVarGetInteger(CVAR_MAP, 1) != 0;
}
bool RedemakeJournal_Indonesian(void);
static bool Indonesian(void) {
    return RedemakeJournal_Indonesian();
}
static const char* Text(const char* en, const char* id) {
    return Indonesian() ? id : en;
}
static void Sfx(uint16_t sfxId) {
    Audio_PlaySfxGeneral(sfxId, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale, &gSfxDefaultFreqAndVolScale,
                         &gSfxDefaultReverb);
}

/* ------------------------------------------------------------------ */
/* GBI drawing helpers (320x240 overlay space, same pattern as         */
/* hud_journal.c; duplicated because that module's helpers are static) */
/* ------------------------------------------------------------------ */
typedef struct {
    uint8_t r, g, b, a;
} Rgba;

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

/* Lora atlas text, ported from 933 KaleidoScope_Font* (same scale
 * semantics: 100 = 4 texels per screen unit, ~9 units font height;
 * horizontal positions in quarters of a unit). Drawn on OVERLAY_DISP,
 * where this module's chrome lives, instead of 933's POLY_OPA_DISP, so
 * labels stay above the tab-bar rects. */
static uint8_t sTabFontTex[TABFONT_TEXEL_COUNT] __attribute__((aligned(16)));
static bool sTabFontReady = false;

static void FontInit(void) {
    if (sTabFontReady) {
        return;
    }
    for (int32_t i = 0; i < TABFONT_TEXEL_COUNT / 2; i++) {
        sTabFontTex[i * 2] = (uint8_t)(0xF0 | (sTabFontPacked[i] >> 4));
        sTabFontTex[i * 2 + 1] = (uint8_t)(0xF0 | (sTabFontPacked[i] & 0x0F));
    }
    sTabFontReady = true;
}
static const TabFontGlyph* FontFindGlyph(uint32_t cp) {
    int32_t lo = 0;
    int32_t hi = TABFONT_GLYPH_COUNT - 1;
    while (lo <= hi) {
        int32_t mid = (lo + hi) / 2;
        if (sTabFontGlyphs[mid].cp == cp) {
            return &sTabFontGlyphs[mid];
        }
        if (sTabFontGlyphs[mid].cp < cp) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return NULL;
}
static uint32_t FontNextCp(const char** p, const char* end) {
    const uint8_t* str;
    uint32_t c;
    if (p == NULL || *p == NULL || *p >= end) {
        return '?';
    }
    str = (const uint8_t*)*p;
    c = str[0];
    if (c < 0x80) {
        *p += 1;
        return c;
    }
    if ((c & 0xE0) == 0xC0 && (*p + 1) < end && (str[1] & 0xC0) == 0x80) {
        *p += 2;
        return ((c & 0x1F) << 6) | (str[1] & 0x3F);
    }
    *p += 1;
    return '?';
}
/* Width in quarters of a screen unit (len < 0 = whole string). */
static int32_t FontWidthQ(const char* text, int32_t len, int32_t sc) {
    const char* p;
    const char* end;
    int32_t w = 0;
    if (text == NULL || len == 0 || sc <= 0) {
        return 0;
    }
    p = text;
    end = text + (len < 0 ? (int32_t)strlen(text) : len);
    while (p < end) {
        const TabFontGlyph* g = FontFindGlyph(FontNextCp(&p, end));
        if (g == NULL) {
            g = FontFindGlyph('?');
        }
        if (g != NULL) {
            w += (g->adv * sc + 50) / 100;
        }
    }
    return w;
}
static void FontDrawQ(PlayState* play, const char* text, int32_t xq, int32_t y, int32_t sc, Rgba c) {
    const char* p;
    const char* end;
    if (text == NULL || sc <= 0 || c.a == 0) {
        return;
    }
    p = text;
    end = text + strlen(text);
    FontInit();
    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetCombineLERP(OVERLAY_DISP++, TEXEL0, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0,
                      TEXEL0, 0, PRIMITIVE, 0);
    gDPSetTextureFilter(OVERLAY_DISP++, G_TF_BILERP);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, c.r, c.g, c.b, c.a);
    while (p < end) {
        uint32_t cp = FontNextCp(&p, end);
        const TabFontGlyph* gl = FontFindGlyph(cp);
        if (gl == NULL) {
            gl = FontFindGlyph('?');
        }
        if (gl == NULL) {
            continue;
        }
        if (cp != ' ' && gl->cw > 0 && gl->off + (uint32_t)gl->cw * TABFONT_GH <= TABFONT_TEXEL_COUNT) {
            int32_t ulx = xq - (TABFONT_PAD * sc) / 100;
            int32_t uly = y * 4;
            int32_t lrx = ulx + (gl->cw * sc) / 100;
            int32_t lry = uly + (TABFONT_GH * sc) / 100;
            gDPLoadTextureBlock(OVERLAY_DISP++, &sTabFontTex[gl->off], G_IM_FMT_IA, G_IM_SIZ_8b, gl->cw, TABFONT_GH,
                                0, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK,
                                G_TX_NOLOD, G_TX_NOLOD);
            gSPWideTextureRectangle(OVERLAY_DISP++, ulx, uly, lrx, lry, G_TX_RENDERTILE, 0, 0, (4 << 10) * 100 / sc,
                                    (4 << 10) * 100 / sc);
        }
        xq += (gl->adv * sc + 50) / 100;
    }
    /* Restore the fill combiner so later rects are not glyph-modulated. */
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetCombineMode(OVERLAY_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPPipeSync(OVERLAY_DISP++);
    CLOSE_DISPS(play->state.gfxCtx);
}
static void FontDrawCenteredQ(PlayState* play, const char* text, int32_t cxq, int32_t y, int32_t sc, Rgba c) {
    FontDrawQ(play, text, cxq - FontWidthQ(text, -1, sc) / 2, y, sc, c);
}
/* Legacy call-site scale: 1 = list/info text, 2 = save-panel text. */
static void DrawText(PlayState* play, const char* text, int16_t x, int16_t y, int16_t scale, Rgba c) {
    FontDrawQ(play, text, (int32_t)x * 4, y, scale >= 2 ? 128 : 64, c);
}
static void DrawTextCentered(PlayState* play, const char* text, int16_t cx, int16_t y, int16_t scale, Rgba c) {
    FontDrawCenteredQ(play, text, (int32_t)cx * 4, y, scale >= 2 ? 128 : 64, c);
}

/* 933 tab bar colours (Bluetufie original, dark variant). */
static const Rgba kBar = { 30, 22, 16, 255 };
static const Rgba kBarLine = { 150, 124, 64, 255 };
static const Rgba kTabActive = { 92, 68, 40, 255 };
static const Rgba kTabUnderline = { 236, 200, 116, 255 };
static const Rgba kChip = { 74, 56, 34, 255 };
static const Rgba kInk = { 255, 244, 214, 255 }; /* 933 PauseInk */
static const Rgba kInkDim = { 190, 176, 146, 255 }; /* 933 PauseDim */
static const Rgba kAccent = { 255, 225, 150, 255 };
static const Rgba kPanel = { 12, 14, 20, 220 };
static const Rgba kPanelEdge = { 201, 162, 75, 255 };

/* ------------------------------------------------------------------ */
/* Tabs: Collection / Equipment / Items / Map / Journal                */
/* (933 order; Journal replaces Options, redemake-feature archive)     */
/* ------------------------------------------------------------------ */
#define TAB_COUNT 5
#define TAB_JOURNAL 4
/* 933 bar: TAB_BAR_H 22, TAB_WIDTH 56, TAB_FIRST_X 48, chips 26..40 and
 * 280..294 (four tabs). The fifth Journal tab narrows tabs to 48 so the
 * strip stays centred in 320 units with the same 14-wide chips. */
#define TAB_BAR_H 22
#define TAB_WIDTH 56
#define TAB_FIRST_X 48
#define TAB_CHIP_L_X 18
#define TAB_SHOWN 4 /* Journal opens from the Map sidebar */
#define TAB_CHIP_R_X (TAB_FIRST_X + TAB_SHOWN * TAB_WIDTH + 8) /* 280 */
#define TAB_CHIP_W 14
static const int32_t kTabPages[TAB_COUNT] = { SOH_PAUSE_PAGE_COLLECTION, SOH_PAUSE_PAGE_EQUIPMENT,
                                              SOH_PAUSE_PAGE_ITEMS, SOH_PAUSE_PAGE_MAP, -1 };
static const char* const kTabLabelsEn[TAB_COUNT] = { "Collection", "Equipment", "Items", "Map", "Journal" };
static const char* const kTabLabelsId[TAB_COUNT] = { "Koleksi", "Perlengkapan", "Item", "Peta", "Jurnal" };

static bool sSideFocus = true; /* Map tab: sidebar or map */
static int sTab = 2; /* Items, the vanilla opening page */
static bool sTabSynced = false;

static uint8_t PauseAlpha(PlayState* play);
static bool IsDungeonScene(int16_t scene);
#include "pause_items.inc"

static int TabForPage(int32_t page) {
    for (int i = 0; i < TAB_COUNT; i++) {
        if (kTabPages[i] == page) {
            return i;
        }
    }
    return 2;
}

static void ApplyTab(PlayState* play) {
    if (sTab == TAB_JOURNAL) {
        RedemakeJournal_SetOpen(true);
        sApi->PauseSetHudOffset(-240, SOH_PAUSE_HUD_HIDE_C_BUTTONS | SOH_PAUSE_HUD_HIDE_RUPEES);
        return;
    }
    RedemakeJournal_SetOpen(false);
    sApi->PauseSetPage(play, kTabPages[sTab]);
    /* The original hides the gameplay HUD while paused. */
    sApi->PauseSetHudOffset(-240, SOH_PAUSE_HUD_HIDE_C_BUTTONS | SOH_PAUSE_HUD_HIDE_RUPEES);
    if (sTab == 3) {
        sSideFocus = true;
    }
}
static void CycleTab(PlayState* play, int dir) {
    int next = sTab;
    for (int i = 0; i < TAB_COUNT; i++) {
        next = (next + dir + TAB_COUNT) % TAB_COUNT;
        if (next != TAB_JOURNAL) {
            break;
        }
    }
    if (next != sTab) {
        sTab = next;
        ApplyTab(play);
        Sfx(dir > 0 ? NA_SE_SY_WIN_SCROLL_RIGHT : NA_SE_SY_WIN_SCROLL_LEFT);
    }
}

/* ------------------------------------------------------------------ */
/* Map Remake (933 MapView data; see header for the input scheme)      */
/* ------------------------------------------------------------------ */
static const int16_t kPointX[12] = { -89, -63, -52, -29, -6, 5, 18, 28, 39, 62, 78, 93 };
static const int16_t kPointY[12] = { 27, 23, 11, -53, 4, 34, 3, 43, 26, -3, -13, 21 };
static const char* const kPointNames[12] = { "Haunted Wasteland", "Gerudo's Fortress", "Gerudo Valley", "Lake Hylia",
                                             "Lon Lon Ranch",     "Market",            "Hyrule Field",  "Death Mountain",
                                             "Kakariko Village",  "Lost Woods",        "Kokiri Forest", "Zora's Domain" };
static const char* const kPointNamesId[12] = { "Gurun Berhantu", "Benteng Gerudo", "Lembah Gerudo", "Danau Hylia",
                                               "Peternakan Lon Lon", "Pasar", "Padang Hyrule", "Gunung Kematian",
                                               "Desa Kakariko", "Hutan Tersesat", "Hutan Kokiri", "Wilayah Zora" };
static const char* const kAreaNames[22] = {
    "Hyrule Field", "Kakariko Village", "Graveyard", "Zora's River", "Kokiri Forest", "Sacred Forest Meadow",
    "Lake Hylia", "Zora's Domain", "Zora's Fountain", "Gerudo Valley", "Lost Woods", "Desert Colossus",
    "Gerudo's Fortress", "Haunted Wasteland", "Market", "Hyrule Castle", "Death Mountain Trail",
    "Death Mountain Crater", "Goron City", "Lon Lon Ranch", "???", "Ganon's Castle"
};
static const char* const kAreaNamesId[22] = {
    "Padang Hyrule", "Desa Kakariko", "Pemakaman", "Sungai Zora", "Hutan Kokiri", "Padang Hutan Suci",
    "Danau Hylia", "Wilayah Zora", "Air Mancur Zora", "Lembah Gerudo", "Hutan Tersesat", "Gurun Colossus",
    "Benteng Gerudo", "Gurun Berhantu", "Pasar", "Istana Hyrule", "Jalur Gunung Kematian",
    "Kawah Gunung Kematian", "Kota Goron", "Peternakan Lon Lon", "???", "Istana Ganon"
};
static const int16_t kAreaCenterX[22] = { 7, 35, 60, 64, 73, 67, -25, 99, 96, -51, 58,
                                          -93, -60, -78, 6, 10, 35, 40, 27, -1, 45, 10 };
static const int16_t kAreaCenterY[22] = { 1, 27, 29, 17, -12, 3, -50, 22, 32, 10, -6,
                                          29, 27, 24, 29, 42, 44, 52, 43, 4, 28, 42 };
static const int8_t kPointGsArea[12] = { 21, 20, 19, 18, 11, 14, 10, 15, 16, 13, 12, 17 };
static const int8_t kPointHeartPieces[12] = { 1, 2, 2, 3, 1, 3, 2, 4, 8, 2, 0, 7 };
static const char* const kDungeonNames[10] = { "Inside the Deku Tree", "Dodongo's Cavern", "Inside Jabu-Jabu's Belly",
                                               "Forest Temple", "Fire Temple", "Water Temple", "Spirit Temple",
                                               "Shadow Temple", "Bottom of the Well", "Ice Cavern" };
static const char* const kDungeonNamesId[10] = { "Dalam Pohon Deku", "Gua Dodongo", "Perut Jabu-Jabu", "Kuil Hutan",
                                                 "Kuil Api", "Kuil Air", "Kuil Roh", "Kuil Bayangan",
                                                 "Dasar Sumur", "Gua Es" };
static const char* const kFloorNames[8] = { "8F", "7F", "6F", "5F", "4F", "3F", "2F", "1F" };

extern uint8_t gAreaGsFlags[];

static float sZoom = 1.0f;
static float sPanX = 0.0f; /* screen units, 933 semantics */
static float sPanY = 0.0f;
static bool sListOpen = false;
static int sListIndex = 0;
static bool sDungeon = false;

typedef struct {
    int32_t worldPoint;  /* -1 = none */
    int32_t dungeonMap;  /* mapIndex, -1 = none */
    int32_t dungeonSlot; /* dungeonMapSlot */
} MapMarker;
static MapMarker sMarker = { -1, -1, -1 };
static bool sMarkerLoaded = false;

static void MarkerLoad(void) {
    if (sMarkerLoaded || sApi == NULL || !SOH_MOD_API_HAS(sApi, StorageGet)) {
        return;
    }
    sMarkerLoaded = true;
    MapMarker stored;
    if (sApi->StorageGet("redemake", "mapMarker", &stored, sizeof(stored)) == sizeof(stored)) {
        sMarker = stored;
    }
}
static void MarkerSave(void) {
    if (sApi != NULL && SOH_MOD_API_HAS(sApi, StorageSet)) {
        sApi->StorageSet("redemake", "mapMarker", &sMarker, sizeof(sMarker));
    }
}

static bool IsDungeonScene(int16_t scene) {
    switch (scene) {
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
        case SCENE_DEKU_TREE_BOSS:
        case SCENE_DODONGOS_CAVERN_BOSS:
        case SCENE_JABU_JABU_BOSS:
        case SCENE_FOREST_TEMPLE_BOSS:
        case SCENE_FIRE_TEMPLE_BOSS:
        case SCENE_WATER_TEMPLE_BOSS:
        case SCENE_SPIRIT_TEMPLE_BOSS:
        case SCENE_SHADOW_TEMPLE_BOSS:
            return true;
        default:
            return false;
    }
}

static void ClampPan(void) {
    float maxX = (sZoom - 1.0f) * 115.0f;
    float maxY = (sZoom - 1.0f) * 75.0f;
    if (sPanX > maxX) sPanX = maxX;
    if (sPanX < -maxX) sPanX = -maxX;
    if (sPanY > maxY) sPanY = maxY;
    if (sPanY < -maxY) sPanY = -maxY;
}
static void ResetMapView(void) {
    sZoom = 1.0f;
    sPanX = 0.0f;
    sPanY = 0.0f;
    sListOpen = false;
}
static void ZoomStep(int dir) {
    static const float levels[] = { 1.0f, 1.5f, 2.25f, 3.0f };
    float target = dir > 0 ? 3.0f : 1.0f;
    for (int i = 0; i < 4; i++) {
        if (dir > 0 && levels[i] > sZoom + 0.01f) {
            target = levels[i];
            break;
        }
        if (dir < 0 && levels[i] < sZoom - 0.01f) {
            target = levels[i];
        }
    }
    /* Anchor at screen centre: pan scales with zoom (933 MapViewSetZoom). */
    sPanX *= target / sZoom;
    sPanY *= target / sZoom;
    sZoom = target;
    ClampPan();
    Sfx(NA_SE_SY_CURSOR);
}
static void CenterOn(float mapX, float mapY) {
    if (sZoom < 1.5f) {
        ZoomStep(1);
    }
    /* Map vertex space -> screen pan (933: K = 1.03 screen units per vertex
     * unit at zoom 1; page centre is the map centre). */
    sPanX = -mapX * 1.03f * sZoom;
    sPanY = mapY * 1.03f * sZoom;
    ClampPan();
}

static int ListCount(void) {
    return sDungeon ? 8 : 12;
}
static void ListSelect(PlayState* play, int index) {
    PauseContext* pauseCtx = &play->pauseCtx;
    if (sDungeon) {
        pauseCtx->cursorSpecialPos = 0;
        pauseCtx->cursorX[PAUSE_MAP] = 0;
        pauseCtx->cursorPoint[PAUSE_MAP] = (int16_t)(index + 3);
        pauseCtx->cursorSlot[PAUSE_MAP] = pauseCtx->cursorPoint[PAUSE_MAP];
        pauseCtx->cursorItem[PAUSE_MAP] = PAUSE_ITEM_NONE;
        pauseCtx->dungeonMapSlot = pauseCtx->cursorPoint[PAUSE_MAP];
        Sfx(NA_SE_SY_CURSOR);
        return;
    }
    if (index < 0 || index > 11 || pauseCtx->worldMapPoints[index] == 0) {
        Sfx(NA_SE_SY_ERROR);
        return;
    }
    pauseCtx->cursorSpecialPos = 0;
    pauseCtx->cursorPoint[PAUSE_WORLD_MAP] = (int16_t)index;
    pauseCtx->cursorItem[PAUSE_MAP] = (uint16_t)index;
    pauseCtx->cursorSlot[PAUSE_MAP] = (int16_t)(index + 0x1F);
    pauseCtx->nameDisplayTimer = 0;
    CenterOn(kPointX[index], kPointY[index]);
    Sfx(NA_SE_SY_CURSOR);
}

static void ToggleMarker(PlayState* play) {
    PauseContext* pauseCtx = &play->pauseCtx;
    MarkerLoad();
    if (sDungeon) {
        int slot = pauseCtx->dungeonMapSlot;
        if (slot < 3 || slot > 10) {
            slot = 3;
        }
        if (sMarker.dungeonMap == gSaveContext.mapIndex && sMarker.dungeonSlot == slot) {
            sMarker.dungeonMap = -1;
            sMarker.dungeonSlot = -1;
            Sfx(NA_SE_SY_CANCEL);
        } else {
            sMarker.dungeonMap = gSaveContext.mapIndex;
            sMarker.dungeonSlot = slot;
            Sfx(NA_SE_SY_DECIDE);
        }
    } else {
        int point = pauseCtx->cursorPoint[PAUSE_WORLD_MAP];
        if (point < 0 || point > 11 || pauseCtx->worldMapPoints[point] == 0) {
            Sfx(NA_SE_SY_ERROR);
            return;
        }
        if (sMarker.worldPoint == point) {
            sMarker.worldPoint = -1;
            Sfx(NA_SE_SY_CANCEL);
        } else {
            sMarker.worldPoint = point;
            Sfx(NA_SE_SY_DECIDE);
        }
    }
    MarkerSave();
}

/* Map input; returns true when the frame's pause input is consumed.
 * Mirrors 933 MapViewUpdate: C-Up/C-Down zoom, C-Left list, C-Right centre
 * on Link, A marker, stick/D-pad pan while zoomed. */
static bool MapUpdate(PlayState* play, Input* input) {
    PauseContext* pauseCtx = &play->pauseCtx;
    sDungeon = IsDungeonScene(play->sceneNum);

    if (sListOpen) {
        int dir = 0;
        if (CHECK_BTN_ALL(input->press.button, BTN_DUP) || pauseCtx->stickRelY > 30) {
            dir = -1;
        } else if (CHECK_BTN_ALL(input->press.button, BTN_DDOWN) || pauseCtx->stickRelY < -30) {
            dir = 1;
        }
        if (dir != 0) {
            sListIndex = (sListIndex + dir + ListCount()) % ListCount();
            Sfx(NA_SE_SY_CURSOR);
        }
        if (CHECK_BTN_ALL(input->press.button, BTN_A)) {
            ListSelect(play, sListIndex);
            sListOpen = false;
        } else if (CHECK_BTN_ANY(input->press.button, BTN_B | BTN_CLEFT)) {
            sListOpen = false;
            Sfx(NA_SE_SY_CANCEL);
        }
        pauseCtx->stickRelX = 0;
        pauseCtx->stickRelY = 0;
        input->press.button &= ~(BTN_DUP | BTN_DDOWN | BTN_DLEFT | BTN_DRIGHT | BTN_A | BTN_B);
        return true;
    }

    bool consumed = false;
    if (CHECK_BTN_ALL(input->press.button, BTN_CUP)) {
        input->press.button &= ~BTN_CUP;
        ZoomStep(1);
        consumed = true;
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_CDOWN)) {
        input->press.button &= ~BTN_CDOWN;
        ZoomStep(-1);
        consumed = true;
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_CLEFT)) {
        input->press.button &= ~BTN_CLEFT;
        sListOpen = true;
        sListIndex = sDungeon ? (pauseCtx->dungeonMapSlot - 3) : pauseCtx->cursorPoint[PAUSE_WORLD_MAP];
        if (sListIndex < 0 || sListIndex >= ListCount()) {
            sListIndex = 0;
        }
        Sfx(NA_SE_SY_CURSOR);
        return true;
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_CRIGHT)) {
        input->press.button &= ~BTN_CRIGHT;
        if (sDungeon || gSaveContext.worldMapArea < 0 || gSaveContext.worldMapArea >= 22) {
            ResetMapView();
        } else {
            CenterOn(kAreaCenterX[gSaveContext.worldMapArea], kAreaCenterY[gSaveContext.worldMapArea]);
        }
        Sfx(NA_SE_SY_CURSOR);
        consumed = true;
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_A)) {
        input->press.button &= ~BTN_A;
        input->cur.button &= ~BTN_A;
        ToggleMarker(play);
        consumed = true;
    }
    if (sZoom > 1.01f) {
        float panX = 0.0f;
        float panY = 0.0f;
        if (pauseCtx->stickRelX > 12 || pauseCtx->stickRelX < -12) {
            panX = -pauseCtx->stickRelX * 0.045f;
        }
        if (pauseCtx->stickRelY > 12 || pauseCtx->stickRelY < -12) {
            panY = pauseCtx->stickRelY * 0.045f;
        }
        if (CHECK_BTN_ALL(input->cur.button, BTN_DLEFT)) panX += 2.2f;
        if (CHECK_BTN_ALL(input->cur.button, BTN_DRIGHT)) panX -= 2.2f;
        if (CHECK_BTN_ALL(input->cur.button, BTN_DUP)) panY += 2.2f;
        if (CHECK_BTN_ALL(input->cur.button, BTN_DDOWN)) panY -= 2.2f;
        if (panX != 0.0f || panY != 0.0f) {
            sPanX += panX;
            sPanY += panY;
            ClampPan();
            pauseCtx->stickRelX = 0;
            pauseCtx->stickRelY = 0;
            input->press.button &= ~(BTN_DUP | BTN_DDOWN | BTN_DLEFT | BTN_DRIGHT);
            consumed = true;
        }
    }
    return consumed;
}

/* Pins in map vertex space (host keeps the zoom/pan matrix loaded). */
static void DrawPinQuad(PlayState* play, float x, float y, float half, Rgba c) {
    Vtx vtx[4];
    memset(vtx, 0, sizeof(vtx));
    vtx[0].v.ob[0] = (int16_t)(x - half);
    vtx[0].v.ob[1] = (int16_t)(y + half);
    vtx[1].v.ob[0] = (int16_t)(x + half);
    vtx[1].v.ob[1] = (int16_t)(y + half);
    vtx[2].v.ob[0] = (int16_t)(x - half);
    vtx[2].v.ob[1] = (int16_t)(y - half);
    vtx[3].v.ob[0] = (int16_t)(x + half);
    vtx[3].v.ob[1] = (int16_t)(y - half);
    for (int i = 0; i < 4; i++) {
        vtx[i].v.cn[0] = c.r;
        vtx[i].v.cn[1] = c.g;
        vtx[i].v.cn[2] = c.b;
        vtx[i].v.cn[3] = c.a;
    }
    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_SHADE, G_CC_SHADE);
    gSPVertex(POLY_OPA_DISP++, vtx, 4, 0);
    gSP1Quadrangle(POLY_OPA_DISP++, 0, 2, 3, 1, 0);
    CLOSE_DISPS(play->state.gfxCtx);
}

static void DrawMapPins(PlayState* play, bool dungeon, void* userData) {
    (void)userData;
    MarkerLoad();
    if (!dungeon) {
        int area = gSaveContext.worldMapArea;
        if (area >= 0 && area < 22) {
            /* You-are-here: gold diamond (two stacked quads) at the area centre. */
            DrawPinQuad(play, kAreaCenterX[area], kAreaCenterY[area], 3.0f, (Rgba){ 236, 200, 116, 255 });
            DrawPinQuad(play, kAreaCenterX[area], kAreaCenterY[area], 1.5f, (Rgba){ 30, 22, 16, 255 });
        }
        if (sMarker.worldPoint >= 0 && sMarker.worldPoint < 12) {
            DrawPinQuad(play, kPointX[sMarker.worldPoint], kPointY[sMarker.worldPoint] + 8, 3.0f,
                        (Rgba){ 220, 60, 60, 255 });
        }
    } else if (sMarker.dungeonMap == gSaveContext.mapIndex &&
               sMarker.dungeonSlot == play->pauseCtx.dungeonMapSlot) {
        DrawPinQuad(play, 12.0f, -6.0f, 3.0f, (Rgba){ 220, 60, 60, 255 });
    }
}

static int PopCount8(uint32_t v) {
    int n = 0;
    v &= 0xFF;
    while (v != 0) {
        n += (int)(v & 1);
        v >>= 1;
    }
    return n;
}

static void DrawMapOverlay(PlayState* play) {
    PauseContext* pauseCtx = &play->pauseCtx;
    SetupSolid(play);
    if (sListOpen) {
        int count = ListCount();
        int16_t x = 150;
        int16_t y = 28;
        int16_t w = 164;
        int16_t h = (int16_t)(18 + count * 11);
        Rect(play, x, y, (int16_t)(x + w), (int16_t)(y + h), kPanel);
        Rect(play, x, y, (int16_t)(x + w), (int16_t)(y + 1), kPanelEdge);
        DrawText(play, sDungeon ? Text("FLOORS", "LANTAI") : Text("AREAS", "WILAYAH"), (int16_t)(x + 6),
                 (int16_t)(y + 4), 1, kAccent);
        for (int i = 0; i < count; i++) {
            int16_t ry = (int16_t)(y + 14 + i * 11);
            const char* name;
            bool dim = false;
            if (sDungeon) {
                name = kFloorNames[i];
            } else {
                name = Indonesian() ? kPointNamesId[i] : kPointNames[i];
                dim = pauseCtx->worldMapPoints[i] == 0;
            }
            if (i == sListIndex) {
                Rect(play, (int16_t)(x + 3), (int16_t)(ry - 2), (int16_t)(x + w - 3), (int16_t)(ry + 8),
                     (Rgba){ 92, 68, 40, 255 });
            }
            DrawText(play, name, (int16_t)(x + 8), ry, 1, dim ? kInkDim : kInk);
        }
        return;
    }
    /* Info strip: current area/dungeon + selected point collectibles. */
    char line[96];
    if (sDungeon) {
        int idx = gSaveContext.mapIndex;
        const char* name = (idx >= 0 && idx < 10) ? (Indonesian() ? kDungeonNamesId[idx] : kDungeonNames[idx]) : "";
        snprintf(line, sizeof(line), "%s", name);
    } else {
        int area = gSaveContext.worldMapArea;
        const char* name = (area >= 0 && area < 22) ? (Indonesian() ? kAreaNamesId[area] : kAreaNames[area]) : "";
        int point = pauseCtx->cursorPoint[PAUSE_WORLD_MAP];
        if (point >= 0 && point < 12 && pauseCtx->worldMapPoints[point] != 0) {
            int gsArea = kPointGsArea[point];
            int total = PopCount8(gAreaGsFlags[gsArea]);
            int got = PopCount8(GET_GS_FLAGS(gsArea) & gAreaGsFlags[gsArea]);
            snprintf(line, sizeof(line), "%s  GS %d/%d  HP %d", name, got, total, kPointHeartPieces[point]);
        } else {
            snprintf(line, sizeof(line), "%s", name);
        }
    }
    Rect(play, 24, 196, 296, 212, kPanel);
    Rect(play, 24, 196, 296, 197, kPanelEdge);
    DrawTextCentered(play, line, 160, 201, 1, kInk);
    char hint[96];
    snprintf(hint, sizeof(hint), "%s", Text("C-Up/Down Zoom   C-Left List   C-Right Link",
                                            "C-Atas/Bawah Zoom   C-Kiri Daftar   C-Kanan Link"));
    DrawTextCentered(play, hint, 140, 213, 1, kInkDim);
}

/* ------------------------------------------------------------------ */
/* Save panel (933 tabbed save panel; host runs the transitions)       */
/* ------------------------------------------------------------------ */
static int sSaveIndex = 0;
static int sSavePhaseSeen = -1;

static bool SavePanelUpdate(PlayState* play, Input* input) {
    SOHSavePromptState prompt = { sizeof(SOHSavePromptState) };
    if (!sApi->PauseGetSavePromptState(play, &prompt) || prompt.choiceCount <= 0) {
        return false;
    }
    if (prompt.phase != sSavePhaseSeen) {
        sSavePhaseSeen = prompt.phase;
        sSaveIndex = 0;
    }
    if (CHECK_BTN_ANY(input->press.button, BTN_DUP | BTN_DLEFT) ||
        play->pauseCtx.stickRelY > 30 || play->pauseCtx.stickRelX < -30) {
        sSaveIndex = (sSaveIndex + prompt.choiceCount - 1) % prompt.choiceCount;
        Sfx(NA_SE_SY_CURSOR);
        return true;
    }
    if (CHECK_BTN_ANY(input->press.button, BTN_DDOWN | BTN_DRIGHT) ||
        play->pauseCtx.stickRelY < -30 || play->pauseCtx.stickRelX > 30) {
        sSaveIndex = (sSaveIndex + 1) % prompt.choiceCount;
        Sfx(NA_SE_SY_CURSOR);
        return true;
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_A)) {
        return sApi->PauseSavePromptConfirm(play, sSaveIndex);
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_B)) {
        /* Back always exits: No on the save question, Continue after. */
        int back = prompt.phase == SOH_SAVE_PROMPT_ASK_SAVE ? 1 : 0;
        return sApi->PauseSavePromptConfirm(play, back);
    }
    return false;
}

static void DrawSavePanel(PlayState* play) {
    SOHSavePromptState prompt = { sizeof(SOHSavePromptState) };
    if (!sApi->PauseGetSavePromptState(play, &prompt)) {
        return;
    }
    if (prompt.phase != sSavePhaseSeen) {
        sSavePhaseSeen = prompt.phase;
        sSaveIndex = 0;
    }
    SetupSolid(play);
    Rect(play, 0, 0, 320, 240, (Rgba){ 10, 8, 6, 200 });
    Rect(play, 68, 50, 252, 202, (Rgba){ 30, 22, 15, 255 });
    Rect(play, 68, 50, 252, 51, (Rgba){ 140, 108, 62, 255 });
    Rect(play, 68, 201, 252, 202, (Rgba){ 140, 108, 62, 255 });
    Rect(play, 68, 50, 69, 202, (Rgba){ 140, 108, 62, 255 });
    Rect(play, 251, 50, 252, 202, (Rgba){ 140, 108, 62, 255 });
    const char* title = prompt.phase == SOH_SAVE_PROMPT_ASK_CONTINUE
                            ? (prompt.choiceCount == 1 ? Text("Saved!", "Tersimpan!")
                                                       : Text("Continue?", "Lanjutkan?"))
                            : Text("Would you like to save?", "Simpan permainan?");
    FontDrawCenteredQ(play, title, 160 * 4, 62, 100, kInk); /* 933 save title scale 100 */
    for (int i = 0; i < prompt.choiceCount; i++) {
        const char* label;
        if (prompt.phase == SOH_SAVE_PROMPT_ASK_CONTINUE) {
            label = i == 0 ? Text("Continue", "Lanjutkan")
                           : (i == 1 && prompt.choiceCount == 3 ? Text("Restart", "Ulangi")
                                                                : Text("Return to Spawn", "Kembali ke Awal"));
        } else {
            label = i == 0 ? Text("Yes", "Ya") : Text("No", "Tidak");
        }
        int16_t y0 = (int16_t)(90 + i * 30);
        bool focused = i == sSaveIndex;
        Rect(play, 84, y0, 236, (int16_t)(y0 + 26),
             focused ? (Rgba){ 204, 152, 44, 255 } : (Rgba){ 56, 41, 27, 255 });
        if (focused) {
            Rect(play, 82, (int16_t)(y0 - 2), 238, y0, (Rgba){ 255, 252, 240, 255 });
            Rect(play, 82, (int16_t)(y0 + 26), 238, (int16_t)(y0 + 28), (Rgba){ 255, 252, 240, 255 });
        }
        FontDrawCenteredQ(play, label, 160 * 4, y0 + 8, 88,
                          focused ? (Rgba){ 48, 32, 16, 255 } : (Rgba){ 236, 226, 196, 255 });
    }
}

/* ------------------------------------------------------------------ */
/* Replacement callbacks                                               */
/* ------------------------------------------------------------------ */
static uint8_t PauseAlpha(PlayState* play) {
    return play->pauseCtx.alpha > 255 ? 255 : (uint8_t)play->pauseCtx.alpha;
}
static Rgba WithAlpha(Rgba c, uint8_t a) {
    c.a = (uint8_t)((uint32_t)c.a * a / 255);
    return c;
}

/* 933 item-page backdrop: brown (58,42,28) + horizontal grain + vignette.
 * POLY_OPA so it lands behind the vanilla page the host draws after it;
 * the tab bar/footer chrome stays on OVERLAY above the page. */
static void FillOpa(PlayState* play, int16_t x1, int16_t y1, int16_t x2, int16_t y2, Rgba c) {
    if (x2 <= x1 || y2 <= y1 || c.a == 0) {
        return;
    }
    OPEN_DISPS(play->state.gfxCtx);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, c.r, c.g, c.b, c.a);
    gSPWideTextureRectangle(POLY_OPA_DISP++, x1 << 2, y1 << 2, x2 << 2, y2 << 2, G_TX_RENDERTILE, 0, 0, 0, 0);
    CLOSE_DISPS(play->state.gfxCtx);
}
static void DrawBackdrop(PlayState* play) {
    uint8_t alpha = PauseAlpha(play);
    int16_t l = OTRGetRectDimensionFromLeftEdge(0);
    int16_t r = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);
    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gSPClearGeometryMode(POLY_OPA_DISP++, G_ZBUFFER | G_SHADE | G_CULL_BOTH | G_FOG | G_LIGHTING | G_TEXTURE_GEN |
                                              G_TEXTURE_GEN_LINEAR | G_SHADING_SMOOTH | G_LOD);
    gDPSetCycleType(POLY_OPA_DISP++, G_CYC_1CYCLE);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPSetOtherMode(POLY_OPA_DISP++,
                    G_AD_DISABLE | G_CD_DISABLE | G_CK_NONE | G_TC_FILT | G_TF_BILERP | G_TT_NONE | G_TL_TILE |
                        G_TD_CLAMP | G_TP_NONE | G_CYC_1CYCLE | G_PM_NPRIMITIVE,
                    G_AC_NONE | G_ZS_PRIM | G_RM_CLD_SURF | G_RM_CLD_SURF2);
    CLOSE_DISPS(play->state.gfxCtx);
    FillOpa(play, l, 0, r, SCREEN_HEIGHT, WithAlpha((Rgba){ 58, 42, 28, 255 }, alpha));
    for (int16_t y = TAB_BAR_H + 2; y < SCREEN_HEIGHT; y += 6) {
        FillOpa(play, l, y, r, (int16_t)(y + 2), (Rgba){ 0, 0, 0, (uint8_t)(alpha * 22 / 255) });
    }
    for (int i = 0; i < 6; i++) {
        uint8_t a = (uint8_t)(alpha * ((6 - i) * 14) / 255);
        FillOpa(play, l, (int16_t)(TAB_BAR_H + 1 + i * 3), r, (int16_t)(TAB_BAR_H + 4 + i * 3),
                (Rgba){ 0, 0, 0, a });
        FillOpa(play, l, (int16_t)(SCREEN_HEIGHT - 3 - i * 3), r, (int16_t)(SCREEN_HEIGHT - i * 3),
                (Rgba){ 0, 0, 0, a });
    }
}

/* 933 footer: Select/Back grouped bottom-right, small badge + label, no
 * wide black strip. Verbs are honest: B is Save on pause content, Back
 * only in the Journal, No on the save prompt; A follows the page. */
#define FOOTER_STRIP_T 221
#define FOOTER_SC 94
static void DrawFooterBadge(PlayState* play, int16_t cx, int16_t cy, Rgba c) {
    static const uint8_t sHalf[11] = { 2, 3, 4, 4, 5, 5, 5, 4, 4, 3, 2 };
    for (int i = 0; i < 11; i++) {
        Rect(play, (int16_t)(cx - sHalf[i]), (int16_t)(cy - 5 + i), (int16_t)(cx + sHalf[i] + 1),
             (int16_t)(cy - 4 + i), c);
    }
}
static void DrawFooterHints(PlayState* play, const char* selectLabel, const char* backLabel) {
    uint8_t alpha = PauseAlpha(play);
    int16_t rightEdge = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);
    int16_t selW = (int16_t)(FontWidthQ(selectLabel, -1, FOOTER_SC) / 4);
    int16_t backW = (int16_t)(FontWidthQ(backLabel, -1, FOOTER_SC) / 4);
    int16_t totalW = (int16_t)(selW + 4 + 11 + 14 + backW + 4 + 11);
    int16_t x1 = (int16_t)(rightEdge - 10 - totalW);
    int16_t x2 = (int16_t)(x1 + selW + 4 + 11 + 14);
    int16_t cy = FOOTER_STRIP_T + 9;
    int16_t badgeAx = (int16_t)(x1 + selW + 4 + 5);
    int16_t badgeBx = (int16_t)(x2 + backW + 4 + 5);
    SetupSolid(play);
    Rect(play, (int16_t)(x1 - 12), FOOTER_STRIP_T, rightEdge, SCREEN_HEIGHT,
         (Rgba){ 18, 13, 10, (uint8_t)(alpha * 7 / 10) });
    Rect(play, (int16_t)(x1 - 12), FOOTER_STRIP_T, rightEdge, FOOTER_STRIP_T + 1, WithAlpha(kBarLine, alpha));
    DrawFooterBadge(play, badgeAx, cy, WithAlpha(kChip, alpha));
    DrawFooterBadge(play, badgeBx, cy, WithAlpha(kChip, alpha));
    FontDrawQ(play, selectLabel, (int32_t)x1 * 4, FOOTER_STRIP_T + 3, FOOTER_SC, WithAlpha(kInk, alpha));
    FontDrawQ(play, backLabel, (int32_t)x2 * 4, FOOTER_STRIP_T + 3, FOOTER_SC, WithAlpha(kInk, alpha));
    FontDrawCenteredQ(play, "A", (int32_t)badgeAx * 4, cy - 4, 70, WithAlpha(kInk, alpha));
    FontDrawCenteredQ(play, "B", (int32_t)badgeBx * 4, cy - 4, 70, WithAlpha(kInk, alpha));
}
static void DrawTabFooter(PlayState* play) {
    const char* selectLabel = Text("Select", "Pilih");
    const char* backLabel = Text("Save", "Simpan");
    if (sTab == TAB_JOURNAL) {
        backLabel = Text("Back", "Kembali");
    } else if (sTab == 3) {
        selectLabel = Text("Marker", "Penanda");
    } else if (sTab == 2) {
        selectLabel = Text("Use", "Pakai");
    } else if (sTab == 1) {
        selectLabel = Text("Equip", "Pasang");
    }
    DrawFooterHints(play, selectLabel, backLabel);
}

#include "pause_ui.inc"

static void DrawTabBar(PlayState* play) {
    uint8_t alpha = PauseAlpha(play);
    int16_t leftEdge = OTRGetRectDimensionFromLeftEdge(0);
    int16_t rightEdge = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);
    SetupSolid(play);
    Rect(play, leftEdge, 0, rightEdge, TAB_BAR_H, WithAlpha(kBar, alpha));
    Rect(play, leftEdge, TAB_BAR_H, rightEdge, TAB_BAR_H + 1, WithAlpha(kBarLine, alpha));
    for (int i = 0; i < TAB_SHOWN; i++) {
        if (i == (sTab == TAB_JOURNAL ? 3 : sTab)) {
            int16_t x = (int16_t)(TAB_FIRST_X + i * TAB_WIDTH);
            Rect(play, x, 0, (int16_t)(x + TAB_WIDTH), TAB_BAR_H, WithAlpha(kTabActive, alpha));
            Rect(play, x, TAB_BAR_H - 2, (int16_t)(x + TAB_WIDTH), TAB_BAR_H, WithAlpha(kTabUnderline, alpha));
        }
    }
    Rect(play, TAB_CHIP_L_X, 5, TAB_CHIP_L_X + TAB_CHIP_W, 17, WithAlpha(kChip, alpha));
    Rect(play, TAB_CHIP_R_X, 5, TAB_CHIP_R_X + TAB_CHIP_W, 17, WithAlpha(kChip, alpha));
    for (int i = 0; i < TAB_SHOWN; i++) {
        bool active = i == (sTab == TAB_JOURNAL ? 3 : sTab);
        const char* label = Indonesian() ? kTabLabelsId[i] : kTabLabelsEn[i];
        int32_t sc = 84;
        while (sc > 48 && FontWidthQ(label, -1, sc) > (TAB_WIDTH - 4) * 4) {
            sc -= 6;
        }
        FontDrawCenteredQ(play, label, (TAB_FIRST_X + i * TAB_WIDTH + TAB_WIDTH / 2) * 4, 6, sc,
                          WithAlpha(!active ? kInkDim : kInk, alpha));
    }
    FontDrawCenteredQ(play, "LB", (TAB_CHIP_L_X + TAB_CHIP_W / 2) * 4, 8, 72, WithAlpha(kInk, alpha));
    FontDrawCenteredQ(play, "RT", (TAB_CHIP_R_X + TAB_CHIP_W / 2) * 4, 8, 72, WithAlpha(kInk, alpha));
    DrawRupees(play, alpha);
}

/* ------------------------------------------------------------------ */
/* Tap zones (generic overlay pointer). onPointer may run on the       */
/* platform UI thread, so it only writes the volatile pending code;    */
/* OnUpdate (game thread) applies it. Codes: 0..4 tab, 5 prev chip,    */
/* 6 next chip, 10..12 save-panel row. Hit geometry mirrors wt-delta's */
/* kaleido touch test: bar hit height TAB_BAR_H+4, slack around chips, */
/* tabs exactly as drawn. Item/equipment/quest slot taps need vanilla  */
/* slot geometry the host does not expose yet (see header gaps).       */
/* ------------------------------------------------------------------ */
#define TAP_NONE (-1)
#define TAP_PREV 5
#define TAP_NEXT 6
#define TAP_SAVE_ROW0 10
#define TAP_J_TAB0 30
#define TAP_J_CLOSE 33
#define TAP_J_ROW0 40
#define TAP_ITEM0 100 /* + slot, Items tab */
static int ItemSlotAt(float x, float y);
static void ItemTapSelect(PlayState* play, int slot);
static volatile int32_t sPendingTap = TAP_NONE;
static volatile bool sTapSessionActive = false;
static volatile float sViewAspect = 4.0f / 3.0f;

static void OverlayDraw_Pause(float width, float height) {
    if (height > 0.0f) {
        sViewAspect = width / height;
    }
}
static bool OverlayPointer_Pause(float nx, float ny, int32_t phase, int32_t pointerId) {
    float x;
    float y;
    (void)pointerId;
    if (phase != SOH_POINTER_DOWN || !sTapSessionActive) {
        return false;
    }
    /* Normalised view -> 320x240 units (centre-anchored, widescreen-aware). */
    x = (nx - 0.5f) * 240.0f * sViewAspect + 160.0f;
    y = ny * 240.0f;
    if (y >= 0.0f && y < TAB_BAR_H + 4) {
        if (x >= TAB_CHIP_L_X - 8 && x < TAB_FIRST_X) {
            sPendingTap = TAP_PREV;
            return true;
        }
        if (x >= TAB_FIRST_X + TAB_SHOWN * TAB_WIDTH && x < TAB_CHIP_R_X + TAB_CHIP_W + 8) {
            sPendingTap = TAP_NEXT;
            return true;
        }
        for (int i = 0; i < TAB_SHOWN; i++) {
            float x0 = (float)(TAB_FIRST_X + i * TAB_WIDTH);
            if (x >= x0 && x < x0 + TAB_WIDTH) {
                sPendingTap = i;
                return true;
            }
        }
        return false;
    }
    if (sTabSynced && sTab == 3) {
        int16_t left = OTRGetRectDimensionFromLeftEdge(0);
        float sx = x - (left < -40 ? 0 : left);
        for (int i = 0; i < SIDE_COUNT_BTN; i++) {
            float y0 = (float)(SIDE_BTN_Y0 + i * SIDE_BTN_STEP);
            if (sx >= 8.0f && sx < 96.0f && y >= y0 && y < y0 + SIDE_BTN_H) {
                sPendingTap = TAP_SIDE0 + i;
                return true;
            }
        }
    }
    if (sTabSynced && sTab == TAB_JOURNAL) {
        int hit = RedemakeJournal_HitTest(x, y);
        if (hit >= 0) {
            sPendingTap = TAP_J_TAB0 + hit;
            return true;
        }
    }
    if (sTabSynced && sTab == 2) {
        int slot = ItemSlotAt(x, y);
        if (slot >= 0) {
            sPendingTap = TAP_ITEM0 + slot;
            return true;
        }
    }
    /* Save-panel rows (84..236, rows at y=90+i*30, height 26); OnUpdate
     * validates the row against the live choice count, so a tap here
     * outside the save prompt is dropped there, never confirmed. */
    if (x >= 84.0f && x < 236.0f && y >= 90.0f && y < 90.0f + 3 * 30.0f) {
        int row = (int)((y - 90.0f) / 30.0f);
        if (y < 90.0f + row * 30.0f + 26.0f) {
            sPendingTap = TAP_SAVE_ROW0 + row;
            return true;
        }
    }
    return false;
}

static void SelectTab(PlayState* play, int tab) {
    if (tab < 0 || tab >= TAB_COUNT || tab == sTab) {
        return;
    }
    if (tab == TAB_JOURNAL && !RedemakeJournal_IsEnabled()) {
        Sfx(NA_SE_SY_ERROR);
        return;
    }
    Sfx(tab > sTab ? NA_SE_SY_WIN_SCROLL_RIGHT : NA_SE_SY_WIN_SCROLL_LEFT);
    sTab = tab;
    ApplyTab(play);
}
/* Applies a queued tap; returns true when it consumed the frame. */
static bool ApplyPendingTap(PlayState* play) {
    int32_t tap = sPendingTap;
    sPendingTap = TAP_NONE;
    if (tap == TAP_NONE) {
        return false;
    }
    if (tap >= TAP_SIDE0 && tap < TAP_SIDE0 + SIDE_COUNT_BTN) {
        if (play->pauseCtx.state != 6 || sTab != 3) {
            return false;
        }
        sSideIndex = tap - TAP_SIDE0;
        if (sSideIndex == 0) {
            sApi->PauseRequestSavePrompt(play);
        } else if (RedemakeJournal_IsEnabled()) {
            sTab = TAB_JOURNAL;
            ApplyTab(play);
            Sfx(NA_SE_SY_DECIDE);
        } else {
            Sfx(NA_SE_SY_ERROR);
        }
        return true;
    }
    if (tap >= TAP_J_TAB0 && tap < TAP_ITEM0) {
        if (play->pauseCtx.state != 6 || sTab != TAB_JOURNAL) {
            return false;
        }
        if (tap == TAP_J_CLOSE) {
            sTab = 3;
            ApplyTab(play);
            Sfx(NA_SE_SY_CANCEL);
        } else {
            RedemakeJournal_Tap(tap - TAP_J_TAB0);
            Sfx(NA_SE_SY_CURSOR);
        }
        return true;
    }
    if (tap >= TAP_ITEM0) {
        if (play->pauseCtx.state != 6 || sTab != 2) {
            return false;
        }
        ItemTapSelect(play, tap - TAP_ITEM0);
        return true;
    }
    if (play->pauseCtx.state == 7) {
        if (tap >= TAP_SAVE_ROW0) {
            SOHSavePromptState prompt = { sizeof(SOHSavePromptState) };
            int row = tap - TAP_SAVE_ROW0;
            if (sApi->PauseGetSavePromptState(play, &prompt) && row < prompt.choiceCount) {
                sSaveIndex = row;
                return sApi->PauseSavePromptConfirm(play, row);
            }
        }
        return false; /* tab taps do nothing over the save panel */
    }
    if (tap >= TAP_SAVE_ROW0) {
        return false; /* save-row tap outside the prompt: drop */
    }
    if (!sTabSynced) {
        sTab = TabForPage(play->pauseCtx.pageIndex);
        sTabSynced = true;
        ApplyTab(play);
    }
    if (tap == TAP_PREV) {
        CycleTab(play, -1);
    } else if (tap == TAP_NEXT) {
        CycleTab(play, 1);
    } else {
        SelectTab(play, tap);
    }
    return true;
}

static void OnOpen(PlayState* play) {
    (void)play;
    sTabSynced = false;
    sSavePhaseSeen = -1;
    sPendingTap = TAP_NONE;
    sTapSessionActive = true;
    ResetMapView();
    MarkerLoad();
}
static void OnClose(PlayState* play) {
    (void)play;
    sTapSessionActive = false;
    sPendingTap = TAP_NONE;
    RedemakeJournal_SetOpen(false);
    ResetMapView();
    sApi->PauseSetHudOffset(0, 0);
}

static bool OnUpdate(PlayState* play, Input* input) {
    if (play->pauseCtx.state == 7) {
        /* Session is latched and the host suppressed the textbox for our
         * panel, so the panel must keep owning input even if toggles moved. */
        if (ApplyPendingTap(play)) {
            return true;
        }
        return SavePanelUpdate(play, input);
    }
    if (TabbedOn()) {
        if (ApplyPendingTap(play)) {
            return true;
        }
    } else {
        sPendingTap = TAP_NONE; /* toggled off mid-session: drop stale taps */
    }
    if (!TabbedOn()) {
        return false; /* master/tabbed toggled off mid-session: vanilla input */
    }
    if (!sTabSynced) {
        sTab = TabForPage(play->pauseCtx.pageIndex);
        sTabSynced = true;
        ApplyTab(play);
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_R)) {
        input->press.button &= ~BTN_R;
        CycleTab(play, 1);
        return true;
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_L)) {
        input->press.button &= ~BTN_L;
        CycleTab(play, -1);
        return true;
    }
    if (sTab == TAB_JOURNAL) {
        if (CHECK_BTN_ALL(input->press.button, BTN_B)) {
            input->press.button &= ~BTN_B;
            sTab = 3;
            ApplyTab(play);
            Sfx(NA_SE_SY_CANCEL);
            return true;
        }
        if (RedemakeJournal_HandleNav(play, input)) {
            input->press.button &= ~(BTN_DUP | BTN_DDOWN | BTN_DLEFT | BTN_DRIGHT);
            return true;
        }
        return false; /* B = save prompt, START = close, vanilla */
    }
    if (sTab == 2) {
        return ItemUpdate(play, input);
    }
    if (sTab == 3 && MapOn()) {
        if (MapSideUpdate(play, input)) {
            return true;
        }
        return MapUpdate(play, input);
    }
    return false;
}

static void OnDraw(PlayState* play) {
    if (play->pauseCtx.state == 7) {
        DrawBackdrop(play);
        DrawSavePanel(play);
        DrawFooterHints(play, Text("Yes", "Ya"), Text("No", "Tidak"));
        return;
    }
    DrawBackdrop(play);
    if (!sTabSynced) {
        /* Opening animation: pageIndex is not final yet; show the tab bar
         * over the vanilla page the host is opening to. */
        sApi->PauseDrawVanillaPage(play, play->pauseCtx.pageIndex);
        DrawTabBar(play);
        DrawTabFooter(play);
        return;
    }
    if (sTab == 2 && play->pauseCtx.state >= 6) {
        DrawItemsPage(play);
    } else if ((sTab == 3 || sTab == TAB_JOURNAL) && MapOn()) {
        /* Screen offset -> map vertex translate: the page matrix scales
         * vertex units by 0.78 * zoom on screen. */
        float scale = sZoom * 0.92f;
        float transX = (sPanX + MapShiftX()) / (0.78f * scale);
        float transY = -sPanY / (0.78f * scale);
        sApi->PauseDrawVanillaMapPage(play, scale, transX, transY, DrawMapPins, NULL);
        DrawMapChrome(play);
        if (sListOpen) {
            DrawMapOverlay(play);
        }
    } else {
        sApi->PauseDrawVanillaPage(play, kTabPages[sTab]);
        sApi->PauseDrawInfoPanel(play);
    }
    DrawTabBar(play);
    DrawTabFooter(play);
    if (sTab == TAB_JOURNAL && play->pauseCtx.state == 6) {
        RedemakeJournal_SetOpen(true);
        RedemakeJournal_DrawPanel(play);
    }
}

/* Lora text for the Journal panel in hud_journal.c. */
void RedemakePause_Text(PlayState* play, const char* str, int x, int y, int sc, uint32_t rgba) {
    FontDrawQ(play, str, x * 4, y, sc,
              (Rgba){ (uint8_t)(rgba >> 24), (uint8_t)(rgba >> 16), (uint8_t)(rgba >> 8), (uint8_t)rgba });
}
void RedemakePause_Wrapped(PlayState* play, const char* str, int x, int y, int width, int sc, uint32_t rgba) {
    Rgba c = { (uint8_t)(rgba >> 24), (uint8_t)(rgba >> 16), (uint8_t)(rgba >> 8), (uint8_t)rgba };
    const char* p = str;
    char line[128];
    for (int n = 0; n < 9 && *p != '\0'; n++) {
        const char* end = p;
        const char* fit = NULL;
        while (*end != '\0') {
            const char* next = end;
            while (*next == ' ') next++;
            while (*next != '\0' && *next != ' ') next++;
            if (FontWidthQ(p, (int32_t)(next - p), sc) > width * 4 && fit != NULL) break;
            fit = next;
            end = next;
        }
        size_t len = (size_t)((fit != NULL ? fit : end) - p);
        if (len >= sizeof(line)) len = sizeof(line) - 1;
        memcpy(line, p, len);
        line[len] = '\0';
        FontDrawQ(play, line, x * 4, y + n * 10, sc, c);
        p = fit != NULL ? fit : end;
        while (*p == ' ') p++;
    }
}

/* B-button save prompt behaviour (933): B = No / Continue, even when the
 * tabbed pause is off and the Better Save textbox is showing. */
static void OnSavePromptInput(PlayState* play, int32_t phase, Input* input, int32_t* choiceIndex) {
    (void)play;
    if (!MasterOn()) {
        return;
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_B)) {
        *choiceIndex = phase == 0 ? 1 : 0;
    }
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

void RedemakePauseMap_Init(const SOHModApi* api) {
    sApi = api;
    if (sApi == NULL || !SOH_MOD_API_HAS(sApi, RegisterMenuWidget)) {
        return;
    }
    ReDemakeMenu_Place(RM_PAUSE, 0);
    AddGroup("Pause Menu & Map");
    AddCheckbox("Tabbed Pause Menu", CVAR_TABBED,
                "Replaces the pause menu with the ReDemake tabbed layout: Collection, Equipment, Items, Map and "
                "Journal tabs (L/R or tap a tab to switch), remake-style save panel. Off by default; takes effect "
                "the next time you pause.",
                0);
    AddCheckbox("Map Remake", CVAR_MAP,
                "Remake world/dungeon map in the tabbed pause: zoom, pan, area/floor list, destination marker and "
                "collectible counts.",
                1);
    AddCheckbox("Better Save Menu", CVAR_BETTER_SAVE,
                "Host save menu: save, then Continue / Restart / Return to Spawn. The tabbed pause save panel "
                "uses it.",
                0);
    if (SOH_MOD_API_HAS(sApi, RegisterHookByName)) {
        SOH_REGISTER_HOOK(sApi, OnSavePromptInput, OnSavePromptInput);
    }
    if (SOH_MOD_API_HAS(sApi, RegisterPauseReplacement)) {
        SOHModPauseReplacement replacement = { sizeof(SOHModPauseReplacement) };
        replacement.key = "redemake.tabbed";
        replacement.label = "ReDemake Tabbed Pause";
        replacement.enabledCvar = CVAR_TABBED;
        replacement.priority = 100;
        replacement.onOpen = OnOpen;
        replacement.onClose = OnClose;
        replacement.onUpdate = OnUpdate;
        replacement.onDraw = OnDraw;
        replacement.flags = SOH_PAUSE_REPLACEMENT_OWNS_SAVE_PANEL;
        replacement.alsoEnabledCvar = CVAR_MASTER;
        /* Off by default, like TabbedPauseMenu in Shipwright-Android. */
        replacement.enabledDefault = 0;
        replacement.alsoEnabledDefault = 1;
        if (sApi->RegisterPauseReplacement(&replacement) && SOH_MOD_API_HAS(sApi, Log)) {
            sApi->Log("[ReDemake] tabbed pause + Map Remake registered");
        }
    } else if (SOH_MOD_API_HAS(sApi, Log)) {
        sApi->Log("[ReDemake] host has no pause replacement service; tabbed pause inactive");
    }
    if (SOH_MOD_API_HAS(sApi, RegisterOverlay)) {
        SOHModOverlay overlay = { sizeof(SOHModOverlay) };
        overlay.key = "redemake.pause-tabs";
        overlay.priority = 30; /* above the mic pill (10); pause taps win */
        overlay.flags = 0;
        overlay.draw = OverlayDraw_Pause; /* records view aspect only */
        overlay.onPointer = OverlayPointer_Pause;
        overlay.onBack = NULL;
        overlay.onConfirm = NULL;
        sApi->RegisterOverlay(&overlay);
    } else if (SOH_MOD_API_HAS(sApi, Log)) {
        sApi->Log("[ReDemake] host has no overlay pointer service; pause tap zones inactive");
    }
}
