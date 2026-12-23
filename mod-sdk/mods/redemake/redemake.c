// ReDemake mod skeleton: proves the host loads redemake.o2r and that feature
// toggles live in the mod, not the APK. Each ported feature adds one widget
// here and gates its hooks on its own CVar.
#include "soh/ModApi/ModApi.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define REDEMAKE_CVAR_ENABLED "gMods.ReDemake.Enabled"

static const SOHModApi* sApi;
static const SOHModRequirements sRequirements = { sizeof(SOHModRequirements), NULL, 0 };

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
        sApi->RegisterMenuSidebar("Enhancements", "ReDemake", NULL, 1);
    }
    SOHModMenuWidget enabled = { sizeof(SOHModMenuWidget) };
    enabled.section = "Enhancements";
    enabled.sidebar = "ReDemake";
    enabled.type = SOH_MOD_MENU_CHECKBOX;
    enabled.label = "Enable ReDemake";
    enabled.cvar = REDEMAKE_CVAR_ENABLED;
    enabled.tooltip = "Master toggle for the ReDemake mod. Feature toggles appear here as they are ported.";
    enabled.defaultInt = 1;
    sApi->RegisterMenuWidget(&enabled);
    if (SOH_MOD_API_HAS(sApi, Log)) {
        sApi->Log("[ReDemake] mod loaded; toggles under Enhancements > ReDemake");
    }
}
