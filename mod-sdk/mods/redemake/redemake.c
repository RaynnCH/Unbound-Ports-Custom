// ReDemake mod: the Shipwright-Android (gameplay-overhaul-933) ReDemake
// feature set as a .o2r mod on the thin Unboundr host. Settings live in the
// ReDemake menu tab right after Enhancements, one sidebar per topic, each
// feature gated by its own CVar. Pause pages are the 933 kaleido code
// (z_kaleido_*.c, symbols prefixed rm_).
#include "soh/ModApi/ModApi.h"
#include "redemake_menu.h"
#include "rm_compat.h"
#include "rm_chrome.h"
#include "macros.h"
#include "functions.h"
#include "variables.h"

#include <libultraship/bridge/consolevariablebridge.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define REDEMAKE_CVAR_ENABLED "gMods.ReDemake.Enabled"
#define REDEMAKE_CVAR_INDONESIAN "gMods.ReDemake.IndonesianLanguage"
#define CVAR_PAUSE "gMods.ReDemake.PauseMenu"

static const SOHModApi* sApi;

void ReDemakeQoL_Init(const SOHModApi* api);
void RedemakeHudJournal_Init(const SOHModApi* api);
void ReDemakeAdaptiveResolution_Init(const SOHModApi* api);
void ReDemakeMicOcarina_Init(const SOHModApi* api);
void RedemakeTouch_Init(const SOHModApi* api);
void ReDemakeSprint_Init(const SOHModApi* api);

static const char* const sRequiredHooks[] = {
    "OnActorUpdate",     "OnPlayerUpdate", "OnInterfaceDrawEnd", "OnPlayerFilterInput",
    "OnKaleidoInput",    "OnCameraResolveView", "OnGameFrameUpdate",
    /* OnOcarinaResolveInput/OnOcarinaResolveSongMatch are deliberately not
     * required: MicOcarina guards them with HasHook so the mod still loads
     * on an older host. */
};
static const SOHModRequirements sRequirements = { sizeof(SOHModRequirements), sRequiredHooks,
                                                  sizeof(sRequiredHooks) / sizeof(sRequiredHooks[0]) };

SOH_MOD_EXPORT void ModSetApi(const SOHModApi* api) {
    sApi = api;
}

SOH_MOD_EXPORT const SOHModRequirements* ModGetRequirements(void) {
    return &sRequirements;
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

// Map sidebar Settings entry: open the host menu (933 SohGui_ToggleMenuFromPause).
void RM_ToggleSettings(void) {
    if (SOH_MOD_API_HAS(sApi, ToggleHostMenu)) {
        sApi->ToggleHostMenu();
    } else if (SOH_MOD_API_HAS(sApi, Log)) {
        sApi->Log("[ReDemake] host has no ToggleHostMenu; Settings entry unavailable");
    }
}

bool RedemakeJournal_IsOpen(void);

static void OnOpen(PlayState* play) {
    (void)play;
    sLoggedDraw = false;
    sFullPages = CVarGetInteger(CVAR_PAGES, 1) != 0;
    if (sFullPages) {
        sSavedTabbed = CVarGetInteger(CVAR_TABBED_933, 0);
        CVarSetInteger(CVAR_TABBED_933, 1);
        sApi->PauseSetHudOffset(-240, SOH_PAUSE_HUD_HIDE_ALL);
        RM_PauseOpen(play);
    } else {
        sApi->PauseSetHudOffset(RM_HUD_OFFSET, SOH_PAUSE_HUD_HIDE_RUPEES);
        RM_ChromeInit();
    }
}

void RM_PauseTouchPoll(PlayState* play);
void RM_PauseTouchPublish(PlayState* play);
void RM_PauseTouchInit(const SOHModApi* api);

static void OnClose(PlayState* play) {
    RM_PauseTouchPublish(NULL);
    (void)play;
    if (sFullPages) {
        CVarSetInteger(CVAR_TABBED_933, sSavedTabbed);
    }
    sApi->PauseSetHudOffset(0, 0);
}

static bool OnUpdate(PlayState* play, Input* input) {
    // Tab keys: BTN_R/BTN_L (933 tabbed) and BTN_Z, the vanilla page-left key
    // the touch "L" button sends (host HandlePageToggles is skipped while a
    // replacement is active, so Z must be handled here or touch L is dead).
    // Gamepad LB/RB are C-Left/C-Right carriers in the ReDemake preset, so
    // they are read raw; their C press is cleared or the item page would
    // also equip on the same frame.
    static uint32_t sRawPadPrev;
    uint32_t raw = SOH_MOD_API_HAS(sApi, GetGamepadButtons) ? sApi->GetGamepadButtons(0) : 0;
    uint32_t rawPress = raw & ~sRawPadPrev;
    s32 dir = 0;
    s32 i;

    sRawPadPrev = raw;
    if (play->pauseCtx.state != 6) {
        return false;
    }
    RM_PauseTouchPoll(play);
    if (RedemakeJournal_IsOpen()) {
        return false; // Journal nav/B-close runs in its OnKaleidoInput hook
    }
    // Raw LB/RB only with their C-carrier press, so a shoulder held from
    // gameplay does not switch tabs on the first pause frame.
    if (CHECK_BTN_ALL(input->press.button, BTN_R) ||
        ((rawPress & SOH_GAMEPAD_RB) != 0 && CHECK_BTN_ALL(input->press.button, BTN_CRIGHT))) {
        dir = 1;
    } else if (CHECK_BTN_ALL(input->press.button, BTN_L) || CHECK_BTN_ALL(input->press.button, BTN_Z) ||
               ((rawPress & SOH_GAMEPAD_LB) != 0 && CHECK_BTN_ALL(input->press.button, BTN_CLEFT))) {
        dir = -1;
    }
    if (dir == 0) {
        return sFullPages && RM_PauseUpdate(play);
    }
    if ((rawPress & (SOH_GAMEPAD_LB | SOH_GAMEPAD_RB)) != 0) {
        input->press.button &= ~(BTN_CLEFT | BTN_CRIGHT);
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
    RM_PauseTouchPublish(play);
    PauseContext* pauseCtx = &play->pauseCtx;
    u8 alpha = (pauseCtx->alpha > 255) ? 255 : (u8)pauseCtx->alpha;

    if (sFullPages) {
        // The 933 pages are cube faces viewed from pauseCtx->eye; the host
        // PauseSetPage only changes pageIndex, so pin the eye to the active
        // page's face or Items draws edge-on (black) and Map as a sliver.
        if (pauseCtx->state == 6 || pauseCtx->state == 7) {
            static const struct {
                s16 page;
                f32 x, z;
            } kEye[] = {
                { PAUSE_ITEM, 0.0f, 64.0f }, { PAUSE_MAP, -64.0f, 0.0f },
                { PAUSE_QUEST, 0.0f, -64.0f }, { PAUSE_EQUIP, 64.0f, 0.0f },
            };
            for (size_t i = 0; i < sizeof(kEye) / sizeof(kEye[0]); i++) {
                if (kEye[i].page == pauseCtx->pageIndex) {
                    pauseCtx->eye.x = kEye[i].x;
                    pauseCtx->eye.y = 0.0f;
                    pauseCtx->eye.z = kEye[i].z;
                    break;
                }
            }
        }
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
    widget.sidebar = sRmSidebar;
    widget.column = sRmColumn;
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

static void RegisterPause(void) {
    if (!SOH_MOD_API_HAS(sApi, RegisterPauseReplacement)) {
        return;
    }
    RM_PauseTouchInit(sApi);
    ReDemakeMenu_Place(RM_PAUSE, 0);
    SOHModMenuWidget widget = { sizeof(SOHModMenuWidget) };
    widget.section = RM_SECTION;
    widget.sidebar = sRmSidebar;
    widget.column = sRmColumn;
    widget.type = SOH_MOD_MENU_CHECKBOX;
    widget.label = "ReDemake Pause Menu";
    widget.cvar = CVAR_PAUSE;
    widget.defaultInt = 1;
    widget.tooltip = "Shipwright-Android ReDemake tabbed pause (Collection, Equipment, Items, Map). L/R switches tabs.";
    sApi->RegisterMenuWidget(&widget);
    SOHModMenuWidget pages = { sizeof(SOHModMenuWidget) };
    pages.section = RM_SECTION;
    pages.sidebar = sRmSidebar;
    pages.column = sRmColumn;
    pages.type = SOH_MOD_MENU_CHECKBOX;
    pages.label = "Halaman ReDemake penuh";
    pages.cvar = CVAR_PAGES;
    pages.defaultInt = 1;
    pages.tooltip = "Turn off to use the game's own pause pages if something looks broken.";
    sApi->RegisterMenuWidget(&pages);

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
        sApi->Log(registered ? "[ReDemake] pause registered" : "[ReDemake] pause registration failed");
    }
}

SOH_MOD_EXPORT void ModInit(void) {
    if (sApi == NULL || !SOH_MOD_API_HAS(sApi, RegisterMenuWidget) || !SOH_MOD_API_HAS(sApi, RegisterMenuSidebar)) {
        return;
    }
    // Registration order is the sidebar order inside the ReDemake tab. The
    // first sidebar creates the tab itself, anchored right after
    // Enhancements so the header reads Settings, Enhancements, ReDemake,
    // Randomizer, Network, Dev Tools.
    static const struct {
        const char* name;
        uint8_t columns;
    } kSidebars[] = {
        { RM_GENERAL, 2 }, { RM_CONTROLS, 2 }, { RM_HUD, 2 },   { RM_PAUSE, 1 },
        { RM_AIM, 2 },     { RM_OCARINA, 2 },  { RM_SPRINT, 1 }, { RM_GAMEPLAY, 1 },
    };
    for (size_t i = 0; i < sizeof(kSidebars) / sizeof(kSidebars[0]); i++) {
        if (i == 0 && SOH_MOD_API_HAS(sApi, RegisterMenuSidebarAt)) {
            sApi->RegisterMenuSidebarAt(RM_SECTION, kSidebars[i].name, RM_SIDEBAR_CVAR, kSidebars[i].columns,
                                        "Enhancements", true);
        } else {
            sApi->RegisterMenuSidebar(RM_SECTION, kSidebars[i].name, RM_SIDEBAR_CVAR, kSidebars[i].columns);
        }
    }
    ReDemakeMenu_Place(RM_GENERAL, 0);
    SOHModMenuWidget enabled = { sizeof(SOHModMenuWidget) };
    enabled.section = RM_SECTION;
    enabled.sidebar = sRmSidebar;
    enabled.column = sRmColumn;
    enabled.type = SOH_MOD_MENU_CHECKBOX;
    enabled.label = "Enable ReDemake";
    enabled.cvar = REDEMAKE_CVAR_ENABLED;
    enabled.tooltip = "Master toggle for the ReDemake mod. Every ReDemake feature has its own toggle below.";
    enabled.defaultInt = 1;
    sApi->RegisterMenuWidget(&enabled);
    {
        SOHModMenuWidget group = { sizeof(SOHModMenuWidget) };
        group.section = RM_SECTION;
        group.sidebar = sRmSidebar;
        group.column = sRmColumn;
        group.type = SOH_MOD_MENU_SEPARATOR_TEXT;
        group.label = "General";
        sApi->RegisterMenuWidget(&group);
    }
    RegisterIndonesian();
    ReDemakeQoL_Init(sApi);
    RedemakeHudJournal_Init(sApi);
    ReDemakeAdaptiveResolution_Init(sApi);
    ReDemakeMicOcarina_Init(sApi);
    RedemakeTouch_Init(sApi);
    ReDemakeSprint_Init(sApi);
    RegisterPause();
    if (SOH_MOD_API_HAS(sApi, Log)) {
        sApi->Log("[ReDemake] 2.2.0 mod loaded; settings in the ReDemake menu tab");
    }
}
