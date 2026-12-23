#include "ModLanguages.h"

#include <cctype>
#include <string>
#include <vector>

#include <libultraship/bridge/consolevariablebridge.h>
#include <spdlog/spdlog.h>

#include "soh/z_message_OTR.h"

extern "C" {
#include "z64.h"
}

namespace {

// CVAR_SETTING("Languages"); spelled out so this file does not depend on
// the generated CVar prefix header.
constexpr const char* kLanguageCVar = "gSettings.Languages";
constexpr size_t kMaxModLanguages = 32;

std::vector<ModLanguageInfo> sLanguages;

bool IsValidKey(const std::string& key) {
    if (key.empty() || key.size() > 16) {
        return false;
    }
    for (char c : key) {
        if (!std::islower((unsigned char)c) && !std::isdigit((unsigned char)c) && c != '_' && c != '-') {
            return false;
        }
    }
    // Built-in table names are not up for registration.
    return key != "eng" && key != "ger" && key != "fra" && key != "jpn" && key != "nes" && key != "staff";
}

bool IsValidTablePath(const std::string& path) {
    return !path.empty() && path.front() != '/' && path.find("..") == std::string::npos;
}

ModLanguageInfo* FindByKey(const std::string& key) {
    for (auto& language : sLanguages) {
        if (language.key == key) {
            return &language;
        }
    }
    return nullptr;
}

const ModLanguageInfo* FindBySetting(int32_t setting) {
    for (const auto& language : sLanguages) {
        if (language.setting == setting) {
            return &language;
        }
    }
    return nullptr;
}

} // namespace

const std::vector<ModLanguageInfo>& ModLanguages_All() {
    return sLanguages;
}

void ModLanguages_SetLoaded(const std::string& key, bool loaded) {
    if (ModLanguageInfo* language = FindByKey(key)) {
        language->loaded = loaded;
    }
}

bool ModLanguages_Register(const SOHModLanguage* language) {
    if (language == nullptr || language->structSize < sizeof(SOHModLanguage) || language->key == nullptr ||
        language->displayName == nullptr || language->displayName[0] == '\0') {
        SPDLOG_ERROR("[ModLanguages] RegisterLanguage: incomplete language definition");
        return false;
    }
    std::string key = language->key;
    std::string table = language->messageTable != nullptr ? language->messageTable : "";
    if (!IsValidKey(key)) {
        SPDLOG_ERROR("[ModLanguages] RegisterLanguage: '{}' is not a usable language key", key);
        return false;
    }
    if (language->baseLanguage != LANGUAGE_ENG && language->baseLanguage != LANGUAGE_GER &&
        language->baseLanguage != LANGUAGE_FRA) {
        // Japanese runs a different textbox path; a table layered on it
        // cannot reuse the PAL message lookup this registry swaps.
        SPDLOG_ERROR("[ModLanguages] RegisterLanguage('{}'): baseLanguage must be LANGUAGE_ENG, GER or FRA", key);
        return false;
    }
    if (!table.empty() && !IsValidTablePath(table)) {
        SPDLOG_ERROR("[ModLanguages] RegisterLanguage('{}'): '{}' is not an archive path", key, table);
        return false;
    }
    if (ModLanguageInfo* existing = FindByKey(key)) {
        if (existing->displayName != language->displayName || existing->baseLanguage != language->baseLanguage ||
            existing->messageTable != table || existing->wrapWidth != language->wrapWidth) {
            SPDLOG_ERROR("[ModLanguages] RegisterLanguage('{}'): already registered with a different definition",
                         key);
            return false;
        }
        return existing->loaded || !OTRMessage_IsInitialized();
    }
    if (sLanguages.size() >= kMaxModLanguages) {
        SPDLOG_ERROR("[ModLanguages] RegisterLanguage('{}'): too many mod languages", key);
        return false;
    }

    ModLanguageInfo info;
    info.key = key;
    info.displayName = language->displayName;
    info.messageTable = table;
    info.baseLanguage = language->baseLanguage;
    info.setting = LANGUAGE_MAX + (int32_t)sLanguages.size();
    info.wrapWidth = language->wrapWidth;
    sLanguages.push_back(info);

    if (!OTRMessage_IsInitialized()) {
        // OTRMessage_Init loads every registered language when it runs.
        return true;
    }
    bool loaded = OTRMessage_LoadDynamicLanguage(key.c_str());
    ModLanguages_SetLoaded(key, loaded);
    if (!loaded) {
        SPDLOG_ERROR("[ModLanguages] RegisterLanguage('{}'): no message table loaded; entry stays hidden", key);
    }
    return loaded;
}

const char* ModLanguages_GetSelectedKey(void) {
    int32_t setting = CVarGetInteger(kLanguageCVar, LANGUAGE_ENG);
    switch (setting) {
        case LANGUAGE_ENG:
            return "eng";
        case LANGUAGE_GER:
            return "ger";
        case LANGUAGE_FRA:
            return "fra";
        case LANGUAGE_JPN:
            return "jpn";
        default:
            break;
    }
    const ModLanguageInfo* language = FindBySetting(setting);
    return (language != nullptr && language->loaded) ? language->key.c_str() : "eng";
}

int32_t ModLanguages_ResolveSetting(int32_t setting) {
    if (setting >= LANGUAGE_ENG && setting < LANGUAGE_MAX) {
        return setting;
    }
    const ModLanguageInfo* language = FindBySetting(setting);
    return (language != nullptr && language->loaded) ? language->baseLanguage : LANGUAGE_ENG;
}

bool ModLanguages_IsLoadedSetting(int32_t setting) {
    const ModLanguageInfo* language = FindBySetting(setting);
    return language != nullptr && language->loaded;
}

uint32_t ModLanguages_GetCount(void) {
    return (uint32_t)sLanguages.size();
}

bool ModLanguages_GetAt(uint32_t index, int32_t* settingOut, const char** keyOut, const char** displayNameOut,
                        bool* loadedOut) {
    if (index >= sLanguages.size()) {
        return false;
    }
    const ModLanguageInfo& language = sLanguages[index];
    if (settingOut != nullptr) {
        *settingOut = language.setting;
    }
    if (keyOut != nullptr) {
        *keyOut = language.key.c_str();
    }
    if (displayNameOut != nullptr) {
        *displayNameOut = language.displayName.c_str();
    }
    if (loadedOut != nullptr) {
        *loadedOut = language.loaded;
    }
    return true;
}
