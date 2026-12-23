#ifndef SOH_MOD_API_MOD_OVERLAY_H
#define SOH_MOD_API_MOD_OVERLAY_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Generic per-frame overlay for mods: screen-space drawing, touch pointer
// events and contextual Back/OK, without a GuiWindow of their own.
//
// draw(width, height) runs once per rendered frame inside a fullscreen,
// input-transparent ImGui window, so the ModUI_Draw* helpers (window draw
// list, absolute pixels, colours packed as 0xAABBGGRR) work there.
// Overlays draw in ascending priority order (higher priority on top) and
// receive pointer/Back/OK in descending priority order until one consumes
// the event. Unless SOH_MOD_OVERLAY_DRAW_OVER_MENU is set, draw is skipped
// while the SoH menu captures input.
//
// onPointer(x, y, phase, pointerId): x/y are normalised to 0..1 over the
// game view. On Android, touches that hit a touch-control are owned by the
// touch controls and never reach overlays; unclaimed touches are offered
// here (down/move/up/cancel). Returning true on down claims the pointer:
// its move/up/cancel keep coming to the same overlay.
//
// onBack(): Android Back, after the touch-layout editor and before SDL
// (so before the SoH menu opens). Not offered while the SoH menu already
// captures input. Return true when consumed, e.g. queue BTN_B to put the
// ocarina away instead of opening the menu over it.
//
// onConfirm(): the OK counterpart of onBack. The host has no platform OK
// event source yet; dispatch exists so a future touch OK chip or gamepad
// confirm can reach overlays without another ABI change. Mods may also
// treat a tap on their own chrome as OK via onPointer.
//
// Threading: draw runs on the render thread. onPointer/onBack may run on
// the platform UI thread, so they must only touch thread-safe state
// (flags, QueueButtonPress) and leave game-state work to a game hook.
//
// QueueButtonPress(mask) queues one frame of N64 pad buttons (BTN_A,
// BTN_B, ...) into pad 0, bypassing the touch-controls gate exactly once,
// so contextual OK/Back works with touch controls off or a gamepad only.

#define SOH_MOD_OVERLAY_DRAW_OVER_MENU (1u << 0)

typedef enum {
    SOH_POINTER_DOWN = 0,
    SOH_POINTER_MOVE = 1,
    SOH_POINTER_UP = 2,
    SOH_POINTER_CANCEL = 3,
} SOHPointerPhase;

typedef struct {
    uint32_t structSize;
    const char* key; // unique, stable; first registration wins
    int32_t priority;
    uint32_t flags; // SOH_MOD_OVERLAY_*
    void (*draw)(float width, float height);
    bool (*onPointer)(float x, float y, int32_t phase, int32_t pointerId);
    bool (*onBack)(void);
    bool (*onConfirm)(void);
} SOHModOverlay;

bool ModOverlay_Register(const SOHModOverlay* overlay);
void ModOverlay_QueueButtonPress(uint32_t buttonMask);
// Host-side dispatch (platform glue and TouchHud); not part of the mod ABI.
bool ModOverlay_HandlePointer(float x, float y, int32_t phase, int32_t pointerId);
bool ModOverlay_HandleBack(void);
bool ModOverlay_HandleConfirm(void);
uint32_t ModOverlay_TakeQueuedButtons(void);

#ifdef __cplusplus
}

void ModOverlay_Init();
#endif

#endif
