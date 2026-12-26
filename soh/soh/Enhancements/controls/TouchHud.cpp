#include "TouchHud.h"
#include "DualScreen.h"
#if defined(__ANDROID__) || (defined(__IOS__) && !defined(__TVOS__))
#include "TouchHudGeometry.h"
#include "TouchHudBindings.h"
#include "TouchOcarina.h"
#include "soh/Enhancements/RemakeControls/RemakeControls.h"
#include "RemakeInputRouter.h"
#include "TouchRightStick.h"
#include "soh/cvar_prefixes.h"
#include "soh/ShipInit.hpp"
#include "soh/OTRGlobals.h"
#include "soh/SohGui/SohGui.hpp"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/QuestLog/QuestLog.h"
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
void KaleidoScope_SwitchPage(PauseContext* pauseCtx, unsigned char pt);
// Declared only for C in OTRGlobals.h (#ifndef __cplusplus); TouchHud_MinimapShift
// below needs them, same local declaration pattern as ControllerHud.cpp.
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
std::atomic<int> naviLatchFrames{0}; // frames the Navi latch stays valid
// Bottom-bar utility request waiting for the pause menu: 0 none, 1 Map page,
// 2 Quest Journal. Deliberately outside ResetGameplay(): opening pause hides
// the gameplay layout, and the request must survive until state 6 arrives.
std::atomic<bool> fileSelectActive{false};
std::atomic<bool> fileSelectInteractive{false};
std::atomic<int> pendingUtility{0};
std::atomic<int> pendingUtilityFrames{0};
std::atomic<bool> pendingUtilitySeenPause{false};
std::atomic<int> stickX{0}, stickY{0};
std::atomic<float> songsRectX{0}, songsRectY{0}, songsRectW{0}, songsRectH{0};
std::atomic<bool> songsRectVisible{false}, songsMenuOpen{false};
std::atomic<int> rightX{0}, rightY{0};
std::mutex layoutMutex;
std::array<TouchHud::Anchor, 10> anchors;
float walletX = .84f, walletY = .945f;
// Native touch menus: fixed-size queues filled from the platform UI thread, drained on the game thread.
struct PointerEvent { float x, y; int phase, id; };
std::mutex menuMutex;
std::array<PointerEvent, 16> pointerQueue;
int pointerHead = 0, pointerCount = 0;
std::array<int, 4> actionQueue;
int actionHead = 0, actionCount = 0;
int touchContext = 0; // 0 none, 1 pause, 2 journal, 3 save prompt (game thread only)
void ClearMenuQueues() {
    std::lock_guard lock(menuMutex);
    pointerHead = pointerCount = actionHead = actionCount = 0;
}
// Gameplay input only. The menu pointer/action queues must survive this: clearing them on a
// layout/scene transition deleted every tap before kaleido/Journal could drain them.
// The Navi/Map latches also survive: they expire on their own (Navi by frame
// count) and clearing them here ate presses whenever the layout flickered.
void ResetGameplay() { held = pending = 0; stickX = stickY = rightX = rightY = 0; }
// Reset() must NOT clear pendingUtility. Opening pause flips the published
// state (pause bit + menu chrome), the Java overlay answers with
// cancelInputs() -> integratedTouchReset() -> here, long before pause reaches
// state 6 -- clearing the request there is exactly why the bottom bar's
// Map/Journal opened a plain pause and never stepped anywhere. The request
// cancels itself in ProcessPendingUtility (menu, save prompt, pause closed
// first, timeout); it is the only state allowed to outlive a reset.
void Reset() { ResetGameplay(); ClearMenuQueues(); }
// Runs on the game thread once per frame. Steps the pause menu to the Map
// page with the same KaleidoScope_SwitchPage ring steps the tab taps use
// (never a raw pageIndex write, which would desync mode/eye), or opens the
// Journal once pause is interactive (QuestLog_Draw closes it outside state 6).
void ProcessPendingUtility(bool menu) {
    const int utility = pendingUtility.load();
    if (utility == 0) return;
    if (menu || !gPlayState || pendingUtilityFrames.fetch_sub(1) <= 0 ||
        gPlayState->pauseCtx.state == 7 || // save prompt: request is stale
        (pendingUtilitySeenPause.load() && gPlayState->pauseCtx.state == 0)) { // user closed pause first
        pendingUtility = 0;
        pendingUtilitySeenPause = false;
        return;
    }
    if (gPlayState->pauseCtx.state != 0) pendingUtilitySeenPause = true; // any opening state counts
    PauseContext* pauseCtx = &gPlayState->pauseCtx;
    if (pauseCtx->state != 6 || pauseCtx->unk_1E4 != 0) return; // still opening / stepping
    if (utility == 2) {
        pendingUtility = 0;
        pendingUtilitySeenPause = false;
        QuestLog_OpenFromPause();
        return;
    }
    if (pauseCtx->pageIndex == PAUSE_MAP) {
        pendingUtility = 0;
        pendingUtilitySeenPause = false;
        pauseCtx->cursorSpecialPos = 0;
        return;
    }
    const int diff = (PAUSE_MAP - pauseCtx->pageIndex + 4) % 4;
    KaleidoScope_SwitchPage(pauseCtx, diff == 3 ? 0 : 2);
}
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
extern "C" int RemakeControls_IsEnabled(void);
extern "C" int HudRemake_ShowContextPrompt(int action);
void Init() {
    GameInteractor::Instance->RegisterGameHook<GameInteractor::OnGameFrameUpdate>([] {
        const auto context = Ship::Context::GetRawInstance();
        const bool menu = context && context->GetWindow() && context->GetWindow()->GetGui() &&
                          context->GetWindow()->GetGui()->
                              IsMenuInputCaptured();
        if (naviLatchFrames.load() > 0 && naviLatchFrames.fetch_sub(1) <= 1) {
            pendingNavi = false;
            naviPressed = false;
        }
        ProcessPendingUtility(menu);
        // Publish the completed frame's actual draws, not save-file assignments.
        // Hidden HUDs and title screens must retain full-sized button letters.
        int next = (menu ? 1 : 0) | (gPlayState != nullptr ? 2 : 0) |
                   (CVarGetInteger(CVAR_ENHANCEMENT("NaviOnL"), 0) ? 4 : 0) |
                   (ManualJumpActive() ? 8 : 0) |
                   (CVarGetInteger(CVAR_SETTING("FreeLook.Enabled"), 0) ? 16 : 0) |
                   (CVarGetInteger(CVAR_CHEAT("MoonJumpOnL"), 0) ? 32 : 0) |
                   (gPlayState && gPlayState->pauseCtx.state != 0 ? 64 : 0) |
                   (OcarinaPlaying() ? 128 : 0);
        // Native touch menus. TouchMenu_Enabled() guards the CVar reads until the context is ready.
        const int pauseState = gPlayState ? gPlayState->pauseCtx.state : 0;
        const bool touchEnabled = TouchMenu_Enabled() != 0;
        const bool tabbed = CVarGetInteger(CVAR_ENHANCEMENT("TabbedPauseMenu"), 0) != 0;
        const bool tabbedRemake = tabbed;
        // TabbedRemake owns the screen from the first opening frame through the save
        // prompt and closing, so its menu bit spans those states too: without
        // it the gameplay controls leak back for a frame at every transition
        // and the Back/OK pills stack over the TabbedRemake bar on the save prompt.
        // The tabbed menu keeps the old state-6-only bit. TouchMenu_PauseActive
        // is deliberately unchanged (state 6 only): it gates HUD/rupee/footer
        // drawing, not touch routing.
        const bool tabbedRemakeTransition = tabbedRemake && (pauseState == 4 || pauseState == 5 || pauseState == 7 ||
                                               pauseState == 0x12);
        // Tabbed pause is fully touchscreen (tap tab/item/equipment/map/
        // journal/save, pinch zoom) when native touch menus are enabled;
        // Classic/off keeps cursor-style gameplay buttons.
        const bool pauseTouch = touchEnabled && tabbed && (pauseState == 6 || tabbedRemakeTransition);
        const bool journal = QuestLog_IsOpen() != 0;
        const bool savePrompt = touchEnabled && tabbed && pauseState == 7;
        // File select owns the screen for its whole lifetime (main menu and
        // every submenu: quest, name keyboard, options, transitions): the
        // gameplay overlay hides and only the A/B pills remain. This follows
        // the ReDemake panel (TabbedPause), not only NativeTouchMenus --
        // gating on touchEnabled alone left gameplay buttons over the
        // options/quest panels when native touch menus were off.
        const bool fileTouch = (touchEnabled || tabbed) && fileSelectActive.load();
        next |= ((pauseTouch || fileTouch) ? 1 << 19 : 0) | ((journal && touchEnabled) ? 1 << 20 : 0) |
                (savePrompt ? 1 << 21 : 0);
        // Bit 22: TabbedRemake pause owns its own Back/OK bar; the touch chrome
        // pills must not stack a second Back/OK pair on top of it. The bit
        // only suppresses the pills, never the menu touch routing.
        // Bit 22 stays clear: the pause has no own Back/OK bar, so the
        // Java chrome pills remain the Back/OK affordance.
        // Bit 30: Modern Item Switching is on, so the C carriers mean
        // prev / jump / next and the touch overlay draws those glyphs.
        // This used to be bit 17, which is also the drawn-content bit for
        // slot 9 (the A button): the A touch label was permanently shrunk
        // to the circle edge and its base made transparent.
        if (RemakeControls_IsEnabled()) {
            next |= 1 << 30;
        }
        // Hide Vanilla A/B is a HUD/UI option only: it suppresses the
        // vanilla A/B circles and sword icon in the game HUD, never the
        // touch controls. ABXY, D-pad and shoulder touch buttons stay
        // drawn in every layout (Classic/N64/GameCube/Modern/ReDemake);
        // hiding them left gameplay with invisible-but-tappable buttons.
        // Bits 23/24/28 are retired and must stay clear.
        // Bits 25-27: HUD glyph family for touch labels (0 original,
        // 1 Xbox, 2 PlayStation, 3 Switch, 4 ReDemake light keys).
        {
            const int hudStyle = CVarGetInteger(CVAR_ENHANCEMENT("RemakeHudStyle"), 0);
            int family = hudStyle;
            if (hudStyle == 4) {
                const int layout = CVarGetInteger(CVAR_ENHANCEMENT("RemakeHudLayout"), 0);
                family = layout == 0 ? 4 : layout;
            }
            next |= (family & 7) << 25;
        }
        // Bit 29: Indonesian (Settings > General > Language) so the touch
        // chrome pill reads Kembali instead of Back.
        if (CVarGetInteger(CVAR_SETTING("Languages"), 0) == 4) {
            next |= 1 << 29;
        }
        // A tap must not leak into the next context (pause -> journal -> save prompt -> game).
        const int touchCtxNow =
            (journal && touchEnabled) ? 2 : (savePrompt ? 3 : (pauseTouch ? 1 : (fileTouch ? 4 : 0)));
        if (touchCtxNow != touchContext) {
            touchContext = touchCtxNow;
            ClearMenuQueues(); // stale taps and Back/OK actions must not leak into the next context
        }
        const auto content = drawnContent.exchange(0);
        if (!menu && active && gPlayState != nullptr) next |= content << 8;
        state = next;
        if (menu) Reset();
    });
}
RegisterShipInitFunc init(Init);
}
// A modal popup (e.g. "No O2R Files", ROM prompts) can be open before the game loop runs, when nothing updates
// `state`. Report it as a menu so the Android touch overlay stops claiming taps and they reach the popup.
// Bit 18: the touch quick-select ring is open (LB held, ReDemake touch style), so the Android overlay routes taps to it.
extern "C" int TouchHud_GetState() {
    // The Android overlay polls this from the first frame, before the console variables exist: never read a CVar
    // unless the carousel is really open (it cannot be before the game runs) and the context is ready.
    int ring = 0;
    if (RemakeControls_IsCarouselOpen()) {
        const auto context = Ship::Context::GetRawInstance();
        if (context && context->GetConsoleVariables() && RemakeControls_TouchQuickActive()) ring = 1 << 18;
    }
    return state | (SohGui::PopupsQueued() > 0 ? 1 : 0) | ring;
}
extern "C" int TouchMenu_Enabled() {
    // Polled by the platform overlay from the first frame: never read a CVar before the context is ready.
    const auto context = Ship::Context::GetRawInstance();
    if (!context || !context->GetConsoleVariables()) return 0;
    // Tri-state: an explicit setting wins; unset (-1) follows the ReDemake touch style.
    const int setting = CVarGetInteger(CVAR_SETTING("TouchControls.NativeTouchMenus"), -1);
    if (setting >= 0) return setting != 0;
    return CVarGetInteger(CVAR_SETTING("TouchControls.Style"), 0) == 4;
}
extern "C" int TouchMenu_PauseActive() {
    return TouchMenu_Enabled() && CVarGetInteger(CVAR_ENHANCEMENT("TabbedPauseMenu"), 0) != 0 && gPlayState &&
           gPlayState->pauseCtx.state == 6;
}
extern "C" void TouchMenu_Pointer(float x, float y, int phase, int pointerId) {
    std::lock_guard lock(menuMutex);
    if (pointerCount == static_cast<int>(pointerQueue.size())) { // full: drop the oldest event
        pointerHead = (pointerHead + 1) % static_cast<int>(pointerQueue.size());
        pointerCount--;
    }
    pointerQueue[(pointerHead + pointerCount) % static_cast<int>(pointerQueue.size())] = {x, y, phase, pointerId};
    pointerCount++;
}
extern "C" int TouchMenu_PollPointer(float* x, float* y, int* phase, int* pointerId) {
    std::lock_guard lock(menuMutex);
    if (pointerCount == 0) return 0;
    const PointerEvent event = pointerQueue[pointerHead];
    pointerHead = (pointerHead + 1) % static_cast<int>(pointerQueue.size());
    pointerCount--;
    if (x) *x = event.x;
    if (y) *y = event.y;
    if (phase) *phase = event.phase;
    if (pointerId) *pointerId = event.id;
    return 1;
}
extern "C" void TouchMenu_ClearPointers() {
    std::lock_guard lock(menuMutex);
    pointerHead = pointerCount = 0;
}
extern "C" void TouchMenu_QueueAction(int action) {
    if (action != TOUCH_MENU_ACTION_BACK && action != TOUCH_MENU_ACTION_OK) return;
    std::lock_guard lock(menuMutex);
    if (actionCount == static_cast<int>(actionQueue.size())) {
        actionHead = (actionHead + 1) % static_cast<int>(actionQueue.size());
        actionCount--;
    }
    actionQueue[(actionHead + actionCount) % static_cast<int>(actionQueue.size())] = action;
    actionCount++;
}
extern "C" int TouchMenu_PollAction() {
    std::lock_guard lock(menuMutex);
    if (actionCount == 0) return 0;
    const int action = actionQueue[actionHead];
    actionHead = (actionHead + 1) % static_cast<int>(actionQueue.size());
    actionCount--;
    return action;
}
extern "C" void SohGui_ToggleMenuFromPause(void);
extern "C" int OcarinaSongMenu_IsOpen(void);
extern "C" void OcarinaSongMenu_Close(void);
extern "C" void FileSelect_SetActive(int active, int interactive) {
    fileSelectActive = active != 0;
    fileSelectInteractive = active != 0 && interactive != 0;
}
extern "C" int FileSelect_IsActive() { return fileSelectActive.load() ? 1 : 0; }
extern "C" int FileSelect_IsInteractive() { return fileSelectInteractive.load() ? 1 : 0; }
extern "C" int TouchMenu_BackPressed() {
    const auto context = Ship::Context::GetRawInstance();
    const bool menu = context && context->GetWindow() && context->GetWindow()->GetGui() &&
                      context->GetWindow()->GetGui()->GetMenuOrMenubarVisible();
    if (menu) {
        SohGui_ToggleMenuFromPause();
        return 1;
    }
    if (QuestLog_IsOpen()) {
        QuestLog_Close();
        return 1;
    }
    // Contextual Back for the ocarina: close the song menu first, otherwise
    // put the ocarina away (B) - never require playing a song to exit.
    {
        if (OcarinaSongMenu_IsOpen()) {
            OcarinaSongMenu_Close();
            return 1;
        }
        if (OcarinaPlaying()) {
            pending.fetch_or((uint32_t)RemakeInputRouter_BackMask()); // router turns physical B into the exit pulse
            return 1;
        }
    }
    if (TouchMenu_Enabled() && gPlayState &&
        (gPlayState->pauseCtx.state == 6 || gPlayState->pauseCtx.state == 7)) {
        TouchMenu_QueueAction(TOUCH_MENU_ACTION_BACK);
        return 1;
    }
    // Contextual Back on the load screen: same BACK action the chrome pill
    // sends, only while file select accepts input.
    if ((TouchMenu_Enabled() ||
         CVarGetInteger(CVAR_ENHANCEMENT("TabbedPauseMenu"), 0) != 0) &&
        fileSelectInteractive.load()) {
        TouchMenu_QueueAction(TOUCH_MENU_ACTION_BACK);
        return 1;
    }
    return 0;
}
extern "C" int TouchHud_GetBindings(int style, int32_t* bindings, int count) {
    if (!bindings || count != TouchHud::BindingCount) return 0;
    style = std::clamp<int>(style, 0, 4);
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
    // A semantic map action must not send N64 L: that may also answer Navi.
    if (mask == TOUCH_MASK_TOGGLE_MINIMAP) { if (down) pendingMap = true; return; }
    if (mask == TOUCH_MASK_OPEN_MAP || mask == TOUCH_MASK_OPEN_JOURNAL) {
        if (!down || (state.load() & 128) || !gPlayState) return; // ocarina notes own the screen
        const int pauseState = gPlayState->pauseCtx.state;
        if (pauseState != 0 && pauseState != 6) return; // already opening/closing/prompt
        if (state.load() & 1) return; // SoH menu owns the screen
        pendingUtility = mask == TOUCH_MASK_OPEN_MAP ? 1 : 2;
        pendingUtilitySeenPause = pauseState == 6;
        pendingUtilityFrames = 300; // ~15s of game frames; pause opening takes far less
        if (pauseState == 0) pending.fetch_or(0x1000); // one-frame Start press opens pause
        return;
    }
    if (mask == TOUCH_MASK_NAVI) {
        // Navi talk is the latch alone, with NO C-up carrier: z_player's talk
        // gate accepts TouchHud_NaviPressed() by itself, while a plain C-up
        // press falls through to first-person look whenever Navi is not
        // calling -- which is why this button used to open first person.
        if (down && !(state.load() & 128)) {
            pendingNavi = true;
            naviLatchFrames = 45; // ~2s of game frames to reach the talk gate
        }
        return;
    }
    if (mask == TOUCH_MASK_FIRST_PERSON) {
        // Plain C-up: first-person look (press again to exit). Modern Item
        // Switching consumes C-up as "use focused item" and moves C-up to
        // D-pad up, so send that carrier instead. No Navi latch, so this
        // never talks; if Navi is actively calling, vanilla C-up answers her
        // first, exactly like a physical C-up.
        mask = 8;
        if (RemakeControls_IsEnabled() && !(state.load() & 128)) mask = 0x40; // BTN_CUSTOM_MODIFIER1: Navi/first-person (R3)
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
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_nativeDialogResult(JNIEnv*, jobject, jint) {}
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_setRegularHudVisible(JNIEnv*, jobject, jboolean visible) {
    TouchHud_SetRegularHudVisible(visible);
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_dishii_soh_MainActivity_integratedRightStick(JNIEnv*, jobject, jint x, jint y) {
    return TouchHud_SetRightStick(x, y);
}
extern "C" JNIEXPORT jintArray JNICALL Java_com_dishii_soh_MainActivity_integratedTouchRing(JNIEnv* env, jobject) {
    jint values[4] = { 0, -1, 0, 125 };
    int count = 0, sel = -1;
    RemakeControls_GetRingInfo(&count, &sel);
    values[0] = count; values[1] = sel; values[2] = RemakeControls_TouchRingActive() ? 1 : 0; // 1 = ring, 0 = slide
    values[3] = RemakeControls_QuickSelectSizePercent(); // HUD size slider value, percent
    const auto result = env->NewIntArray(4);
    if (result) env->SetIntArrayRegion(result, 0, 4, values);
    return result;
}
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_integratedRingSelect(JNIEnv*, jobject, jint index) {
    RemakeControls_TouchSelect(index);
}
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_integratedRingUse(JNIEnv*, jobject) {
    RemakeControls_TouchUseFocused();
}
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_integratedQuickSelectSize(JNIEnv*, jobject,
                                                                                             jint percent,
                                                                                             jboolean commit) {
    RemakeControls_TouchSetSizePercent(percent, commit);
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
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_integratedTouchPointer(JNIEnv*, jobject, jfloat x, jfloat y, jint phase, jint pointerId) {
    TouchMenu_Pointer(x, y, phase, pointerId);
}
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_integratedTouchMenuAction(JNIEnv*, jobject, jint action) {
    TouchMenu_QueueAction(action);
}
extern "C" JNIEXPORT jfloatArray JNICALL Java_com_dishii_soh_MainActivity_integratedSongsTouch(JNIEnv* env, jobject) {
    float values[6] = {0, 0, 0, 0, 0, 0};
    TouchHud_SongsTouchRect(values);
    const auto result = env->NewFloatArray(6);
    if (result) env->SetFloatArrayRegion(result, 0, 6, values);
    return result;
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_dishii_soh_MainActivity_integratedBackPressed(JNIEnv*, jobject) {
    return TouchMenu_BackPressed() != 0;
}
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
extern "C" void TouchHud_SetSongsTouchRect(float x, float y, float w, float h, int visible, int menuOpen) {
    songsRectX = x; songsRectY = y; songsRectW = w; songsRectH = h;
    songsRectVisible = visible != 0;
    songsMenuOpen = menuOpen != 0;
}
extern "C" int TouchHud_SongsTouchRect(float* out) {
    if (!out) return 0;
    out[0] = songsRectVisible.load() ? 1.0f : 0.0f;
    out[1] = songsRectX.load(); out[2] = songsRectY.load();
    out[3] = songsRectW.load(); out[4] = songsRectH.load();
    out[5] = songsMenuOpen.load() ? 1.0f : 0.0f;
    return songsRectVisible.load() || songsMenuOpen.load();
}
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
    // Gate only, never reset here: an inactive frame (pause chrome, regular
    // HUD, layout republish) must not eat a held/pending press. Clearing is
    // explicit: TouchHud_Reset (suspend/cancel), the SoH menu, and the
    // regular-HUD visibility flip. The menu queues survive for the same
    // reason (see ResetGameplay).
    if (!TouchHud_IsActive()) return 0;
    // Latch, never assign: PadMgr may poll more than once before z_player /
    // z_map_exp consume the press, and assigning the exchanged value wiped
    // the latch on the second poll.
    if (pendingMap.exchange(false)) mapPressed = true;
    if (pendingNavi.exchange(false)) naviPressed = true;
    return TouchHud::OcarinaButtons(held.load() | pending.exchange(0), (state.load() & 128) != 0,
                                   CVarGetInteger(CVAR_SETTING("CustomOcarina.Enabled"), 0) != 0);
}
// Do not consume the latch while the layout is inactive: the press must
// survive until the consumer can actually act on it.
extern "C" int TouchHud_MapPressed() { return TouchHud_IsActive() && mapPressed.exchange(false); }
extern "C" int TouchHud_NaviPressed() { return TouchHud_IsActive() && naviPressed.exchange(false); }
extern "C" void TouchHud_Stick(int8_t* x, int8_t* y) {
    // Same gate-only rule as TouchHud_Buttons: keep the last stick value
    // while inactive instead of zeroing it; explicit resets clear it.
    if (!TouchHud_IsActive()) return;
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
extern "C" int TouchMenu_Enabled() { return 0; }
extern "C" int TouchMenu_PauseActive() { return 0; }
extern "C" void TouchMenu_Pointer(float, float, int, int) { }
extern "C" int TouchMenu_PollPointer(float*, float*, int*, int*) { return 0; }
extern "C" void TouchMenu_ClearPointers() { }
extern "C" void TouchMenu_QueueAction(int) { }
extern "C" int TouchMenu_PollAction() { return 0; }
extern "C" int TouchMenu_BackPressed() { return 0; }
namespace {
bool stubFileSelectActive = false;
bool stubFileSelectInteractive = false;
} // namespace
extern "C" void FileSelect_SetActive(int active, int interactive) {
    stubFileSelectActive = active != 0;
    stubFileSelectInteractive = active != 0 && interactive != 0;
}
extern "C" int FileSelect_IsActive() { return stubFileSelectActive ? 1 : 0; }
extern "C" int FileSelect_IsInteractive() { return stubFileSelectInteractive ? 1 : 0; }
extern "C" void TouchHud_SetSongsTouchRect(float, float, float, float, int, int) { }
extern "C" int TouchHud_SongsTouchRect(float*) { return 0; }
#endif
