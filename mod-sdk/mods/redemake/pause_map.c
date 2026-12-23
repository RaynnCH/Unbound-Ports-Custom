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
 * Known gaps vs 933 (host debt, see docs/PAUSE.md): no touch tap zones or
 * pointer (needs the generic overlay/pointer primitive), tab bar is GBI
 * rects + 3x5 font instead of the Lora atlas, minimap style/location-name
 * suppression needs minimap/title-card hooks, dungeon floor list selection
 * relies on the vanilla dungeon-map sync.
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

#define CVAR_MASTER "gMods.ReDemake.Enabled"
#define CVAR_TABBED "gMods.ReDemake.TabbedPause"   /* 933 TabbedPauseMenu, default 0 */
#define CVAR_MAP "gMods.ReDemake.MapRemake"        /* 933 MapRemakeMode, default 1 */
#define CVAR_JOURNAL_LANG "gMods.ReDemake.JournalLanguage"
#define CVAR_BETTER_SAVE "gEnhancements.BetterSaveMenu" /* host toggle, not a copy */

static const SOHModApi* sApi;

bool RedemakeJournal_IsEnabled(void);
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
static bool Indonesian(void) {
    int32_t mode = CVarGetInteger(CVAR_JOURNAL_LANG, 2);
    if (mode == 2) {
        return CVarGetInteger("gSettings.Languages", 0) == 5;
    }
    return mode == 1;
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
        case '!': return 0b010010010000010;
        case '?': return 0b110001010000010;
        case '\'': return 0b010010000000000;
        case '-': return 0b000000111000000;
        case '/': return 0b001001010100100;
        case ':': return 0b000010000010000;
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
static void DrawTextCentered(PlayState* play, const char* text, int16_t cx, int16_t y, int16_t scale, Rgba c) {
    DrawText(play, text, (int16_t)(cx - TextWidth(text, scale) / 2), y, scale, c);
}

/* 933 tab bar colours (Bluetufie original, dark variant). */
static const Rgba kBar = { 30, 22, 16, 255 };
static const Rgba kBarLine = { 150, 124, 64, 255 };
static const Rgba kTabActive = { 92, 68, 40, 255 };
static const Rgba kTabUnderline = { 236, 200, 116, 255 };
static const Rgba kChip = { 74, 56, 34, 255 };
static const Rgba kInk = { 245, 240, 225, 255 };
static const Rgba kInkDim = { 190, 180, 155, 255 };
static const Rgba kAccent = { 255, 225, 150, 255 };
static const Rgba kPanel = { 12, 14, 20, 220 };
static const Rgba kPanelEdge = { 201, 162, 75, 255 };

/* ------------------------------------------------------------------ */
/* Tabs: Collection / Equipment / Items / Map / Journal                */
/* (933 order; Journal replaces Options, redemake-feature archive)     */
/* ------------------------------------------------------------------ */
#define TAB_COUNT 5
#define TAB_JOURNAL 4
static const int32_t kTabPages[TAB_COUNT] = { SOH_PAUSE_PAGE_COLLECTION, SOH_PAUSE_PAGE_EQUIPMENT,
                                              SOH_PAUSE_PAGE_ITEMS, SOH_PAUSE_PAGE_MAP, -1 };
static const char* const kTabLabelsEn[TAB_COUNT] = { "Collection", "Equipment", "Items", "Map", "Journal" };
static const char* const kTabLabelsId[TAB_COUNT] = { "Koleksi", "Perlengkapan", "Item", "Peta", "Jurnal" };

static int sTab = 2; /* Items, the vanilla opening page */
static bool sTabSynced = false;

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
        sApi->PauseSetHudOffset(8, SOH_PAUSE_HUD_HIDE_C_BUTTONS);
        return;
    }
    RedemakeJournal_SetOpen(false);
    sApi->PauseSetPage(play, kTabPages[sTab]);
    /* 933: HUD below the tab bar; C buttons hidden on Collection, whole
     * button cluster hidden on Map (hide mask covers C buttons + rupees). */
    uint32_t hide = 0;
    if (sTab == 0 || sTab == 3) {
        hide |= SOH_PAUSE_HUD_HIDE_C_BUTTONS;
    }
    if (sTab == 3) {
        hide |= SOH_PAUSE_HUD_HIDE_RUPEES;
    }
    sApi->PauseSetHudOffset(8, hide);
}

static void CycleTab(PlayState* play, int dir) {
    int next = sTab;
    for (int i = 0; i < TAB_COUNT; i++) {
        next = (next + dir + TAB_COUNT) % TAB_COUNT;
        if (next != TAB_JOURNAL || RedemakeJournal_IsEnabled()) {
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
    snprintf(hint, sizeof(hint), "%s", Text("C-UP/DN ZOOM  C-LEFT LIST  C-RIGHT LINK  A MARKER",
                                            "C-ATAS/BAWAH ZOOM  C-KIRI DAFTAR  C-KANAN LINK  A PENANDA"));
    DrawTextCentered(play, hint, 160, 218, 1, kInkDim);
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
    DrawTextCentered(play, title, 160, 62, 2, (Rgba){ 255, 244, 214, 255 });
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
        DrawTextCentered(play, label, 160, (int16_t)(y0 + 9), 2,
                         focused ? (Rgba){ 48, 32, 16, 255 } : (Rgba){ 236, 226, 196, 255 });
    }
}

/* ------------------------------------------------------------------ */
/* Replacement callbacks                                               */
/* ------------------------------------------------------------------ */
static void DrawTabBar(PlayState* play) {
    SetupSolid(play);
    Rect(play, 0, 0, 320, 22, kBar);
    Rect(play, 0, 22, 320, 23, kBarLine);
    /* Five tabs across 320 units (933: four 56-wide tabs from x=48 + L/R
     * chips; the Journal tab takes the fifth slot). */
    const int16_t tabW = 52;
    const int16_t firstX = 30;
    Rect(play, 8, 5, 24, 17, kChip);
    DrawTextCentered(play, "L", 16, 8, 1, kInk);
    for (int i = 0; i < TAB_COUNT; i++) {
        int16_t x = (int16_t)(firstX + i * tabW);
        bool active = i == sTab;
        bool dim = i == TAB_JOURNAL && !RedemakeJournal_IsEnabled();
        if (active) {
            Rect(play, x, 0, (int16_t)(x + tabW), 22, kTabActive);
            Rect(play, x, 20, (int16_t)(x + tabW), 22, kTabUnderline);
        }
        const char* label = Indonesian() ? kTabLabelsId[i] : kTabLabelsEn[i];
        DrawTextCentered(play, label, (int16_t)(x + tabW / 2), 8, 1, dim ? kInkDim : (active ? kAccent : kInk));
    }
    Rect(play, 296, 5, 312, 17, kChip);
    DrawTextCentered(play, "R", 304, 8, 1, kInk);
}

static void OnOpen(PlayState* play) {
    (void)play;
    sTabSynced = false;
    sSavePhaseSeen = -1;
    ResetMapView();
    MarkerLoad();
}
static void OnClose(PlayState* play) {
    (void)play;
    RedemakeJournal_SetOpen(false);
    ResetMapView();
    sApi->PauseSetHudOffset(0, 0);
}

static bool OnUpdate(PlayState* play, Input* input) {
    if (play->pauseCtx.state == 7) {
        /* Session is latched and the host suppressed the textbox for our
         * panel, so the panel must keep owning input even if toggles moved. */
        return SavePanelUpdate(play, input);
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
        if (RedemakeJournal_HandleNav(play, input)) {
            input->press.button &= ~(BTN_DUP | BTN_DDOWN | BTN_DLEFT | BTN_DRIGHT);
            return true;
        }
        return false; /* B = save prompt, START = close, vanilla */
    }
    if (sTab == 3 && MapOn()) {
        return MapUpdate(play, input);
    }
    return false;
}

static void OnDraw(PlayState* play) {
    if (play->pauseCtx.state == 7) {
        DrawSavePanel(play);
        return;
    }
    if (!sTabSynced) {
        /* Opening animation: pageIndex is not final yet; show the tab bar
         * over the vanilla page the host is opening to. */
        sApi->PauseDrawVanillaPage(play, play->pauseCtx.pageIndex);
        DrawTabBar(play);
        return;
    }
    if (sTab == TAB_JOURNAL) {
        SetupSolid(play);
        Rect(play, 0, 23, 320, 240, (Rgba){ 10, 8, 6, 160 });
        if (play->pauseCtx.state == 6) {
            RedemakeJournal_SetOpen(true);
            RedemakeJournal_DrawPanel(play);
        }
        DrawTabBar(play);
        return;
    }
    if (sTab == 3 && MapOn()) {
        /* Screen pan -> map vertex translate: pan is in screen units, the
         * page matrix scales vertex units by 0.78 * zoom on screen. */
        float transX = sPanX / (0.78f * sZoom);
        float transY = -sPanY / (0.78f * sZoom);
        sApi->PauseDrawVanillaMapPage(play, sZoom, transX, transY, DrawMapPins, NULL);
        DrawMapOverlay(play);
    } else {
        sApi->PauseDrawVanillaPage(play, kTabPages[sTab]);
        sApi->PauseDrawInfoPanel(play);
    }
    DrawTabBar(play);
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

void RedemakePauseMap_Init(const SOHModApi* api) {
    sApi = api;
    if (sApi == NULL || !SOH_MOD_API_HAS(sApi, RegisterMenuWidget)) {
        return;
    }
    AddCheckbox("Tabbed Pause Menu", CVAR_TABBED,
                "Replaces the pause menu with the ReDemake tabbed layout: Collection, Equipment, Items, Map and "
                "Journal tabs (L/R to switch), remake-style save panel. Takes effect the next time you pause.",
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
        if (sApi->RegisterPauseReplacement(&replacement) && SOH_MOD_API_HAS(sApi, Log)) {
            sApi->Log("[ReDemake] tabbed pause + Map Remake registered");
        }
    } else if (SOH_MOD_API_HAS(sApi, Log)) {
        sApi->Log("[ReDemake] host has no pause replacement service; tabbed pause inactive");
    }
}
