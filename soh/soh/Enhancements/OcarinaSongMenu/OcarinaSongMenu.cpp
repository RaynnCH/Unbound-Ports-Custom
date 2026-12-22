#include <libultraship/bridge/consolevariablebridge.h>
#include "libultraship/libultra/controller.h"
#include <ship/Context.h>
#include <libultraship/controller/controldeck/ControlDeck.h>
#include <ship/controller/controldevice/controller/mapping/sdl/SDLButtonToButtonMapping.h>
#include <fast/Fast3dGui.h>
#include <imgui.h>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <memory>
#include <vector>

#include "OcarinaSongMenu.h"
#include "soh/Enhancements/RemakeControls/RemakeControls.h"
#include "soh/OTRGlobals.h"
#include "soh/Enhancements/controls/TouchHud.h"
#include "soh/cvar_prefixes.h"
#include "textures/parameter_static/parameter_static.h"

extern "C" {
#include "z64.h"
#include "macros.h"
#include "variables.h"
#include "functions.h"
extern OcarinaNote sOcarinaSongNotes[OCARINA_SONG_MAX][20];
extern PlayState* gPlayState;
// Definida em code_800EC960.c mas não declarada nos headers (marcada como "Unused" no jogo)
void AudioOcarina_EnableInput(u8 inputEnabled);
// Acessores adicionados em code_800EC960.c
u8 AudioOcarina_IsActive(void);
u8 AudioOcarina_IsInputEnabled(void);
u8 AudioOcarina_MenuPerformSong(s8 songId);
void AudioOcarina_MenuCancelPerform(void);
u8 AudioOcarina_MenuPerformState(s8* songId, u8* notePos, u8* noteCount);
void SohGui_ToggleMenuFromPause(void);
}

// TEMPORÁRIO: mostra uma linha de diagnóstico no canto da tela. Mude para 0 depois de resolver.
#define OSM_DEBUG 0

namespace {

#define CVAR_OCA_MENU_NAME CVAR_ENHANCEMENT("OcarinaSongMenu")

// Botões de controle usados pelo menu (mude aqui se quiser outro mapeamento)
constexpr int kBtnToggle = BTN_DUP; // legacy only; never used to open (it can sound a note)
constexpr int kBtnPrev = BTN_DLEFT;
constexpr int kBtnNext = BTN_DRIGHT;
constexpr int kBtnPlay = BTN_Z; // select = perform the song for real

constexpr float kPi = 3.14159265f;

// Cor do disco escuro de cada bolinha (também usada para "recortar" formas, como a lua)
const ImU32 kDiscColor = IM_COL32(25, 25, 30, 235);

struct SongInfo {
    const char* name;
    const char* desc;
    int songId;    // OCARINA_SONG_*
    int questItem; // QUEST_SONG_*
    ImU32 color;   // cor principal do ícone
};

const SongInfo kSongs[] = {
    { "Zelda's Lullaby", "A gentle melody for the royal family.", OCARINA_SONG_LULLABY, QUEST_SONG_LULLABY,
      IM_COL32(230, 200, 90, 255) },
    { "Epona's Song", "A melody that calls your horse.", OCARINA_SONG_EPONAS, QUEST_SONG_EPONA,
      IM_COL32(210, 140, 80, 255) },
    { "Saria's Song", "A cheerful tune from a friend in the forest.", OCARINA_SONG_SARIAS, QUEST_SONG_SARIA,
      IM_COL32(90, 200, 100, 255) },
    { "Sun's Song", "Turns day to night, and night to day.", OCARINA_SONG_SUNS, QUEST_SONG_SUN,
      IM_COL32(250, 200, 60, 255) },
    { "Song of Time", "Opens the Door of Time.", OCARINA_SONG_TIME, QUEST_SONG_TIME, IM_COL32(120, 160, 240, 255) },
    { "Song of Storms", "Calls forth rain and storms.", OCARINA_SONG_STORMS, QUEST_SONG_STORMS,
      IM_COL32(170, 175, 215, 255) },
    { "Minuet of Forest", "This melody will take you to the Sacred Forest Meadow.", OCARINA_SONG_MINUET,
      QUEST_SONG_MINUET, IM_COL32(70, 190, 90, 255) },
    { "Bolero of Fire", "This melody will take you to Death Mountain Crater.", OCARINA_SONG_BOLERO, QUEST_SONG_BOLERO,
      IM_COL32(240, 80, 50, 255) },
    { "Serenade of Water", "This whimsical melody will take you to Lake Hylia.", OCARINA_SONG_SERENADE,
      QUEST_SONG_SERENADE, IM_COL32(80, 130, 240, 255) },
    { "Requiem of Spirit", "This melody will take you to the Desert Colossus.", OCARINA_SONG_REQUIEM,
      QUEST_SONG_REQUIEM, IM_COL32(235, 160, 70, 255) },
    { "Nocturne of Shadow", "This melody will take you to the Graveyard.", OCARINA_SONG_NOCTURNE, QUEST_SONG_NOCTURNE,
      IM_COL32(170, 80, 190, 255) },
    { "Prelude of Light", "This melody will take you to the Temple of Time.", OCARINA_SONG_PRELUDE, QUEST_SONG_PRELUDE,
      IM_COL32(245, 235, 140, 255) },
};
constexpr int kSongCount = (int)(sizeof(kSongs) / sizeof(kSongs[0]));

enum BtnNote { BN_A = 0, BN_DOWN, BN_RIGHT, BN_LEFT, BN_UP, BN_NONE };

BtnNote PitchToButton(u8 pitch) {
    switch (pitch) {
        case OCARINA_PITCH_D4:
            return BN_A;
        case OCARINA_PITCH_F4:
            return BN_DOWN;
        case OCARINA_PITCH_A4:
            return BN_RIGHT;
        case OCARINA_PITCH_B4:
            return BN_LEFT;
        case OCARINA_PITCH_D5:
            return BN_UP;
        default:
            return BN_NONE;
    }
}

// Lê as notas direto da tabela do jogo
std::vector<BtnNote> GetSongButtons(int songId) {
    std::vector<BtnNote> out;
    for (int i = 0; i < 20; i++) {
        u8 pitch = sOcarinaSongNotes[songId][i].pitch;
        if (pitch == OCARINA_PITCH_NONE) {
            if (sOcarinaSongNotes[songId][i].length == 0) {
                break; // fim da música
            }
            continue;
        }
        BtnNote b = PitchToButton(pitch);
        if (b != BN_NONE) {
            out.push_back(b);
        }
    }
    return out;
}

// ---- Estado do menu ----
bool sOpen = false;
bool sSavedInputEnabled = false;
int sSel = 0;
int sDeniedFrames = 0;
int sOpenedFrame = -1;
// Tap forwarded from the Android touch view (normalized coords), consumed
// by DrawMenu row hit-testing. ImGui mouse alone never sees those fingers.
bool sTapPending = false;
float sTapX = 0.0f, sTapY = 0.0f;
int sPrevButtons = 0;
int sPrevStickDir = 0;
int sPrevStickDirY = 0;

bool IsSongLearned(const SongInfo& s) {
    return CHECK_QUEST_ITEM(s.questItem);
}

bool IsGameplayReady() {
    return gPlayState != nullptr && gSaveContext.gameMode == 0 && gPlayState->pauseCtx.state == 0;
}


// Default once: L3/LS click, only when the action is unbound. When L3
// already does something else, R3/RS click is the alternative (also only
// when free); when both are taken the action stays unbound for the player
// to place. D-Pad Up never opens it (it can sound a note). The Auto HUD
// glyph follows whichever binding really exists (L3, R3, LS, RS, ...).
void SeedShowSongsBindingOnce() {
    if (CVarGetInteger(CVAR_ENHANCEMENT("ShowOcarinaSongsSeeded"), 0) != 0) return;
    auto deck = Ship::Context::GetRawInstance()->GetControlDeck();
    auto controller = deck ? deck->GetControllerByPort(0) : nullptr;
    auto button = controller ? controller->GetButton(BTN_CUSTOM_SHOW_OCARINA_SONGS) : nullptr;
    if (!button) return;
    CVarSetInteger(CVAR_ENHANCEMENT("ShowOcarinaSongsSeeded"), 1);
    for (const auto& e : button->GetAllButtonMappings()) {
        if (e.second != nullptr && e.second->GetMappingType() == MAPPING_TYPE_GAMEPAD) return;
    }
    static const CONTROLLERBUTTONS_T kKnown[] = {
        BTN_A, BTN_B, BTN_CUP, BTN_CDOWN, BTN_CLEFT, BTN_CRIGHT, BTN_L, BTN_R, BTN_Z, BTN_START,
        BTN_DUP, BTN_DDOWN, BTN_DLEFT, BTN_DRIGHT, BTN_CUSTOM_JUMP, BTN_CUSTOM_SPRINT, BTN_CUSTOM_MAP,
        BTN_CUSTOM_OCARINA_NOTE_D4, BTN_CUSTOM_OCARINA_NOTE_F4, BTN_CUSTOM_OCARINA_NOTE_A4,
        BTN_CUSTOM_OCARINA_NOTE_B4, BTN_CUSTOM_OCARINA_NOTE_D5,
    };
    auto sdlButtonTaken = [&](int wanted) {
        for (CONTROLLERBUTTONS_T mask : kKnown) {
            auto other = controller->GetButton(mask);
            if (!other) continue;
            for (const auto& e : other->GetAllButtonMappings()) {
                int port = 0, bit = 0, sdl = -1;
                if (e.second != nullptr && e.second->GetMappingType() == MAPPING_TYPE_GAMEPAD &&
                    sscanf(e.first.c_str(), "P%d-B%d-SDLB%d", &port, &bit, &sdl) == 3 && sdl == wanted) {
                    return true;
                }
            }
        }
        return false;
    };
    const int chosen = !sdlButtonTaken(SDL_CONTROLLER_BUTTON_LEFTSTICK)  ? SDL_CONTROLLER_BUTTON_LEFTSTICK
                       : !sdlButtonTaken(SDL_CONTROLLER_BUTTON_RIGHTSTICK) ? SDL_CONTROLLER_BUTTON_RIGHTSTICK
                                                                           : -1;
    if (chosen < 0) return;
    auto mapping = std::make_shared<Ship::SDLButtonToButtonMapping>(0, BTN_CUSTOM_SHOW_OCARINA_SONGS,
                                                                    static_cast<int32_t>(chosen));
    button->AddButtonMapping(mapping);
    mapping->SaveToConfig();
    button->SaveButtonMappingIdsToConfig();
}

bool IsPerforming() {
    return AudioOcarina_MenuPerformState(nullptr, nullptr, nullptr) != 0;
}

// Contexts where performing a chosen song is the same act as playing it by
// hand: free play (Zora's waterfall, warps, Epona, ...), a song check
// prompt, and the no-warp check. Teaching, recording, the memory game and
// the frogs keep their own rules and never accept a menu performance.
bool CanPerformHere() {
    if (gPlayState == nullptr) return false;
    const int action = gPlayState->msgCtx.ocarinaAction;
    return action == OCARINA_ACTION_FREE_PLAY || action == OCARINA_ACTION_CHECK_NOWARP ||
           (action >= OCARINA_ACTION_CHECK_MINUET && action <= OCARINA_ACTION_CHECK_STORMS) ||
           (action >= OCARINA_ACTION_PLAYBACK_MINUET && action <= OCARINA_ACTION_PLAYBACK_STORMS);
}

void OpenMenu() {
    sOpen = true;
    sOpenedFrame = ImGui::GetFrameCount();
    sDeniedFrames = 0;
    sSavedInputEnabled = AudioOcarina_IsInputEnabled() != 0;
    AudioOcarina_EnableInput(false); // note buttons, touch notes and mic pause while open
}

// Cancel a performance and stay in the menu, ready to pick another song.
// The checker is reset by the audio layer, so no partial song remains.
void CancelPerformStayOpen() {
    AudioOcarina_MenuCancelPerform();
    AudioOcarina_EnableInput(false);
}

void CloseMenu() {
    if (!sOpen) {
        return;
    }
    sOpen = false;
    sTapPending = false;
    if (IsPerforming()) {
        AudioOcarina_MenuCancelPerform();
    }
    if (AudioOcarina_IsActive()) {
        AudioOcarina_EnableInput(sSavedInputEnabled);
    }
}

// Selecting a learned song performs it: notes sound one by one into the
// game's own checker, then the staff, "You played", fanfare and the scene
// trigger (waterfall, warp, horse, door, ...) follow as with manual play.
bool PerformSelected() {
    if (IsPerforming()) return false;
    const bool warpHere = gPlayState != nullptr &&
                          gPlayState->msgCtx.ocarinaAction == OCARINA_ACTION_CHECK_NOWARP &&
                          kSongs[sSel].songId < OCARINA_SONG_SARIAS;
    if (!IsSongLearned(kSongs[sSel]) || !CanPerformHere() || warpHere ||
        AudioOcarina_MenuPerformSong((s8)kSongs[sSel].songId) == 0) {
        sDeniedFrames = 90;
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Ícones desenhados por código
// ---------------------------------------------------------------------------

// Forma de "lente" (folha, olho). Convexa. angle em radianos.
void DrawLens(ImDrawList* dl, ImVec2 c, float halfLen, float halfWid, float angle, ImU32 col) {
    const int n = 10;
    ImVec2 pts[2 * n];
    int count = 0;
    const float ca = cosf(angle), sa = sinf(angle);
    for (int i = 0; i < n; i++) {
        float t = (float)i / (float)(n - 1);
        float u = (t - 0.5f) * 2.0f * halfLen;
        float v = -sinf(kPi * t) * halfWid;
        pts[count++] = ImVec2(c.x + u * ca - v * sa, c.y + u * sa + v * ca);
    }
    for (int i = n - 2; i >= 1; i--) {
        float t = (float)i / (float)(n - 1);
        float u = (t - 0.5f) * 2.0f * halfLen;
        float v = sinf(kPi * t) * halfWid;
        pts[count++] = ImVec2(c.x + u * ca - v * sa, c.y + u * sa + v * ca);
    }
    dl->AddConvexPolyFilled(pts, count, col);
}

// Lua crescente: círculo menos um círculo deslocado (recorte na cor do disco)
void DrawCrescent(ImDrawList* dl, ImVec2 c, float rad, ImU32 col) {
    dl->AddCircleFilled(c, rad, col, 32);
    dl->AddCircleFilled(ImVec2(c.x + rad * 0.45f, c.y - rad * 0.3f), rad * 0.85f, kDiscColor, 32);
}

// Desenha o ícone da música "idx" centrado em c, cabendo em um círculo de raio rad
void DrawSongIcon(ImDrawList* dl, ImVec2 c, float rad, int idx, ImU32 col) {
    const float R = rad;
    switch (idx) {
        case 0: { // Zelda's Lullaby: Triforce
            const float s = R * 0.95f;
            ImVec2 apex(c.x, c.y - s * 0.9f);
            ImVec2 bl(c.x - s, c.y + s * 0.8f);
            ImVec2 br(c.x + s, c.y + s * 0.8f);
            ImVec2 bm(c.x, c.y + s * 0.8f);
            ImVec2 ml(c.x - s * 0.5f, c.y - s * 0.05f);
            ImVec2 mr(c.x + s * 0.5f, c.y - s * 0.05f);
            dl->AddTriangleFilled(apex, ml, mr, col);
            dl->AddTriangleFilled(ml, bl, bm, col);
            dl->AddTriangleFilled(mr, bm, br, col);
            break;
        }
        case 1: { // Epona's Song: ferradura
            dl->PathArcTo(c, R * 0.62f, kPi * 0.62f, kPi * 2.38f, 24);
            dl->PathStroke(col, 0, R * 0.3f);
            for (int k = 0; k < 3; k++) {
                float a = kPi * (1.0f + 0.5f * (float)k);
                dl->AddCircleFilled(ImVec2(c.x + cosf(a) * R * 0.62f, c.y + sinf(a) * R * 0.62f), R * 0.07f,
                                    kDiscColor);
            }
            break;
        }
        case 2: { // Saria's Song: folha
            const float a = -kPi * 0.25f;
            DrawLens(dl, c, R * 0.95f, R * 0.55f, a, col);
            ImVec2 d(cosf(a) * R * 0.75f, sinf(a) * R * 0.75f);
            dl->AddLine(ImVec2(c.x - d.x, c.y - d.y), ImVec2(c.x + d.x, c.y + d.y), kDiscColor, 1.5f);
            break;
        }
        case 3: { // Sun's Song: sol e lua
            ImVec2 sc(c.x - R * 0.2f, c.y - R * 0.15f);
            const float sr = R * 0.4f;
            dl->AddCircleFilled(sc, sr, col, 24);
            for (int k = 0; k < 8; k++) {
                float a = kPi * 0.25f * (float)k;
                dl->AddLine(ImVec2(sc.x + cosf(a) * sr * 1.35f, sc.y + sinf(a) * sr * 1.35f),
                            ImVec2(sc.x + cosf(a) * sr * 1.9f, sc.y + sinf(a) * sr * 1.9f), col, 2.5f);
            }
            DrawCrescent(dl, ImVec2(c.x + R * 0.5f, c.y + R * 0.45f), R * 0.35f, IM_COL32(235, 235, 255, 255));
            break;
        }
        case 4: { // Song of Time: ampulheta
            const float w = R * 0.6f, h = R * 0.85f;
            dl->AddTriangleFilled(ImVec2(c.x - w, c.y - h), ImVec2(c.x + w, c.y - h), ImVec2(c.x, c.y), col);
            dl->AddTriangleFilled(ImVec2(c.x - w, c.y + h), ImVec2(c.x + w, c.y + h), ImVec2(c.x, c.y), col);
            const float bar = R * 0.14f;
            dl->AddRectFilled(ImVec2(c.x - w - bar, c.y - h - bar), ImVec2(c.x + w + bar, c.y - h + bar),
                              IM_COL32(235, 235, 255, 255), 2.0f);
            dl->AddRectFilled(ImVec2(c.x - w - bar, c.y + h - bar), ImVec2(c.x + w + bar, c.y + h + bar),
                              IM_COL32(235, 235, 255, 255), 2.0f);
            break;
        }
        case 5: { // Song of Storms: nuvem e raio
            dl->AddCircleFilled(ImVec2(c.x - R * 0.4f, c.y - R * 0.15f), R * 0.35f, col, 20);
            dl->AddCircleFilled(ImVec2(c.x + R * 0.05f, c.y - R * 0.35f), R * 0.42f, col, 20);
            dl->AddCircleFilled(ImVec2(c.x + R * 0.45f, c.y - R * 0.1f), R * 0.32f, col, 20);
            dl->AddRectFilled(ImVec2(c.x - R * 0.5f, c.y - R * 0.15f), ImVec2(c.x + R * 0.55f, c.y + R * 0.17f), col,
                              4.0f);
            ImVec2 p0(c.x + R * 0.1f, c.y + R * 0.0f);
            ImVec2 p1(c.x - R * 0.2f, c.y + R * 0.45f);
            ImVec2 p2(c.x + R * 0.05f, c.y + R * 0.45f);
            ImVec2 p3(c.x - R * 0.15f, c.y + R * 0.95f);
            const ImU32 bolt = IM_COL32(255, 230, 70, 255);
            dl->AddLine(p0, p1, bolt, 3.0f);
            dl->AddLine(p1, p2, bolt, 3.0f);
            dl->AddLine(p2, p3, bolt, 3.0f);
            break;
        }
        case 6: { // Minuet of Forest: árvore
            dl->AddRectFilled(ImVec2(c.x - R * 0.12f, c.y + R * 0.5f), ImVec2(c.x + R * 0.12f, c.y + R * 0.92f),
                              IM_COL32(140, 90, 50, 255));
            const float apexY[3] = { -0.2f, -0.55f, -0.95f };
            const float baseY[3] = { 0.6f, 0.15f, -0.25f };
            const float halfW[3] = { 0.8f, 0.62f, 0.45f };
            for (int k = 0; k < 3; k++) {
                ImVec2 apex(c.x, c.y + R * apexY[k]);
                ImVec2 l(c.x - R * halfW[k], c.y + R * baseY[k]);
                ImVec2 r(c.x + R * halfW[k], c.y + R * baseY[k]);
                dl->AddTriangleFilled(apex, l, r, col);
                dl->AddTriangle(apex, l, r, kDiscColor, 1.5f);
            }
            break;
        }
        case 7: { // Bolero of Fire: chama
            dl->AddCircleFilled(ImVec2(c.x, c.y + R * 0.3f), R * 0.55f, col, 24);
            dl->AddTriangleFilled(ImVec2(c.x + R * 0.05f, c.y - R * 0.95f), ImVec2(c.x - R * 0.5f, c.y + R * 0.15f),
                                  ImVec2(c.x + R * 0.5f, c.y + R * 0.15f), col);
            dl->AddTriangleFilled(ImVec2(c.x - R * 0.5f, c.y - R * 0.45f), ImVec2(c.x - R * 0.58f, c.y + R * 0.25f),
                                  ImVec2(c.x - R * 0.1f, c.y + R * 0.0f), col);
            const ImU32 inner = IM_COL32(255, 225, 110, 255);
            dl->AddCircleFilled(ImVec2(c.x, c.y + R * 0.4f), R * 0.28f, inner, 20);
            dl->AddTriangleFilled(ImVec2(c.x, c.y - R * 0.2f), ImVec2(c.x - R * 0.26f, c.y + R * 0.3f),
                                  ImVec2(c.x + R * 0.26f, c.y + R * 0.3f), inner);
            break;
        }
        case 8: { // Serenade of Water: gota
            dl->AddCircleFilled(ImVec2(c.x, c.y + R * 0.3f), R * 0.6f, col, 24);
            dl->AddTriangleFilled(ImVec2(c.x, c.y - R * 0.95f), ImVec2(c.x - R * 0.55f, c.y + R * 0.1f),
                                  ImVec2(c.x + R * 0.55f, c.y + R * 0.1f), col);
            dl->AddCircleFilled(ImVec2(c.x - R * 0.22f, c.y + R * 0.38f), R * 0.1f, IM_COL32(235, 245, 255, 255), 12);
            break;
        }
        case 9: { // Requiem of Spirit: olho
            DrawLens(dl, c, R * 0.95f, R * 0.55f, 0.0f, col);
            dl->AddCircleFilled(c, R * 0.33f, kDiscColor, 20);
            dl->AddCircleFilled(ImVec2(c.x - R * 0.1f, c.y - R * 0.1f), R * 0.1f, col, 12);
            break;
        }
        case 10: { // Nocturne of Shadow: lua crescente e estrela
            DrawCrescent(dl, c, R * 0.85f, col);
            dl->AddCircleFilled(ImVec2(c.x + R * 0.5f, c.y + R * 0.35f), R * 0.1f, col, 12);
            break;
        }
        case 11: { // Prelude of Light: estrela de luz
            for (int k = 0; k < 8; k++) {
                float a = kPi * 0.25f * (float)k;
                float len = (k % 2 == 0) ? R : R * 0.65f;
                float dx = cosf(a), dy = sinf(a);
                float px = -dy, py = dx;
                const float baseR = R * 0.2f, w = R * 0.17f;
                ImVec2 b1(c.x + dx * baseR + px * w, c.y + dy * baseR + py * w);
                ImVec2 b2(c.x + dx * baseR - px * w, c.y + dy * baseR - py * w);
                dl->AddTriangleFilled(ImVec2(c.x + dx * len, c.y + dy * len), b1, b2, col);
            }
            dl->AddCircleFilled(c, R * 0.3f, col, 20);
            break;
        }
        default:
            break;
    }
}

// ---------------------------------------------------------------------------
// Texturas do jogo (parameter_static) registradas no ImGui uma única vez
// ---------------------------------------------------------------------------
// Mesma ordem do enum BtnNote: A, C-baixo, C-direita, C-esquerda, C-cima
const char* const kBtnTexNames[5] = { "OSM_BtnA", "OSM_BtnCDown", "OSM_BtnCRight", "OSM_BtnCLeft", "OSM_BtnCUp" };
bool sTexturesRegistered = false;

std::shared_ptr<Fast::Fast3dGui> GetFastGui() {
    return std::dynamic_pointer_cast<Fast::Fast3dGui>(Ship::Context::GetRawInstance()->GetWindow()->GetGui());
}

void EnsureTexturesRegistered() {
    if (sTexturesRegistered) {
        return;
    }
    auto gui = GetFastGui();
    if (gui == nullptr) {
        return;
    }
    sTexturesRegistered = true;
    const char* paths[5] = { gOcarinaBtnIconATex, gOcarinaBtnIconCDownTex, gOcarinaBtnIconCRightTex,
                             gOcarinaBtnIconCLeftTex, gOcarinaBtnIconCUpTex };
    for (int i = 0; i < 5; i++) {
        gui->LoadGuiTexture(kBtnTexNames[i], paths[i], "", ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
    }
}

// Nota da pauta: pitch-first disc, same language as the staff, with the
// bound button small under the pitch (active ocarina preset, Auto HUD).
void DrawNoteBlock(ImDrawList* dl, ImVec2 c, BtnNote n, float scale = 1.0f) {
    static const char* kPitch[5] = { "D4", "F4", "A4", "B4", "D5" };
    if ((int)n < 0 || (int)n >= 5) return;
    const bool white = CVarGetInteger(CVAR_ENHANCEMENT("HudRemakeGlyphTheme"), 0) == 1;
    const ImU32 ink = white ? IM_COL32(52, 42, 26, 255) : IM_COL32(246, 240, 220, 255);
    const ImU32 inkDim = white ? IM_COL32(110, 96, 70, 255) : IM_COL32(196, 186, 158, 255);
    auto centered = [&](const char* text, float cy, float fs, ImU32 col) {
        ImVec2 ts = ImGui::CalcTextSize(text);
        ts.x *= fs / ImGui::GetFontSize();
        ts.y *= fs / ImGui::GetFontSize();
        dl->AddText(ImGui::GetFont(), fs, ImVec2(c.x - ts.x * 0.5f, cy - ts.y * 0.5f), col, text);
    };
    centered(kPitch[(int)n], c.y - 6.0f * scale, 15.0f * scale, ink);
    char label[16];
    snprintf(label, sizeof(label), "%s", RemakeHud_NoteLabel((int)n, ""));
    float fs = 10.5f * scale;
    const float w = ImGui::CalcTextSize(label).x * fs / ImGui::GetFontSize();
    if (w > 30.0f * scale && w > 0.0f) fs *= (30.0f * scale) / w;
    centered(label, c.y + 7.5f * scale, fs, inkDim);
}

// Dica discreta no rodapé enquanto a Ocarina está em uso e o menu está fechado
void DrawOpenHint() {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    char textBuf[128];
    char songsLabel[16], backLabel[16];
    snprintf(songsLabel, sizeof(songsLabel), "%s",
             RemakeHud_BindingLabel(BTN_CUSTOM_SHOW_OCARINA_SONGS, "L3"));
    snprintf(backLabel, sizeof(backLabel), "%s", RemakeHud_BindingLabel(BTN_B, "B"));
    snprintf(textBuf, sizeof(textBuf), "Songs %s  |  Back %s",
             songsLabel, backLabel);
    const char* text = textBuf;
    ImVec2 ts = ImGui::CalcTextSize(text);
    const float padX = 16.0f, padY = 8.0f;
    float cx = vp->Pos.x + vp->Size.x * 0.5f;
    float y = vp->Pos.y + vp->Size.y * 0.14f; // longe dos botões de toque (Settings/Start) embaixo
    ImVec2 pMin(cx - ts.x * 0.5f - padX, y - padY);
    ImVec2 pMax(cx + ts.x * 0.5f + padX, y + ts.y + padY);
    dl->AddRectFilled(pMin, pMax, IM_COL32(0, 0, 0, 150), 12.0f);
    dl->AddRect(pMin, pMax, IM_COL32(255, 255, 255, 120), 12.0f, 0, 1.5f);
    dl->AddText(ImVec2(cx - ts.x * 0.5f, y), IM_COL32_WHITE, text);
}

void DrawMenu() {
    EnsureTexturesRegistered();
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float W = vp->Size.x, H = vp->Size.y;
    const bool white = CVarGetInteger(CVAR_ENHANCEMENT("HudRemakeGlyphTheme"), 0) == 1;
    const ImU32 gold = white ? IM_COL32(150, 124, 64, 255) : IM_COL32(216, 184, 110, 255);
    const ImU32 goldDim = white ? IM_COL32(170, 146, 92, 200) : IM_COL32(150, 118, 66, 200);
    const ImU32 ink = white ? IM_COL32(52, 42, 26, 255) : IM_COL32(246, 240, 220, 255);
    const ImU32 inkDim = white ? IM_COL32(110, 96, 70, 255) : IM_COL32(196, 186, 158, 255);
    const bool clicked = ImGui::IsMouseClicked(0);
    const bool tapped = sTapPending;
    const ImVec2 tapPos(vp->Pos.x + sTapX * W, vp->Pos.y + sTapY * H);
    auto hitRect = [&](ImVec2 a, ImVec2 b) {
        const bool mouse = clicked && io.MousePos.x >= a.x && io.MousePos.x <= b.x && io.MousePos.y >= a.y &&
                           io.MousePos.y <= b.y;
        const bool touch = tapped && tapPos.x >= a.x && tapPos.x <= b.x && tapPos.y >= a.y && tapPos.y <= b.y;
        return mouse || touch;
    };
    s8 performSong = -1;
    u8 performPos = 0, performCount = 0;
    const bool performing =
        AudioOcarina_MenuPerformState(&performSong, &performPos, &performCount) != 0;
    auto textAt = [&](const char* t, ImVec2 pos, float fs, ImU32 col) {
        dl->AddText(ImGui::GetFont(), fs, pos, col, t);
    };
    auto textW = [&](const char* t, float fs) { return ImGui::CalcTextSize(t).x * fs / ImGui::GetFontSize(); };

    // Panel sits in the upper screen, clear of the parchment staff at the
    // bottom and of the touch layout: nothing stacks any more.
    ImVec2 pMin(vp->Pos.x + W * 0.13f, vp->Pos.y + H * 0.07f);
    ImVec2 pMax(vp->Pos.x + W * 0.87f, vp->Pos.y + H * 0.68f);
    dl->AddRectFilled(ImVec2(pMin.x, pMin.y + H * 0.008f), ImVec2(pMax.x, pMax.y + H * 0.008f),
                      IM_COL32(0, 0, 0, 90), H * 0.024f);
    if (white) {
        dl->AddRectFilledMultiColor(pMin, pMax, IM_COL32(240, 226, 188, 242), IM_COL32(234, 214, 170, 242),
                                    IM_COL32(216, 192, 140, 242), IM_COL32(226, 204, 156, 242));
    } else {
        dl->AddRectFilled(pMin, pMax, IM_COL32(10, 13, 11, 222), H * 0.024f);
    }
    dl->AddRect(pMin, pMax, gold, H * 0.024f, 0, fmaxf(1.2f, H * 0.0022f));
    dl->AddRect(ImVec2(pMin.x + H * 0.010f, pMin.y + H * 0.010f), ImVec2(pMax.x - H * 0.010f, pMax.y - H * 0.010f),
                goldDim, H * 0.018f, 0, 1.0f);

    const float titleFs = H * 0.034f;
    const char* title = "Ocarina Songs";
    textAt(title, ImVec2((pMin.x + pMax.x - textW(title, titleFs)) * 0.5f, pMin.y + H * 0.022f), titleFs, gold);
    const SongInfo& sel = kSongs[sSel];
    const bool selLearned = IsSongLearned(sel);
    if (sDeniedFrames > 0) sDeniedFrames--;
    char playingSub[96];
    const char* sub = selLearned ? sel.desc : "Not learned yet";
    if (performing) {
        snprintf(playingSub, sizeof(playingSub), "Playing %s...  (%d/%d)", sel.name, (int)performPos,
                 (int)performCount);
        sub = playingSub;
    } else if (sDeniedFrames > 0) {
        sub = selLearned ? "That song cannot be played here" : "Not learned yet";
    }
    const float subFs = H * 0.021f;
    textAt(sub, ImVec2((pMin.x + pMax.x - textW(sub, subFs)) * 0.5f, pMin.y + H * 0.066f), subFs, inkDim);

    // Two-column list of every song: learned songs show name + note discs,
    // unlearned stay an elegant "???" with no spoiler notes.
    const float listTop = pMin.y + H * 0.108f;
    const float rowH = (pMax.y - H * 0.062f - listTop) / 6.0f;
    const float colW = (pMax.x - pMin.x - W * 0.05f) * 0.5f;
    for (int i = 0; i < kSongCount; i++) {
        const int col = i % 2, row = i / 2;
        ImVec2 a(pMin.x + W * 0.025f + col * colW, listTop + row * rowH);
        ImVec2 b(a.x + colW - W * 0.012f, a.y + rowH - H * 0.008f);
        const bool learned = IsSongLearned(kSongs[i]);
        if (i == sSel) {
            dl->AddRectFilled(a, b, white ? IM_COL32(255, 250, 232, 150) : IM_COL32(216, 184, 110, 42),
                              H * 0.014f);
            dl->AddRect(a, b, gold, H * 0.014f, 0, fmaxf(1.2f, H * 0.002f));
        }
        const float iconR = rowH * 0.34f;
        ImVec2 ic(a.x + iconR + W * 0.010f, (a.y + b.y) * 0.5f);
        dl->AddCircleFilled(ic, iconR, learned ? kDiscColor : IM_COL32(52, 52, 58, 210), 28);
        dl->AddCircle(ic, iconR, i == sSel ? gold : goldDim, 28, i == sSel ? 2.4f : 1.4f);
        DrawSongIcon(dl, ic, iconR * 0.68f, i, learned ? kSongs[i].color : IM_COL32(120, 120, 128, 255));
        const float nameFs = H * 0.023f;
        textAt(learned ? kSongs[i].name : "???", ImVec2(ic.x + iconR + W * 0.012f, ic.y - nameFs * 0.52f), nameFs,
               learned ? ink : inkDim);
        if (learned) {
            std::vector<BtnNote> notes = GetSongButtons(kSongs[i].songId);
            const float nr = rowH * 0.20f;
            float nx = b.x - W * 0.012f - nr - (float)(notes.size() - 1) * nr * 2.25f;
            for (size_t n = 0; n < notes.size(); n++) {
                ImVec2 c(nx + (float)n * nr * 2.25f, ic.y);
                // While performing, discs fill gold as each note sounds and
                // the sounding note gets a bright ring: the same sequence
                // the staff below is receiving.
                const bool sounded = performing && i == sSel && (int)n < (int)performPos;
                const bool sounding = performing && i == sSel && (int)n == (int)performPos - 1;
                dl->AddCircleFilled(c, nr,
                                    sounded ? IM_COL32(216, 184, 110, 245)
                                            : (white ? IM_COL32(246, 240, 224, 235) : IM_COL32(16, 18, 20, 235)),
                                    24);
                dl->AddCircle(c, sounding ? nr * 1.22f : nr, sounding ? gold : goldDim, 24,
                              sounding ? 2.6f : 1.2f);
                DrawNoteBlock(dl, c, notes[n], nr / 20.0f);
            }
        }
        if (!performing && hitRect(a, b)) {
            sSel = i;
            PerformSelected(); // tap/click = perform; unlearned only flashes the hint
        }
    }

    // Footer: choose, play for real, cancel/close, with the bound buttons
    // (Auto HUD glyphs). Mic state stays a small cue: it pauses while the
    // panel is open and while a song performs, so humming cannot clash.
    const float footFs = H * 0.021f;
    char foot[224];
    char aLabel[16], bLabel[16], songsLabel[16];
    snprintf(aLabel, sizeof(aLabel), "%s", RemakeHud_BindingLabel(BTN_A, "A"));
    snprintf(bLabel, sizeof(bLabel), "%s", RemakeHud_BindingLabel(BTN_B, "B"));
    snprintf(songsLabel, sizeof(songsLabel), "%s",
             RemakeHud_BindingLabel(BTN_CUSTOM_SHOW_OCARINA_SONGS, "L3"));
    if (performing) {
        snprintf(foot, sizeof(foot), "Playing...  |  %s cancel  |  %s close%s", songsLabel, bLabel,
                 "");
    } else {
        snprintf(foot, sizeof(foot), "Arrows choose  |  %s or tap: play  |  %s/%s close%s", aLabel,
                 bLabel, songsLabel,
                 "");
    }
    textAt(foot, ImVec2((pMin.x + pMax.x - textW(foot, footFs)) * 0.5f, pMax.y - H * 0.042f), footFs, inkDim);
    // Mouse click outside the panel closes (desktop). Touch taps outside
    // the panel belong to the layout controls (D-pad/A/B navigation) and
    // never reach here; B, L3 or the capsule closes on touch.
    if (!performing && ImGui::GetFrameCount() > sOpenedFrame + 1 && clicked &&
        (io.MousePos.x < pMin.x || io.MousePos.x > pMax.x || io.MousePos.y < pMin.y ||
         io.MousePos.y > pMax.y)) {
        CloseMenu();
    }
    sTapPending = false;
}

} // namespace

// Sem moldura de janela: mesmo padrão do InputViewer
void OcarinaSongMenuWindow::Draw() {
    if (!IsVisible()) {
        return;
    }
    DrawElement();
    SyncVisibilityConsoleVariable();
}

void OcarinaSongMenuWindow::DrawElement() {
    // ---- Lê o controle e detecta "acabou de apertar" ----
    OSContPad* pads =
        std::dynamic_pointer_cast<LUS::ControlDeck>(Ship::Context::GetRawInstance()->GetControlDeck())->GetPads();
    int cur = 0;
    int stickDir = 0;
    int stickDirY = 0;
    if (pads != nullptr) {
        cur = pads[0].button;
        // Touch buttons (Android touch HUD) are merged into the game's input in padmgr.c, not into the control
        // deck pads, so read the game's merged input as well. Same bit layout as the pads.
        if (gPlayState != nullptr) {
            cur |= gPlayState->state.input[0].cur.button;
        }
        int stickX = pads[0].stick_x;
        int stickY = pads[0].stick_y;
        if (gPlayState != nullptr && std::abs(gPlayState->state.input[0].cur.stick_x) > std::abs(stickX)) {
            stickX = gPlayState->state.input[0].cur.stick_x;
        }
        if (gPlayState != nullptr && std::abs(gPlayState->state.input[0].cur.stick_y) > std::abs(stickY)) {
            stickY = gPlayState->state.input[0].cur.stick_y;
        }
        stickDir = (stickX > 40) - (stickX < -40);
        stickDirY = (stickY > 40) - (stickY < -40); // N64 stick Y is up-positive
    }
    int pressed = cur & ~sPrevButtons;
    int stickPressed = (stickDir != 0 && stickDir != sPrevStickDir) ? stickDir : 0;
    int stickPressedY = (stickDirY != 0 && stickDirY != sPrevStickDirY) ? stickDirY : 0;
    sPrevButtons = cur;
    sPrevStickDir = stickDir;
    sPrevStickDirY = stickDirY;

    // ---- Só funciona com a opção ligada, em gameplay e com a Ocarina ativa ----
    bool enabled = CVarGetInteger(CVAR_OCA_MENU_NAME, 1) != 0 &&
                   CVarGetInteger(CVAR_ENHANCEMENT("HudRemakeOcarinaSongMenu"), 1) != 0;
    bool ready = IsGameplayReady();
    bool active = AudioOcarina_IsActive() != 0;
    bool ocarinaActive = enabled && ready && active;
    if (enabled) SeedShowSongsBindingOnce();

#if OSM_DEBUG
    {
        char dbg[256];
        snprintf(dbg, sizeof(dbg), "OSM debug | option=%d ready=%d ocarinaActive=%d pads=%s buttons=0x%04X pressed=0x%04X open=%d",
                 enabled ? 1 : 0, ready ? 1 : 0, active ? 1 : 0, pads != nullptr ? "ok" : "NULL", cur, pressed,
                 sOpen ? 1 : 0);
        ImVec2 pos(ImGui::GetMainViewport()->Pos.x + 10.0f, ImGui::GetMainViewport()->Pos.y + 40.0f);
        ImGui::GetForegroundDrawList()->AddText(ImVec2(pos.x + 1, pos.y + 1), IM_COL32(0, 0, 0, 255), dbg);
        ImGui::GetForegroundDrawList()->AddText(pos, IM_COL32(255, 255, 0, 255), dbg);
    }
#endif

    if (!ocarinaActive) {
        if (sOpen) {
            // Recognition clears the ocarina flags at the last note: the
            // panel closes and the staff/"You played" takes over. Drain
            // any queued songs tap so it cannot leak into the next context.
            float nx, ny;
            int phase, id;
            while (TouchMenu_PollPointer(&nx, &ny, &phase, &id)) {
            }
        }
        CloseMenu();
        return;
    }

    if (sOpen && (RemakeControlsOverlay_IsMenuOpen() || ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
        CloseMenu();
        return;
    }

    // Taps forwarded by the Android touch view, which owns every finger
    // above the SDL surface: without this bridge the drawn capsule and
    // the song rows could never be tapped on touch layouts. A tap on the
    // published capsule rect toggles (or cancels a performance, staying
    // open); any other tap while open goes to the panel hit-testing.
    {
        float nx, ny;
        int phase, id;
        while (TouchMenu_PollPointer(&nx, &ny, &phase, &id)) {
            if (phase != 0) continue; // tap acts on finger down
            float rect[6] = {0, 0, 0, 0, 0, 0};
            TouchHud_SongsTouchRect(rect);
            const float pad = 0.012f;
            const bool onCapsule = rect[0] > 0.5f && nx >= rect[1] - pad && nx <= rect[1] + rect[3] + pad &&
                                   ny >= rect[2] - pad && ny <= rect[2] + rect[4] + pad;
            if (onCapsule) {
                if (IsPerforming()) {
                    CancelPerformStayOpen();
                } else if (sOpen) {
                    CloseMenu();
                    return;
                } else {
                    OpenMenu();
                }
            } else if (sOpen) {
                sTapPending = true;
                sTapX = nx;
                sTapY = ny;
            }
        }
    }

    // Dedicated Show Ocarina Songs binding (default L3/LS click, R3/RS
    // alternative, touch capsule/slot) toggles and never plays a note.
    // While a song performs it cancels and stays open to pick another.
    const bool showSongsPressed = (pressed & BTN_CUSTOM_SHOW_OCARINA_SONGS) != 0;
    // No D-Pad Up fallback: it can be a D5 note / extra item and must
    // never make a sound just to open this menu. L3/R3/touch only.
    if (showSongsPressed) {
        if (IsPerforming()) {
            CancelPerformStayOpen();
        } else if (sOpen) {
            CloseMenu();
            return;
        } else {
            OpenMenu();
        }
    }
    if (sOpen && (pressed & BTN_B)) {
        CloseMenu(); // B cancels any performance and exits, no song required
        return;
    }
    if (!sOpen) {
        // HUD Remake draws its own small idle hint (with the Songs cue);
        // the old top hint would stack on top of it.
        if (!RemakeControlsOverlay_IsMenuOpen() && !HudRemake_IsEnabled()) {
            DrawOpenHint();
        }
        return;
    }
    if (!IsPerforming()) {
        // Arrows (D-pad or stick, both axes) choose; A/OK or a tap on the
        // row performs; B or the Show Songs binding (L3) closes. Note
        // input is paused while open, so D-pad Up sounds no D5 here.
        if ((pressed & BTN_DDOWN) || stickPressedY < 0) {
            sSel = (sSel + 2) % kSongCount; // next row in the two-column list
        }
        if ((pressed & BTN_DUP) || stickPressedY > 0) {
            sSel = (sSel + kSongCount - 2) % kSongCount;
        }
        if ((pressed & kBtnNext) || stickPressed > 0) {
            sSel = (sSel + 1) % kSongCount;
        }
        if ((pressed & kBtnPrev) || stickPressed < 0) {
            sSel = (sSel + kSongCount - 1) % kSongCount;
        }
        if (pressed & (BTN_A | kBtnPlay)) {
            PerformSelected();
        }
    }

    DrawMenu();
}

extern "C" int OcarinaSongMenu_IsOpen(void) {
    return sOpen ? 1 : 0;
}

extern "C" int OcarinaSongMenu_IsPerforming(void) {
    return IsPerforming() ? 1 : 0;
}

extern "C" void OcarinaSongMenu_Close(void) {
    CloseMenu();
}

extern "C" void OcarinaSongMenu_Toggle(void) {
    if (!AudioOcarina_IsActive() || !IsGameplayReady()) return;
    if (CVarGetInteger(CVAR_OCA_MENU_NAME, 1) == 0 ||
        CVarGetInteger(CVAR_ENHANCEMENT("HudRemakeOcarinaSongMenu"), 1) == 0) return;
    if (IsPerforming()) CancelPerformStayOpen();
    else if (sOpen) CloseMenu();
    else OpenMenu();
}

namespace {
int ApplyShowOcarinaSongsStick(int stick) {
    const auto context = Ship::Context::GetRawInstance();
    if (!context || !context->GetControlDeck()) return 0;
    auto controller = context->GetControlDeck()->GetControllerByPort(0);
    auto button = controller ? controller->GetButton(BTN_CUSTOM_SHOW_OCARINA_SONGS) : nullptr;
    if (!button) return 0;
    button->ClearAllButtonMappingsForDeviceType(Ship::PhysicalDeviceType::SDLGamepad);
    if (stick >= 0) {
        auto mapping = std::make_shared<Ship::SDLButtonToButtonMapping>(0, BTN_CUSTOM_SHOW_OCARINA_SONGS, stick);
        button->AddButtonMapping(mapping);
        mapping->SaveToConfig();
        button->SaveButtonMappingIdsToConfig();
    }
    CVarSetInteger(CVAR_ENHANCEMENT("ShowOcarinaSongsSeeded"), 1);
    return 1;
}
} // namespace
extern "C" int RemakeShowOcarinaSongs_ApplyL3() { return ApplyShowOcarinaSongsStick(SDL_CONTROLLER_BUTTON_LEFTSTICK); }
extern "C" int RemakeShowOcarinaSongs_ApplyR3() { return ApplyShowOcarinaSongsStick(SDL_CONTROLLER_BUTTON_RIGHTSTICK); }
extern "C" int RemakeShowOcarinaSongs_Clear() { return ApplyShowOcarinaSongsStick(-1); }
