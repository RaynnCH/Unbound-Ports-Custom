#include "QuestLog.h"

#include <imgui.h>
#include <libultraship/bridge/consolevariablebridge.h>
#include "soh/cvar_prefixes.h"
#include "soh/Enhancements/RemakeControls/RemakeControls.h"
#include "soh/Enhancements/controls/TouchHud.h"
#include "libultraship/libultra/controller.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

extern "C" {
#include "z64.h"
#include "macros.h"
#include "variables.h"
#include "functions.h"
extern PlayState* gPlayState;
void KaleidoScope_RequestPage(int page);
}

namespace {
constexpr const char* kEnabled = CVAR_ENHANCEMENT("QuestLog.Enabled");
constexpr const char* kPause = CVAR_ENHANCEMENT("QuestLog.PauseMap");
constexpr const char* kToast = CVAR_ENHANCEMENT("QuestLog.Toast");
constexpr const char* kLang = CVAR_ENHANCEMENT("QuestLog.Language"); // 0 English, 1 Indonesian, 2 follow the game language

struct Step {
    const char* titleEn;
    const char* titleId;
    const char* hintEn;
    const char* hintId;
    bool (*done)();
    int group; // > 0: steps with the same group can be done in any order
};

bool Quest(int q) {
    return CHECK_QUEST_ITEM(q) != 0;
}
bool HasItem(int item) {
    for (size_t i = 0; i < ARRAY_COUNT(gSaveContext.inventory.items); i++) {
        if (gSaveContext.inventory.items[i] == item) {
            return true;
        }
    }
    return false;
}
bool Event(int flag) {
    return Flags_GetEventChkInf(flag) != 0;
}
bool IsAdultProgress() {
    return Event(EVENTCHKINF_PULLED_MASTER_SWORD_FROM_PEDESTAL) || LINK_IS_ADULT;
}
bool AllStones() {
    return Quest(QUEST_KOKIRI_EMERALD) && Quest(QUEST_GORON_RUBY) && Quest(QUEST_ZORA_SAPPHIRE);
}

// Each "done" also becomes true once a later milestone is reached, so skipped steps never block the log.
bool DoneSword() {
    return CHECK_OWNED_EQUIP(EQUIP_TYPE_SWORD, EQUIP_INV_SWORD_KOKIRI) || Quest(QUEST_KOKIRI_EMERALD) ||
           IsAdultProgress();
}
bool DoneShield() {
    return CHECK_OWNED_EQUIP(EQUIP_TYPE_SHIELD, EQUIP_INV_SHIELD_DEKU) || Quest(QUEST_KOKIRI_EMERALD) ||
           IsAdultProgress();
}
bool DoneDekuTree() {
    return Quest(QUEST_KOKIRI_EMERALD) || IsAdultProgress();
}
bool DoneOcarina() {
    return HasItem(ITEM_OCARINA_FAIRY) || HasItem(ITEM_OCARINA_TIME) || IsAdultProgress();
}
bool DoneLullaby() {
    return Quest(QUEST_SONG_LULLABY) || AllStones() || IsAdultProgress();
}
bool DoneGoron() {
    return Quest(QUEST_GORON_RUBY) || IsAdultProgress();
}
bool DoneZora() {
    return Quest(QUEST_ZORA_SAPPHIRE) || IsAdultProgress();
}
bool DoneSongTime() {
    return Quest(QUEST_SONG_TIME) || IsAdultProgress();
}
bool DoneMasterSword() {
    return IsAdultProgress();
}
bool DoneForest() {
    return Quest(QUEST_MEDALLION_FOREST);
}
bool DoneFire() {
    return Quest(QUEST_MEDALLION_FIRE);
}
bool DoneWater() {
    return Quest(QUEST_MEDALLION_WATER);
}
bool DoneShadow() {
    return Quest(QUEST_MEDALLION_SHADOW);
}
bool DoneSpirit() {
    return Quest(QUEST_MEDALLION_SPIRIT);
}
bool DoneLight() {
    return Quest(QUEST_MEDALLION_LIGHT) || (Quest(QUEST_MEDALLION_SHADOW) && Quest(QUEST_MEDALLION_SPIRIT) &&
                                            Event(EVENTCHKINF_RAINBOW_BRIDGE_BUILT));
}
bool DoneFinal() {
    return false; // the last objective stays until the credits
}

const Step kSteps[] = {
    { "Find the Kokiri Sword", "Cari Kokiri Sword",
      "Explore Kokiri Forest. The Kokiri Sword is in a chest in the forest, on a high ledge you reach by climbing. "
      "Mido will not let you pass without a sword and shield.",
      "Jelajahi Kokiri Forest. Kokiri Sword ada di dalam peti di hutan, di tebing tinggi yang dicapai dengan memanjat. "
      "Mido tidak akan mengizinkanmu lewat tanpa pedang dan perisai.",
      DoneSword, 0 },
    { "Get the Deku Shield", "Ambil Deku Shield",
      "Buy a Deku Shield at the Kokiri Shop in Kokiri Forest (40 rupees).",
      "Beli Deku Shield di Kokiri Shop, Kokiri Forest (40 rupee).", DoneShield, 0 },
    { "Enter the Great Deku Tree", "Masuk ke Great Deku Tree",
      "With sword and shield, show them to Mido and go north to the Great Deku Tree. Talk to him, enter and finish the "
      "dungeon to get the Kokiri Emerald.",
      "Dengan pedang dan perisai, tunjukkan ke Mido lalu pergi ke utara menuju Great Deku Tree. Bicara dengannya, masuk dan "
      "selesaikan dungeon untuk mendapat Kokiri Emerald.",
      DoneDekuTree, 0 },
    { "Meet Saria and get the Fairy Ocarina", "Temui Saria dan ambil Fairy Ocarina",
      "Leave Kokiri Forest through the Lost Woods bridge on the east side. Saria waits there and gives you the Fairy "
      "Ocarina.",
      "Tinggalkan Kokiri Forest lewat jembatan Lost Woods di sisi timur. Saria menunggumu di sana dan memberikan "
      "Fairy Ocarina.",
      DoneOcarina, 0 },
    { "Meet Princess Zelda", "Temui Putri Zelda",
      "Cross Hyrule Field north to Hyrule Castle Town. Go through the town to the castle courtyard to meet Zelda and "
      "learn Zelda's Lullaby.",
      "Seberangi Hyrule Field ke utara menuju Hyrule Castle Town. Lewati kota menuju halaman kastil untuk bertemu Zelda "
      "dan mempelajari Zelda's Lullaby.",
      DoneLullaby, 0 },
    { "Get the Goron's Ruby", "Ambil Goron's Ruby",
      "Go to Kakariko Village, then up the Death Mountain trail (show Zelda's Letter to the guard at the gate). Reach "
      "Goron City and beat Dodongo's Cavern for the Goron's Ruby.",
      "Pergi ke Kakariko Village, lalu naik jalur Death Mountain (tunjukkan Zelda's Letter ke penjaga gerbang). Capai "
      "Goron City dan kalahkan Dodongo's Cavern untuk Goron's Ruby.",
      DoneGoron, 1 },
    { "Get the Zora's Sapphire", "Ambil Zora's Sapphire",
      "Follow the river from Hyrule Field to Zora's River, then Zora's Domain. Play Zelda's Lullaby for Ruto's Letter "
      "and finish Jabu-Jabu's Belly for the Zora's Sapphire.",
      "Ikuti sungai dari Hyrule Field ke Zora's River lalu Zora's Domain. Mainkan Zelda's Lullaby untuk Ruto's Letter "
      "dan selesaikan Jabu-Jabu's Belly untuk Zora's Sapphire.",
      DoneZora, 1 },
    { "Open the Door of Time", "Buka Door of Time",
      "With all three Spiritual Stones, return to Hyrule Castle Town and run to the drawbridge. Zelda gives you the "
      "Ocarina of Time and the Song of Time. Then go to the Temple of Time.",
      "Dengan ketiga Spiritual Stone, kembali ke Hyrule Castle Town dan lari ke jembatan gantung. Zelda memberimu "
      "Ocarina of Time dan Song of Time. Lalu pergi ke Temple of Time.",
      DoneSongTime, 0 },
    { "Pull the Master Sword", "Cabut Master Sword",
      "In the Temple of Time, place the three stones on the altar, play the Song of Time and pull the Master Sword.",
      "Di Temple of Time, letakkan ketiga batu di altar, mainkan Song of Time dan cabut Master Sword.",
      DoneMasterSword, 0 },
    { "Forest Temple", "Forest Temple",
      "As adult, go to Sacred Forest Meadow through the Lost Woods. Sheik teaches the Minuet of Forest. Beat the Forest "
      "Temple for the Forest Medallion.",
      "Sebagai dewasa, pergi ke Sacred Forest Meadow lewat Lost Woods. Sheik mengajarkan Minuet of Forest. Kalahkan "
      "Forest Temple untuk Forest Medallion.",
      DoneForest, 2 },
    { "Fire Temple", "Fire Temple",
      "Climb Death Mountain to the crater. Sheik teaches the Bolero of Fire. Beat the Fire Temple in Goron City's "
      "mountain for the Fire Medallion.",
      "Naik Death Mountain ke kawah. Sheik mengajarkan Bolero of Fire. Kalahkan Fire Temple untuk Fire Medallion.",
      DoneFire, 2 },
    { "Water Temple", "Water Temple",
      "Go to Lake Hylia. Sheik teaches the Serenade of Water in Zora's Domain area (Ice Cavern helps). Beat the Water "
      "Temple at the bottom of the lake for the Water Medallion.",
      "Pergi ke Lake Hylia. Sheik mengajarkan Serenade of Water. Kalahkan Water Temple di dasar danau untuk Water "
      "Medallion.",
      DoneWater, 2 },
    { "Shadow Temple", "Shadow Temple",
      "Needs the Forest, Fire and Water Medallions. Go to the Kakariko graveyard for the Nocturne of Shadow, then beat "
      "the Shadow Temple (you need the Lens of Truth from the well).",
      "Butuh Forest, Fire, dan Water Medallion. Pergi ke kuburan Kakariko untuk Nocturne of Shadow, lalu kalahkan "
      "Shadow Temple (butuh Lens of Truth dari sumur).",
      DoneShadow, 3 },
    { "Spirit Temple", "Spirit Temple",
      "Go through Gerudo Valley and the Gerudo Fortress to the Desert Colossus. Learn the Requiem of Spirit and beat "
      "the Spirit Temple.",
      "Lewati Gerudo Valley dan Gerudo Fortress menuju Desert Colossus. Pelajari Requiem of Spirit dan kalahkan Spirit "
      "Temple.",
      DoneSpirit, 3 },
    { "Light Medallion", "Light Medallion",
      "Return to the Temple of Time. Rauru gives you the Light Medallion and Zelda the Light Arrows once the Shadow and "
      "Spirit Medallions are yours.",
      "Kembali ke Temple of Time. Rauru memberi Light Medallion dan Zelda memberi Light Arrow setelah Shadow dan "
      "Spirit Medallion kamu miliki.",
      DoneLight, 0 },
    { "Ganon's Castle", "Ganon's Castle",
      "Take Link to Ganon's Castle over the rainbow bridge, clear the six trials and face Ganondorf.",
      "Pergi ke Ganon's Castle lewat jembatan pelangi, selesaikan enam cobaan dan hadapi Ganondorf.", DoneFinal, 0 },
};
constexpr int kStepCount = static_cast<int>(sizeof(kSteps) / sizeof(kSteps[0]));

int sCurrent = -1;
std::string sOthers; // names of other steps available now (same group)
float sToastTime = 0.0f;
int sLastShown = -2;

bool Usable() {
    return CVarGetInteger(kEnabled, 0) != 0 && gPlayState != nullptr && !IS_RANDO &&
           gSaveContext.gameMode == GAMEMODE_NORMAL;
}

// The Journal entries in the pause sidebar / TabbedRemake rail are always shown,
// so explicitly opening the Journal must work even when the Quest Log
// toggle (which only controls the objective card and toast) is off.
// Gating the explicit open on kEnabled made Journal a dead button that
// only highlighted. Randomizer saves stay excluded: the guide is built
// from vanilla story progress.
bool JournalUsable() {
    return gPlayState != nullptr && !IS_RANDO && gSaveContext.gameMode == GAMEMODE_NORMAL;
}

bool Indonesian() {
    // 0 English, 1 Indonesian, 2 follow the game language (Settings > General > Language)
    const int mode = CVarGetInteger(kLang, 0);
    if (mode == 2) {
        return false; // Unbound has no Indonesian game language; pick it explicitly in the menu
    }
    return mode == 1;
}

const char* Title(const Step& s) {
    return Indonesian() ? s.titleId : s.titleEn;
}
const char* Hint(const Step& s) {
    return Indonesian() ? s.hintId : s.hintEn;
}

void Refresh() {
    sCurrent = -1;
    sOthers.clear();
    for (int i = 0; i < kStepCount; i++) {
        if (!kSteps[i].done()) {
            sCurrent = i;
            break;
        }
    }
    if (sCurrent >= 0 && kSteps[sCurrent].group > 0) {
        for (int j = sCurrent + 1; j < kStepCount; j++) {
            if (kSteps[j].group == kSteps[sCurrent].group && !kSteps[j].done()) {
                if (!sOthers.empty()) {
                    sOthers += ", ";
                }
                sOthers += Title(kSteps[j]);
            }
        }
    }
}

void DrawWrapped(ImDrawList* dl, ImVec2 pos, float fs, float wrap, ImU32 col, const char* text, float* outH) {
    ImFont* font = ImGui::GetFont();
    ImVec2 sz = font->CalcTextSizeA(fs, 100000.0f, wrap, text);
    dl->AddText(font, fs, ImVec2(pos.x + 1, pos.y + 1), IM_COL32(0, 0, 0, 200), text, nullptr, wrap);
    dl->AddText(font, fs, pos, col, text, nullptr, wrap);
    *outH = sz.y;
}

// Panel: a rounded dark card with the title, the hint and the other options.
float DrawCard(ImDrawList* dl, ImVec2 mn, float w, float alpha, bool compact, float scale = 1.0f,
               bool measureOnly = false) {
    const Step& s = kSteps[sCurrent];
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float H = vp->Size.y;
    const float fs = std::max(10.0f, H * 0.032f * scale);
    const float pad = fs * 0.8f;
    const float wrap = w - pad * 2.0f;
    ImFont* font = ImGui::GetFont();

    const char* head = Indonesian() ? "Tujuan" : "Objective";
    const char* alsoHead = Indonesian() ? "Juga tersedia: " : "Also available: ";
    std::string also = sOthers.empty() ? std::string() : (std::string(alsoHead) + sOthers);

    float hHead = fs * 0.85f;
    float hTitle = font->CalcTextSizeA(fs * 1.15f, 100000.0f, wrap, Title(s)).y;
    float hHint = compact ? 0.0f : font->CalcTextSizeA(fs * 0.9f, 100000.0f, wrap, Hint(s)).y;
    float hAlso = (compact || also.empty()) ? 0.0f : font->CalcTextSizeA(fs * 0.85f, 100000.0f, wrap, also.c_str()).y;
    float total = pad * 2.0f + hHead + hTitle + (hHint > 0 ? hHint + pad * 0.4f : 0) + (hAlso > 0 ? hAlso + pad * 0.4f : 0);

    if (measureOnly) {
        return total;
    }
    const int a = static_cast<int>(255.0f * alpha);
    const ImVec2 mx(mn.x + w, mn.y + total);
    dl->AddRectFilled(mn, mx, IM_COL32(12, 14, 20, static_cast<int>(215.0f * alpha)), fs * 0.6f);
    dl->AddRect(mn, mx, IM_COL32(255, 214, 120, static_cast<int>(200.0f * alpha)), fs * 0.6f, 0, fmaxf(1.5f, fs * 0.1f));

    float y = mn.y + pad;
    float h;
    dl->AddText(font, fs * 0.85f, ImVec2(mn.x + pad, y), IM_COL32(255, 214, 120, a), head);
    y += hHead;
    DrawWrapped(dl, ImVec2(mn.x + pad, y), fs * 1.15f, wrap, IM_COL32(255, 255, 255, a), Title(s), &h);
    y += h;
    if (!compact) {
        y += pad * 0.4f;
        DrawWrapped(dl, ImVec2(mn.x + pad, y), fs * 0.9f, wrap, IM_COL32(225, 225, 225, a), Hint(s), &h);
        y += h;
        if (!also.empty()) {
            y += pad * 0.4f;
            DrawWrapped(dl, ImVec2(mn.x + pad, y), fs * 0.85f, wrap, IM_COL32(170, 200, 255, a), also.c_str(), &h);
        }
    }
    return total;
}

// ---- Side quests (shown in the Journal) ----
struct Side {
    const char* titleEn;
    const char* titleId;
    const char* hintEn;
    const char* hintId;
    bool (*done)();
    void (*progress)(char* out, size_t n); // optional "x / y" text
};

int SongCount() {
    int n = 0;
    for (int q = QUEST_SONG_MINUET; q <= QUEST_SONG_STORMS; q++) {
        n += Quest(q) ? 1 : 0;
    }
    return n;
}
int HeartPieces() {
    return (gSaveContext.inventory.questItems & 0xF0000000) >> 28;
}
bool SideEpona() {
    return Event(EVENTCHKINF_EPONA_OBTAINED);
}
bool SideSkulltulas() {
    return gSaveContext.inventory.gsTokens >= 100;
}
bool SideHearts() {
    return false; // always in progress: pieces keep coming until every one is found
}
bool SideMasks() {
    return Event(EVENTCHKINF_PAID_BACK_BUNNY_HOOD_FEE);
}
bool SideGerudoCard() {
    return Quest(QUEST_GERUDO_CARD);
}
bool SideBiggoron() {
    return gSaveContext.bgsFlag != 0 || CHECK_OWNED_EQUIP(EQUIP_TYPE_SWORD, EQUIP_INV_SWORD_BIGGORON);
}
bool SideSongs() {
    return SongCount() >= 12;
}
void ProgSkulltulas(char* o, size_t n) {
    snprintf(o, n, "%d / 100", gSaveContext.inventory.gsTokens);
}
void ProgHearts(char* o, size_t n) {
    snprintf(o, n, "%d / 4", HeartPieces());
}
void ProgSongs(char* o, size_t n) {
    snprintf(o, n, "%d / 12", SongCount());
}

const Side kSide[] = {
    { "Get Epona", "Dapatkan Epona",
      "Lon Lon Ranch, south of Hyrule Castle Town. As a child, talk to Malon and learn Epona's Song with the "
      "Ocarina. As an adult, beat Ingo in the race to keep Epona.",
      "Lon Lon Ranch, di selatan Hyrule Castle Town. Saat kecil, bicara dengan Malon dan pelajari Epona's Song "
      "dengan Ocarina. Saat dewasa, kalahkan Ingo dalam balapan untuk mendapatkan Epona.",
      SideEpona, nullptr },
    { "Gold Skulltulas", "Gold Skulltula",
      "Gold Skulltulas appear on walls, mostly at night. Bring tokens to the cursed family in the House of Skulltula, "
      "Kakariko Village: rewards at 10, 20, 30, 40, 50 and 100 tokens.",
      "Gold Skulltula muncul di dinding, kebanyakan malam hari. Bawa token ke keluarga terkutuk di House of "
      "Skulltula, Kakariko Village: hadiah di 10, 20, 30, 40, 50 dan 100 token.",
      SideSkulltulas, ProgSkulltulas },
    { "Heart Pieces", "Heart Piece",
      "Four Heart Pieces make one new heart. They are hidden everywhere: in chests, minigames, trades and secret "
      "spots. Check each area again with new items.",
      "Empat Heart Piece menjadi satu hati baru. Tersembunyi di mana-mana: peti, minigame, tukar-menukar dan tempat "
      "rahasia. Periksa lagi tiap area dengan item baru.",
      SideHearts, ProgHearts },
    { "Learn all songs", "Pelajari semua lagu",
      "Twelve ocarina songs in total: from Saria, Zelda, Sheik, the windmill and more. Check the Quest page of the "
      "pause menu for which ones you are missing.",
      "Total dua belas lagu ocarina: dari Saria, Zelda, Sheik, kincir angin dan lainnya. Lihat halaman Quest di pause "
      "menu untuk melihat lagu yang belum kamu punya.",
      SideSongs, ProgSongs },
    { "Mask Trading", "Tukar Topeng",
      "Happy Mask Shop in Hyrule Castle Town (after receiving Zelda's Letter). Borrow masks, sell them to people "
      "around Hyrule, return and repay. The last one is the Bunny Hood.",
      "Happy Mask Shop di Hyrule Castle Town (setelah menerima Zelda's Letter). Pinjam topeng, jual ke orang-orang "
      "di Hyrule, kembali dan bayar. Yang terakhir adalah Bunny Hood.",
      SideMasks, nullptr },
    { "Gerudo Card", "Gerudo Card",
      "As an adult, free the four carpenters locked in the Gerudo Fortress. The Gerudo leader then gives you the "
      "Gerudo Card.",
      "Saat dewasa, bebaskan empat tukang kayu yang terkurung di Gerudo Fortress. Pemimpin Gerudo lalu memberimu "
      "Gerudo Card.",
      SideGerudoCard, nullptr },
    { "Biggoron's Sword", "Biggoron's Sword",
      "Adult trading sequence: it starts with the Pocket Egg and ends with Biggoron on Death Mountain Trail. Each "
      "item must be traded in time, so keep moving.",
      "Rantai tukar-menukar saat dewasa: dimulai dengan Pocket Egg dan berakhir pada Biggoron di Death Mountain "
      "Trail. Tiap item harus ditukar tepat waktu, jadi jangan menunda.",
      SideBiggoron, nullptr },
};
constexpr int kSideCount = static_cast<int>(sizeof(kSide) / sizeof(kSide[0]));

// ---- Journal (pause screen, Map page) ----
bool sJournalOpen = false;
bool sJournalExplicit = false; // opened from the pause sidebar/rail: show even if the Quest Log toggle is off
int sTab = 0;      // 0 main quest, 1 side quests, 2 ocarina songs
int sSel = 0;
float sScroll = 0.0f; // first visible row (fractional while dragging)
int sPrevPad = 0;

struct Row {
    const char* title;
    const char* hint;
    int state;        // 0 not yet, 1 current / available, 2 done
    char prog[24];
};

int BuildRows(Row* rows) {
    int n = 0;
    if (sTab == 0) {
        for (int i = 0; i < kStepCount; i++) {
            Row& r = rows[n++];
            r.title = Title(kSteps[i]);
            r.hint = Hint(kSteps[i]);
            const bool done = kSteps[i].done();
            const bool avail = !done && sCurrent >= 0 &&
                               (i == sCurrent || (kSteps[sCurrent].group > 0 && kSteps[i].group == kSteps[sCurrent].group));
            r.state = done ? 2 : (avail ? 1 : 0);
            r.prog[0] = 0;
        }
    } else if (sTab == 2) {
        // Ocarina songs: unlocked ones show their note glyphs, locked ones stay a silhouette.
        // Notes are generated from the game's own song table (the same source
        // the Song Menu and the matcher read), with the microphone note name
        // beside each button, so this list can never drift from the game.
        struct SongRow {
            const char* name;
            int questItem;
            int songId;
        };
        static const SongRow kSongRows[12] = {
            { "Minuet of Forest", QUEST_SONG_MINUET, OCARINA_SONG_MINUET },
            { "Bolero of Fire", QUEST_SONG_BOLERO, OCARINA_SONG_BOLERO },
            { "Serenade of Water", QUEST_SONG_SERENADE, OCARINA_SONG_SERENADE },
            { "Requiem of Spirit", QUEST_SONG_REQUIEM, OCARINA_SONG_REQUIEM },
            { "Nocturne of Shadow", QUEST_SONG_NOCTURNE, OCARINA_SONG_NOCTURNE },
            { "Prelude of Light", QUEST_SONG_PRELUDE, OCARINA_SONG_PRELUDE },
            { "Zelda's Lullaby", QUEST_SONG_LULLABY, OCARINA_SONG_LULLABY },
            { "Epona's Song", QUEST_SONG_EPONA, OCARINA_SONG_EPONAS },
            { "Saria's Song", QUEST_SONG_SARIA, OCARINA_SONG_SARIAS },
            { "Sun's Song", QUEST_SONG_SUN, OCARINA_SONG_SUNS },
            { "Song of Time", QUEST_SONG_TIME, OCARINA_SONG_TIME },
            { "Song of Storms", QUEST_SONG_STORMS, OCARINA_SONG_STORMS },
        };
        static char sSongHints[12][256];
        for (int i = 0; i < 12; i++) {
            Row& r = rows[n++];
            const bool learned = CHECK_QUEST_ITEM(kSongRows[i].questItem);
            r.title = learned ? kSongRows[i].name : "???";
            if (learned) {
                // Pitch first, wide-spaced like discs on a staff (the mic
                // sings these); N64 buttons are the secondary second line.
                // Zelda's Lullaby reads "B4    D5    A4    B4    D5    A4".
                const char* pitches[20];
                char buttonBufs[20][16];
                const char* buttons[20];
                int count = 0;
                for (int note = 0; note < 20; note++) {
                    const int pitch = sOcarinaSongNotes[kSongRows[i].songId][note].pitch;
                    const char* pitchName = nullptr;
                    int noteIndex = -1;
                    if (pitch == OCARINA_PITCH_D4) {
                        pitchName = "D4";
                        noteIndex = 0;
                    } else if (pitch == OCARINA_PITCH_F4) {
                        pitchName = "F4";
                        noteIndex = 1;
                    } else if (pitch == OCARINA_PITCH_A4) {
                        pitchName = "A4";
                        noteIndex = 2;
                    } else if (pitch == OCARINA_PITCH_B4) {
                        pitchName = "B4";
                        noteIndex = 3;
                    } else if (pitch == OCARINA_PITCH_D5) {
                        pitchName = "D5";
                        noteIndex = 4;
                    }
                    if (pitchName == nullptr) {
                        if (note > 0 && pitch == OCARINA_PITCH_NONE &&
                            sOcarinaSongNotes[kSongRows[i].songId][note].length > 20) {
                            break; // end of song (short NONE entries are pauses)
                        }
                        continue;
                    }
                    pitches[count] = pitchName;
                    // Second line: the button really bound to this note in
                    // the active ocarina preset (Auto HUD), not A/C names.
                    snprintf(buttonBufs[count], sizeof(buttonBufs[count]), "%s",
                             RemakeHud_NoteLabel(noteIndex, ""));
                    buttons[count] = buttonBufs[count];
                    count++;
                }
                char* out = sSongHints[i];
                size_t left = sizeof(sSongHints[i]);
                out[0] = '\0';
                for (int pass = 0; pass < 2; pass++) {
                    for (int note = 0; note < count; note++) {
                        const int written =
                            snprintf(out, left, "%s%s", note > 0 ? (pass == 0 ? "    " : "  ") : "",
                                     pass == 0 ? pitches[note] : buttons[note]);
                        if (written < 0 || static_cast<size_t>(written) >= left) {
                            break;
                        }
                        out += written;
                        left -= static_cast<size_t>(written);
                    }
                    if (pass == 0 && count > 0 && left > 1) {
                        const int written = snprintf(out, left, "\n");
                        if (written > 0 && static_cast<size_t>(written) < left) {
                            out += written;
                            left -= static_cast<size_t>(written);
                        }
                    }
                }
                r.hint = sSongHints[i];
            } else {
                r.hint = Indonesian() ? "Lagu ini belum dipelajari." : "This song has not been learned yet.";
            }
            r.state = learned ? 2 : 0;
            r.prog[0] = 0;
        }
    } else {
        for (int i = 0; i < kSideCount; i++) {
            Row& r = rows[n++];
            r.title = Indonesian() ? kSide[i].titleId : kSide[i].titleEn;
            r.hint = Indonesian() ? kSide[i].hintId : kSide[i].hintEn;
            r.state = kSide[i].done() ? 2 : 1;
            r.prog[0] = 0;
            if (kSide[i].progress != nullptr) {
                kSide[i].progress(r.prog, sizeof(r.prog));
            }
        }
    }
    return n;
}

bool Hit(ImVec2 mn, ImVec2 mx) {
    const ImVec2 m = ImGui::GetIO().MousePos;
    return m.x >= mn.x && m.x <= mx.x && m.y >= mn.y && m.y <= mx.y;
}

void DrawCheck(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    dl->AddLine(ImVec2(c.x - r * 0.55f, c.y), ImVec2(c.x - r * 0.1f, c.y + r * 0.45f), col, fmaxf(2.0f, r * 0.3f));
    dl->AddLine(ImVec2(c.x - r * 0.1f, c.y + r * 0.45f), ImVec2(c.x + r * 0.6f, c.y - r * 0.5f), col,
                fmaxf(2.0f, r * 0.3f));
}

// Button on the pause screen (top centre). Returns true when tapped / clicked.
bool DrawChip(ImDrawList* dl, ImVec2 mn, ImVec2 mx, const char* text, float fs) {
    const bool hover = Hit(mn, mx);
    dl->AddRectFilled(mn, mx, IM_COL32(12, 14, 20, hover ? 245 : 215), (mx.y - mn.y) * 0.5f);
    dl->AddRect(mn, mx, IM_COL32(255, 214, 120, 220), (mx.y - mn.y) * 0.5f, 0, 2.0f);
    ImFont* font = ImGui::GetFont();
    const ImVec2 ts = font->CalcTextSizeA(fs, 100000.0f, 0.0f, text);
    dl->AddText(font, fs, ImVec2((mn.x + mx.x - ts.x) * 0.5f, (mn.y + mx.y - ts.y) * 0.5f), IM_COL32(255, 255, 255, 255),
                text);
    return hover && ImGui::IsMouseClicked(0);
}

bool InRect(ImVec2 p, ImVec2 mn, ImVec2 mx) {
    return p.x >= mn.x && p.x <= mx.x && p.y >= mn.y && p.y <= mx.y;
}

// Native touch: while the Journal is open it owns the TouchMenu pointer/action queues (kaleido does not
// consume them), so taps and list swipes are handled here. Mouse handling below is unchanged.
struct JournalTouch {
    bool active = false;
    int id = -1;
    ImVec2 down{ 0, 0 };
    ImVec2 last{ 0, 0 };
    bool inList = false;
    bool dragged = false;
};
JournalTouch sTouch;

void HandleJournalTouch(ImVec2 origin, float W, float H, const ImVec2* tabMn, const ImVec2* tabMx, ImVec2 closeMn,
                        ImVec2 closeMx, ImVec2 lMin, ImVec2 lMax, float rowH, int visible, int count) {
    float nx, ny;
    int phase, id;
    while (TouchMenu_PollPointer(&nx, &ny, &phase, &id)) {
        if (!sJournalOpen) {
            continue; // drain only: the tap that closed the Journal must not leak into the pause menu
        }
        const ImVec2 p(origin.x + nx * W, origin.y + ny * H);
        if (phase == 0) { // down
            if (!sTouch.active) {
                sTouch = { true, id, p, p, InRect(p, lMin, lMax), false };
            }
        } else if (phase == 1) { // move
            if (sTouch.active && id == sTouch.id) {
                if (sTouch.inList && std::fabs(p.y - sTouch.down.y) > H * 0.01f) {
                    sTouch.dragged = true;
                }
                if (sTouch.dragged) {
                    sScroll -= (p.y - sTouch.last.y) / rowH;
                    sScroll = std::max(0.0f, std::min(static_cast<float>(std::max(0, count - visible)), sScroll));
                    // Selection follows the swipe, like D-pad navigation keeps it in view.
                    const int first = static_cast<int>(sScroll);
                    sSel = std::max(first, std::min(first + visible - 1, sSel));
                    sSel = std::max(0, std::min(count - 1, sSel));
                }
                sTouch.last = p;
            }
        } else if (phase == 2) { // up
            if (sTouch.active && id == sTouch.id) {
                if (!sTouch.dragged) {
                    if (InRect(sTouch.down, closeMn, closeMx) && InRect(p, closeMn, closeMx)) {
                        QuestLog_Close();
                    } else {
                        bool handled = false;
                        for (int t = 0; t < 3; t++) {
                            if (InRect(sTouch.down, tabMn[t], tabMx[t]) && InRect(p, tabMn[t], tabMx[t])) {
                                if (sTab != t) {
                                    sTab = t;
                                    sSel = 0;
                                    sScroll = 0.0f;
                                }
                                handled = true;
                            }
                        }
                        if (!handled && sTouch.inList && InRect(p, lMin, lMax)) {
                            const int row = static_cast<int>(std::floor(sScroll + (p.y - lMin.y) / rowH));
                            if (row >= 0 && row < count) {
                                sSel = row;
                            }
                        }
                    }
                }
                sTouch.active = false;
            }
        } else { // cancel
            if (sTouch.active && id == sTouch.id) {
                sTouch.active = false;
            }
        }
    }
}

void DrawJournal(ImDrawList* dl, ImVec2 origin, float W, float H) {
    ImGuiIO& io = ImGui::GetIO();
    const float fs = std::max(13.0f, H * 0.032f);
    ImFont* font = ImGui::GetFont();

    const ImVec2 pMin(origin.x + W * 0.08f, origin.y + H * 0.08f);
    const ImVec2 pMax(origin.x + W * 0.92f, origin.y + H * 0.90f);
    const float pad = fs * 0.9f;
    // Tabs + close geometry first, so touch taps can be resolved before drawing.
    const char* tabs[3] = { Indonesian() ? "Misi Utama" : "Main Quest", Indonesian() ? "Misi Sampingan" : "Side Quests", Indonesian() ? "Lagu Ocarina" : "Ocarina Songs" };
    const char* closeText = Indonesian() ? "Tutup" : "Close";
    const float ty = pMin.y + pad * 0.7f;
    ImVec2 tabMn[3], tabMx[3];
    float x = pMin.x + pad;
    for (int t = 0; t < 3; t++) {
        const ImVec2 ts = font->CalcTextSizeA(fs * 1.1f, 100000.0f, 0.0f, tabs[t]);
        tabMn[t] = ImVec2(x, ty);
        tabMx[t] = ImVec2(x + ts.x + pad * 1.4f, ty + ts.y + pad * 0.8f);
        x = tabMx[t].x + pad * 0.5f;
    }
    const ImVec2 closeTs = font->CalcTextSizeA(fs, 100000.0f, 0.0f, closeText);
    const ImVec2 closeMn(pMax.x - pad - closeTs.x - pad * 1.2f, ty);
    const ImVec2 closeMx(pMax.x - pad, ty + closeTs.y + pad * 0.8f);

    const float bodyTop = ty + fs * 1.1f + pad * 2.0f;
    const float bodyBot = pMax.y - pad;
    const float splitX = pMin.x + (pMax.x - pMin.x) * 0.42f;
    const float rowH = fs * 2.1f;
    const int visible = std::max(1, static_cast<int>((bodyBot - bodyTop) / rowH));
    const ImVec2 lMin(pMin.x + pad, bodyTop), lMax(splitX - pad * 0.5f, bodyBot);

    Row rows[32];
    int count = BuildRows(rows);
    sSel = std::max(0, std::min(count - 1, sSel));
    HandleJournalTouch(origin, W, H, tabMn, tabMx, closeMn, closeMx, lMin, lMax, rowH, visible, count);
    if (!sJournalOpen) {
        return; // closed by a tap or the contextual Back action
    }
    count = BuildRows(rows); // the tab may have changed
    sSel = std::max(0, std::min(count - 1, sSel));

    // Dim the page behind
    dl->AddRectFilled(origin, ImVec2(origin.x + W, origin.y + H), IM_COL32(0, 0, 0, 150));
    dl->AddRectFilled(pMin, pMax, IM_COL32(12, 14, 20, 238), fs * 0.8f);
    dl->AddRect(pMin, pMax, IM_COL32(255, 214, 120, 230), fs * 0.8f, 0, 3.0f);
    for (int t = 0; t < 3; t++) {
        const ImVec2 mn = tabMn[t], mx = tabMx[t];
        const bool active = sTab == t;
        dl->AddRectFilled(mn, mx, active ? IM_COL32(255, 214, 120, 255) : IM_COL32(60, 64, 78, 255), fs * 0.5f);
        dl->AddText(font, fs * 1.1f, ImVec2(mn.x + pad * 0.7f, mn.y + pad * 0.4f),
                    active ? IM_COL32(25, 20, 10, 255) : IM_COL32(230, 230, 230, 255), tabs[t]);
        if (Hit(mn, mx) && ImGui::IsMouseClicked(0) && sTab != t) {
            sTab = t;
            sSel = 0;
            sScroll = 0.0f;
        }
    }
    if (DrawChip(dl, closeMn, closeMx, closeText, fs)) {
        QuestLog_Close();
    }

    // List (left)
    if (Hit(lMin, lMax)) {
        sScroll -= io.MouseWheel;
        if (io.MouseDown[0] && !ImGui::IsMouseClicked(0)) {
            sScroll -= io.MouseDelta.y / rowH;
        }
    }
    // keep the selection in view when the pad moved it
    if (sSel < static_cast<int>(sScroll)) {
        sScroll = static_cast<float>(sSel);
    } else if (sSel >= static_cast<int>(sScroll) + visible) {
        sScroll = static_cast<float>(sSel - visible + 1);
    }
    sScroll = std::max(0.0f, std::min(static_cast<float>(std::max(0, count - visible)), sScroll));
    dl->PushClipRect(lMin, lMax, true);
    const int first = static_cast<int>(sScroll);
    for (int i = first; i < count && i < first + visible + 1; i++) {
        const float y0 = lMin.y + (static_cast<float>(i) - sScroll) * rowH;
        const ImVec2 mn(lMin.x, y0), mx(lMax.x, y0 + rowH - 4.0f);
        const Row& r = rows[i];
        const bool sel = i == sSel;
        dl->AddRectFilled(mn, mx, sel ? IM_COL32(70, 62, 36, 255) : IM_COL32(26, 28, 38, 255), fs * 0.4f);
        if (sel) {
            dl->AddRect(mn, mx, IM_COL32(255, 214, 120, 255), fs * 0.4f, 0, 2.0f);
        }
        const ImVec2 ic(mn.x + fs * 0.9f, (mn.y + mx.y) * 0.5f);
        if (r.state == 2) {
            DrawCheck(dl, ic, fs * 0.5f, IM_COL32(110, 220, 130, 255));
        } else if (r.state == 1) {
            dl->AddTriangleFilled(ImVec2(ic.x - fs * 0.25f, ic.y - fs * 0.4f), ImVec2(ic.x - fs * 0.25f, ic.y + fs * 0.4f),
                                  ImVec2(ic.x + fs * 0.45f, ic.y), IM_COL32(255, 214, 120, 255));
        } else {
            dl->AddCircle(ic, fs * 0.28f, IM_COL32(120, 120, 130, 255), 16, 2.0f);
        }
        const ImU32 col = r.state == 2 ? IM_COL32(150, 190, 155, 255)
                                       : (r.state == 1 ? IM_COL32(255, 255, 255, 255) : IM_COL32(150, 150, 160, 255));
        dl->AddText(font, fs, ImVec2(mn.x + fs * 1.9f, (mn.y + mx.y - fs) * 0.5f), col, r.title);
        if (Hit(lMin, lMax) && Hit(mn, mx) && ImGui::IsMouseClicked(0)) {
            sSel = i;
        }
    }
    dl->PopClipRect();

    // Details (right)
    const Row& r = rows[sSel];
    const float dx = splitX + pad * 0.5f;
    const float dw = pMax.x - pad - dx;
    float y = bodyTop;
    float h;
    DrawWrapped(dl, ImVec2(dx, y), fs * 1.35f, dw, IM_COL32(255, 255, 255, 255), r.title, &h);
    y += h + pad * 0.5f;
    const char* status;
    ImU32 sc;
    if (r.state == 2) {
        status = Indonesian() ? "Selesai" : "Completed";
        sc = IM_COL32(110, 220, 130, 255);
    } else if (r.state == 1) {
        status = Indonesian() ? "Sedang dikerjakan" : "In progress";
        sc = IM_COL32(255, 214, 120, 255);
    } else {
        status = Indonesian() ? "Belum tersedia" : "Not yet";
        sc = IM_COL32(150, 150, 160, 255);
    }
    dl->AddText(font, fs * 0.95f, ImVec2(dx, y), sc, status);
    if (r.prog[0] != 0) {
        char buf[48];
        snprintf(buf, sizeof(buf), "   %s", r.prog);
        const ImVec2 ts = font->CalcTextSizeA(fs * 0.95f, 100000.0f, 0.0f, status);
        dl->AddText(font, fs * 0.95f, ImVec2(dx + ts.x, y), IM_COL32(255, 255, 255, 255), buf);
    }
    y += fs * 1.0f + pad * 0.6f;
    DrawWrapped(dl, ImVec2(dx, y), fs * 0.95f, dw, IM_COL32(225, 225, 225, 255), r.hint, &h);
}

int JournalRowCount() {
    return sTab == 0 ? kStepCount : (sTab == 2 ? 12 : kSideCount);
}

// Pad / touch handling for the Journal while the Map page is up.
void UpdateJournalInput(int count) {
    const int cur = gPlayState->state.input[0].cur.button;
    const int pressed = cur & ~sPrevPad;
    sPrevPad = cur;
    if (pressed & BTN_CUP) {
        sJournalOpen = !sJournalOpen;
        TouchMenu_ClearPointers();
    }
    if (sJournalOpen) {
        if (pressed & BTN_DDOWN) {
            sSel = std::min(count - 1, sSel + 1);
        }
        if (pressed & BTN_DUP) {
            sSel = std::max(0, sSel - 1);
        }
        if (pressed & BTN_CLEFT) {
            sTab = 0;
            sSel = 0;
        }
        if (pressed & BTN_CRIGHT) {
            sTab = (sTab + 1) % 3;
            sSel = 0;
        }
    }
}

// ReDemake-style tab strip on top of the pause menu. Page order follows the game's ring (R goes Items -> Map ->
// Collection -> Equipment); the vanilla pages underneath stay untouched. Journal opens the Quest Journal.
void DrawPauseTabs() {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float W = vp->Size.x, H = vp->Size.y;
    const bool id = Indonesian();
    struct Tab {
        const char* en;
        const char* idn;
        int page; // PAUSE_* page, -1 = Journal
    };
    static const Tab tabs[5] = { { "Collection", "Koleksi", PAUSE_QUEST },
                                 { "Equipment", "Perlengkapan", PAUSE_EQUIP },
                                 { "Items", "Item", PAUSE_ITEM },
                                 { "Map", "Peta", PAUSE_MAP },
                                 { "Journal", "Jurnal", -1 } };
    const PauseContext& pc = gPlayState->pauseCtx;
    const float barH = std::max(26.0f, H * 0.075f);
    const float fs = barH * 0.42f;
    const float tabW = std::min(W * 0.17f, barH * 4.2f);
    const float x0 = vp->Pos.x + (W - tabW * 5.0f) * 0.5f;
    const float y0 = vp->Pos.y;
    dl->AddRectFilled(ImVec2(vp->Pos.x, y0), ImVec2(vp->Pos.x + W, y0 + barH), IM_COL32(30, 22, 16, 235));
    dl->AddLine(ImVec2(vp->Pos.x, y0 + barH), ImVec2(vp->Pos.x + W, y0 + barH), IM_COL32(120, 92, 52, 255), 2.0f);
    for (int i = 0; i < 5; i++) {
        const ImVec2 mn(x0 + tabW * i, y0), mx(x0 + tabW * (i + 1), y0 + barH);
        const bool active = tabs[i].page >= 0 && pc.pageIndex == tabs[i].page;
        const bool hover = Hit(mn, mx);
        if (active) {
            dl->AddRectFilled(mn, mx, IM_COL32(92, 68, 40, 255));
            dl->AddRectFilled(ImVec2(mn.x, mx.y - 4.0f), mx, IM_COL32(236, 200, 116, 255));
        } else if (hover) {
            dl->AddRectFilled(mn, mx, IM_COL32(60, 44, 28, 255));
        }
        const char* label = id ? tabs[i].idn : tabs[i].en;
        const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(fs, 100000.0f, 0.0f, label);
        dl->AddText(ImGui::GetFont(), fs, ImVec2((mn.x + mx.x - ts.x) * 0.5f, (mn.y + mx.y - ts.y) * 0.5f - 2.0f),
                    active ? IM_COL32(255, 240, 200, 255) : IM_COL32(200, 180, 140, 255), label);
        if (hover && ImGui::IsMouseClicked(0) && pc.unk_1E4 == 0) {
            if (tabs[i].page < 0) {
                QuestLog_OpenFromPause();
            } else if (pc.pageIndex != tabs[i].page) {
                KaleidoScope_RequestPage(tabs[i].page);
            }
        }
    }
}
} // namespace

extern "C" int QuestLog_IsOpen(void) {
    return sJournalOpen ? 1 : 0;
}

extern "C" void QuestLog_OpenFromPause(void) {
    if (!JournalUsable()) {
        return;
    }
    sJournalOpen = true;
    sJournalExplicit = true;
    sTouch.active = false;
    // Sync the pad snapshot so a held button does not toggle the Journal straight back off.
    sPrevPad = gPlayState->state.input[0].cur.button;
    TouchMenu_ClearPointers(); // the tap that opened it must not land inside the Journal
}

extern "C" void QuestLog_Close(void) {
    sJournalOpen = false;
    sJournalExplicit = false;
    sTouch.active = false;
    TouchMenu_ClearPointers();
}

extern "C" const char* QuestLog_GetTitle(void) {
    if (!Usable()) {
        return "";
    }
    Refresh();
    return sCurrent >= 0 ? Title(kSteps[sCurrent]) : "";
}

extern "C" const char* QuestLog_GetHint(void) {
    if (!Usable()) {
        return "";
    }
    Refresh();
    return sCurrent >= 0 ? Hint(kSteps[sCurrent]) : "";
}

extern "C" void QuestLog_Draw(void) {
    // Open Journal (from the Map page, C-Up, or the pause sidebar): draw it over any pause page.
    if (sJournalOpen) {
        if (!(sJournalExplicit ? JournalUsable() : Usable()) || gPlayState->pauseCtx.state != 6) {
            QuestLog_Close();
        } else if (RemakeControlsOverlay_IsMenuOpen()) {
            TouchMenu_ClearPointers(); // menu on top owns the taps; do not replay them into the Journal later
            return;
        } else {
            Refresh();
            // sCurrent < 0 (every main step done) still shows the guide:
            // all rows simply read Completed.
            UpdateJournalInput(JournalRowCount());
            if (sJournalOpen) {
                ImGuiViewport* vp = ImGui::GetMainViewport();
                DrawJournal(ImGui::GetForegroundDrawList(), vp->Pos, vp->Size.x, vp->Size.y);
            }
            return;
        }
    }
    if (CVarGetInteger(CVAR_ENHANCEMENT("TabbedPauseMenu"), 1) != 0 && JournalUsable() &&
        !RemakeControlsOverlay_IsMenuOpen() && gPlayState->pauseCtx.state == 6 && gPlayState->pauseCtx.alpha > 120) {
        DrawPauseTabs();
    }
    if (!Usable() || RemakeControlsOverlay_IsMenuOpen()) {
        return;
    }
    Refresh();
    if (sCurrent < 0) {
        return;
    }
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float W = vp->Size.x, H = vp->Size.y;

    // Pause screen, Map page: full card at the bottom centre.
    const PauseContext& pc = gPlayState->pauseCtx;
    const bool paused = pc.state == 6 && pc.pageIndex == PAUSE_MAP && pc.alpha > 200;
    if (paused) {
        UpdateJournalInput(JournalRowCount());
        if (sJournalOpen) {
            DrawJournal(dl, vp->Pos, W, H);
            return;
        }
        // With the tabbed pause menu the left panel (Save / Load / Settings) leaves its lower part empty: the card
        // goes there in a narrow, short form and the Journal button above the menu entries, so the map stays free.
        const bool tabbed = CVarGetInteger(CVAR_ENHANCEMENT("TabbedPauseMenu"), 0) != 0;
        if (tabbed) {
            // The System sidebar already carries Journal; the floating chip and
            // objective card only overlapped Save/Settings in the tabbed pause.
            return;
        }
        const float baseFs = std::max(13.0f, H * 0.032f);
        if (CVarGetInteger(kPause, 1) != 0) {
            if (tabbed) {
                const float w = W * 0.172f;
                const ImVec2 pos(vp->Pos.x + W * 0.222f, vp->Pos.y + H * 0.715f);
                const float maxH = H * 0.155f;
                float scale = 0.62f;
                bool compact = false;
                const float steps[4] = { 0.62f, 0.5f, 0.42f, 0.0f };
                for (int i = 0; i < 4; i++) {
                    scale = steps[i] > 0.0f ? steps[i] : 0.5f;
                    compact = steps[i] == 0.0f; // last resort: title only
                    if (DrawCard(dl, pos, w, 1.0f, compact, scale, true) <= maxH) {
                        break;
                    }
                }
                DrawCard(dl, pos, w, 1.0f, compact, scale);
            } else {
                const float w = std::min(W * 0.62f, H * 1.3f);
                DrawCard(dl, ImVec2(vp->Pos.x + (W - w) * 0.5f, vp->Pos.y + H * 0.64f), w, 1.0f, false);
            }
        }
        const char* label = Indonesian() ? "Jurnal Misi" : "Quest Journal";
        const float fs = tabbed ? baseFs * 0.8f : baseFs;
        const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(fs, 100000.0f, 0.0f, label);
        const ImVec2 mn = tabbed ? ImVec2(vp->Pos.x + W * 0.222f, vp->Pos.y + H * 0.2f)
                                 : ImVec2(vp->Pos.x + (W - ts.x) * 0.5f - fs, vp->Pos.y + H * 0.572f);
        const ImVec2 mx(mn.x + ts.x + fs * 2.0f, mn.y + ts.y + fs * 0.8f);
        if (DrawChip(dl, mn, mx, label, fs)) {
            sJournalOpen = true;
        }
        return;
    }
    sJournalOpen = false;
    sJournalExplicit = false;
    sPrevPad = 0;
    if (pc.state != 0 || pc.debugState != 0) {
        return;
    }

    // Toast on the HUD: shown for a few seconds whenever the objective changes (and on entering the game).
    if (sLastShown != sCurrent) {
        sLastShown = sCurrent;
        sToastTime = 7.0f;
    }
    if (CVarGetInteger(kToast, 1) == 0) {
        return;
    }
    const bool quiet = gPlayState->msgCtx.msgMode == MSGMODE_NONE && gPlayState->csCtx.state == CS_STATE_IDLE;
    const float dt = std::min(ImGui::GetIO().DeltaTime, 0.1f);
    if (sToastTime > 0.0f && quiet) {
        sToastTime -= dt;
    }
    if (sToastTime > 0.0f && quiet) {
        const float alpha = std::min(1.0f, std::min(sToastTime, 7.0f - sToastTime + 0.0f) * 2.0f);
        // Small toast near the top, clear of the cinematic location name (30% height).
        const float w = std::min(W * 0.36f, H * 0.85f);
        DrawCard(dl, ImVec2(vp->Pos.x + (W - w) * 0.5f, vp->Pos.y + H * 0.07f), w, std::max(0.0f, alpha), true, 0.85f);
    }
}
