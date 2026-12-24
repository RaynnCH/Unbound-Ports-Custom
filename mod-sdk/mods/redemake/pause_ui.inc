/* Tab bar extras and Map tab chrome, laid out from the Shipwright-Android
 * ReDemake pause. Included by pause_map.c after the font helpers. */

static int sSideIndex = 0;
#define TAP_SIDE0 20 /* Map sidebar row */
static volatile int32_t sPendingTap; /* defined with the tap zones below */

#define SIDE_W 104
#define SIDE_BTN_Y0 56
#define SIDE_BTN_STEP 34
#define SIDE_BTN_H 25
#define SIDE_COUNT_BTN 2 /* Save, Journal */

static void DrawRupees(PlayState* play, uint8_t alpha) {
    int16_t right = (int16_t)(OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH) - 8);
    char num[16];
    snprintf(num, sizeof(num), "%d/%d", (int)gSaveContext.rupees, (int)CUR_CAPACITY(UPG_WALLET));
    int16_t x = (int16_t)(right - FontWidthQ(num, -1, 96) / 4);
    bool full = gSaveContext.rupees >= CUR_CAPACITY(UPG_WALLET);
    SetupSolid(play);
    for (int i = -5; i <= 5; i++) {
        int hw = i < -2 ? i + 6 : (i > 2 ? 6 - i : 3);
        Rect(play, (int16_t)(x - 8 - hw), (int16_t)(11 + i), (int16_t)(x - 8 + hw), (int16_t)(12 + i),
             (Rgba){ 130, 130, 255, alpha });
    }
    FontDrawQ(play, num, (int32_t)x * 4, 6, 96,
              full ? (Rgba){ 255, 214, 120, alpha } : (Rgba){ 255, 244, 214, alpha });
}

static void Frame(PlayState* play, int16_t x1, int16_t y1, int16_t x2, int16_t y2, Rgba fill, Rgba edge) {
    SetupSolid(play);
    Rect(play, x1, y1, x2, y2, fill);
    Rect(play, x1, y1, x2, (int16_t)(y1 + 1), edge);
    Rect(play, x1, (int16_t)(y2 - 1), x2, y2, edge);
    Rect(play, x1, y1, (int16_t)(x1 + 1), y2, edge);
    Rect(play, (int16_t)(x2 - 1), y1, x2, y2, edge);
}

static void DrawMapChrome(PlayState* play) {
    uint8_t alpha = PauseAlpha(play);
    int16_t left = OTRGetRectDimensionFromLeftEdge(0);
    int16_t right = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);
    const char* labels[SIDE_COUNT_BTN] = { Text("Save", "Simpan"), Text("Journal", "Jurnal") };
    Rgba gold = { 120, 92, 52, alpha };

    /* Sidebar, anchored to the left edge like the original in 16:9. */
    int16_t sx = (int16_t)(left < -40 ? 0 : left);
    SetupSolid(play);
    Rect(play, sx, TAB_BAR_H + 4, (int16_t)(sx + SIDE_W), 214, (Rgba){ 16, 12, 10, (uint8_t)(alpha * 225 / 255) });
    for (int i = 0; i < SIDE_COUNT_BTN; i++) {
        int16_t y = (int16_t)(SIDE_BTN_Y0 + i * SIDE_BTN_STEP);
        bool sel = i == sSideIndex;
        Frame(play, (int16_t)(sx + 8), y, (int16_t)(sx + 96), (int16_t)(y + SIDE_BTN_H),
              sel ? (Rgba){ 92, 68, 40, alpha } : (Rgba){ 46, 34, 24, alpha }, gold);
        if (sel) {
            Rect(play, (int16_t)(sx + 8), y, (int16_t)(sx + 11), (int16_t)(y + SIDE_BTN_H),
                 (Rgba){ 236, 200, 116, alpha });
        }
        FontDrawQ(play, labels[i], (int32_t)(sx + 18) * 4, y + 8, 92,
                  sel ? (Rgba){ 255, 244, 214, alpha } : (Rgba){ 190, 176, 146, alpha });
    }
    FontDrawQ(play, "Menu", (int32_t)(sx + 10) * 4, 36, 72, (Rgba){ 236, 200, 116, alpha });
    FontDrawQ(play, sSideFocus ? Text("Right: to map", "Kanan: ke peta") : Text("Left: to menu", "Kiri: ke menu"),
              (int32_t)(sx + 10) * 4, 198, 58, (Rgba){ 236, 200, 116, alpha });

    /* Map frame, "you are here" plate and zoom plate. */
    int16_t fx = (int16_t)(sx + SIDE_W + 4);
    SetupSolid(play);
    Rect(play, fx, TAB_BAR_H + 4, (int16_t)(right - 3), TAB_BAR_H + 5, gold);
    Rect(play, fx, 213, (int16_t)(right - 3), 214, gold);
    Rect(play, fx, TAB_BAR_H + 4, (int16_t)(fx + 1), 214, gold);
    Rect(play, (int16_t)(right - 4), TAB_BAR_H + 4, (int16_t)(right - 3), 214, gold);

    const char* place = "";
    if (IsDungeonScene(play->sceneNum)) {
        int idx = gSaveContext.mapIndex;
        if (idx >= 0 && idx < 10) {
            place = Indonesian() ? kDungeonNamesId[idx] : kDungeonNames[idx];
        }
    } else {
        int area = gSaveContext.worldMapArea;
        if (area >= 0 && area < 22) {
            place = Indonesian() ? kAreaNamesId[area] : kAreaNames[area];
        }
    }
    char line[96];
    snprintf(line, sizeof(line), "%s: %s", Text("You are here", "Kamu di sini"), place);
    Frame(play, (int16_t)(fx + 4), 30, (int16_t)(fx + 160), 48, (Rgba){ 190, 148, 98, alpha }, gold);
    FontDrawCenteredQ(play, line, (int32_t)(fx + 82) * 4, 35, 74, (Rgba){ 52, 34, 18, alpha });

    int16_t mid = (int16_t)((fx + right) / 2);
    snprintf(line, sizeof(line), "C-Up/Down Zoom - C-Left %s - %d%%", Text("Region", "Wilayah"),
             (int)(sZoom * 100.0f + 0.5f));
    Frame(play, (int16_t)(mid - 90), 198, (int16_t)(mid + 90), 211, (Rgba){ 150, 112, 72, alpha }, gold);
    FontDrawCenteredQ(play, line, (int32_t)mid * 4, 201, 68, (Rgba){ 40, 26, 14, alpha });
}

/* Screen units the vanilla map page is moved right to sit in the frame. */
static float MapShiftX(void) {
    int16_t left = OTRGetRectDimensionFromLeftEdge(0);
    int16_t right = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);
    int16_t sx = (int16_t)(left < -40 ? 0 : left);
    return (sx + SIDE_W + 4 + right) / 2.0f - 154.0f;
}

/* Returns true when the sidebar used the input. */
static bool MapSideUpdate(PlayState* play, Input* input) {
    static bool held = false;
    int sx = input->rel.stick_x;
    int sy = input->rel.stick_y;
    bool moved = sx > 40 || sx < -40 || sy > 40 || sy < -40;
    bool edge = moved && !held;
    held = moved;
    if (sListOpen) {
        return false;
    }
    bool toLeft = CHECK_BTN_ALL(input->press.button, BTN_DLEFT) || (edge && sx < -40);
    bool toRight = CHECK_BTN_ALL(input->press.button, BTN_DRIGHT) || (edge && sx > 40);
    if (!sSideFocus) {
        if (toLeft && sZoom <= 1.01f) {
            sSideFocus = true;
            Sfx(NA_SE_SY_CURSOR);
            return true;
        }
        return false;
    }
    if (toRight) {
        sSideFocus = false;
        Sfx(NA_SE_SY_CURSOR);
    } else if (CHECK_BTN_ALL(input->press.button, BTN_DUP) || (edge && sy > 40)) {
        sSideIndex = (sSideIndex + SIDE_COUNT_BTN - 1) % SIDE_COUNT_BTN;
        Sfx(NA_SE_SY_CURSOR);
    } else if (CHECK_BTN_ALL(input->press.button, BTN_DDOWN) || (edge && sy < -40)) {
        sSideIndex = (sSideIndex + 1) % SIDE_COUNT_BTN;
        Sfx(NA_SE_SY_CURSOR);
    } else if (CHECK_BTN_ALL(input->press.button, BTN_A)) {
        sPendingTap = TAP_SIDE0 + sSideIndex;
        input->press.button &= ~BTN_A;
        input->cur.button &= ~BTN_A;
    } else {
        return false;
    }
    play->pauseCtx.stickRelX = 0;
    play->pauseCtx.stickRelY = 0;
    input->press.button &= ~(BTN_DUP | BTN_DDOWN | BTN_DLEFT | BTN_DRIGHT);
    return true;
}
