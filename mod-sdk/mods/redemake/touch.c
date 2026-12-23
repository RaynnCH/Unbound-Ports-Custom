/*
 * touch.c -- ReDemake touch style for redemake.o2r, registered through the
 * generic host touch hook (RegisterTouchStyle / RegisterTouchAction).
 *
 * Merge contract (redemake.c):
 *   - Call RedemakeTouch_Init(sApi) once from ModInit, after the master
 *     "Enable ReDemake" widget is registered.
 *   - No GameInteractor hooks are required by this module beyond
 *     OnPlayerFilterInput / OnPlayerUpdate, already declared for the
 *     HUD/Journal module; on a host without the touch hook the module
 *     registers its toggle and otherwise stays inert (SOH_MOD_API_HAS).
 *
 * Behaviour source of truth: build/gameplay-overhaul-933 via the
 * redemake-feature archive style 4 (IntegratedTouchView mode 4 /
 * TouchHudLayout style 4): the full GameCube geometry with the key in
 * each slot remapped so ReDemake functions stay synced -- A action,
 * X sword left of A, Y Manual Jump, B put away, Z use item, LB/RB
 * quick-select carriers, RT next quick item -- plus the bottom utility
 * bar Pause / Aim / Map / Journal / Navi / Settings. Map opens the pause
 * Map page and Journal opens the Quest Journal directly (933 bottom-bar
 * behaviour); Aim is the host first-person action, Navi the host Navi
 * action, Pause/Settings the host controls.
 *
 * The host owns rendering, Edit Layout (drag/resize/hide, persisted per
 * style key), binding assignments and input routing; this file only
 * defines the layout and the two custom utility actions. Master toggle
 * and the Touch Style toggle gate the style live through the host's
 * enabled-CVar mechanism: turning either off falls back to GameCube.
 */
#include "soh/ModApi/ModApi.h"
#include "redemake_menu.h"

#include <libultraship/bridge/consolevariablebridge.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "functions.h"
#include "macros.h"
#include "variables.h"

#define CVAR_MASTER "gMods.ReDemake.Enabled"
#define CVAR_TOUCH "gMods.ReDemake.TouchStyle"

#define ACTION_OPEN_MAP "raynnch.redemake.open_map"
#define ACTION_OPEN_JOURNAL "raynnch.redemake.open_journal"

static const SOHModApi* sApi;

bool RedemakeJournal_OpenFromUtility(void);
/* Exported by the host kaleido overlay; not declared in functions.h. */
void KaleidoScope_SwitchPage(PauseContext* pauseCtx, uint8_t pt);

static bool TouchOn(void) {
    return CVarGetInteger(CVAR_MASTER, 1) != 0 && CVarGetInteger(CVAR_TOUCH, 1) != 0;
}

/* ------------------------------------------------------------------ */
/* Utility actions: open pause on the Map page / with the Journal     */
/* ------------------------------------------------------------------ */
/* 0 none, 1 Map page, 2 Journal. The request survives opening pause:
 * Start is injected for one frame, then the page switch / Journal open
 * happens once pause reaches its interactive state (6), mirroring the
 * archive's pending-utility state machine. */
static int sPendingUtility = 0;
static int sPendingFrames = 0;
static bool sPendingSeenPause = false;
static bool sInjectStart = false;

static void RequestUtility(int utility) {
    if (!TouchOn() || gPlayState == NULL) {
        return;
    }
    Player* player = GET_PLAYER(gPlayState);
    if (player != NULL && (player->stateFlags2 & PLAYER_STATE2_OCARINA_PLAYING)) {
        return; /* ocarina owns the screen */
    }
    const int pauseState = gPlayState->pauseCtx.state;
    if (pauseState != 0 && pauseState != 6) {
        return;
    }
    sPendingUtility = utility;
    sPendingSeenPause = pauseState == 6;
    sPendingFrames = 300;
    if (pauseState == 0) {
        sInjectStart = true;
    }
}

static void OnOpenMap(void* userData) {
    (void)userData;
    RequestUtility(1);
}

static void OnOpenJournal(void* userData) {
    (void)userData;
    RequestUtility(2);
}

static void TouchFilterInput(Player* player, Input* input) {
    (void)player;
    if (sInjectStart) {
        sInjectStart = false;
        input->press.button |= BTN_START;
        input->cur.button |= BTN_START;
    }
}

static void TouchPlayerUpdate(void) {
    if (sPendingUtility == 0 || gPlayState == NULL) {
        return;
    }
    PauseContext* pauseCtx = &gPlayState->pauseCtx;
    if (--sPendingFrames <= 0 || pauseCtx->state == 7 ||
        (sPendingSeenPause && pauseCtx->state == 0)) {
        sPendingUtility = 0;
        sPendingSeenPause = false;
        return;
    }
    if (pauseCtx->state != 0) {
        sPendingSeenPause = true;
    }
    if (pauseCtx->state != 6 || pauseCtx->unk_1E4 != 0) {
        return;
    }
    if (sPendingUtility == 2 && RedemakeJournal_OpenFromUtility()) {
        sPendingUtility = 0;
        sPendingSeenPause = false;
        return;
    }
    /* Map page (also the Journal fallback when that feature is off). */
    if (pauseCtx->pageIndex == PAUSE_MAP) {
        sPendingUtility = 0;
        sPendingSeenPause = false;
        pauseCtx->cursorSpecialPos = 0;
        return;
    }
    const int diff = (PAUSE_MAP - pauseCtx->pageIndex + 4) % 4;
    KaleidoScope_SwitchPage(pauseCtx, diff == 3 ? 0 : 2);
}

/* ------------------------------------------------------------------ */
/* Style definition (archive mode 4 geometry; see header comment)     */
/* ------------------------------------------------------------------ */
#define ANCHOR_RB (SOH_TOUCH_ANCHOR_RIGHT | SOH_TOUCH_ANCHOR_BOTTOM)
#define ANCHOR_RT (SOH_TOUCH_ANCHOR_RIGHT | SOH_TOUCH_ANCHOR_TOP)
#define ANCHOR_LT (SOH_TOUCH_ANCHOR_LEFT | SOH_TOUCH_ANCHOR_TOP)
#define UTILITY SOH_TOUCH_FLAG_UTILITY

static const SOHModTouchControl kControls[] = {
    /* key, label, action, custom, x, y, w, h, slot, stick, color, flags */
    /* Face cluster, docked right/bottom (GameCube slots, ReDemake keys). */
    { "a", "A", SOH_TOUCH_ACTION_A, NULL, 99, 101, 74, 74, -1, -1, 0x22707b, ANCHOR_RB },
    { "b", "X", SOH_TOUCH_ACTION_SWORD_B, NULL, 187, 77, 58, 58, -1, -1, 0x537397, ANCHOR_RB },
    { "cd", "Y", SOH_TOUCH_ACTION_MANUAL_JUMP, NULL, 153, 167, 58, 58, -1, -1, 0x715b96, ANCHOR_RB },
    { "l", "B", SOH_TOUCH_ACTION_EXTRA_L, NULL, 57, 173, 58, 58, -1, -1, 0xa13d42, ANCHOR_RB },
    { "fairy", "Z", SOH_TOUCH_ACTION_ITEM_DOWN, NULL, 63, 95, 78, 46, -1, -1, 0x764f9e, ANCHOR_RT },
    { "cr", "\xe2\x96\xb6", SOH_TOUCH_ACTION_ITEM_RIGHT, NULL, 176, 210, 28, 28, -1, -1, 0xdfb52b, ANCHOR_RB },
    { "z", "L", SOH_TOUCH_ACTION_TARGET, NULL, 63, 41, 78, 46, -1, -1, 0, ANCHOR_LT },
    { "r", "R", SOH_TOUCH_ACTION_ITEM_RIGHT, NULL, 63, 41, 78, 46, -1, -1, 0, ANCHOR_RT },
    { "cl", "LB", SOH_TOUCH_ACTION_ITEM_LEFT, NULL, 63, 95, 52, 27, -1, -1, 0, ANCHOR_LT },
    /* D-pad (extra item slots), left of centre like the archive. */
    { "du", "\xe2\x96\xb2", SOH_TOUCH_ACTION_DPAD_UP, NULL, 58, 0.398f, 28, 28, -1, -1, 0, SOH_TOUCH_ANCHOR_LEFT },
    { "dd", "\xe2\x96\xbc", SOH_TOUCH_ACTION_DPAD_DOWN, NULL, 58, 0.562f, 28, 28, -1, -1, 0, SOH_TOUCH_ANCHOR_LEFT },
    { "dl", "\xe2\x97\x80", SOH_TOUCH_ACTION_DPAD_LEFT, NULL, 26, 0.48f, 28, 28, -1, -1, 0, SOH_TOUCH_ANCHOR_LEFT },
    { "dr", "\xe2\x96\xb6", SOH_TOUCH_ACTION_DPAD_RIGHT, NULL, 90, 0.48f, 28, 28, -1, -1, 0, SOH_TOUCH_ANCHOR_LEFT },
    /* Bottom utility bar: Pause / Aim / Map / Journal / Navi / Settings.
     * The host lays utility controls out as one contiguous bar (segment
     * 40..52 units, centred in the free row, 933 preset4gc3); x here only
     * sets the left-to-right order, y is the bar centre from the bottom. */
    { "start", "Pause", SOH_TOUCH_ACTION_PAUSE, NULL, 0.335f, 32, 52, 36, -1, -1, 0x141a24, UTILITY | SOH_TOUCH_ANCHOR_BOTTOM },
    { "aim", "Aim", SOH_TOUCH_ACTION_FIRST_PERSON, NULL, 0.405f, 32, 52, 36, -1, -1, 0x141a24, UTILITY | SOH_TOUCH_ANCHOR_BOTTOM },
    { "openmap", "Map", SOH_TOUCH_ACTION_CUSTOM, ACTION_OPEN_MAP, 0.475f, 32, 52, 36, -1, -1, 0x141a24, UTILITY | SOH_TOUCH_ANCHOR_BOTTOM },
    { "journal", "Journal", SOH_TOUCH_ACTION_CUSTOM, ACTION_OPEN_JOURNAL, 0.545f, 32, 52, 36, -1, -1, 0x141a24, UTILITY | SOH_TOUCH_ANCHOR_BOTTOM },
    { "navi", "Navi", SOH_TOUCH_ACTION_NAVI, NULL, 0.615f, 32, 52, 36, -1, -1, 0x141a24, UTILITY | SOH_TOUCH_ANCHOR_BOTTOM },
    { "settings", "Settings", SOH_TOUCH_ACTION_DISABLED, NULL, 0.685f, 32, 52, 36, -1, -1, 0x141a24, UTILITY | SOH_TOUCH_ANCHOR_BOTTOM },
    /* Sticks + show/hide eye. */
    { "move", "Move", SOH_TOUCH_ACTION_DISABLED, NULL, 0.15f, 0.80f, 132, 132, -1, 0, 0, 0 },
    { "look", "Look", SOH_TOUCH_ACTION_DISABLED, NULL, 0.59f, 0.69f, 120, 120, -1, 1, 0, 0 },
    { "eye", "\xe2\x97\x89", SOH_TOUCH_ACTION_DISABLED, NULL, 26, 26, 28, 28, -1, -1, 0, ANCHOR_RB },
};

void RedemakeTouch_Init(const SOHModApi* api) {
    sApi = api;
    if (sApi == NULL || !SOH_MOD_API_HAS(sApi, RegisterMenuWidget)) {
        return;
    }
    ReDemakeMenu_Place(RM_CONTROLS, 1);
    SOHModMenuWidget group = { sizeof(SOHModMenuWidget) };
    group.section = RM_SECTION;
    group.sidebar = sRmSidebar;
    group.column = sRmColumn;
    group.type = SOH_MOD_MENU_SEPARATOR_TEXT;
    group.label = "Touch Controls";
    sApi->RegisterMenuWidget(&group);
    SOHModMenuWidget toggle = { sizeof(SOHModMenuWidget) };
    toggle.section = RM_SECTION;
    toggle.sidebar = sRmSidebar;
    toggle.column = sRmColumn;
    toggle.type = SOH_MOD_MENU_CHECKBOX;
    toggle.label = "ReDemake Touch Style";
    toggle.cvar = CVAR_TOUCH;
    toggle.tooltip = "Adds the ReDemake layout to Settings > Touch Controls (GameCube base, "
                     "utility bar, Edit Layout). Turning it off falls back to GameCube.";
    toggle.defaultInt = 1;
    sApi->RegisterMenuWidget(&toggle);

    if (!SOH_MOD_API_HAS(sApi, RegisterTouchStyle) || !SOH_MOD_API_HAS(sApi, RegisterTouchAction)) {
        if (SOH_MOD_API_HAS(sApi, Log)) {
            sApi->Log("[ReDemake] host has no touch-style hook; touch style unavailable");
        }
        return;
    }
    const SOHModTouchActionDef openMap = { sizeof(SOHModTouchActionDef), ACTION_OPEN_MAP,
                                           "Open Map", OnOpenMap, NULL, NULL };
    const SOHModTouchActionDef openJournal = { sizeof(SOHModTouchActionDef), ACTION_OPEN_JOURNAL,
                                               "Open Journal", OnOpenJournal, NULL, NULL };
    sApi->RegisterTouchAction(&openMap);
    sApi->RegisterTouchAction(&openJournal);

    SOHModTouchStyle style = { sizeof(SOHModTouchStyle) };
    style.key = "raynnch.redemake";
    style.label = "ReDemake";
    style.baseStyle = SOH_TOUCH_STYLE_GAMECUBE;
    style.controls = kControls;
    style.controlCount = (uint32_t)(sizeof(kControls) / sizeof(kControls[0]));
    style.flags = 0;
    style.enabledCvar = CVAR_MASTER;
    style.jumpControlKey = "cd";
    style.enabledCvar2 = CVAR_TOUCH;
    if (!sApi->RegisterTouchStyle(&style)) {
        if (SOH_MOD_API_HAS(sApi, Log)) {
            sApi->Log("[ReDemake] touch style registration refused by host");
        }
        return;
    }
    if (SOH_MOD_API_HAS(sApi, RegisterHookByName)) {
        SOH_REGISTER_HOOK(sApi, OnPlayerFilterInput, TouchFilterInput);
        SOH_REGISTER_HOOK(sApi, OnPlayerUpdate, TouchPlayerUpdate);
    }
    if (SOH_MOD_API_HAS(sApi, Log)) {
        sApi->Log("[ReDemake] touch style registered (Settings > Touch Controls > ReDemake)");
    }
}
