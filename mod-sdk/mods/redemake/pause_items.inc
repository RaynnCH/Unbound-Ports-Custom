/* Items page of the tabbed pause, ported from Shipwright-Android
 * (z_kaleido_item.c slot layout/frames, z_kaleido_scope_PAL.c detail panel).
 * The mod draws the whole page and owns the cursor; equipping still goes
 * through the host (PauseEquipItem) so C-button rules stay vanilla.
 * Included by pause_map.c after the drawing helpers. */
#include "pause_item_text.h"
#include "overlays/misc/ovl_kaleido_scope/z_kaleido_scope.h" /* CHECK_AGE_REQ_SLOT */

#define ITEM_PANEL_X 222 /* ITEM_DETAIL_X - 14 */
#define ITEM_DETAIL_X 236

/* Page units, y up, as gKaleidoItemSlotLayout */
static const int16_t kSlotPos[24][2] = {
    { -88, 31 },  { -56, -49 }, { -88, -49 }, { 24, 31 },   { -24, 47 },  { -24, -49 },
    { -56, 47 },  { 40, -17 },  { -56, -17 }, { 88, -33 },  { -24, 15 },  { 8, -49 },
    { -56, 15 },  { 8, -17 },   { -88, -17 }, { 88, 31 },   { -24, -17 }, { 40, -49 },
    { -88, -81 }, { -56, -81 }, { -24, -81 }, { 8, -81 },   { 40, -81 },  { 72, -81 },
};

typedef struct {
    int16_t icon, fw, fh, cx, cy;
} SlotStyle;
#define ST_NORMAL { 26, 30, 30, 6, 6 }
#define ST_HEX { 26, 30, 30, 15, 8 }
#define ST_ARROW { 22, 30, 26, 6, 6 }
#define ST_HUGE { 54, 62, 62, 10, 10 }
static const SlotStyle kSlotStyle[24] = {
    { 28, 30, 62, 8, 8 }, ST_HEX,    ST_NORMAL, ST_HUGE,   ST_ARROW,  ST_HEX,
    ST_NORMAL,            ST_NORMAL, ST_NORMAL, { 44, 62, 50, 9, 9 }, ST_ARROW, ST_HEX,
    ST_NORMAL,            ST_NORMAL, ST_HEX,    ST_HUGE,   ST_ARROW,  ST_HEX,
    ST_NORMAL,            ST_NORMAL, ST_NORMAL, ST_NORMAL, ST_NORMAL, ST_NORMAL,
};

static int sItemCursor = 0;
static bool sItemStickHeld = false;

/* Page -> screen: the original page is scaled 0.78 and shifted left 64. */
static int16_t PageX(int v) {
    return (int16_t)(94 + (v * 80) / 100);
}
static int16_t PageY(int v) {
    return (int16_t)(120 - (v * 80) / 100);
}
static int16_t PageLen(int v) {
    return (int16_t)((v * 80) / 100);
}

static bool ItemUsable(int item) {
    return item >= 0 && item < ITEM_NONE && item < 0x82 && gItemIcons[item] != NULL;
}

static void OctagonFill(PlayState* play, int16_t cx, int16_t cy, int hw, int hh, int cutX, int cutY, Rgba c) {
    for (int row = -hh; row < hh; row++) {
        int edge = hh - (row < 0 ? -row - 1 : row) - 1; /* rows away from the tip */
        int w = hw;
        if (cutY > 0 && edge < cutY) {
            w = hw - cutX + (cutX * (edge + 1)) / cutY;
        }
        Rect(play, (int16_t)(cx - w), (int16_t)(cy + row), (int16_t)(cx + w), (int16_t)(cy + row + 1), c);
    }
}

static void DrawIcon(PlayState* play, int item, int16_t cx, int16_t cy, int size, Rgba tint) {
    if (!ItemUsable(item) || size <= 0) {
        return;
    }
    int x = cx - size / 2;
    int y = cy - size / 2;
    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetCombineMode(OVERLAY_DISP++, G_CC_MODULATERGBA_PRIM, G_CC_MODULATERGBA_PRIM);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, tint.r, tint.g, tint.b, tint.a);
    gDPLoadTextureBlock(OVERLAY_DISP++, gItemIcons[item], G_IM_FMT_RGBA, G_IM_SIZ_32b, 32, 32, 0,
                        G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                        G_TX_NOLOD);
    gSPWideTextureRectangle(OVERLAY_DISP++, x << 2, y << 2, (x + size) << 2, (y + size) << 2, G_TX_RENDERTILE, 0, 0,
                            (1 << 10) * 32 / size, (1 << 10) * 32 / size);
    CLOSE_DISPS(play->state.gfxCtx);
    SetupSolid(play);
}

/* Closest slot in direction (dx, dy up positive) that holds an item. */
static int ItemSlotInDir(int from, int dx, int dy) {
    int best = -1;
    int bestScore = 0;
    for (int i = 0; i < 24; i++) {
        if (i == from || gSaveContext.inventory.items[i] == ITEM_NONE) {
            continue;
        }
        int ox = kSlotPos[i][0] - kSlotPos[from][0];
        int oy = kSlotPos[i][1] - kSlotPos[from][1];
        int along = dx != 0 ? ox * dx : oy * dy;
        int across = dx != 0 ? oy : ox;
        if (along <= 0) {
            continue;
        }
        int score = along + (across < 0 ? -across : across) * 3;
        if (best < 0 || score < bestScore) {
            best = i;
            bestScore = score;
        }
    }
    return best;
}

/* Never leave the cursor on an empty slot: that drew a lone blank frame. */
static void ItemFixCursor(void) {
    if (gSaveContext.inventory.items[sItemCursor] != ITEM_NONE) {
        return;
    }
    for (int i = 0; i < 24; i++) {
        if (gSaveContext.inventory.items[i] != ITEM_NONE) {
            sItemCursor = i;
            return;
        }
    }
}

static void ItemSyncCursor(PlayState* play) {
    PauseContext* pauseCtx = &play->pauseCtx;
    int item = gSaveContext.inventory.items[sItemCursor];
    pauseCtx->cursorPoint[PAUSE_ITEM] = (int16_t)sItemCursor;
    pauseCtx->cursorSlot[PAUSE_ITEM] = (uint16_t)sItemCursor;
    pauseCtx->cursorItem[PAUSE_ITEM] = item == ITEM_NONE ? PAUSE_ITEM_NONE : (uint16_t)item;
    pauseCtx->cursorSpecialPos = 0;
}

/* Screen point -> occupied slot, or -1. Called from the pointer callback. */
static int ItemSlotAt(float x, float y) {
    for (int i = 0; i < 24; i++) {
        float dx = x - PageX(kSlotPos[i][0]);
        float dy = y - PageY(kSlotPos[i][1]);
        float hw = PageLen(kSlotStyle[i].fw / 2);
        float hh = PageLen(kSlotStyle[i].fh / 2);
        if (gSaveContext.inventory.items[i] != ITEM_NONE && dx >= -hw && dx < hw && dy >= -hh && dy < hh) {
            return i;
        }
    }
    return -1;
}

static void ItemTapSelect(PlayState* play, int slot) {
    if (play->pauseCtx.unk_1E4 != 0 || slot < 0 || slot >= 24) {
        return;
    }
    sItemCursor = slot;
    ItemSyncCursor(play);
    Sfx(NA_SE_SY_CURSOR);
}

static bool ItemUpdate(PlayState* play, Input* input) {
    if (play->pauseCtx.state != 6 || play->pauseCtx.unk_1E4 != 0) {
        return false;
    }
    int dx = 0;
    int dy = 0;
    int sx = input->rel.stick_x;
    int sy = input->rel.stick_y;
    bool dpadEquips = CVarGetInteger("gEnhancements.DpadEquips", 0) != 0;
    bool stick = sx > 30 || sx < -30 || sy > 30 || sy < -30;
    if (stick && !sItemStickHeld) {
        if ((sx < 0 ? -sx : sx) >= (sy < 0 ? -sy : sy)) {
            dx = sx > 0 ? 1 : -1;
        } else {
            dy = sy > 0 ? 1 : -1;
        }
    }
    sItemStickHeld = stick;
    if (!dpadEquips) {
        if (CHECK_BTN_ALL(input->press.button, BTN_DLEFT)) {
            dx = -1;
        } else if (CHECK_BTN_ALL(input->press.button, BTN_DRIGHT)) {
            dx = 1;
        } else if (CHECK_BTN_ALL(input->press.button, BTN_DUP)) {
            dy = 1;
        } else if (CHECK_BTN_ALL(input->press.button, BTN_DDOWN)) {
            dy = -1;
        }
    }
    if (dx != 0 || dy != 0) {
        int next = ItemSlotInDir(sItemCursor, dx, dy);
        if (next >= 0) {
            sItemCursor = next;
            Sfx(NA_SE_SY_CURSOR);
        }
    }
    ItemFixCursor();
    ItemSyncCursor(play);

    int button = 0;
    if (CHECK_BTN_ALL(input->press.button, BTN_CLEFT)) {
        button = 1;
    } else if (CHECK_BTN_ALL(input->press.button, BTN_CDOWN)) {
        button = 2;
    } else if (CHECK_BTN_ALL(input->press.button, BTN_CRIGHT)) {
        button = 3;
    } else if (dpadEquips && CHECK_BTN_ALL(input->press.button, BTN_DUP)) {
        button = 4;
    } else if (dpadEquips && CHECK_BTN_ALL(input->press.button, BTN_DDOWN)) {
        button = 5;
    } else if (dpadEquips && CHECK_BTN_ALL(input->press.button, BTN_DLEFT)) {
        button = 6;
    } else if (dpadEquips && CHECK_BTN_ALL(input->press.button, BTN_DRIGHT)) {
        button = 7;
    }
    if (button != 0) {
        int item = gSaveContext.inventory.items[sItemCursor];
        if (ItemUsable(item) && item != ITEM_SOLD_OUT && CHECK_AGE_REQ_SLOT(sItemCursor)) {
            sApi->PauseEquipItem(play, (uint8_t)button, (uint16_t)item, (uint16_t)sItemCursor);
        } else {
            Sfx(NA_SE_SY_ERROR);
        }
        return true;
    }
    return false;
}

static bool HasAmmo(int item) {
    return item == ITEM_STICK || item == ITEM_NUT || item == ITEM_BOMB || item == ITEM_BOW ||
           item == ITEM_SLINGSHOT || item == ITEM_BOMBCHU || item == ITEM_BEAN;
}

static const TabItemText* ItemText(int item) {
    for (int i = 0; i < TABITEM_TEXT_COUNT; i++) {
        if (sTabItemTexts[i].id == item) {
            return &sTabItemTexts[i];
        }
    }
    return NULL;
}

/* Greedy word wrap, centred; returns the number of lines drawn. */
static int DrawWrapped(PlayState* play, const char* str, int32_t cxq, int y, int lineH, int32_t maxWq, int32_t sc,
                       Rgba c) {
    int lines = 0;
    const char* p = str;
    while (*p != '\0' && lines < 6) {
        const char* end = p;
        const char* fit = NULL;
        while (*end != '\0') {
            const char* next = end;
            while (*next == ' ') {
                next++;
            }
            while (*next != '\0' && *next != ' ') {
                next++;
            }
            if (FontWidthQ(p, (int32_t)(next - p), sc) > maxWq && fit != NULL) {
                break;
            }
            fit = next;
            end = next;
        }
        char line[96];
        size_t len = (size_t)((fit != NULL ? fit : end) - p);
        if (len >= sizeof(line)) {
            len = sizeof(line) - 1;
        }
        memcpy(line, p, len);
        line[len] = '\0';
        FontDrawCenteredQ(play, line, cxq, y + lines * lineH, sc, c);
        lines++;
        p = fit != NULL ? fit : end;
        while (*p == ' ') {
            p++;
        }
    }
    return lines;
}

static void DrawItemDetail(PlayState* play, uint8_t alpha) {
    int item = gSaveContext.inventory.items[sItemCursor];
    int panelR = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH) - 8;
    int panelW = panelR - ITEM_DETAIL_X;
    int cx = (ITEM_DETAIL_X + panelR) / 2;
    int size = panelW - 16 < 64 ? panelW - 16 : 64;
    const TabItemText* text = ItemText(item);
    Rgba ink = { 255, 244, 214, alpha };
    if (panelW < 40 || !ItemUsable(item)) {
        return;
    }
    DrawIcon(play, item, (int16_t)cx, (int16_t)(TAB_BAR_H + 8 + size / 2), size, (Rgba){ 255, 255, 255, alpha });
    if (text == NULL) {
        return;
    }
    int y = TAB_BAR_H + 12 + size;
    int32_t sc = 110;
    while (sc > 60 && FontWidthQ(text->name, -1, sc) > (panelW - 4) * 4) {
        sc -= 6;
    }
    FontDrawCenteredQ(play, text->name, cx * 4, y, sc, ink);
    y += 14;
    if (HasAmmo(item)) {
        char qty[8];
        snprintf(qty, sizeof(qty), "%d", (int)AMMO(item));
        FontDrawCenteredQ(play, qty, cx * 4, y, 100, ink);
        y += 12;
    }
    SetupSolid(play);
    Rect(play, ITEM_DETAIL_X + 4, (int16_t)y, (int16_t)(panelR - 4), (int16_t)(y + 1),
         (Rgba){ 120, 92, 52, alpha });
    y += 5;
    int lines = DrawWrapped(play, text->desc, cx * 4, y, 10, (panelW - 8) * 4, 82, (Rgba){ 222, 212, 186, alpha });
    if (text->magic[0] != '\0') {
        DrawWrapped(play, text->magic, cx * 4, y + lines * 10 + 3, 10, (panelW - 4) * 4, 74,
                    (Rgba){ 126, 214, 120, alpha });
    }
}

static void DrawItemsPage(PlayState* play) {
    uint8_t alpha = PauseAlpha(play);
    int16_t rightEdge = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);
    ItemFixCursor();
    SetupSolid(play);
    for (int i = 0; i < 6; i++) {
        Rect(play, (int16_t)(ITEM_PANEL_X - 18 + i * 3), TAB_BAR_H + 1, (int16_t)(ITEM_PANEL_X - 15 + i * 3),
             SCREEN_HEIGHT, (Rgba){ 0, 0, 0, (uint8_t)(alpha * ((i + 1) * 36) / 255) });
    }
    Rect(play, ITEM_PANEL_X, TAB_BAR_H + 1, rightEdge, SCREEN_HEIGHT, (Rgba){ 6, 6, 9, alpha });

    for (int i = 0; i < 24; i++) {
        const SlotStyle* st = &kSlotStyle[i];
        int item = gSaveContext.inventory.items[i];
        bool has = item != ITEM_NONE;
        bool sel = i == sItemCursor;
        if (!has) {
            continue;
        }
        int grow = sel ? 2 : 0;
        int hw = PageLen(st->fw / 2 + grow);
        int hh = PageLen(st->fh / 2 + grow);
        int cutX = PageLen(st->cx);
        int cutY = PageLen(st->cy);
        int border = sel ? 2 : 1;
        int16_t x = PageX(kSlotPos[i][0]);
        int16_t y = PageY(kSlotPos[i][1]);
        cutX = cutX > hw ? hw : cutX;
        cutY = cutY > hh ? hh : cutY;
        OctagonFill(play, x, y, hw, hh, cutX, cutY,
                    sel ? (Rgba){ 255, 250, 230, alpha } : (Rgba){ 96, 76, 50, alpha });
        OctagonFill(play, x, y, hw - border, hh - border, cutX > hw - border ? hw - border : cutX,
                    cutY > hh - border ? hh - border : cutY,
                    sel ? (Rgba){ 176, 128, 24, alpha } : (Rgba){ 22, 17, 13, alpha });
        if (has) {
            bool allowed = CHECK_AGE_REQ_SLOT(i);
            Rgba tint = allowed ? (Rgba){ 255, 255, 255, alpha } : (Rgba){ 90, 90, 90, alpha };
            DrawIcon(play, item, x, y, PageLen(st->icon + grow), tint);
            if (HasAmmo(item)) {
                char qty[8];
                snprintf(qty, sizeof(qty), "%d", (int)AMMO(item));
                FontDrawCenteredQ(play, qty, (x + hw - 5) * 4, y + hh - 9, 72, (Rgba){ 255, 255, 255, alpha });
                SetupSolid(play);
            }
        }
    }

    /* Which C button each slot is assigned to */
    for (int b = 0; b < 3; b++) {
        static const char* const kChipName[3] = { "C<", "Cv", "C>" };
        int slot = gSaveContext.equips.cButtonSlots[b];
        if (slot < 0 || slot >= 24 || gSaveContext.inventory.items[slot] == ITEM_NONE) {
            continue;
        }
        int16_t x = (int16_t)(PageX(kSlotPos[slot][0]) - PageLen(kSlotStyle[slot].fw / 2));
        int16_t y = (int16_t)(PageY(kSlotPos[slot][1]) - PageLen(kSlotStyle[slot].fh / 2));
        SetupSolid(play);
        Rect(play, x - 1, y - 1, x + 10, y + 8, (Rgba){ 224, 180, 50, alpha });
        FontDrawCenteredQ(play, kChipName[b], (x + 4) * 4, y, 60, (Rgba){ 20, 14, 8, alpha });
    }

    DrawItemDetail(play, alpha);
}
