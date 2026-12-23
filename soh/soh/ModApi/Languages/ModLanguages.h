#ifndef SOH_MOD_API_MOD_LANGUAGES_H
#define SOH_MOD_API_MOD_LANGUAGES_H

#include <stdbool.h>
#include <stdint.h>

// A language a mod adds to Settings > General > Language.
//
// The host allocates the setting value dynamically (>= LANGUAGE_MAX, in
// registration order); mods never pick or store it. The game itself keeps
// running as baseLanguage (a LANGUAGE_* value, so nothing indexed by
// language can go out of range) and only the message table is swapped:
// ids missing from the registered table fall back, per id, to the base
// language's table, mod overrides included.
//
// messageTable is the archive path of a binary message table in the mod's
// own .o2r (e.g. "text/ind_message_data_static/ind_message_data_static"),
// or NULL to ship only text/<key>/messages.json. When both exist the
// binary table loads first and the JSON applies on top as a per-mod delta,
// then override/<folder>/* files apply last, as for the built-in
// languages. Registration fails when no source loads, so the menu entry
// only ever appears for a table that is really there.
//
// wrapWidth 0 leaves text byte-for-byte as written. Above 0, the host
// reflows each message at load time so no line is wider than wrapWidth
// font units: overflowing lines wrap at a space and text that no longer
// fits the box moves into a new box. Boxes using control codes whose
// layout cannot be predicted are left untouched.
typedef struct {
    uint32_t structSize;
    const char* key;          // "ind": permanent, used in asset paths
    const char* displayName;  // "Indonesian": the Settings combobox entry
    int32_t baseLanguage;     // LANGUAGE_ENG/GER/FRA the game runs as
    const char* messageTable; // archive path, or NULL for JSON only
    uint16_t wrapWidth;       // 0 = no reflow
} SOHModLanguage;

#ifdef __cplusplus
extern "C" {
#endif

bool ModLanguages_Register(const SOHModLanguage* language);
// Key of the language the player selected: "eng"/"ger"/"fra"/"jpn" for the
// built-ins, the registered key for a mod language, "eng" when the stored
// setting names a language that is not loaded.
const char* ModLanguages_GetSelectedKey(void);

// Host-internal: resolve a stored Languages setting to the LANGUAGE_* the
// game runs as. Built-ins pass through; a loaded mod language resolves to
// its base; anything else (unknown, negative, mod removed) is LANGUAGE_ENG.
int32_t ModLanguages_ResolveSetting(int32_t setting);
bool ModLanguages_IsLoadedSetting(int32_t setting);
uint32_t ModLanguages_GetCount(void);
bool ModLanguages_GetAt(uint32_t index, int32_t* settingOut, const char** keyOut, const char** displayNameOut,
                        bool* loadedOut);

#ifdef __cplusplus
}

#include <string>
#include <vector>

struct ModLanguageInfo {
    std::string key;
    std::string displayName;
    std::string messageTable;
    int32_t baseLanguage = 0;
    int32_t setting = -1;
    uint16_t wrapWidth = 0;
    bool loaded = false;
};

// Host-internal registry, in registration (setting value) order.
const std::vector<ModLanguageInfo>& ModLanguages_All();
void ModLanguages_SetLoaded(const std::string& key, bool loaded);
#endif

#endif
