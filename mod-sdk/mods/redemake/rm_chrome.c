// ReDemake pause chrome: background, tab bar and rupee counter, extracted from
// Shipwright-Android (build/gameplay-overhaul-933). Only drawing code lives here;
// the page contents and all page input are the host's own.
#include "rm_compat.h"
#include "soh/Enhancements/controls/ControllerHud.h"
#include "z_kaleido_scope.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "textures/item_name_static/item_name_static.h"
#include "textures/icon_item_static/icon_item_static.h"
#include "textures/icon_item_24_static/icon_item_24_static.h"
#include "textures/icon_item_nes_static/icon_item_nes_static.h"
#include "textures/icon_item_ger_static/icon_item_ger_static.h"
#include "textures/icon_item_fra_static/icon_item_fra_static.h"
#include "textures/icon_item_jpn_static/icon_item_jpn_static.h"
#include "textures/icon_item_gameover_static/icon_item_gameover_static.h"
#include "textures/map_name_static/map_name_static.h"
#include "textures/map_48x85_static/map_48x85_static.h"
#include "textures/parameter_static/parameter_static.h"
#include "z_kaleido_tabfont.h"
#include <math.h>
#include "vt.h"
#include <libultraship/bridge/resourcebridge.h>
#include "soh/frame_interpolation.h"
#include "soh/Enhancements/cosmetics/cosmeticsTypes.h"
#include "soh/Enhancements/game-interactor/GameInteractor_Hooks.h"
#include "soh/OTRGlobals.h"
#include "soh/ResourceManagerHelpers.h"
#include "soh/SaveManager.h"
#include "soh/Enhancements/kaleido.h"
#include "soh/Enhancements/controls/TouchHud.h"
#include "soh/framebuffer_effects.h"
#include <soh_assets.h>
#include <libultraship/bridge/consolevariablebridge.h>
const char* RemakeHud_BindingLabel(int mask, const char* fallback);
void QuestLog_OpenFromPause(void);
// Indonesian is a settings language (Languages == 4), not a save language:
// gSaveContext.language only ever holds ENG/GER/FRA/JPN, so comparing it
// against LANGUAGE_INDONESIAN_SETTING was always false.
static bool KaleidoScope_Indonesian(void) {
    return CVarGetInteger(CVAR_SETTING("Languages"), LANGUAGE_ENG) == LANGUAGE_INDONESIAN_SETTING;
}

// Pause chrome follows the HUD glyph theme (Black dark / White parchment,
// thin gold border), the same language as TabbedRemake and the diamond prompt.
static bool KaleidoScope_PauseWhite(void) {
    return CVarGetInteger(CVAR_ENHANCEMENT("HudRemakeGlyphTheme"), 0) == 1;
}
static u8 KaleidoScope_PauseInkR(void) { return KaleidoScope_PauseWhite() ? 38 : 255; }
static u8 KaleidoScope_PauseInkG(void) { return KaleidoScope_PauseWhite() ? 40 : 244; }
static u8 KaleidoScope_PauseInkB(void) { return KaleidoScope_PauseWhite() ? 32 : 214; }
static u8 KaleidoScope_PauseDimR(void) { return KaleidoScope_PauseWhite() ? 96 : 190; }
static u8 KaleidoScope_PauseDimG(void) { return KaleidoScope_PauseWhite() ? 92 : 176; }
static u8 KaleidoScope_PauseDimB(void) { return KaleidoScope_PauseWhite() ? 74 : 146; }
#define TAB_OPEN_HOLD_FRAMES 6

static bool KaleidoScope_TexturePointerUsable(const void* texture) {
    uintptr_t address = (uintptr_t)texture;

    return (address >= 0x10000) && ((address & 1) == 0);
}
#define ITEM_PAGE_SHIFT_X 64.0f
#define ITEM_PAGE_SHIFT_INFO_X 84
#define ITEM_PAGE_SCALE 0.78f
#define ITEM_DETAIL_X 236
#define EQUIP_HIDE_PAGE_ARROWS 1
#define MAP_PAGE_SHIFT_X (64.0f)
#define TAB_TEX_H 40
#define TAB_BAR_H 22
#define TAB_WIDTH 56 // four tabs: Collection, Equipment, Items, Map
#define TAB_FIRST_X 48

typedef struct {
    const char* en;
    const char* id;
    u16 page;
} TabBarLabel;

void KaleidoScope_FontDrawCentered(PlayState* play, const char* str, s32 cxq, s32 y, s32 sc, u8 r, u8 g, u8 b, u8 a);
s32 KaleidoScope_FontWidthQ(const char* str, s32 len, s32 sc);
#define TAB_BAR_COUNT 4

// Tab order, geometry and colors as the Bluetufie original (TAB_WIDTH 56,
// TAB_FIRST_X 48, L box at 26..40, R box after the last tab); the labels
// themselves are font text so they follow the Languages setting.
static TabBarLabel sTabBarLabels[TAB_BAR_COUNT] = {
    { "Collection", "Koleksi", PAUSE_QUEST },
    { "Equipment", "Perlengkapan", PAUSE_EQUIP },
    { "Items", "Item", PAUSE_ITEM },
    { "Map", "Peta", PAUSE_MAP },
};

static bool KaleidoScope_TabIsActive(s32 index, PauseContext* pauseCtx) {
    return index >= 0 && index < TAB_BAR_COUNT && sTabBarLabels[index].page == pauseCtx->pageIndex;
}

void KaleidoScope_TabBarFill(PlayState* play, s32 left, s32 top, s32 right, s32 bottom, u8 r, u8 g, u8 b,
                                    u8 a) {
    OPEN_DISPS(play->state.gfxCtx);

    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, r, g, b, a);
    gDPFillWideRectangle(POLY_OPA_DISP++, left, top, right, bottom);

    CLOSE_DISPS(play->state.gfxCtx);
}

static void KaleidoScope_DrawTabBar(PlayState* play) {
    PauseContext* pauseCtx = &play->pauseCtx;
    u8 alpha = (pauseCtx->alpha > 255) ? 255 : (u8)pauseCtx->alpha;
    s32 leftEdge = OTRGetRectDimensionFromLeftEdge(0);
    s32 rightEdge = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);
    s32 i;

    OPEN_DISPS(play->state.gfxCtx);

    // Graphics state for filled rectangles (the same as the opaque background)
    Gfx_SetupDL_39Opa(play->state.gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCycleType(POLY_OPA_DISP++, G_CYC_1CYCLE);
    gDPSetRenderMode(POLY_OPA_DISP++, G_RM_CLD_SURF, G_RM_CLD_SURF2);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);

    // Warna persis Bluetufie: bar cokelat gelap flat (30,22,16), garis emas
    // (120,92,52) di dasarnya, tab aktif blok (92,68,40) + underline emas
    // terang (236,200,116), kotak L/R (74,56,34). Tanpa scallop/hearts
    // tambahan versi fix8.
    KaleidoScope_TabBarFill(play, leftEdge, 0, rightEdge, TAB_BAR_H, KaleidoScope_PauseWhite() ? 246 : 30,
                            KaleidoScope_PauseWhite() ? 240 : 22, KaleidoScope_PauseWhite() ? 224 : 16, alpha);
    KaleidoScope_TabBarFill(play, leftEdge, TAB_BAR_H, rightEdge, TAB_BAR_H + 1, 150, 124, 64, alpha);
    for (i = 0; i < TAB_BAR_COUNT; i++) {
        if (KaleidoScope_TabIsActive(i, pauseCtx)) {
            s32 x = TAB_FIRST_X + i * TAB_WIDTH;

            KaleidoScope_TabBarFill(play, x, 0, x + TAB_WIDTH, TAB_BAR_H, KaleidoScope_PauseWhite() ? 232 : 92,
                                    KaleidoScope_PauseWhite() ? 214 : 68, KaleidoScope_PauseWhite() ? 178 : 40, alpha);
            KaleidoScope_TabBarFill(play, x, TAB_BAR_H - 2, x + TAB_WIDTH, TAB_BAR_H, 236, 200, 116, alpha);
        }
    }
    KaleidoScope_TabBarFill(play, 26, 5, 40, 17, 74, 56, 34, alpha);
    KaleidoScope_TabBarFill(play, TAB_FIRST_X + TAB_BAR_COUNT * TAB_WIDTH + 8, 5,
                            TAB_FIRST_X + TAB_BAR_COUNT * TAB_WIDTH + 22, 17, 74, 56, 34, alpha);
    gDPPipeSync(POLY_OPA_DISP++);

    // Graphics state for the L/R IA8 glyphs colored by the primary color
    gDPSetCombineLERP(POLY_OPA_DISP++, TEXEL0, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0,
                      TEXEL0, 0, PRIMITIVE, 0);
    gDPSetTextureFilter(POLY_OPA_DISP++, G_TF_BILERP);

    for (i = 0; i < TAB_BAR_COUNT; i++) {
        bool active = KaleidoScope_TabIsActive(i, pauseCtx);
        const char* label = KaleidoScope_Indonesian() ? sTabBarLabels[i].id : sTabBarLabels[i].en;
        s32 sc = 84;

        while (sc > 48 && KaleidoScope_FontWidthQ(label, -1, sc) > (TAB_WIDTH - 4) * 4) {
            sc -= 6;
        }
        KaleidoScope_FontDrawCentered(play, label, (TAB_FIRST_X + i * TAB_WIDTH + TAB_WIDTH / 2) * 4, 6, sc,
                                      active ? KaleidoScope_PauseInkR() : KaleidoScope_PauseDimR(),
                                      active ? KaleidoScope_PauseInkG() : KaleidoScope_PauseDimG(),
                                      active ? KaleidoScope_PauseInkB() : KaleidoScope_PauseDimB(), alpha);
    }

    // Tab-switch chips follow the L/R binding (Auto on), static preset
    // with Auto off, "?" when unbound; no baked L/R texture any more.
    {
        char labelL[16], labelR[16];
        s32 scL = 72, scR = 72;
        snprintf(labelL, sizeof(labelL), "%s", RemakeHud_BindingLabel(BTN_L, "L"));
        snprintf(labelR, sizeof(labelR), "%s", RemakeHud_BindingLabel(BTN_R, "R"));
        while (scL > 45 && KaleidoScope_FontWidthQ(labelL, -1, scL) > 12 * 4) {
            scL -= 6;
        }
        while (scR > 45 && KaleidoScope_FontWidthQ(labelR, -1, scR) > 12 * 4) {
            scR -= 6;
        }
        KaleidoScope_FontDrawCentered(play, labelL, 33 * 4, 8, scL, KaleidoScope_PauseInkR(), KaleidoScope_PauseInkG(),
                                      KaleidoScope_PauseInkB(), alpha);
        KaleidoScope_FontDrawCentered(play, labelR, (TAB_FIRST_X + TAB_BAR_COUNT * TAB_WIDTH + 15) * 4, 8, scR,
                                      KaleidoScope_PauseInkR(), KaleidoScope_PauseInkG(), KaleidoScope_PauseInkB(),
                                      alpha);
    }

    CLOSE_DISPS(play->state.gfxCtx);
}

// ---------------------------------------------------------------------------------------------------------------
// Item detail panel (item page of the tabbed menu): large icon, name and quantity.
// The numbers use a 5x7 pixel font drawn with rectangles (no textures); final art comes later.
// ---------------------------------------------------------------------------------------------------------------
static const u8 sPixelGlyphs[12][7] = {
    { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E }, // 0
    { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E }, // 1
    { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F }, // 2
    { 0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E }, // 3
    { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 }, // 4
    { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E }, // 5
    { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E }, // 6
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 }, // 7
    { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E }, // 8
    { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C }, // 9
    { 0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10 }, // /
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C }, // .
};

void KaleidoScope_SetupFillState(PlayState* play) {
    OPEN_DISPS(play->state.gfxCtx);

    Gfx_SetupDL_39Opa(play->state.gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCycleType(POLY_OPA_DISP++, G_CYC_1CYCLE);
    gDPSetRenderMode(POLY_OPA_DISP++, G_RM_CLD_SURF, G_RM_CLD_SURF2);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);

    CLOSE_DISPS(play->state.gfxCtx);
}

// Draws text with digits and '/' ; returns the width in screen units
static s32 KaleidoScope_PixelTextWidth(const char* str, s32 scale) {
    s32 n = 0;
    while (str[n] != '\0') {
        n++;
    }
    return n * 6 * scale; // includes the 1-unit shadow
}

static void KaleidoScope_DrawPixelText(PlayState* play, const char* str, s32 x, s32 y, s32 scale, u8 r, u8 g, u8 b,
                                       u8 a) {
    s32 i;
    s32 row;
    s32 col;

    OPEN_DISPS(play->state.gfxCtx);

    for (i = 0; str[i] != '\0'; i++) {
        s32 glyph;
        if (str[i] >= '0' && str[i] <= '9') {
            glyph = str[i] - '0';
        } else if (str[i] == '/') {
            glyph = 10;
        } else if (str[i] == '.') {
            glyph = 11;
        } else {
            continue;
        }
        for (row = 0; row < 7; row++) {
            for (col = 0; col < 5; col++) {
                if (sPixelGlyphs[glyph][row] & (0x10 >> col)) {
                    s32 px = x + (i * 6 + col) * scale;
                    s32 py = y + row * scale;
                    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 0, 0, 0, a);
                    gDPFillWideRectangle(POLY_OPA_DISP++, px + 1, py + 1, px + scale + 1, py + scale + 1);
                    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, r, g, b, a);
                    gDPFillWideRectangle(POLY_OPA_DISP++, px, py, px + scale, py + scale);
                }
            }
        }
    }
    gDPPipeSync(POLY_OPA_DISP++);

    CLOSE_DISPS(play->state.gfxCtx);
}

// ---------------------------------------------------------------------------------------------------------------
// Tabbed menu text: uses the atlas of the Lora font from z_kaleido_tabfont.h (generated by gen_font.py).
// Horizontal text positions are in quarters of a screen unit (xq); "sc" is the scale in percent
// (100 = 4 texels per unit, i.e. ~9 units of font height).
// ---------------------------------------------------------------------------------------------------------------
static u8 sTabFontTex[TABFONT_TEXEL_COUNT] __attribute__((aligned(16)));
static bool sTabFontReady = false;

static void KaleidoScope_FontInit(void) {
    s32 i;

    if (sTabFontReady) {
        return;
    }
    // The atlas stores 4 bits of alpha per texel; IA8 uses max intensity (F) and this alpha
    for (i = 0; i < TABFONT_TEXEL_COUNT / 2; i++) {
        sTabFontTex[i * 2] = 0xF0 | (sTabFontPacked[i] >> 4);
        sTabFontTex[i * 2 + 1] = 0xF0 | (sTabFontPacked[i] & 0x0F);
    }
    sTabFontReady = true;
}

static const TabFontGlyph* KaleidoScope_FontFindGlyph(u32 cp) {
    s32 lo = 0;
    s32 hi = TABFONT_GLYPH_COUNT - 1;

    while (lo <= hi) {
        s32 mid = (lo + hi) / 2;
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

// Reads the next UTF-8 character (only 1 and 2 bytes, enough for accented Latin)
static u32 KaleidoScope_FontNextCp(const char** p, const char* end) {
    const u8* s;
    u32 c;

    if ((p == NULL) || (*p == NULL) || (*p >= end)) {
        return '?';
    }
    s = (const u8*)*p;
    c = s[0];

    if (c < 0x80) {
        *p += 1;
        return c;
    }
    if (((c & 0xE0) == 0xC0) && ((*p + 1) < end) && ((s[1] & 0xC0) == 0x80)) {
        *p += 2;
        return ((c & 0x1F) << 6) | (s[1] & 0x3F);
    }
    *p += 1;
    return '?';
}

// Width in quarters of a screen unit (len < 0 = to the end of the string)
s32 KaleidoScope_FontWidthQ(const char* str, s32 len, s32 sc) {
    const char* p;
    const char* end;
    s32 w = 0;

    if ((str == NULL) || (len == 0) || (sc <= 0)) {
        return 0;
    }
    p = str;
    end = str + ((len < 0) ? (s32)strlen(str) : len);

    while (p < end) {
        u32 cp = KaleidoScope_FontNextCp(&p, end);
        const TabFontGlyph* g = KaleidoScope_FontFindGlyph(cp);
        if (g == NULL) {
            g = KaleidoScope_FontFindGlyph('?');
        }
        if (g != NULL) {
            w += (g->adv * sc + 50) / 100;
        }
    }
    return w;
}

// Draws text with the left edge at xq and the top at y (screen units)
void KaleidoScope_FontDraw(PlayState* play, const char* str, s32 len, s32 xq, s32 y, s32 sc, u8 r, u8 g, u8 b,
                                  u8 a) {
    const char* p;
    const char* end;

    if ((str == NULL) || (len == 0) || (sc <= 0)) {
        return;
    }
    p = str;
    end = str + ((len < 0) ? (s32)strlen(str) : len);

    OPEN_DISPS(play->state.gfxCtx);

    KaleidoScope_FontInit();

    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineLERP(POLY_OPA_DISP++, TEXEL0, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0,
                      TEXEL0, 0, PRIMITIVE, 0);
    gDPSetTextureFilter(POLY_OPA_DISP++, G_TF_BILERP);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, r, g, b, a);

    while (p < end) {
        u32 cp = KaleidoScope_FontNextCp(&p, end);
        const TabFontGlyph* gl = KaleidoScope_FontFindGlyph(cp);

        if (gl == NULL) {
            gl = KaleidoScope_FontFindGlyph('?');
        }
        if (gl == NULL) {
            continue;
        }
        if ((cp != ' ') && (gl->cw > 0) && (gl->off + (u32)gl->cw * TABFONT_GH <= TABFONT_TEXEL_COUNT) &&
            KaleidoScope_TexturePointerUsable(&sTabFontTex[gl->off])) {
            s32 ulx = xq - (TABFONT_PAD * sc) / 100;
            s32 uly = y * 4;
            s32 lrx = ulx + (gl->cw * sc) / 100;
            s32 lry = uly + (TABFONT_GH * sc) / 100;

            gDPLoadTextureBlock(POLY_OPA_DISP++, &sTabFontTex[gl->off], G_IM_FMT_IA, G_IM_SIZ_8b, gl->cw, TABFONT_GH, 0,
                                G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK,
                                G_TX_NOLOD, G_TX_NOLOD);
            gSPWideTextureRectangle(POLY_OPA_DISP++, ulx, uly, lrx, lry, G_TX_RENDERTILE, 0, 0, (4 << 10) * 100 / sc,
                                    (4 << 10) * 100 / sc);
        }
        xq += (gl->adv * sc + 50) / 100;
    }
    // Restore the fill combiner: without this every colour fill drawn after
    // text (TabbedRemake hearts, rings, panels) is modulated by the last glyph.
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPPipeSync(POLY_OPA_DISP++);

    CLOSE_DISPS(play->state.gfxCtx);
}

void KaleidoScope_FontDrawCentered(PlayState* play, const char* str, s32 cxq, s32 y, s32 sc, u8 r, u8 g, u8 b,
                                          u8 a) {
    s32 w = KaleidoScope_FontWidthQ(str, -1, sc);

    KaleidoScope_FontDraw(play, str, -1, cxq - w / 2, y, sc, r, g, b, a);
}
#define DETAIL_NAME_SC 125
#define DETAIL_MAX_SC 85
#define DETAIL_DESC_SC 94
#define DETAIL_DESC_LINE_H 11
#define EQUIP_PAGE_TO_SCREEN 1.03f
#define EQUIP_NAME_SC 118
#define EQUIP_DESC_SC 90
#define EQUIP_DESC_LINE_H 10
#define TAB_RUPEE_MIN_ROOM 79
#define TAB_RUPEE_MARGIN_R 18
#define TAB_RUPEE_GAP 4
#define TAB_RUPEE_ICON_W 12
#define TAB_RUPEE_ICON_H 12

// ---------------------------------------------------------------------------------------------------------------
// Rupees at the top right of the tab bar, as in the remake: icon, large quantity and smaller "/max".
// Keep TAB_RUPEE_MIN_ROOM equal to TABBED_PAUSE_RUPEE_MIN_ROOM in z_parameter.c (there the original counter is
// hidden only when this one has room to appear).
// ---------------------------------------------------------------------------------------------------------------

// Formats with a thousands separator (1.000), as the remake does in Portuguese
static void KaleidoScope_FormatThousands(char* out, size_t size, s32 value) {
    if (value >= 1000) {
        snprintf(out, size, "%d.%03d", (int)(value / 1000), (int)(value % 1000));
    } else {
        snprintf(out, size, "%d", (int)value);
    }
}

static void KaleidoScope_DrawTabBarRupees(PlayState* play) {
    static const u8 sWalletColors[4][3] = {
        { 200, 255, 100 }, // carteira inicial (verde)
        { 130, 130, 255 }, // carteira do adulto (azul)
        { 255, 100, 100 }, // carteira do gigante (vermelha)
        { 255, 90, 255 },  // carteira do magnata (roxa)
    };
    PauseContext* pauseCtx = &play->pauseCtx;
    u8 alpha = (pauseCtx->alpha > 255) ? 255 : (u8)pauseCtx->alpha;
    s32 rightEdge = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);
    s32 tabsEnd = TAB_FIRST_X + TAB_BAR_COUNT * TAB_WIDTH + 22;
    s32 rupees = (gSaveContext.rupees < 0) ? 0 : gSaveContext.rupees;
    s32 capacity = CUR_CAPACITY(UPG_WALLET);
    s32 wallet = CUR_UPG_VALUE(UPG_WALLET);
    char num[12];
    char maxStr[14];
    s32 numW;
    s32 maxW;
    s32 endX = rightEdge - TAB_RUPEE_MARGIN_R;
    s32 numX;
    s32 maxX;
    s32 iconX;
    s32 iconY = (TAB_BAR_H - TAB_RUPEE_ICON_H) / 2;
    u8 nr = 255, ng = 244, nb = 214;
    s32 numScale = 1; // same small size as /max: the 2x digits filled the bar and clipped at the edge
    bool showMax = true;

    if (rightEdge - tabsEnd < TAB_RUPEE_MIN_ROOM) {
        return;
    }
    if (wallet < 0 || wallet > 3) {
        wallet = 0;
    }

    KaleidoScope_FormatThousands(num, sizeof(num), rupees);
    maxStr[0] = '/';
    KaleidoScope_FormatThousands(maxStr + 1, sizeof(maxStr) - 1, capacity);

    // Tries, in order: big number + "/max", only the big number, only the small number.
    // With TAB_RUPEE_MIN_ROOM guaranteed, the last option always fits (the original counter only disappears if it fits).
    maxW = KaleidoScope_PixelTextWidth(maxStr, 1);
    numW = KaleidoScope_PixelTextWidth(num, 1);
    maxX = endX - maxW;
    numX = maxX - 3 - numW;
    iconX = numX - TAB_RUPEE_GAP - TAB_RUPEE_ICON_W;
    if (iconX < tabsEnd + 4) {
        showMax = false;
        numX = endX - numW;
        iconX = numX - TAB_RUPEE_GAP - TAB_RUPEE_ICON_W;
        if (iconX < tabsEnd + 4) {
            numScale = 1;
            numW = KaleidoScope_PixelTextWidth(num, 1);
            numX = endX - numW;
            iconX = numX - TAB_RUPEE_GAP - TAB_RUPEE_ICON_W;
            if (iconX < tabsEnd + 4) {
                return;
            }
        }
    }

    // Pause ink, not the gameplay HUD neon: gold when full, gray with zero
    if (rupees != 0 && rupees >= capacity) {
        nr = 255, ng = 214, nb = 120;
    } else if (rupees == 0) {
        nr = 150, ng = 150, nb = 150;
    }

    OPEN_DISPS(play->state.gfxCtx);

    KaleidoScope_SetupFillState(play);

    // Icon: the original HUD rupee texture (IA8 16x16), tinted with the wallet color
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineLERP(POLY_OPA_DISP++, TEXEL0, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0,
                      TEXEL0, 0, PRIMITIVE, 0);
    gDPSetTextureFilter(POLY_OPA_DISP++, G_TF_BILERP);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, sWalletColors[wallet][0], sWalletColors[wallet][1],
                    sWalletColors[wallet][2], alpha);
    gDPLoadTextureBlock(POLY_OPA_DISP++, gRupeeCounterIconTex, G_IM_FMT_IA, G_IM_SIZ_8b, 16, 16, 0,
                        G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK,
                        G_TX_NOLOD, G_TX_NOLOD);
    gSPWideTextureRectangle(POLY_OPA_DISP++, iconX << 2, iconY << 2, (iconX + TAB_RUPEE_ICON_W) << 2,
                            (iconY + TAB_RUPEE_ICON_H) << 2, G_TX_RENDERTILE, 0, 0, (16 << 10) / TAB_RUPEE_ICON_W,
                            (16 << 10) / TAB_RUPEE_ICON_H);
    gDPPipeSync(POLY_OPA_DISP++);

    // Returns to filled-rectangle state for the numbers
    KaleidoScope_SetupFillState(play);

    KaleidoScope_DrawPixelText(play, num, numX, (TAB_BAR_H - 7 * numScale) / 2, numScale, nr, ng, nb, alpha);
    if (showMax) {
        KaleidoScope_DrawPixelText(play, maxStr, maxX, (TAB_BAR_H - 7) / 2, 1, 170, 160, 140, alpha);
    }

    CLOSE_DISPS(play->state.gfxCtx);
}
#define FOOTER_STRIP_T 221
#define FOOTER_SC 94

// ---------------------------------------------------------------------------------------------------------------
// Item page background: brown with subtle grain and vignette, and the right side (detail panel) in black
// with a smooth transition. Drawn behind everything, after the dark fill.
// ---------------------------------------------------------------------------------------------------------------
static void KaleidoScope_DrawItemPageBackground(PlayState* play, u8 alpha, bool withDetailPanel) {
    s32 l = OTRGetRectDimensionFromLeftEdge(0);
    s32 r = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);
    s32 panelX = ITEM_DETAIL_X - 14;
    s32 y;
    s32 i;

    OPEN_DISPS(play->state.gfxCtx);

    KaleidoScope_SetupFillState(play);

    // Latar persis Bluetufie: cokelat (58,42,28) + urat horizontal halus
    KaleidoScope_TabBarFill(play, l, 0, r, SCREEN_HEIGHT, KaleidoScope_PauseWhite() ? 246 : 58,
                            KaleidoScope_PauseWhite() ? 240 : 42, KaleidoScope_PauseWhite() ? 224 : 28, alpha);
    for (y = TAB_BAR_H + 2; y < SCREEN_HEIGHT; y += 6) {
        KaleidoScope_TabBarFill(play, l, y, r, y + 2, 0, 0, 0, (u8)(alpha * 22 / 255));
    }

    // Vignette at the top and bottom
    for (i = 0; i < 6; i++) {
        u8 a = (u8)(alpha * ((6 - i) * 14) / 255);
        KaleidoScope_TabBarFill(play, l, TAB_BAR_H + 1 + i * 3, r, TAB_BAR_H + 4 + i * 3, 0, 0, 0, a);
        KaleidoScope_TabBarFill(play, l, SCREEN_HEIGHT - 3 - i * 3, r, SCREEN_HEIGHT - i * 3, 0, 0, 0, a);
    }

    // Transition to the black right panel (item page only)
    if (withDetailPanel) {
        for (i = 0; i < 6; i++) {
            u8 a = (u8)(alpha * ((i + 1) * 36) / 255);
            KaleidoScope_TabBarFill(play, panelX - 18 + i * 3, 0, panelX - 15 + i * 3, SCREEN_HEIGHT, 0, 0, 0, a);
        }
        KaleidoScope_TabBarFill(play, panelX, 0, r, SCREEN_HEIGHT, KaleidoScope_PauseWhite() ? 238 : 6,
                                KaleidoScope_PauseWhite() ? 230 : 6, KaleidoScope_PauseWhite() ? 210 : 9, alpha);
    }
    gDPPipeSync(POLY_OPA_DISP++);

    CLOSE_DISPS(play->state.gfxCtx);
}
#define QUEST_PANEL_EDGE 128
#define QUEST_PANEL_CX 66
#define QUEST_PREVIEW_SIZE 64
#define QUEST_PREVIEW_Y 62
#define QUEST_NAME_SC 118
#define QUEST_DESC_SC 90
#define QUEST_DESC_LINE_H 10

// ---------------------------------------------------------------------------------------------------------------
// Collection tab, as in the remake: black left panel with the highlighted item (name, divider and description) and, on the right,
// a bronze hexagon with the medallions at the vertices and the spiritual stones in the center. Slot positions come from
// z_kaleido_collect.c (sQuestSlotLayout); here only what sits behind the icons (background and frames) and the panel is drawn.
// ---------------------------------------------------------------------------------------------------------------

typedef struct {
    const char* name;
    const char* desc;
} QuestSlotText;
#define QUEST_AA_TEX 64

// Smooth shapes: the discs and hexagon tips use 64x64 IA8 textures with an anti-aliased edge (4 bits of alpha),
// generated once by code and stretched with bilinear filtering; the straight parts are rectangles with 1/4-unit
// precision (~1 pixel). So nothing looks "stepped", unlike the other tabs.
enum { QUEST_TEX_DISC, QUEST_TEX_TR, QUEST_TEX_TL, QUEST_TEX_BR, QUEST_TEX_BL, QUEST_TEX_COUNT };
#define MAP_SIDEBAR_MAX_BUTTONS 4
#define MAP_SIDEBAR_X 0
#define MAP_SIDEBAR_W 104
#define MAP_SIDEBAR_BTN_X (MAP_SIDEBAR_X + 8)
#define MAP_SIDEBAR_BTN_W 88
#define MAP_SIDEBAR_BTN_H 26
#define MAP_SIDEBAR_BTN_Y0 58
#define MAP_SIDEBAR_BTN_Y0_CONFIRM 92 // layar konfirmasi: tombol turun memberi tempat peringatan
#define MAP_SIDEBAR_BTN_STEP 34

// ---- Sidebar halaman Map: geometri persis Bluetufie ----
// Bluetufie: Save / Load / Settings. Racikan satu-satunya: Journal disisipkan
// sebelum Settings (QuestLog_OpenFromPause yang sudah ada), jadi 4 tombol
// besar H28 step38 Y0 64 seperti aslinya. Control/Map/Title Screen versi
// fix7/fix8 dihapus dari pause ini.

typedef enum {
    MAP_SIDEBAR_VIEW_MAIN,    // Save / Load / Journal / Settings
    MAP_SIDEBAR_VIEW_SLOTS,   // File 1..3 / Back
    MAP_SIDEBAR_VIEW_CONFIRM, // warning + Load / Cancel
} MapSidebarView;

typedef enum {
    MAP_SIDEBAR_SAVE,
    MAP_SIDEBAR_LOAD,
    MAP_SIDEBAR_JOURNAL,
    MAP_SIDEBAR_SETTINGS,
} MapSidebarMainButton;
#define TOUCH_TAP_SLOP 14.0f
#define TOUCH_SWIPE_MIN_DX 40.0f
#define TOUCH_CHIP_Y0 190
#define TOUCH_CHIP_Y1 216
#define TOUCH_CHIP_GAP 4
#define TOUCH_PAGE_TO_SCREEN 1.03f


// ---- Native touch hit-zones (TouchMenu bridge in TouchHud.h) ----
// Pointer coordinates arrive normalized (0..1) and are converted to screen units here. Taps move the
// existing cursor or inject the same button press the gamepad would produce, so all equip/sidebar logic
// stays in its current place. Nothing here runs while native touch is disabled.

enum { TOUCH_PHASE_DOWN, TOUCH_PHASE_MOVE, TOUCH_PHASE_UP, TOUCH_PHASE_CANCEL };
enum {
    TOUCH_HIT_NONE,
    TOUCH_HIT_TAB,
    TOUCH_HIT_ITEM_SLOT,
    TOUCH_HIT_EQUIP_CHIP,
    TOUCH_HIT_EQUIP_SLOT,
    TOUCH_HIT_QUEST_SLOT,
    TOUCH_HIT_SIDEBAR_BTN,
    TOUCH_HIT_MAP_AREA,
    TOUCH_HIT_TAB_PREV, // L box at the left end of the tab bar
    TOUCH_HIT_TAB_NEXT, // R box at the right end of the tab bar
};

void RM_ChromeInit(void) {
    KaleidoScope_FontInit();
}

void RM_ChromeBackground(PlayState* play, u8 alpha) {
    s32 left = OTRGetRectDimensionFromLeftEdge(0);
    s32 right = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);

    OPEN_DISPS(play->state.gfxCtx);
    KaleidoScope_TabBarFill(play, left, 0, right, SCREEN_HEIGHT, 10, 10, 18, alpha);
    Gfx_SetupDL_39Opa(play->state.gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCycleType(POLY_OPA_DISP++, G_CYC_1CYCLE);
    gDPSetRenderMode(POLY_OPA_DISP++, G_RM_CLD_SURF, G_RM_CLD_SURF2);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    KaleidoScope_DrawItemPageBackground(play, alpha, false);
    CLOSE_DISPS(play->state.gfxCtx);
}

void RM_ChromeTabs(PlayState* play) {
    KaleidoScope_DrawTabBar(play);
    KaleidoScope_DrawTabBarRupees(play);
}
