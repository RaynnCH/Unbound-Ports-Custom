// ReDemake: the Shipwright-Android (build/gameplay-overhaul-933) pause menu,
// compiled into a mod. The z_kaleido_*.c files are that code; this file only
// connects it to the host's pause replacement.
#include "soh/ModApi/ModApi.h"
#include "rm_compat.h"
#include "z_kaleido_scope.h"

#include <libultraship/bridge/consolevariablebridge.h>
#include <stddef.h>

#define RM_SECTION "ReDemake"
#define RM_SIDEBAR "Pause Menu"
#define CVAR_TABBED "gEnhancements.TabbedPauseMenu"

#define REDEMAKE_CVAR_INDONESIAN "gMods.ReDemake.IndonesianLanguage"

void rm_KaleidoScope_Draw(PlayState* play);
static const SOHModApi* sApi;

SOH_MOD_EXPORT void ModSetApi(const SOHModApi* api) {
    sApi = api;
}

void RM_HostEquip(PlayState* play, s32 target, u16 item, u16 slot) {
    sApi->PauseEquipItem(play, (uint8_t)(target + 1), item, slot);
}

static void OnOpen(PlayState* play) {
    sApi->PauseSetHudOffset(-240, SOH_PAUSE_HUD_HIDE_C_BUTTONS | SOH_PAUSE_HUD_HIDE_RUPEES);
    RM_PauseOpen(play);
}

static void OnClose(PlayState* play) {
    (void)play;
    sApi->PauseSetHudOffset(0, 0);
}

static bool OnUpdate(PlayState* play, Input* input) {
    (void)input;
    return RM_PauseUpdate(play);
}

static void OnDraw(PlayState* play) {
    KaleidoScope_Draw(play);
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
    widget.column = 1;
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
    widget.column = 1;
    widget.type = SOH_MOD_MENU_CHECKBOX;
    widget.label = "ReDemake Pause Menu";
    widget.cvar = CVAR_TABBED;
    widget.tooltip = "The tabbed pause menu from Shipwright-Android ReDemake.";
    sApi->RegisterMenuWidget(&widget);
    RegisterIndonesian();

    if (!SOH_MOD_API_HAS(sApi, RegisterPauseReplacement)) {
        return;
    }
    SOHModPauseReplacement pause = { sizeof(SOHModPauseReplacement) };
    pause.key = "redemake.tabbed";
    pause.label = "ReDemake pause";
    pause.enabledCvar = CVAR_TABBED;
    pause.onOpen = OnOpen;
    pause.onClose = OnClose;
    pause.onUpdate = OnUpdate;
    pause.onDraw = OnDraw;
    sApi->RegisterPauseReplacement(&pause);
}
