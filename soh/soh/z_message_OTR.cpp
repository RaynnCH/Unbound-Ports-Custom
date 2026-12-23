#include "z_message_OTR.h"
#include <libultraship/libultraship.h>
#include "soh/resource/type/Scene.h"
#include "soh/ModApi/Languages/ModLanguages.h"
#include "soh/ModApi/ModQuests/ModQuests.h"
#include "soh/unbound/UnboundJson.h"
#include "soh/unbound/UnboundSchema.h"
#include <ship/utils/StringHelper.h>
#include "global.h"
#include "vt.h"
#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/Context.h>
#include <ship/resource/ResourceManager.h>

#include "soh/resource/type/Text.h"

extern "C" {
#include <message_data_static.h>
}

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <array>
#include <deque>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" MessageTableEntry* sNesMessageEntryTablePtr;
extern "C" MessageTableEntry* sGerMessageEntryTablePtr;
extern "C" MessageTableEntry* sFraMessageEntryTablePtr;
extern "C" MessageTableEntry* sJpnMessageEntryTablePtr;
extern "C" MessageTableEntry* sStaffMessageEntryTablePtr;
extern "C" float sFontWidths[144];
extern "C" char* _message_0xFFFC_nes;

namespace {

namespace K = SOH::Unbound::Schema;

constexpr uint16_t kTerminatorId = 0xFFFF;
constexpr char kMessageEnd = '\x02';

enum MessageLanguage { MSG_NES, MSG_GER, MSG_FRA, MSG_JPN, MSG_STAFF, MSG_LANGUAGE_COUNT };

struct LanguageSpec {
    MessageLanguage language;
    std::string jsonName;
    std::string folder;
    std::string baseFile;
    std::string altBaseFile;
    uint16_t firstId;
    uint16_t wrapWidth = 0; // mod languages only: reflow width, 0 = as written
    bool dynamic = false;   // registered by a mod (ModApi/Languages)
};

const LanguageSpec kLanguages[MSG_LANGUAGE_COUNT] = {
    { MSG_NES, "eng", "text/nes_message_data_static", "text/nes_message_data_static/nes_message_data_static",
      "text/nes_message_data_static/ntsc_nes_message_data_static", 0x0001 },
    { MSG_GER, "ger", "text/ger_message_data_static", "text/ger_message_data_static/ger_message_data_static", "",
      0x0001 },
    { MSG_FRA, "fra", "text/fra_message_data_static", "text/fra_message_data_static/fra_message_data_static", "",
      0x0001 },
    { MSG_JPN, "jpn", "text/jpn_message_data_static", "text/jpn_message_data_static/jpn_message_data_static", "",
      0x0001 },
    { MSG_STAFF, "staff", "text/staff_message_data_static", "text/staff_message_data_static/staff_message_data_static",
      "", 0x0500 },
};

// ---------------------------------------------------------------------------------------------------------------
// Mod-language text reflow (wrapWidth > 0)
//
// A translation written with line breaks for a wider text box than the one the renderer draws runs past the
// right edge. When such a table is loaded each overflowing line is wrapped at a space, the remainder is pushed
// onto the following line, and anything that no longer fits in the box is moved into a new box. Text that
// already fits is left byte-for-byte as the translator wrote it.
// ---------------------------------------------------------------------------------------------------------------
struct ReflowTok {
    std::string bytes;
    float w = 0;
    bool space = false;
};
using ReflowLine = std::vector<ReflowTok>;

int ReflowArgLen(uint8_t c) {
    switch (c) {
        case 0x05: case 0x06: case 0x0C: case 0x0E: case 0x13: case 0x14: case 0x1E:
            return 1;
        case 0x07: case 0x11: case 0x12:
            return 2;
        case 0x15:
            return 3;
        default:
            return 0;
    }
}

bool ReflowIsTerminator(uint8_t c) {
    return c == 0x02 || c == 0x04 || c == 0x07 || c == 0x0A || c == 0x0B || c == 0x0C;
}

// Codes whose on-screen layout we can't predict; a box containing one is never touched.
bool ReflowIsUnsafe(uint8_t c) {
    return c == 0x06 || c == 0x10 || c == 0x15 || c == 0x1B || c == 0x1C || c == 0x1D || c == 0x1E;
}

float ReflowLineWidth(const ReflowLine& l) {
    float w = 0;
    for (auto& t : l)
        w += t.w;
    return w;
}

std::string ReflowSegment(const std::vector<ReflowLine>& in, float limit, int cap) {
    std::vector<ReflowLine> lines = in;
    bool changed = false;

    for (size_t i = 0; i < lines.size(); i++) {
        while (ReflowLineWidth(lines[i]) > limit) {
            // last space that keeps the head inside the limit; if none fits, break at the first space
            int best = -1;
            float w = 0;
            for (size_t k = 0; k < lines[i].size(); k++) {
                if (lines[i][k].space && w <= limit) {
                    best = (int)k;
                }
                w += lines[i][k].w;
                if (w > limit && best >= 0) {
                    break;
                }
            }
            if (best < 0) {
                for (size_t k = 1; k + 1 < lines[i].size(); k++) {
                    if (lines[i][k].space) {
                        best = (int)k;
                        break;
                    }
                }
            }
            if (best <= 0) {
                break; // a single over-long word; nothing sensible to do
            }
            ReflowLine tail(lines[i].begin() + best + 1, lines[i].end());
            lines[i].erase(lines[i].begin() + best, lines[i].end());
            // drop trailing spaces on the head
            while (!lines[i].empty() && lines[i].back().space)
                lines[i].pop_back();
            changed = true;

            if (i + 1 < lines.size() && !lines[i + 1].empty()) {
                ReflowTok sp;
                sp.bytes = " ";
                sp.w = sFontWidths[0];
                sp.space = true;
                tail.push_back(sp);
                tail.insert(tail.end(), lines[i + 1].begin(), lines[i + 1].end());
                lines[i + 1] = tail;
            } else {
                lines.insert(lines.begin() + i + 1, tail);
            }
            if (tail.empty()) {
                break;
            }
            break; // continue the loop on the next line
        }
    }

    if (!changed) {
        return {};
    }

    std::string out;
    char color = '@';
    for (size_t i = 0; i < lines.size(); i++) {
        if (i > 0) {
            if ((int)i >= cap && ((int)i % cap) == 0) {
                out += '\x04';
                if (color != '@') {
                    out += '\x05';
                    out += color;
                }
            } else {
                out += '\x01';
            }
        }
        for (size_t k = 0; k < lines[i].size(); k++) {
            const auto& t = lines[i][k];
            if (t.bytes.size() == 2 && t.bytes[0] == '\x05') {
                color = t.bytes[1];
            }
            out += t.bytes;
        }
    }
    return out;
}

std::string ReflowMessage(const std::string& msg, float limit) {
    // Split into box segments. Each segment keeps its terminator (and the terminator's arguments).
    std::string out;
    size_t pos = 0;
    bool any = false;

    while (pos < msg.size()) {
        std::vector<ReflowLine> lines(1);
        std::string trailer;
        std::string raw;
        bool unsafe = false;
        int origLines = 1;
        std::string carriedColorFix;

        while (pos < msg.size()) {
            uint8_t c = (uint8_t)msg[pos];
            if (c >= 0x20) {
                pos++; // printable character: consume it (forgetting this looped forever)
            }
            if (c < 0x20) {
                int n = ReflowArgLen(c);
                std::string code = msg.substr(pos, 1 + n);
                pos += 1 + n;
                if (ReflowIsTerminator(c)) {
                    trailer = code;
                    raw += code;
                    break;
                }
                raw += code;
                if (c == 0x01) {
                    lines.emplace_back();
                    origLines++;
                    continue;
                }
                if (ReflowIsUnsafe(c)) {
                    unsafe = true;
                }
                ReflowTok t;
                t.bytes = code;
                if (c == 0x0F) {
                    t.w = 48; // player name
                } else if (c >= 0x16 && c <= 0x19) {
                    t.w = 60; // timers / scores
                } else if (c == 0x1F) {
                    t.w = 60;
                }
                lines.back().push_back(t);
            } else {
                ReflowTok t;
                t.bytes = std::string(1, (char)c);
                t.space = (c == ' ');
                t.w = (c - ' ' < 144) ? sFontWidths[c - ' '] : 8.0f;
                // A lost box break can leave a sentence end glued to the next word ("...semalam.Pastikan").
                if (!lines.back().empty() && c >= 'A' && c <= 'Z') {
                    const auto& prev = lines.back().back();
                    if (prev.bytes.size() == 1 && (prev.bytes[0] == '.' || prev.bytes[0] == '!' || prev.bytes[0] == '?') &&
                        lines.back().size() >= 2) {
                        const auto& before = lines.back()[lines.back().size() - 2];
                        if (before.bytes.size() == 1 && before.bytes[0] >= 'a' && before.bytes[0] <= 'z') {
                            ReflowTok sp;
                            sp.bytes = " ";
                            sp.w = sFontWidths[0];
                            sp.space = true;
                            lines.back().push_back(sp);
                            raw += ' ';
                        }
                    }
                }
                lines.back().push_back(t);
                raw += (char)c;
            }
        }

        bool tooWide = false;
        for (auto& l : lines) {
            if (ReflowLineWidth(l) > limit) {
                tooWide = true;
            }
        }

        std::string body;
        if (!unsafe && tooWide) {
            int cap = std::max(3, origLines);
            body = ReflowSegment(lines, limit, cap);
        }
        if (!body.empty()) {
            out += body;
            out += trailer;
            any = true;
        } else {
            out += raw;
        }
    }
    return any ? out : msg;
}

// The deque keeps c_str() pointers stable across growth.
struct MessageTable {
    std::deque<std::string> storage;
    std::vector<MessageTableEntry> entries;
    std::unordered_map<uint16_t, size_t> index;
    bool loaded = false;

    void Set(uint16_t id, uint8_t typePos, std::string bytes, uint16_t wrapWidth = 0) {
        if (id == kTerminatorId) {
            return;
        }
        if (wrapWidth > 0) {
            bytes = ReflowMessage(bytes, (float)wrapWidth);
        }
        if (bytes.empty() || bytes.back() != kMessageEnd) {
            bytes.push_back(kMessageEnd);
        }
        storage.push_back(std::move(bytes));
        const std::string& owned = storage.back();

        MessageTableEntry entry;
        entry.textId = id;
        entry.typePos = typePos;
        entry.segment = owned.c_str();
        entry.msgSize = static_cast<u32>(owned.size());

        auto it = index.find(id);
        if (it != index.end()) {
            entries[it->second] = entry;
        } else {
            index[id] = entries.size();
            entries.push_back(entry);
        }
    }

    void Set(const SOH::MessageEntry& msg, uint16_t wrapWidth = 0) {
        Set(msg.id, (uint8_t)((msg.textboxType << 4) | msg.textboxYPos), msg.msg, wrapWidth);
    }

    MessageTableEntry* Find(uint16_t id) {
        auto it = index.find(id);
        return it == index.end() ? nullptr : &entries[it->second];
    }

    MessageTableEntry* Finalize() {
        MessageTableEntry terminator = { kTerminatorId, 0, nullptr, 0 };
        entries.push_back(terminator);
        loaded = true;
        return entries.data();
    }
};

std::array<MessageTable, MSG_LANGUAGE_COUNT> sTables;
std::map<std::string, MessageTable> sDynamicTables;
// The previous tables live until the next reload: a message on screen may still point into them.
std::array<MessageTable, MSG_LANGUAGE_COUNT> sPreviousTables;
std::map<std::string, MessageTable> sPreviousDynamicTables;
bool sInitialized = false;

std::shared_ptr<SOH::Text> LoadTextResource(const std::string& path) {
    return std::static_pointer_cast<SOH::Text>(
        Ship::Context::GetRawInstance()->GetResourceManager()->LoadResource(path));
}

bool LoadJsonBase(MessageTable& table, const LanguageSpec& spec);

bool LoadBase(MessageTable& table, const LanguageSpec& spec) {
    if (spec.dynamic) {
        // A mod language's binary table first, then text/<key>/messages.json
        // applies on top as a per-mod delta instead of replacing the whole
        // translation. Either source alone is enough.
        bool loaded = false;
        if (!spec.baseFile.empty()) {
            auto file = LoadTextResource(spec.baseFile);
            if (file != nullptr) {
                for (const auto& msg : file->messages) {
                    table.Set(msg, spec.wrapWidth);
                }
                loaded = !table.entries.empty();
            }
        }
        if (LoadJsonBase(table, spec)) {
            loaded = true;
        }
        return loaded;
    }
    if (LoadJsonBase(table, spec)) {
        return true;
    }

    auto file = LoadTextResource(spec.baseFile);
    if (file == nullptr && !spec.altBaseFile.empty()) {
        file = LoadTextResource(spec.altBaseFile);
    }
    if (file == nullptr) {
        return false;
    }
    for (const auto& msg : file->messages) {
        table.Set(msg);
    }
    if (table.entries.empty() || table.entries[0].textId != spec.firstId) {
        SPDLOG_WARN("[Unbound] {} does not start at message {:#06x}", spec.baseFile, spec.firstId);
    }
    return true;
}

void LoadOverrides(MessageTable& table, const LanguageSpec& spec) {
    auto files = Ship::Context::GetRawInstance()->GetResourceManager()->GetArchiveManager()->ListFiles(
        std::string("override/") + spec.folder + "/*");
    if (files == nullptr) {
        return;
    }
    for (const auto& path : *files) {
        if (ModQuests_IsPathAsleep(path.c_str())) {
            continue;
        }
        auto file = LoadTextResource(path);
        if (file == nullptr) {
            continue;
        }
        for (const auto& msg : file->messages) {
            table.Set(msg, spec.wrapWidth);
        }
    }
}

struct DecodedCodePoint {
    uint32_t value;
    size_t length;
};

DecodedCodePoint DecodeUtf8(const std::string& utf8, size_t i) {
    unsigned char c = utf8[i];
    size_t length = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
    if (length == 0 || i + length > utf8.size()) {
        return { 0, 0 };
    }
    uint32_t cp = length == 1 ? c : c & (0x7F >> length);
    for (size_t k = 1; k < length; k++) {
        unsigned char cont = utf8[i + k];
        if ((cont & 0xC0) != 0x80) {
            return { 0, 0 };
        }
        cp = (cp << 6) | (cont & 0x3F);
    }
    return { cp, length };
}

std::string JsonTextToBytes(const std::string& utf8, size_t& replaced) {
    constexpr char kReplacement = '?';
    std::string bytes;
    bytes.reserve(utf8.size());
    for (size_t i = 0; i < utf8.size();) {
        DecodedCodePoint cp = DecodeUtf8(utf8, i);
        if (cp.length == 0) {
            bytes.push_back(kReplacement);
            replaced++;
            i += 1;
        } else if (cp.value > 0xFF) {
            bytes.push_back(kReplacement);
            replaced++;
            i += cp.length;
        } else {
            bytes.push_back((char)cp.value);
            i += cp.length;
        }
    }
    return bytes;
}

bool ParseMessageId(const std::string& key, uint16_t& id) {
    int64_t parsed = 0;
    if (!SOH::Unbound::ParseIntString(key, parsed) || parsed < 0 || parsed >= kTerminatorId) {
        return false;
    }
    id = (uint16_t)parsed;
    return true;
}

void ApplyJsonMessage(MessageTable& table, const nlohmann::json& entry, uint16_t id, const std::string& path,
                      uint16_t wrapWidth = 0) {
    uint8_t box = (uint8_t)SOH::Unbound::ToInt(entry.value(K::kBox, nlohmann::json(0)));
    uint8_t ypos = (uint8_t)SOH::Unbound::ToInt(entry.value(K::kYPos, nlohmann::json(0)));
    size_t replaced = 0;
    std::string bytes = JsonTextToBytes(entry.at(K::kText).get<std::string>(), replaced);
    if (replaced > 0) {
        SPDLOG_WARN("[Unbound] {}: message {:#06x} has {} character(s) outside U+0000-U+00FF, written as '?'", path, id,
                    replaced);
    }
    table.Set(id, (uint8_t)((box << 4) | ypos), std::move(bytes), wrapWidth);
}

size_t ApplyJsonMessages(MessageTable& table, const nlohmann::json& messages, const std::string& path,
                         uint16_t wrapWidth = 0) {
    size_t count = 0;
    if (!messages.is_object()) {
        SPDLOG_ERROR("[Unbound] {}: \"messages\" must be an object keyed by id (SPEC.md §5)", path);
        return 0;
    }
    for (const auto& [key, entry] : messages.items()) {
        if (!entry.is_object() || (!key.empty() && key[0] == '$')) {
            continue;
        }
        uint16_t id = 0;
        if (!ParseMessageId(key, id)) {
            SPDLOG_ERROR("[Unbound] {}: message key \"{}\" is not an id in 0-65534; skipped", path, key);
            continue;
        }
        if (!entry.contains(K::kText) || !entry[K::kText].is_string()) {
            SPDLOG_ERROR("[Unbound] {}: message {} has no \"text\"; skipped", path, key);
            continue;
        }
        ApplyJsonMessage(table, entry, id, path, wrapWidth);
        count++;
    }
    return count;
}

bool LoadJsonBase(MessageTable& table, const LanguageSpec& spec) {
    std::string path = std::string(K::kMessagesPathPrefix) + spec.jsonName + K::kMessagesPathSuffix;
    nlohmann::json doc = SOH::Unbound::LoadMergedJson(path);
    if (!doc.is_object()) {
        return false;
    }
    try {
        size_t count =
            ApplyJsonMessages(table, doc.value(K::kMessages, nlohmann::json::object()), path, spec.wrapWidth);
        SPDLOG_INFO("[Unbound] {}: {} message(s)", path, count);
        return true;
    } catch (const std::exception& e) {
        SPDLOG_ERROR("[Unbound] {}: {}", path, e.what());
        return false;
    }
}

LanguageSpec DynamicSpec(const ModLanguageInfo& info) {
    LanguageSpec spec;
    spec.language = MSG_NES; // unused for dynamic tables
    spec.jsonName = info.key;
    spec.baseFile = info.messageTable;
    size_t slash = info.messageTable.rfind('/');
    spec.folder = slash == std::string::npos ? "text/" + info.key + "_message_data_static"
                                             : info.messageTable.substr(0, slash);
    spec.firstId = 0x0001;
    spec.wrapWidth = info.wrapWidth;
    spec.dynamic = true;
    return spec;
}

// Loads one registered mod language from the archives mounted now. A
// missing or unreadable table is not an error for the game: the language
// simply stays unloaded (hidden from Settings, base language used).
bool LoadDynamicTable(const ModLanguageInfo& info) {
    if (Ship::Context::GetRawInstance() == nullptr ||
        Ship::Context::GetRawInstance()->GetResourceManager() == nullptr) {
        return false;
    }
    LanguageSpec spec = DynamicSpec(info);
    MessageTable table;
    try {
        if (!LoadBase(table, spec)) {
            return false;
        }
        LoadOverrides(table, spec);
    } catch (...) {
        SPDLOG_WARN("[Unbound] mod language '{}' could not be loaded; base language will be used", info.key);
        return false;
    }
    if (table.entries.empty()) {
        return false;
    }
    table.Finalize();
    auto existing = sDynamicTables.find(info.key);
    if (existing != sDynamicTables.end()) {
        sPreviousDynamicTables[info.key] = std::move(existing->second);
    }
    sDynamicTables[info.key] = std::move(table);
    return true;
}

void PublishTables() {
    sNesMessageEntryTablePtr = sTables[MSG_NES].loaded ? sTables[MSG_NES].entries.data() : nullptr;
    sGerMessageEntryTablePtr = sTables[MSG_GER].loaded ? sTables[MSG_GER].entries.data() : nullptr;
    sFraMessageEntryTablePtr = sTables[MSG_FRA].loaded ? sTables[MSG_FRA].entries.data() : nullptr;
    sJpnMessageEntryTablePtr = sTables[MSG_JPN].loaded ? sTables[MSG_JPN].entries.data() : nullptr;
    sStaffMessageEntryTablePtr = sTables[MSG_STAFF].loaded ? sTables[MSG_STAFF].entries.data() : nullptr;

    MessageTableEntry* fffc = sTables[MSG_NES].loaded ? sTables[MSG_NES].Find(0xFFFC) : nullptr;
    _message_0xFFFC_nes = fffc != nullptr ? (char*)fffc->segment : nullptr;
}

} // namespace

extern "C" void OTRMessage_Init(void) {
    if (sInitialized) {
        return;
    }
    sInitialized = true;

    for (const auto& spec : kLanguages) {
        MessageTable& table = sTables[spec.language];
        if (LoadBase(table, spec)) {
            LoadOverrides(table, spec);
        }
    }
    for (auto& table : sTables) {
        if (!table.entries.empty()) {
            table.Finalize();
        }
    }
    PublishTables();
    // Languages registered before init (mods load after it in the normal
    // boot; this also covers a reload, where the registry already exists).
    for (const auto& info : ModLanguages_All()) {
        ModLanguages_SetLoaded(info.key, LoadDynamicTable(info));
    }
}

extern "C" bool OTRMessage_IsInitialized(void) {
    return sInitialized;
}

extern "C" bool OTRMessage_LoadDynamicLanguage(const char* key) {
    if (key == nullptr) {
        return false;
    }
    for (const auto& info : ModLanguages_All()) {
        if (info.key == key) {
            bool loaded = LoadDynamicTable(info);
            ModLanguages_SetLoaded(info.key, loaded);
            return loaded;
        }
    }
    return false;
}

extern "C" MessageTableEntry* OTRMessage_GetSelectedDynamicTable(int32_t* baseLanguageOut) {
    // CVAR_SETTING("Languages"), spelled out as in ModLanguages.cpp.
    int32_t setting = CVarGetInteger("gSettings.Languages", LANGUAGE_ENG);
    for (const auto& info : ModLanguages_All()) {
        if (info.setting == setting && info.loaded) {
            auto table = sDynamicTables.find(info.key);
            if (table != sDynamicTables.end() && table->second.loaded) {
                if (baseLanguageOut != nullptr) {
                    *baseLanguageOut = info.baseLanguage;
                }
                return table->second.entries.data();
            }
            return nullptr;
        }
    }
    return nullptr;
}

extern "C" void OTRMessage_Reload(void) {
    if (!sInitialized) {
        return;
    }
    sPreviousTables = std::move(sTables);
    sTables = {};
    sPreviousDynamicTables = std::move(sDynamicTables);
    sDynamicTables.clear();
    sInitialized = false;
    OTRMessage_Init();
}

extern "C" MessageTableEntry* OTRMessage_Find(MessageTableEntry* table, u16 textId) {
    for (auto& t : sTables) {
        if (t.loaded && t.entries.data() == table) {
            return t.Find(textId);
        }
    }
    for (auto& [key, t] : sDynamicTables) {
        if (t.loaded && t.entries.data() == table) {
            return t.Find(textId);
        }
    }
    return nullptr;
}
