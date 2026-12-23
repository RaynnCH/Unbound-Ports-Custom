// ReDemake mod skeleton: proves the host loads redemake.o2r and that feature
// toggles live in the mod, not the APK. Each ported feature adds one widget
// here and gates its hooks on its own CVar.
#include "soh/ModApi/ModApi.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define REDEMAKE_CVAR_ENABLED "gMods.ReDemake.Enabled"

static const SOHModApi* sApi;

void ReDemakeQoL_Init(const SOHModApi* api);
void RedemakeHudJournal_Init(const SOHModApi* api);

static const char* const sRequiredHooks[] = {
    "OnActorUpdate", "OnPlayerUpdate", "OnInterfaceDrawEnd",
    "OnPlayerFilterInput", "OnKaleidoInput", "OnCameraResolveView",
};
static const SOHModRequirements sRequirements = { sizeof(SOHModRequirements), sRequiredHooks,
                                                  sizeof(sRequiredHooks) / sizeof(sRequiredHooks[0]) };

SOH_MOD_EXPORT void ModSetApi(const SOHModApi* api) {
    sApi = api;
}

SOH_MOD_EXPORT const SOHModRequirements* ModGetRequirements(void) {
    return &sRequirements;
}

SOH_MOD_EXPORT void ModInit(void) {
    if (sApi == NULL || !SOH_MOD_API_HAS(sApi, RegisterMenuWidget)) {
        return;
    }
    if (SOH_MOD_API_HAS(sApi, RegisterMenuSidebar)) {
        // The host rejects a NULL selection CVar; use the Enhancements
        // section's own selection CVar, as the built-in Missing Link mod does.
        sApi->RegisterMenuSidebar("Enhancements", "ReDemake", "gSettings.Menu.EnhancementsSidebarSection", 1);
    }
    SOHModMenuWidget enabled = { sizeof(SOHModMenuWidget) };
    enabled.section = "Enhancements";
    enabled.sidebar = "ReDemake";
    enabled.type = SOH_MOD_MENU_CHECKBOX;
    enabled.label = "Enable ReDemake";
    enabled.cvar = REDEMAKE_CVAR_ENABLED;
    enabled.tooltip = "Master toggle for the ReDemake mod. Every ReDemake feature has its own toggle below.";
    enabled.defaultInt = 1;
    sApi->RegisterMenuWidget(&enabled);
    ReDemakeQoL_Init(sApi);
    RedemakeHudJournal_Init(sApi);
    if (SOH_MOD_API_HAS(sApi, Log)) {
        sApi->Log("[ReDemake] mod loaded; toggles under Enhancements > ReDemake");
    }
}
