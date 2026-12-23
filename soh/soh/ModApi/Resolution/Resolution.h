#ifndef SOH_MOD_API_RESOLUTION_H
#define SOH_MOD_API_RESOLUTION_H

#include <stdbool.h>
#include <stdint.h>

// A snapshot of the host's internal-resolution state, for dynamic-resolution
// mods. Set structSize to sizeof(SOHResolutionState) before calling.
typedef struct {
    uint32_t structSize;
    float configuredScale;  // The player's Internal Resolution slider; claims never change it.
    float effectiveScale;   // The scale the host last applied (configuredScale while no claim wins).
    float frameTimeSeconds; // Duration of the last rendered frame, as the host measured it.
    uint32_t targetFps;     // Interpolation target the host is presenting at.
    int16_t sceneNum;       // Current scene, or -1 outside gameplay.
    bool advancedEnabled;   // Advanced Resolution owns the framebuffer; claims are not applied.
    bool lowResEnabled;     // N64 (low-res) mode owns the framebuffer; claims are not applied.
    bool debuggerActive;    // The graphics debugger is stepping; claims are not applied.
    bool claimActive;       // A resolution claim currently wins arbitration.
} SOHResolutionState;

#ifdef __cplusplus
extern "C" {
#endif

bool Resolution_GetState(SOHResolutionState* state);
// Claim an effective internal-resolution scale (0.5..2.0, never above the
// player's configured scale). The highest priority claim wins; ties go to the
// smallest scale. The host applies the winner after each rendered frame and
// restores the configured scale when the last claim is released. Re-requesting
// with the same owner replaces that owner's claim.
bool Resolution_Request(const char* owner, int32_t priority, float scale);
void Resolution_Release(const char* owner);

#ifdef __cplusplus
}

// Applies the winning claim (or restores the configured scale) if it changed.
// Called by the host after every rendered frame and from the Internal
// Resolution slider, so the slider always caps a live claim.
void Resolution_Apply();
// Records the last rendered frame's duration for Resolution_GetState.
void Resolution_NoteRenderFrame(float frameTimeSeconds);
#endif

#endif
