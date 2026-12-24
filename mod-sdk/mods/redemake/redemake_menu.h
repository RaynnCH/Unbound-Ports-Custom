// Placement of every ReDemake setting: its own top-level "ReDemake" menu tab,
// one sidebar per topic. Call ReDemakeMenu_Place() before adding widgets.
#ifndef REDEMAKE_MENU_H
#define REDEMAKE_MENU_H

#include <stdint.h>

#define RM_SECTION "ReDemake"
#define RM_SIDEBAR_CVAR "gMods.ReDemake.MenuSidebar"
#define RM_GENERAL "General"
#define RM_CONTROLS "Controls"
#define RM_HUD "HUD & Journal"
#define RM_PAUSE "Pause & Map"
#define RM_AIM "Third Person Aim"
#define RM_SPRINT "Sprint"
#define RM_OCARINA "Ocarina"
#define RM_GAMEPLAY "Gameplay"

static const char* sRmSidebar = RM_GENERAL;
static uint8_t sRmColumn = 0;

static inline void ReDemakeMenu_Place(const char* sidebar, uint8_t column) {
    sRmSidebar = sidebar;
    sRmColumn = column;
}

#endif
