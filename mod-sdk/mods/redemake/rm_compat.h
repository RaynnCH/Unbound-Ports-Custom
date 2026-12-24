#ifndef RM_COMPAT_H
#define RM_COMPAT_H
#include <stdbool.h>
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
