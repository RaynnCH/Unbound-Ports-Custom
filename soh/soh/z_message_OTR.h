#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "z64.h"
#include "message_data_static.h"

#ifdef __cplusplus
extern "C" {
#endif

void OTRMessage_Init(void);
bool OTRMessage_IsInitialized(void);

// SOH [Unbound] rebuilds the tables from the archives mounted now (a mod quest's world changed).
void OTRMessage_Reload(void);

MessageTableEntry* OTRMessage_Find(MessageTableEntry* table, u16 textId);

// Mod languages (ModApi/Languages): loads (or reloads) one registered
// language's table from the archives mounted now. False when no source
// loaded; the language then stays out of the Settings menu.
bool OTRMessage_LoadDynamicLanguage(const char* key);

// The selected mod language's table, or NULL when a built-in language is
// selected or the selected mod language is not loaded. When non-NULL,
// *baseLanguageOut (if given) receives the LANGUAGE_* it layers on, whose
// table is the per-id fallback.
MessageTableEntry* OTRMessage_GetSelectedDynamicTable(int32_t* baseLanguageOut);

#ifdef __cplusplus
}
#endif
