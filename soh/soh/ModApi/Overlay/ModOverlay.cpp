#include "ModOverlay.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include <imgui.h>
#include <libultraship/libultraship.h>
#include <spdlog/spdlog.h>

#include "soh/cvar_prefixes.h"

namespace {

struct Overlay {
    std::string key;
    int32_t priority = 0;
    uint32_t flags = 0;
    void (*draw)(float width, float height) = nullptr;
    bool (*onPointer)(float x, float y, int32_t phase, int32_t pointerId) = nullptr;
    bool (*onBack)(void) = nullptr;
    bool (*onConfirm)(void) = nullptr;
};

// Registration happens in ModInit (game thread); pointer/Back dispatch may
// come from the platform UI thread and draw from the render thread, so the
// registry is mutex-guarded and dispatch works on a snapshot.
std::mutex sMutex;
std::vector<Overlay> sOverlays; // ascending priority
std::unordered_map<int32_t, std::string> sPointerOwners;
std::atomic<uint32_t> sQueuedButtons{ 0 };

std::vector<Overlay> Snapshot() {
    std::lock_guard<std::mutex> lock(sMutex);
    return sOverlays;
}

bool MenuCaptured() {
    const auto context = Ship::Context::GetRawInstance();
    return context != nullptr && context->GetWindow() != nullptr && context->GetWindow()->GetGui() != nullptr &&
           context->GetWindow()->GetGui()->IsMenuInputCaptured();
}

class ModOverlayWindow final : public Ship::GuiWindow {
  public:
    using GuiWindow::GuiWindow;

    void Draw() override {
        DrawElement();
    }
    void InitElement() override {
    }
    void UpdateElement() override {
    }
    void DrawElement() override {
        const std::vector<Overlay> overlays = Snapshot();
        if (overlays.empty()) {
            return;
        }
        const bool menu = MenuCaptured();
        const ImGuiIO& io = ImGui::GetIO();
        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(io.DisplaySize);
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                                       ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                                       ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                                       ImGuiWindowFlags_NoBringToFrontOnFocus;
        if (ImGui::Begin("##ModOverlay", nullptr, flags)) {
            for (const Overlay& overlay : overlays) {
                if (overlay.draw == nullptr) {
                    continue;
                }
                if (menu && (overlay.flags & SOH_MOD_OVERLAY_DRAW_OVER_MENU) == 0) {
                    continue;
                }
                overlay.draw(io.DisplaySize.x, io.DisplaySize.y);
            }
        }
        ImGui::End();
    }
};

std::shared_ptr<ModOverlayWindow> sWindow;

} // namespace

void ModOverlay_Init() {
    auto gui = Ship::Context::GetRawInstance()->GetWindow()->GetGui();
    sWindow = std::make_shared<ModOverlayWindow>(CVAR_WINDOW("ModOverlay"), "Mod Overlay");
    gui->AddGuiWindow(sWindow);
    sWindow->Show(); // overlays decide their own visibility per frame
}

extern "C" bool ModOverlay_Register(const SOHModOverlay* overlay) {
    if (overlay == nullptr || overlay->key == nullptr || overlay->key[0] == '\0' ||
        overlay->structSize < sizeof(SOHModOverlay)) {
        return false;
    }
    Overlay entry;
    entry.key = overlay->key;
    entry.priority = overlay->priority;
    entry.flags = overlay->flags;
    entry.draw = overlay->draw;
    entry.onPointer = overlay->onPointer;
    entry.onBack = overlay->onBack;
    entry.onConfirm = overlay->onConfirm;
    std::lock_guard<std::mutex> lock(sMutex);
    for (const Overlay& existing : sOverlays) {
        if (existing.key == entry.key) {
            SPDLOG_WARN("[ModOverlay] Overlay '{}' is already registered; keeping the first", entry.key);
            return false;
        }
    }
    sOverlays.push_back(entry);
    std::stable_sort(sOverlays.begin(), sOverlays.end(),
                     [](const Overlay& a, const Overlay& b) { return a.priority < b.priority; });
    return true;
}

extern "C" void ModOverlay_QueueButtonPress(uint32_t buttonMask) {
    sQueuedButtons.fetch_or(buttonMask, std::memory_order_release);
}

extern "C" uint32_t ModOverlay_TakeQueuedButtons(void) {
    return sQueuedButtons.exchange(0, std::memory_order_acq_rel);
}

extern "C" bool ModOverlay_HandlePointer(float x, float y, int32_t phase, int32_t pointerId) {
    const std::vector<Overlay> overlays = Snapshot();
    if (phase != SOH_POINTER_DOWN) {
        std::string owner;
        {
            std::lock_guard<std::mutex> lock(sMutex);
            const auto it = sPointerOwners.find(pointerId);
            if (it != sPointerOwners.end()) {
                owner = it->second;
                if (phase == SOH_POINTER_UP || phase == SOH_POINTER_CANCEL) {
                    sPointerOwners.erase(it);
                }
            }
        }
        if (owner.empty()) {
            return false;
        }
        for (const Overlay& overlay : overlays) {
            if (overlay.key == owner && overlay.onPointer != nullptr) {
                return overlay.onPointer(x, y, phase, pointerId);
            }
        }
        return false;
    }
    for (auto it = overlays.rbegin(); it != overlays.rend(); ++it) {
        if (it->onPointer != nullptr && it->onPointer(x, y, phase, pointerId)) {
            std::lock_guard<std::mutex> lock(sMutex);
            sPointerOwners[pointerId] = it->key;
            return true;
        }
    }
    return false;
}

extern "C" bool ModOverlay_HandleBack(void) {
    const std::vector<Overlay> overlays = Snapshot();
    for (auto it = overlays.rbegin(); it != overlays.rend(); ++it) {
        if (it->onBack != nullptr && it->onBack()) {
            return true;
        }
    }
    return false;
}

extern "C" bool ModOverlay_HandleConfirm(void) {
    const std::vector<Overlay> overlays = Snapshot();
    for (auto it = overlays.rbegin(); it != overlays.rend(); ++it) {
        if (it->onConfirm != nullptr && it->onConfirm()) {
            return true;
        }
    }
    return false;
}
