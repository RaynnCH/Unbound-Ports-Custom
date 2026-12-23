// ReDemake mod skeleton: proves the host loads redemake.o2r and that feature
// toggles live in the mod, not the APK. Each ported feature adds one widget
// here and gates its hooks on its own CVar.
#include "soh/ModApi/ModApi.h"
#include "redemake_menu.h"

#include <libultraship/bridge/consolevariablebridge.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define REDEMAKE_CVAR_ENABLED "gMods.ReDemake.Enabled"
#define REDEMAKE_CVAR_INDONESIAN "gMods.ReDemake.IndonesianLanguage"

static const SOHModApi* sApi;

void ReDemakeQoL_Init(const SOHModApi* api);
void RedemakeHudJournal_Init(const SOHModApi* api);
void ReDemakeAdaptiveResolution_Init(const SOHModApi* api);
void ReDemakeMicOcarina_Init(const SOHModApi* api);
void RedemakeTouch_Init(const SOHModApi* api);
void RedemakePauseMap_Init(const SOHModApi* api);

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
    if (CVarGetInteger(REDEMAKE_CVAR_ENABLED, 1) == 0 || CVarGetInteger(REDEMAKE_CVAR_INDONESIAN, 1) == 0) {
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
    if (sApi == NULL || !SOH_MOD_API_HAS(sApi, RegisterMenuWidget)) {
        return;
    }
    if (!SOH_MOD_API_HAS(sApi, RegisterMenuSidebar)) {
        return;
    }
    // Registration order is the sidebar order inside the ReDemake tab.
    static const struct {
        const char* name;
        uint8_t columns;
    } kSidebars[] = {
        { RM_GENERAL, 2 }, { RM_CONTROLS, 2 }, { RM_HUD, 2 },      { RM_PAUSE, 1 },
        { RM_AIM, 2 },     { RM_OCARINA, 2 },  { RM_GAMEPLAY, 1 },
    };
    for (size_t i = 0; i < sizeof(kSidebars) / sizeof(kSidebars[0]); i++) {
        sApi->RegisterMenuSidebar(RM_SECTION, kSidebars[i].name, RM_SIDEBAR_CVAR, kSidebars[i].columns);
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
    RedemakePauseMap_Init(sApi);
    if (SOH_MOD_API_HAS(sApi, Log)) {
        sApi->Log("[ReDemake] mod loaded; settings in the ReDemake menu tab");
    }
}
