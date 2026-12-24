// ReDemake pause: the Shipwright-Android tab bar and background around the
// host's own pause pages. The host draws the pages and handles their cursor and
// equipping; this mod draws the frame and switches tabs with L/R.
#include "soh/ModApi/ModApi.h"
#include "rm_compat.h"
#include "rm_chrome.h"
#include "macros.h"
#include "functions.h"
#include "variables.h"

#include <libultraship/bridge/consolevariablebridge.h>
#include <stddef.h>

#define RM_SECTION "ReDemake"
#define RM_SIDEBAR "Pause Menu"
#define CVAR_PAUSE "gMods.ReDemake.PauseMenu"

#define REDEMAKE_CVAR_INDONESIAN "gMods.ReDemake.IndonesianLanguage"

static const SOHModApi* sApi;

SOH_MOD_EXPORT void ModSetApi(const SOHModApi* api) {
    sApi = api;
}

// The gameplay HUD draws over the pause: move it just below the tab bar.
#define RM_HUD_OFFSET 23

// Tab order, matching the labels in rm_chrome.c.
static const s16 sTabPages[] = { PAUSE_QUEST, PAUSE_EQUIP, PAUSE_ITEM, PAUSE_MAP };
static bool sLoggedDraw;

// The full Shipwright-Android pages (z_kaleido_*.c, symbols prefixed rm_).
void rm_KaleidoScope_Draw(PlayState* play);
void RM_PauseOpen(PlayState* play);
bool RM_PauseUpdate(PlayState* play);
#define CVAR_PAGES "gMods.ReDemake.FullPages"
#define CVAR_TABBED_933 "gEnhancements.TabbedPauseMenu"
static bool sFullPages; // latched while the pause is open
static s32 sSavedTabbed;

void RM_HostEquip(PlayState* play, s32 target, u16 item, u16 slot) {
    sApi->PauseEquipItem(play, (uint8_t)(target + 1), item, slot);
}

static void OnOpen(PlayState* play) {
    (void)play;
    sLoggedDraw = false;
    sFullPages = CVarGetInteger(CVAR_PAGES, 1) != 0;
    if (sFullPages) {
        sSavedTabbed = CVarGetInteger(CVAR_TABBED_933, 0);
        CVarSetInteger(CVAR_TABBED_933, 1);
        sApi->PauseSetHudOffset(-240, SOH_PAUSE_HUD_HIDE_C_BUTTONS | SOH_PAUSE_HUD_HIDE_RUPEES);
        RM_PauseOpen(play);
    } else {
        sApi->PauseSetHudOffset(RM_HUD_OFFSET, SOH_PAUSE_HUD_HIDE_RUPEES);
        RM_ChromeInit();
    }
}

static void OnClose(PlayState* play) {
    (void)play;
    if (sFullPages) {
        CVarSetInteger(CVAR_TABBED_933, sSavedTabbed);
    }
    sApi->PauseSetHudOffset(0, 0);
}

static bool OnUpdate(PlayState* play, Input* input) {
    s32 dir = CHECK_BTN_ALL(input->press.button, BTN_R) ? 1 : CHECK_BTN_ALL(input->press.button, BTN_L) ? -1 : 0;
    s32 i;

    if (dir == 0 || play->pauseCtx.state != 6) {
        if (sFullPages) {
            RM_PauseUpdate(play);
        }
        return false;
    }
    for (i = 0; i < 4; i++) {
        if (sTabPages[i] == play->pauseCtx.pageIndex) {
            if (sApi->PauseSetPage(play, sTabPages[(i + dir + 4) % 4])) {
                Audio_PlaySfxGeneral(dir > 0 ? NA_SE_SY_WIN_SCROLL_RIGHT : NA_SE_SY_WIN_SCROLL_LEFT,
                                     &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale, &gSfxDefaultFreqAndVolScale,
                                     &gSfxDefaultReverb);
            }
            break;
        }
    }
    return true;
}

static void OnDraw(PlayState* play) {
    PauseContext* pauseCtx = &play->pauseCtx;
    u8 alpha = (pauseCtx->alpha > 255) ? 255 : (u8)pauseCtx->alpha;

    if (sFullPages) {
        rm_KaleidoScope_Draw(play);
        if (!sLoggedDraw && SOH_MOD_API_HAS(sApi, Log)) {
            sLoggedDraw = true;
            sApi->Log("[ReDemake] full ReDemake pages drawn");
        }
        return;
    }
    RM_ChromeBackground(play, alpha);
    // While the menu is still opening the page index is not final yet.
    if (pauseCtx->state == 6 || pauseCtx->state == 7 || pauseCtx->state == 0x12) {
        bool drawn = sApi->PauseDrawVanillaPage(play, pauseCtx->pageIndex);

        sApi->PauseDrawInfoPanel(play);
        if (!sLoggedDraw && SOH_MOD_API_HAS(sApi, Log)) {
            sLoggedDraw = true;
            sApi->Log(drawn ? "[ReDemake] pause page drawn" : "[ReDemake] host refused to draw the pause page");
        }
    }
    RM_ChromeTabs(play);
}

// Indonesian dialog text, selectable in Settings > General > Language.
// The table ships in this mod (assets/text/ind/messages.json);
// ids it does not cover (other mods' text) fall back to English. The
// translation was written for a wider text box, so the host reflows it
// to 285 font units at load. Registration happens once at ModInit, so
// the toggle below applies from the next launch.
static void RegisterIndonesian(void) {
    SOHModMenuWidget widget = { sizeof(SOHModMenuWidget) };
    widget.section = RM_SECTION;
    widget.sidebar = RM_SIDEBAR;
    widget.column = 0; // columns are 0-based; 1 is rejected on a one-column sidebar
    widget.type = SOH_MOD_MENU_CHECKBOX;
    widget.label = "Indonesian Language";
    widget.cvar = REDEMAKE_CVAR_INDONESIAN;
    widget.tooltip =
        "Adds Indonesian to Settings > General > Language. Dialog text becomes Indonesian; text without a "
        "translation stays English. Applies from the next launch.";
    widget.defaultInt = 1;
    sApi->RegisterMenuWidget(&widget);

    if (!SOH_MOD_API_HAS(sApi, RegisterLanguage)) {
        if (SOH_MOD_API_HAS(sApi, Log)) {
            sApi->Log("[ReDemake] host has no RegisterLanguage; Indonesian language unavailable");
        }
        return;
    }
    if (CVarGetInteger(REDEMAKE_CVAR_INDONESIAN, 1) == 0) {
        return;
    }
    SOHModLanguage indonesian = { sizeof(SOHModLanguage) };
    indonesian.key = "ind";
    indonesian.displayName = "Indonesian";
    indonesian.baseLanguage = LANGUAGE_ENG;
    indonesian.messageTable = ""; // table ships as text/ind/messages.json
    indonesian.wrapWidth = 285;
    if (!sApi->RegisterLanguage(&indonesian) && SOH_MOD_API_HAS(sApi, Log)) {
        sApi->Log("[ReDemake] Indonesian message table did not load; language entry hidden");
    }
}

SOH_MOD_EXPORT void ModInit(void) {
    if (sApi == NULL || !SOH_MOD_API_HAS(sApi, RegisterMenuWidget) || !SOH_MOD_API_HAS(sApi, RegisterMenuSidebar)) {
        return;
    }
    sApi->RegisterMenuSidebar(RM_SECTION, RM_SIDEBAR, "gMods.ReDemake.MenuSidebar", 1);

    SOHModMenuWidget widget = { sizeof(SOHModMenuWidget) };
    widget.section = RM_SECTION;
    widget.sidebar = RM_SIDEBAR;
    widget.column = 0; // columns are 0-based; 1 is rejected on a one-column sidebar
    widget.type = SOH_MOD_MENU_CHECKBOX;
    widget.label = "ReDemake Pause Menu (1.2.0)";
    widget.cvar = CVAR_PAUSE;
    widget.defaultInt = 1;
    widget.tooltip = "Shipwright-Android ReDemake tabs around the pause pages. L/R switches tabs.";
    sApi->RegisterMenuWidget(&widget);
    SOHModMenuWidget pages = { sizeof(SOHModMenuWidget) };
    pages.section = RM_SECTION;
    pages.sidebar = RM_SIDEBAR;
    pages.column = 0;
    pages.type = SOH_MOD_MENU_CHECKBOX;
    pages.label = "Halaman ReDemake penuh";
    pages.cvar = CVAR_PAGES;
    pages.defaultInt = 1;
    pages.tooltip = "Turn off to use the game's own pause pages if something looks broken.";
    sApi->RegisterMenuWidget(&pages);
    RegisterIndonesian();

    if (!SOH_MOD_API_HAS(sApi, RegisterPauseReplacement)) {
        return;
    }
    SOHModPauseReplacement pause = { sizeof(SOHModPauseReplacement) };
    pause.key = "redemake.tabbed";
    pause.label = "ReDemake pause";
    pause.enabledCvar = CVAR_PAUSE;
    pause.enabledDefault = 1;
    pause.onOpen = OnOpen;
    pause.onClose = OnClose;
    pause.onUpdate = OnUpdate;
    pause.onDraw = OnDraw;
    bool registered = sApi->RegisterPauseReplacement(&pause);
    if (SOH_MOD_API_HAS(sApi, Log)) {
        sApi->Log(registered ? "[ReDemake] 1.2.0 pause registered" : "[ReDemake] 1.2.0 pause registration failed");
    }
}
