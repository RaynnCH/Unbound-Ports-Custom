#include "TouchHud.h"
#include "DualScreen.h"
#if defined(__ANDROID__) || (defined(__IOS__) && !defined(__TVOS__))
#include "TouchHudGeometry.h"
#include "TouchHudBindings.h"
#include "TouchOcarina.h"
#include "TouchRightStick.h"
#include "soh/Enhancements/RemakeControls/RemakeControls.h"
#include "soh/ShipInit.hpp"
#include "soh/OTRGlobals.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include <ship/Context.h>
#include <libultraship/bridge/consolevariablebridge.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>
#ifdef __ANDROID__
#include <jni.h>
#endif
#include <atomic>
#include <array>
#include <mutex>
extern "C" {
#include "functions.h"
#include "macros.h"
#include "variables.h"
extern PlayState* gPlayState;
int16_t OTRGetRectDimensionFromLeftEdge(float value);
int16_t OTRGetRectDimensionFromRightEdge(float value);
}
namespace {
std::atomic<bool> active{false};
std::atomic<bool> regularHudVisible{false};
std::atomic<bool> naviUtilityIcon{false};
std::atomic<int> state{1}; // menu-captured until first game frame; low bits: menu/play/Navi-on-L/jump/free-look
std::atomic<uint32_t> drawnContent{0};
std::atomic<uint32_t> held{0}, pending{0};
std::atomic<bool> pendingMap{false}, mapPressed{false};
std::atomic<bool> pendingNavi{false}, naviPressed{false};
std::atomic<int> naviLatchFrames{0};
struct PointerEvent { float x, y; int phase, id; };
std::mutex menuMutex;
std::array<PointerEvent, 64> pointerQueue{};
int pointerHead = 0, pointerCount = 0;
std::atomic<float> songsX{0}, songsY{0}, songsW{0}, songsH{0};
std::atomic<bool> songsVisible{false}, songsMenuOpen{false};
std::atomic<int> stickX{0}, stickY{0};
std::atomic<int> rightX{0}, rightY{0};
std::mutex layoutMutex;
std::array<TouchHud::Anchor, 10> anchors;
float walletX = .84f, walletY = .945f;
void Reset() { held = pending = 0; pendingMap = mapPressed = pendingNavi = naviPressed = false; stickX = stickY = rightX = rightY = 0; }
bool AcceptsTouchInput() {
#if defined(__IOS__) && !defined(__TVOS__)
    // The Duo dashboard draws the inventory HUD while the upper touch controls still steer Link.
    return active && !regularHudVisible && !(state.load() & 1);
#else
    return TouchHud_IsActive();
#endif
}
bool ManualJumpActive() {
    return CVarGetInteger(CVAR_ENHANCEMENT("ManualJump"), 1) &&
           !CVarGetInteger(CVAR_SETTING("DisableChanges"), 0);
}
bool OcarinaPlaying() {
    return gPlayState && GET_PLAYER(gPlayState) &&
           (GET_PLAYER(gPlayState)->stateFlags2 & PLAYER_STATE2_OCARINA_PLAYING);
}
void Init() {
    GameInteractor::Instance->RegisterGameHook<GameInteractor::OnGameFrameUpdate>([] {
        const auto context = Ship::Context::GetRawInstance();
        const bool menu = context && context->GetWindow() && context->GetWindow()->GetGui() &&
                          context->GetWindow()->GetGui()->
                              IsMenuInputCaptured();
        // Publish the completed frame's actual draws, not save-file assignments.
        // Hidden HUDs and title screens must retain full-sized button letters.
        int next = (menu ? 1 : 0) | (gPlayState != nullptr ? 2 : 0) |
                   (CVarGetInteger(CVAR_ENHANCEMENT("NaviOnL"), 0) ? 4 : 0) |
                   (ManualJumpActive() ? 8 : 0) |
                   (CVarGetInteger(CVAR_SETTING("FreeLook.Enabled"), 0) ? 16 : 0) |
                   (CVarGetInteger(CVAR_CHEAT("MoonJumpOnL"), 0) ? 32 : 0) |
                   (gPlayState && gPlayState->pauseCtx.state != 0 ? 64 : 0) |
                   (OcarinaPlaying() ? 128 : 0);
        if (RemakeControls_IsEnabled()) next |= 1 << 17;
        {
            const int hudStyle = CVarGetInteger(CVAR_ENHANCEMENT("RemakeHudStyle"), 0);
            int family = hudStyle;
            if (hudStyle == 4) {
                const int layout = CVarGetInteger(CVAR_ENHANCEMENT("RemakeHudLayout"), 0);
                family = layout == 0 ? 4 : layout;
            }
            next |= (family & 7) << 25;
        }
        if (naviLatchFrames.load() > 0 && naviLatchFrames.fetch_sub(1) <= 1) {
            pendingNavi = false; naviPressed = false;
        }
        const auto content = drawnContent.exchange(0);
        if (!menu && active && gPlayState != nullptr) next |= content << 8;
        state = next;
        if (menu) Reset();
    });
}
RegisterShipInitFunc init(Init);
}
extern "C" int TouchHud_GetState() {
    int ring = 0;
    if (RemakeControls_IsCarouselOpen()) {
        const auto context = Ship::Context::GetRawInstance();
        if (context && context->GetConsoleVariables() && RemakeControls_TouchQuickActive()) ring = 1 << 18;
    }
    return state | ring;
}
extern "C" void TouchMenu_Pointer(float x, float y, int phase, int pointerId) {
    std::lock_guard lock(menuMutex);
    if (pointerCount == (int)pointerQueue.size()) { pointerHead = (pointerHead + 1) % (int)pointerQueue.size(); pointerCount--; }
    pointerQueue[(pointerHead + pointerCount) % (int)pointerQueue.size()] = {x, y, phase, pointerId};
    pointerCount++;
}
extern "C" int TouchMenu_PollPointer(float* x, float* y, int* phase, int* pointerId) {
    std::lock_guard lock(menuMutex);
    if (pointerCount == 0) return 0;
    const PointerEvent event = pointerQueue[pointerHead];
    pointerHead = (pointerHead + 1) % (int)pointerQueue.size(); pointerCount--;
    if (x) *x = event.x; if (y) *y = event.y; if (phase) *phase = event.phase; if (pointerId) *pointerId = event.id;
    return 1;
}
extern "C" void TouchMenu_ClearPointers() { std::lock_guard lock(menuMutex); pointerHead = pointerCount = 0; }
extern "C" void TouchHud_SetSongsTouchRect(float x, float y, float w, float h, int visible, int menuOpen) {
    songsX = x; songsY = y; songsW = w; songsH = h; songsVisible = visible != 0; songsMenuOpen = menuOpen != 0;
}
extern "C" int TouchHud_SongsTouchRect(float* out) {
    if (!out) return 0;
    out[0] = songsVisible ? 1.0f : 0.0f; out[1] = songsX; out[2] = songsY;
    out[3] = songsW; out[4] = songsH; out[5] = songsMenuOpen ? 1.0f : 0.0f;
    return songsVisible ? 1 : 0;
}
extern "C" int TouchHud_GetBindings(int style, int32_t* bindings, int count) {
    if (!bindings || count != TouchHud::BindingCount) return 0;
    style = std::clamp<int>(style, 0, TouchHud::MaxStyle);
    const auto context = Ship::Context::GetRawInstance();
    const bool settingsReady = context && context->GetConsoleVariables();
    for (int i=0; i<TouchHud::BindingCount; ++i) {
        int action = settingsReady ? CVarGetInteger(TouchHud::BindingCvar(style, i), TouchHud::DefaultAction(style, i))
                                   : TouchHud::DefaultAction(style, i);
        bindings[i] = action >= 0 && action < TouchHud::ActionCount ? action : TouchHud::DefaultAction(style, i);
    }
    if (settingsReady && ManualJumpActive() && !OcarinaPlaying() && !(gPlayState && gPlayState->pauseCtx.state != 0)) {
        int index = TouchHud::JumpIndex(style, CVarGetInteger(TouchHud::JumpCvar(style), 2));
        if (index >= 0) bindings[index] = TouchHud::ManualJump;
    }
    return TouchHud::BindingCount;
}
extern "C" void TouchHud_SetButton(uint32_t mask, int down) {
    if (mask == TOUCH_MASK_TOGGLE_MINIMAP) { if (down) pendingMap = true; return; }
    if (mask == TOUCH_MASK_NAVI) {
        // Latch alone: z_player accepts it, and no C-up carrier means this
        // can never fall through to first-person look when Navi is silent.
        if (down && !(state.load() & 128)) { pendingNavi = true; naviLatchFrames = 45; }
        return;
    }
    if (mask == TOUCH_MASK_FIRST_PERSON) {
        mask = 8;
        if (RemakeControls_IsEnabled() && !(state.load() & 128)) mask = 0x800; // D-up carrier
    }
    if (down) { held.fetch_or(mask); pending.fetch_or(mask); }
    else held.fetch_and(~static_cast<uint32_t>(mask));
}
extern "C" void TouchHud_SetStick(int x, int y) {
    stickX = std::clamp(x, -85, 85); stickY = std::clamp(y, -85, 85);
}
extern "C" int TouchHud_SetRightStick(int x, int y) {
    int style = CVarGetInteger(CVAR_SETTING("TouchControls.Style"), TouchHud::DefaultStyle);
    if (style != 1 && style != 2) { rightX = rightY = 0; return 0; }
    rightX = std::clamp(x, -85, 85); rightY = std::clamp(y, -85, 85);
    return 1;
}
extern "C" uint32_t TouchHud_RightStick(int8_t* x, int8_t* y) {
    if (!AcceptsTouchInput()) return 0;
    int style = CVarGetInteger(CVAR_SETTING("TouchControls.Style"), TouchHud::DefaultStyle);
    if (style != 1 && style != 2) return 0;
    const auto result = TouchHud::RouteRightStick(style, (state.load() & 128) != 0,
        CVarGetInteger(CVAR_SETTING("CustomOcarina.RightStick"), 0),
        CVarGetInteger(CVAR_SETTING("FreeLook.Enabled"), 0),
        CVarGetInteger(CVAR_SETTING("TouchControls.GameCubeStickCamera"), 0), rightX.load(), rightY.load());
    // An idle touch stick must not erase a connected controller's input.
    if (result.x != 0 || result.y != 0) { *x = result.x; *y = result.y; }
    return result.buttons;
}
extern "C" void TouchHud_Reset() { Reset(); active = false; }
extern "C" void TouchHud_SetLayout(const float* values, int count, int visible, int useNaviIcon) {
    if (!visible) { active = false; return; }
    if (values == nullptr || count != 32) { active = false; return; }
    std::lock_guard lock(layoutMutex);
    for (int i = 0; i < 10; ++i) anchors[i] = {values[i*3], values[i*3+1], values[i*3+2]};
    walletX = values[30];
    walletY = values[31];
    naviUtilityIcon = useNaviIcon;
    active = true;
}
extern "C" void TouchHud_SetRegularHudVisible(int visible) {
    if (regularHudVisible.exchange(visible != 0) != (visible != 0)) Reset();
}
#ifdef __ANDROID__
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_setRegularHudVisible(JNIEnv*, jobject, jboolean visible) {
    TouchHud_SetRegularHudVisible(visible);
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_dishii_soh_MainActivity_integratedRightStick(JNIEnv*, jobject, jint x, jint y) {
    return TouchHud_SetRightStick(x, y);
}
extern "C" JNIEXPORT jintArray JNICALL Java_com_dishii_soh_MainActivity_integratedTouchRing(JNIEnv* env, jobject) {
    int count = 0, sel = -1; RemakeControls_GetRingInfo(&count, &sel);
    const auto result = env->NewIntArray(4);
    if (result) { jint values[4] = {count, sel, RemakeControls_TouchRingActive() ? 1 : 0, RemakeControls_QuickSelectSizePercent()}; env->SetIntArrayRegion(result, 0, 4, values); }
    return result;
}
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_integratedRingSelect(JNIEnv*, jobject, jint index) { RemakeControls_TouchSelect(index); }
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_integratedRingUse(JNIEnv*, jobject) { RemakeControls_TouchUseFocused(); }
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_integratedQuickSelectSize(JNIEnv*, jobject, jint percent, jboolean commit) { RemakeControls_TouchSetSizePercent(percent, commit); }
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_integratedTouchPointer(JNIEnv*, jobject, jfloat x, jfloat y, jint phase, jint pointerId) { TouchMenu_Pointer(x, y, phase, pointerId); }
extern "C" JNIEXPORT jfloatArray JNICALL Java_com_dishii_soh_MainActivity_integratedSongsTouch(JNIEnv* env, jobject) {
    float values[6]; TouchHud_SongsTouchRect(values);
    const auto result = env->NewFloatArray(6);
    if (result) env->SetFloatArrayRegion(result, 0, 6, values);
    return result;
}
extern "C" JNIEXPORT jint JNICALL Java_com_dishii_soh_MainActivity_integratedTouchState(JNIEnv*, jobject) {
    return TouchHud_GetState();
}
extern "C" JNIEXPORT jintArray JNICALL Java_com_dishii_soh_MainActivity_integratedTouchBindings(JNIEnv* env, jobject, jint style) {
    std::array<int32_t, TouchHud::BindingCount> bindings;
    TouchHud_GetBindings(style, bindings.data(), bindings.size());
    const auto result = env->NewIntArray(bindings.size());
    if (result) env->SetIntArrayRegion(result, 0, bindings.size(), bindings.data());
    return result;
}
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_integratedTouchButton(JNIEnv*, jobject, jint mask, jboolean down) {
    TouchHud_SetButton(static_cast<uint32_t>(mask), down);
}
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_integratedTouchStick(JNIEnv*, jobject, jint x, jint y) {
    TouchHud_SetStick(x, y);
}
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_integratedTouchReset(JNIEnv*, jobject) { TouchHud_Reset(); }
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_integratedTouchLayout(JNIEnv* env, jobject, jfloatArray values, jboolean visible, jboolean useNaviIcon) {
    if (!visible || !values || env->GetArrayLength(values) != 32) {
        TouchHud_SetLayout(nullptr, 0, false, false);
        return;
    }
    std::array<float, 32> data;
    env->GetFloatArrayRegion(values, 0, data.size(), data.data());
    if (env->ExceptionCheck()) { TouchHud_SetLayout(nullptr, 0, false, false); return; }
    TouchHud_SetLayout(data.data(), data.size(), visible, useNaviIcon);
}
#endif
extern "C" int TouchHud_SwapCorners() {
    if (!CVarGetInteger(CVAR_SETTING("TouchControls.SwapMinimapAndRupees"), 0) ||
        TouchHud_RegularHudVisible() || CVarGetInteger(CVAR_SETTING("TouchControls.Disabled"), 0))
        return false;
    const bool classic = CVarGetInteger(CVAR_SETTING("TouchControls.Style"), TouchHud::DefaultStyle) == 0;
    return classic ? !(state.load() & 1) : TouchHud_IsActive();
}

extern "C" void TouchHud_WalletOrigin(int16_t* x, int16_t* y) {
    const bool classic = CVarGetInteger(CVAR_SETTING("TouchControls.Style"), TouchHud::DefaultStyle) == 0;
    const int left = OTRGetRectDimensionFromLeftEdge(0);
    const int width = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH) - left;
    std::lock_guard lock(layoutMutex);
    // Fit the icon and up to three digits between Map and the right edge, below the face buttons.
    const float cx = classic || walletX <= 0 ? .84f : walletX;
    const float cy = classic || walletY <= 0 ? .945f : walletY;
    *x = left + std::clamp(int(cx * width) - 20, 0, std::max(0, width - 40));
    *y = std::clamp(int(cy * SCREEN_HEIGHT) - 8, 16, SCREEN_HEIGHT - 18);
}

extern "C" int16_t TouchHud_MinimapShift(int16_t originalX) {
    // Translate every layer by the same distance, including mirrored marks and compass arrows.
    return OTRGetRectDimensionFromLeftEdge(12) - OTRGetRectDimensionFromRightEdge(originalX);
}

extern "C" int TouchHud_NaviUtilityIcon() { return TouchHud_IsActive() && naviUtilityIcon; }
extern "C" int TouchHud_RegularHudVisible() {
    return regularHudVisible || DualScreen_UsingBottom();
}
extern "C" int TouchHud_IsActive() { return active && !TouchHud_RegularHudVisible() && !(state.load() & 1); }
extern "C" void TouchHud_MarkContent(int slot) {
    if (TouchHud_IsActive() && slot >= 0 && slot < 10) drawnContent.fetch_or(1u << slot);
}
extern "C" int TouchHud_ItemHidden(int slot) {
    if (!TouchHud_IsActive() || slot < 0 || slot >= 10) return false;
    std::lock_guard lock(layoutMutex);
    return anchors[slot].size == 0;
}
extern "C" int TouchHud_ItemRect(int slot, int16_t* x, int16_t* y, int16_t* size) {
    if (!TouchHud_IsActive() || slot < 0 || slot >= 10) return false;
    std::lock_guard lock(layoutMutex);
    if (!TouchHud::Valid(anchors[slot])) return false;
    const auto rect = TouchHud::Project(anchors[slot], Ship::Context::GetRawInstance()->GetWindow()->GetAspectRatio());
    *x = rect.x; *y = rect.y; *size = rect.size;
    return true;
}
extern "C" uint32_t TouchHud_Buttons() {
    if (!AcceptsTouchInput()) { Reset(); return 0; }
    mapPressed = pendingMap.exchange(false);
    naviPressed = pendingNavi.exchange(false);
    return TouchHud::OcarinaButtons(held.load() | pending.exchange(0), (state.load() & 128) != 0,
                                   CVarGetInteger(CVAR_SETTING("CustomOcarina.Enabled"), 0) != 0);
}
extern "C" int TouchHud_MapPressed() { return AcceptsTouchInput() && mapPressed.exchange(false); }
extern "C" int TouchHud_NaviPressed() { return AcceptsTouchInput() && naviPressed.exchange(false); }
extern "C" void TouchHud_Stick(int8_t* x, int8_t* y) {
    if (!AcceptsTouchInput()) return;
    if (stickX != 0 || stickY != 0) { *x = stickX; *y = stickY; }
}
#else
extern "C" int TouchHud_GetState() { return 0; }
extern "C" int TouchHud_GetBindings(int, int32_t*, int) { return 0; }
extern "C" void TouchHud_SetButton(uint32_t, int) { }
extern "C" void TouchHud_SetStick(int, int) { }
extern "C" void TouchHud_Reset() { }
extern "C" void TouchHud_SetLayout(const float*, int, int, int) { }
extern "C" int TouchHud_IsActive() { return 0; }
extern "C" int TouchHud_SwapCorners() { return 0; }
extern "C" void TouchHud_WalletOrigin(int16_t*, int16_t*) {}
extern "C" int16_t TouchHud_MinimapShift(int16_t) { return 0; }
extern "C" int TouchHud_RegularHudVisible() { return 0; }
extern "C" void TouchHud_SetRegularHudVisible(int) { }
extern "C" void TouchHud_MarkContent(int) { }
extern "C" int TouchHud_MapPressed() { return 0; }
extern "C" int TouchHud_NaviUtilityIcon() { return 0; }
extern "C" int TouchHud_NaviPressed() { return 0; }
extern "C" int TouchHud_ItemHidden(int) { return 0; }
extern "C" int TouchHud_ItemRect(int, int16_t*, int16_t*, int16_t*) { return 0; }
extern "C" uint32_t TouchHud_Buttons() { return 0; }
extern "C" int TouchHud_SetRightStick(int, int) { return 0; }
extern "C" uint32_t TouchHud_RightStick(int8_t*, int8_t*) { return 0; }
extern "C" void TouchHud_Stick(int8_t*, int8_t*) { }
extern "C" void TouchMenu_Pointer(float, float, int, int) { }
extern "C" int TouchMenu_PollPointer(float*, float*, int*, int*) { return 0; }
extern "C" void TouchMenu_ClearPointers() { }
extern "C" void TouchHud_SetSongsTouchRect(float, float, float, float, int, int) { }
extern "C" int TouchHud_SongsTouchRect(float*) { return 0; }
#endif
