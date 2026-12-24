#ifndef RM_COMPAT933_H
#define RM_COMPAT933_H
#include <stdbool.h>
/* Build definitions the game target has and mod targets do not. */
#ifndef CVAR_PREFIX_COSMETIC
#define CVAR_PREFIX_COSMETIC "gCosmetics"
#endif
#ifndef CVAR_PREFIX_ENHANCEMENT
#define CVAR_PREFIX_ENHANCEMENT "gEnhancements"
#endif
#ifndef CVAR_PREFIX_SETTING
#define CVAR_PREFIX_SETTING "gSettings"
#endif
#ifndef CVAR_PREFIX_GENERAL
#define CVAR_PREFIX_GENERAL "gGeneral"
#endif
#ifndef CVAR_PREFIX_DEVELOPER_TOOLS
#define CVAR_PREFIX_DEVELOPER_TOOLS "gDeveloperTools"
#endif
#ifndef LOG_LEVEL_GAME_PRINTS
#define LOG_LEVEL_GAME_PRINTS 0
#endif
#include "rm_prefix.h"
#include "z64.h"
#ifndef LANGUAGE_INDONESIAN_SETTING
#define LANGUAGE_INDONESIAN_SETTING 5
#endif
int TouchMenu_Enabled(void);
int TouchMenu_PauseActive(void);
void TouchMenu_ClearPointers(void);
void RM_HostEquip(PlayState* play, s32 target, u16 item, u16 slot);
void RM_PauseOpen(PlayState* play);
bool RM_PauseUpdate(PlayState* play);
#endif
