#ifndef RM_COMPAT_H
#define RM_COMPAT_H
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
#include "z64.h"
#ifndef LANGUAGE_INDONESIAN_SETTING
#define LANGUAGE_INDONESIAN_SETTING 5
#endif
#endif
