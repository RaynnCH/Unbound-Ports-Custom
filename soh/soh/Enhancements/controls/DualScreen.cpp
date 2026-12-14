#include "DualScreen.h"
#include "DualScreenPolicy.h"
#include "soh/cvar_prefixes.h"
#include <libultraship/bridge/consolevariablebridge.h>
#include <imgui.h>

#ifdef __ANDROID__
#include "soh/ShipInit.hpp"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/controls/ControllerHud.h"
#include "soh/ModApi/CustomItemRegistry/CustomItemRegistry.h"
#include "soh/ModApi/ModQuests/ModQuests.h"
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>
#include <ship/window/gui/GuiWindow.h>
#include <fast/Fast3dWindow.h>
#include <fast/interpreter.h>
#include <jni.h>
#include <array>
#include <atomic>
#include <mutex>
#include <cstring>
#include <string>
#include <chrono>
extern "C" {
#include "global.h"
#include "overlays/misc/ovl_kaleido_scope/z_kaleido_scope.h"
extern PlayState* gPlayState;
u8 BombArrows_HandleEquipCommit(PlayState*, u16, u16*, u16*);
}
namespace {
constexpr int Width = 1280, Height = 960;
std::atomic<bool> surface{ false }, enabled{ false }, focusRequest{ false }, focused{ false }, releaseInput{ false };
std::atomic<bool> gameSupported{ false };
std::atomic<int> menuFocusWaitFrames{ 0 };
bool hudTarget = false, capturing = false, readPending = false;
int framebuffer = -1;
std::array<uint16_t, Width * Height> rawPixels{};
std::array<jint, Width * Height> pixels{};
std::array<jint, 9> status{};
std::array<std::string, 7> labels;
std::mutex snapshotMutex, commandMutex;
int pendingSlot = -1, pendingButton = -1, pendingScene = -1;
uint32_t eligible = 0, targets = 0;
int result = 0;
bool Supported() {
    const char* quest = ModQuests_GetActive();
    return !quest || !quest[0] || std::strcmp(quest, "new-master-quest") == 0;
}
bool Safe() {
    return gPlayState && gSaveContext.gameMode == GAMEMODE_NORMAL && Supported() && gPlayState->pauseCtx.state == 0 &&
           gPlayState->pauseCtx.debugState == 0 && gPlayState->transitionMode == TRANS_MODE_OFF &&
           gPlayState->transitionTrigger == TRANS_TRIGGER_OFF && !GameInteractor::IsGameplayPaused() &&
           !GET_PLAYER(gPlayState)->actor.parent;
}
void Update() {
    enabled = CVarGetInteger(CVAR_SETTING("DualScreen.Enabled"), 0) != 0;
    gameSupported = gPlayState && gSaveContext.gameMode == GAMEMODE_NORMAL && Supported();
    const auto gui = Ship::Context::GetRawInstance()->GetWindow()->GetGui();
    const bool available = enabled && surface && Safe() && !gui->IsMenuInputCaptured();
    bool menuFocusAccepted = false;
    if (menuFocusWaitFrames > 0) {
        if (available) {
            menuFocusAccepted = true;
            menuFocusWaitFrames = 0;
        } else
            --menuFocusWaitFrames;
    }
    if (!available && menuFocusWaitFrames <= 0 && focusRequest.exchange(false))
        releaseInput = true;
    focused = available && focusRequest;
    eligible = targets = 0;
    if (available) {
        for (int slot = 0; slot < 24; ++slot) {
            const int item = gSaveContext.inventory.items[slot];
            // Quest items and masks retain their existing age rules. Magic arrows need the bow.
            const bool ageAllowed = CHECK_AGE_REQ_SLOT(slot);
            const bool arrow = item == ITEM_ARROW_FIRE || item == ITEM_ARROW_ICE || item == ITEM_ARROW_LIGHT;
            if (item != ITEM_NONE && item != ITEM_CUSTOM && ageAllowed && (!arrow || INV_CONTENT(ITEM_BOW) == ITEM_BOW))
                eligible |= 1u << slot;
        }
        targets = 7; // C-left, C-down, C-right
        if (ControllerHud_DpadEquipsEnabled()) {
            const uint16_t allowed = ControllerHud_AssignableDpadButtons();
            const uint16_t masks[] = { BTN_DUP, BTN_DDOWN, BTN_DLEFT, BTN_DRIGHT };
            for (int i = 0; i < 4; ++i)
                if (allowed & masks[i])
                    targets |= 1u << (i + 3);
        }
    }
    {
        std::lock_guard lock(commandMutex);
        if (pendingSlot >= 0) {
            result = -1;
            if (DualScreenPolicy::CanAssign(focused, gPlayState && pendingScene == gPlayState->sceneNum, eligible,
                                            targets, pendingSlot, pendingButton)) {
                const int destination = pendingButton - 1;
                u16 item = gSaveContext.inventory.items[pendingSlot];
                const bool arrow = item == ITEM_ARROW_FIRE || item == ITEM_ARROW_ICE || item == ITEM_ARROW_LIGHT;
                u16 inventorySlot =
                    arrow && !CVarGetInteger(CVAR_ENHANCEMENT("SeparateArrows"), 0) ? SLOT_BOW : pendingSlot;
                if (arrow)
                    item = ITEM_BOW_ARROW_FIRE + (item == ITEM_ARROW_FIRE ? 0 : item == ITEM_ARROW_ICE ? 1 : 2);
                if (!BombArrows_HandleEquipCommit(gPlayState, pendingButton, &item, &inventorySlot))
                    DualScreenPolicy::SwapDuplicate(inventorySlot, destination, gSaveContext.equips.buttonItems,
                                                    gSaveContext.equips.cButtonSlots, [&](int button) {
                                                        CustomItemRegistry_CopyEquippedKey(pendingButton, button);
                                                        if (gSaveContext.equips.buttonItems[button] != ITEM_NONE)
                                                            Interface_LoadItemIcon2(gPlayState, button);
                                                    });
                CustomItemRegistry_Unequip(pendingButton);
                gSaveContext.equips.buttonItems[pendingButton] = item;
                gSaveContext.equips.cButtonSlots[destination] = inventorySlot;
                Interface_LoadItemIcon1(gPlayState, pendingButton);
                result = 1;
            }
            pendingSlot = pendingButton = -1;
        }
    }
    std::lock_guard lock(snapshotMutex);
    status[0] = enabled ? (CVarGetInteger(CVAR_SETTING("DualScreen.ControllerShortcut"), 0) ? 3 : 1) : 0;
    status[1] = available;
    status[2] = focused;
    status[3] = eligible;
    status[4] = targets;
    status[5] = result;
    status[6] = gPlayState && gSaveContext.gameMode == GAMEMODE_NORMAL && Supported() ? gPlayState->sceneNum : -1;
    if (menuFocusAccepted)
        ++status[8];
    for (int i = 0; i < 7; ++i)
        labels[i] = ControllerHud_SlotLabel(i + 1);
}
void ResetSession(int32_t) {
    focusRequest = focused = false;
    menuFocusWaitFrames = 0;
    releaseInput = true;
    std::lock_guard lock(commandMutex);
    pendingSlot = pendingButton = -1;
}
RegisterShipInitFunc init([] {
    GameInteractor::Instance->RegisterGameHook<GameInteractor::OnGameFrameUpdate>(Update);
    GameInteractor::Instance->RegisterGameHook<GameInteractor::OnLoadGame>(ResetSession);
    GameInteractor::Instance->RegisterGameHook<GameInteractor::OnExitGame>(ResetSession);
});
} // namespace
extern "C" int DualScreen_HudTarget() {
    return hudTarget;
}
extern "C" int DualScreen_UsingBottom() {
    return enabled && surface && gameSupported;
}
extern "C" int DualScreen_ShowMap() {
    return CVarGetInteger(CVAR_SETTING("DualScreen.LiveMap"), 1);
}
extern "C" int DualScreen_IsAssigning() {
    return focusRequest && surface && enabled;
}
extern "C" void DualScreen_FilterPad(OSContPad* pad) {
    if (DualScreen_IsAssigning() || releaseInput) {
        if (!DualScreen_IsAssigning() && pad->button == 0)
            releaseInput = false;
        pad->button = 0;
        pad->stick_x = pad->stick_y = pad->right_stick_x = pad->right_stick_y = 0;
    }
}
extern "C" void DualScreen_Bottom(PlayState* play) {
    if (!capturing)
        return;
    hudTarget = true;
    OPEN_DISPS(play->state.gfxCtx);
    gsSPSetFB(OVERLAY_DISP++, framebuffer);
    gSPViewport(OVERLAY_DISP++, &play->interfaceCtx.view.vp);
    gDPSetScissor(OVERLAY_DISP++, G_SC_NON_INTERLACE, 0, 0, 320, 240);
    CLOSE_DISPS(play->state.gfxCtx);
}
extern "C" void DualScreen_Top(PlayState* play) {
    if (!capturing)
        return;
    hudTarget = false;
    OPEN_DISPS(play->state.gfxCtx);
    gsSPResetFB(OVERLAY_DISP++);
    gSPViewport(OVERLAY_DISP++, &play->interfaceCtx.view.vp);
    const auto& viewport = play->interfaceCtx.view.viewport;
    gDPSetScissor(OVERLAY_DISP++, G_SC_NON_INTERLACE, viewport.leftX, viewport.topY, viewport.rightX, viewport.bottomY);
    CLOSE_DISPS(play->state.gfxCtx);
}
extern "C" void DualScreen_BeginHud(PlayState* play) {
    capturing = enabled && surface && Supported() && gSaveContext.gameMode == GAMEMODE_NORMAL;
    if (!capturing)
        return;
    if (framebuffer < 0) {
        auto window = std::dynamic_pointer_cast<Fast::Fast3dWindow>(Ship::Context::GetRawInstance()->GetWindow());
        auto interpreter = window ? window->GetInterpreterWeak().lock() : nullptr;
        if (!interpreter) {
            capturing = false;
            return;
        }
        framebuffer = interpreter->CreateFixedScaledFrameBuffer(Width, Height, 320, 240);
    }
    DualScreen_Bottom(play);
    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetCycleType(OVERLAY_DISP++, G_CYC_FILL);
    gDPSetFillColor(OVERLAY_DISP++, 0x10851085);
    gDPFillRectangle(OVERLAY_DISP++, 0, 0, 319, 239);
    gDPPipeSync(OVERLAY_DISP++);
    CLOSE_DISPS(play->state.gfxCtx);
}
extern "C" void DualScreen_EndHud(PlayState* play) {
    if (!capturing)
        return;
    OPEN_DISPS(play->state.gfxCtx);
    if (focused) {
        Gfx_SetupDL_39Overlay(play->state.gfxCtx);
        gDPSetCombineMode(OVERLAY_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        for (int slot = 0; slot < 24; ++slot) {
            const int item = gSaveContext.inventory.items[slot];
            if (item == ITEM_NONE || item == ITEM_CUSTOM)
                continue;
            const int x = 20 + (slot % 6) * 26, y = 80 + (slot / 6) * 26;
            gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 255, 255, 255, (eligible & (1u << slot)) ? 255 : 80);
            gDPLoadTextureBlock(OVERLAY_DISP++, gItemIcons[item], G_IM_FMT_RGBA, G_IM_SIZ_32b, 32, 32, 0, G_TX_CLAMP,
                                G_TX_CLAMP, 0, 0, 0, 0);
            gSPWideTextureRectangle(OVERLAY_DISP++, x * 4, y * 4, (x + 22) * 4, (y + 22) * 4, G_TX_RENDERTILE, 0, 0,
                                    (32 << 10) / 22, (32 << 10) / 22);
        }
    }
    CLOSE_DISPS(play->state.gfxCtx);
    readPending = true;
    DualScreen_Top(play);
    capturing = false;
}
extern "C" void DualScreen_PublishFrame() {
    if (!readPending)
        return;
    readPending = false;
    static auto lastRead = std::chrono::steady_clock::time_point{};
    const auto now = std::chrono::steady_clock::now();
    if (now - lastRead < std::chrono::milliseconds(33))
        return;
    lastRead = now;
    // Read once after interpolation finishes, rather than stalling the GPU on every interpolated frame.
    auto window = std::dynamic_pointer_cast<Fast::Fast3dWindow>(Ship::Context::GetRawInstance()->GetWindow());
    auto interpreter = window ? window->GetInterpreterWeak().lock() : nullptr;
    if (!interpreter)
        return;
    interpreter->GetCurrentRenderingAPI()->ReadFramebufferToCPU(framebuffer, Width, Height, rawPixels.data());
    std::lock_guard lock(snapshotMutex);
    for (int y = 0; y < Height; ++y)
        for (int x = 0; x < Width; ++x) {
            // The engine's offscreen OpenGL framebuffers invert Y while drawing, so CPU rows are already top-down.
            const uint16_t v = rawPixels[y * Width + x];
            const int r = (v >> 11) & 31, g = (v >> 6) & 31, b = (v >> 1) & 31;
            pixels[y * Width + x] = 0xff000000u | ((r * 255 / 31) << 16) | ((g * 255 / 31) << 8) | (b * 255 / 31);
        }
    ++status[7];
    readPending = false;
}
extern "C" JNIEXPORT jintArray JNICALL Java_com_dishii_soh_MainActivity_dualScreenState(JNIEnv* env, jobject) {
    std::lock_guard lock(snapshotMutex);
    auto array = env->NewIntArray(status.size());
    if (array)
        env->SetIntArrayRegion(array, 0, status.size(), status.data());
    return array;
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_dishii_soh_MainActivity_dualScreenPixels(JNIEnv* env, jobject,
                                                                                        jintArray array) {
    if (!array || env->GetArrayLength(array) != Width * Height)
        return false;
    std::lock_guard lock(snapshotMutex);
    if (!status[7])
        return false;
    env->SetIntArrayRegion(array, 0, pixels.size(), pixels.data());
    return !env->ExceptionCheck();
}
extern "C" JNIEXPORT jobjectArray JNICALL Java_com_dishii_soh_MainActivity_dualScreenLabels(JNIEnv* env, jobject) {
    const auto stringClass = env->FindClass("java/lang/String");
    if (!stringClass)
        return nullptr;
    auto array = env->NewObjectArray(7, stringClass, nullptr);
    if (!array)
        return nullptr;
    std::lock_guard lock(snapshotMutex);
    for (int i = 0; i < 7; ++i) {
        auto label = env->NewStringUTF(labels[i].c_str());
        if (!label)
            return nullptr;
        env->SetObjectArrayElement(array, i, label);
        env->DeleteLocalRef(label);
    }
    return array;
}
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_dualScreenSurface(JNIEnv*, jobject, jboolean ready) {
    surface = ready;
    if (!ready) {
        focusRequest = focused = false;
        menuFocusWaitFrames = 0;
        releaseInput = true;
    }
}
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_dualScreenFocus(JNIEnv*, jobject, jboolean value) {
    focusRequest = value;
    if (!value) {
        focused = false;
        menuFocusWaitFrames = 0;
        releaseInput = true;
    }
}
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_dualScreenAssign(JNIEnv*, jobject, jint slot,
                                                                                    jint button, jint scene) {
    std::lock_guard lock(commandMutex);
    pendingSlot = slot;
    pendingButton = button;
    pendingScene = scene;
}
#else
extern "C" int DualScreen_HudTarget() {
    return 0;
}
extern "C" int DualScreen_UsingBottom() {
    return 0;
}
extern "C" int DualScreen_ShowMap() {
    return 1;
}
extern "C" int DualScreen_IsAssigning() {
    return 0;
}
extern "C" void DualScreen_FilterPad(OSContPad*) {
}
extern "C" void DualScreen_BeginHud(struct PlayState*) {
}
extern "C" void DualScreen_Top(struct PlayState*) {
}
extern "C" void DualScreen_Bottom(struct PlayState*) {
}
extern "C" void DualScreen_EndHud(struct PlayState*) {
}
extern "C" void DualScreen_PublishFrame() {
}
#endif

void DrawDualScreenOptions() {
#ifdef __ANDROID__
    if (!ImGui::CollapsingHeader("Dual Screen"))
        return;
    bool value = CVarGetInteger(CVAR_SETTING("DualScreen.Enabled"), 0);
    bool changed = ImGui::Checkbox("Enable Dual Screen", &value);
    if (changed)
        CVarSetInteger(CVAR_SETTING("DualScreen.Enabled"), value);
    ImGui::BeginDisabled(!value);
    bool map = CVarGetInteger(CVAR_SETTING("DualScreen.LiveMap"), 1);
    if (ImGui::Checkbox("Show live map", &map)) {
        CVarSetInteger(CVAR_SETTING("DualScreen.LiveMap"), map);
        changed = true;
    }
    int shortcut = CVarGetInteger(CVAR_SETTING("DualScreen.ControllerShortcut"), 0);
    if (ImGui::Combo("Controller shortcut", &shortcut, "Menu / touch only\0L3\0")) {
        CVarSetInteger(CVAR_SETTING("DualScreen.ControllerShortcut"), shortcut);
        changed = true;
    }
    if (shortcut)
        ImGui::TextWrapped("L3 replaces its gameplay action while dual-screen mode is active. Leave this off to retain "
                           "L3 for Manual Jump.");
    ImGui::BeginDisabled(!surface || !Safe());
    if (ImGui::Button("Navigate Lower Screen")) {
        focusRequest = true;
        menuFocusWaitFrames = 10;
        const auto gui = Ship::Context::GetRawInstance()->GetWindow()->GetGui();
        if (gui->GetMenu())
            gui->GetMenu()->Hide();
    }
    ImGui::EndDisabled();
    ImGui::TextWrapped("HUD and map move to the lower display. Touch Assign Items or choose Navigate Lower Screen "
                       "here. A confirms; B returns to gameplay. Item assignment pauses gameplay.");
    ImGui::TextWrapped("Supports Ocarina of Time, Master Quest and New Master Quest.");
    ImGui::EndDisabled();
    ImGui::TextWrapped(surface ? "Lower display connected."
                               : "Waiting for a second display. The regular HUD stays available.");
    if (changed)
        Ship::Context::GetRawInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
#endif
}
