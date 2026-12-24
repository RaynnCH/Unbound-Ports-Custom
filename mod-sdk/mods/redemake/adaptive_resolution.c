// ReDemake Adaptive Resolution module for redemake.o2r.
//
// Port of build/gameplay-overhaul-933's AdaptiveResolutionController
// (soh/soh/Android/AdaptiveResolution.h): lowers the render resolution only
// after sustained missed refresh intervals, and only keeps the reduction if
// measured frame time improves. The configured scale is never changed.
//
// The brain lives here; applying the effective scale is the host's generic
// resolution claim (RequestResolutionScale), driven from OnRenderFrameUpdate
// at the presentation rate, exactly where the source updated it. On a host
// without the claim/hook the toggle is shown but inert.
#include "soh/ModApi/ModApi.h"
#include "redemake_menu.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

int32_t CVarGetInteger(const char* name, int32_t defaultValue);

#define CVAR_MASTER "gMods.ReDemake.Enabled"
#define CVAR_ADAPTIVE_RESOLUTION "gMods.ReDemake.AdaptiveResolution"
#define CLAIM_OWNER "redemake.adaptive-resolution"

static const SOHModApi* sApi;
static bool sHostReady;

// --- Controller (1:1 port; see the source header for the rationale) ---

typedef struct {
    float configuredScale;
    float scale;
    float previousScale;
    float baselineAverage;
    float windowTime;
    float evaluationTime;
    uint32_t targetFps;
    uint32_t windowFrames;
    uint32_t missedFrames;
    uint32_t evaluationFrames;
    int32_t sceneId;
    bool initialized;
    bool active;
    bool evaluating;
    bool downscaleWasIneffective;
} AdaptiveResolutionController;

static AdaptiveResolutionController sController;

static float ClampF(float value, float min, float max) {
    return value < min ? min : (value > max ? max : value);
}

static void ControllerClearWindow(AdaptiveResolutionController* c) {
    c->windowFrames = 0;
    c->missedFrames = 0;
    c->windowTime = 0.0f;
}

static void ControllerReset(AdaptiveResolutionController* c, float configuredScale, uint32_t targetFps,
                            int32_t sceneId, bool active) {
    c->configuredScale = configuredScale;
    c->targetFps = targetFps;
    c->sceneId = sceneId;
    c->active = active;
    c->initialized = true;
    c->scale = configuredScale;
    c->previousScale = configuredScale;
    c->baselineAverage = 0.0f;
    c->downscaleWasIneffective = false;
    c->evaluating = false;
    c->evaluationFrames = 0;
    c->evaluationTime = 0.0f;
    ControllerClearWindow(c);
}

static float ControllerUpdate(AdaptiveResolutionController* c, float configuredScale, float frameTimeSeconds,
                              uint32_t targetFps, bool enabled, int32_t sceneId) {
    const uint32_t kObservationWindowFrames = 60;
    const uint32_t kEvaluationFrames = 120;
    const uint32_t kMissedFramesToAct = 4;
    const float kScaleStep = 0.9f;
    const float kRequiredImprovement = 0.03f;

    if (!isfinite(configuredScale)) {
        configuredScale = 1.0f;
    }
    configuredScale = ClampF(configuredScale, 0.5f, 2.0f);

    // 25 FPS targets are a common handheld choice; the missed-frame and
    // improvement checks below still gate every actual scale change.
    const bool active = enabled && targetFps >= 25;
    if (!c->initialized || configuredScale != c->configuredScale || targetFps != c->targetFps ||
        sceneId != c->sceneId || active != c->active) {
        ControllerReset(c, configuredScale, targetFps, sceneId, active);
    }

    if (!active || !isfinite(frameTimeSeconds) || frameTimeSeconds <= 0.0f || frameTimeSeconds > 0.25f) {
        ControllerClearWindow(c);
        if (c->evaluating) {
            // A pause or app switch invalidates the before/after timing comparison.
            c->evaluating = false;
            c->evaluationFrames = 0;
            c->evaluationTime = 0.0f;
        }
        return c->scale;
    }

    if (c->evaluating) {
        c->evaluationTime += frameTimeSeconds;
        ++c->evaluationFrames;
        if (c->evaluationFrames >= kEvaluationFrames) {
            const float evaluationAverage = c->evaluationTime / (float)c->evaluationFrames;
            // Don't trade image quality for a resolution change that didn't make a
            // measurable difference; that generally means the bottleneck is elsewhere.
            if (evaluationAverage >= c->baselineAverage * (1.0f - kRequiredImprovement)) {
                c->scale = c->previousScale;
                c->downscaleWasIneffective = true;
            }
            c->evaluating = false;
            c->evaluationFrames = 0;
            c->evaluationTime = 0.0f;
            ControllerClearWindow(c);
        }
        return c->scale;
    }

    c->windowTime += frameTimeSeconds;
    ++c->windowFrames;
    if (frameTimeSeconds > (1.5f / (float)targetFps)) {
        ++c->missedFrames;
    }

    if (c->windowFrames >= kObservationWindowFrames) {
        const float averageFrameTime = c->windowTime / (float)c->windowFrames;
        if (c->missedFrames >= kMissedFramesToAct && !c->downscaleWasIneffective) {
            const float minimumScale = c->configuredScale < 0.5f ? c->configuredScale : 0.5f;
            const float nextScale = c->scale * kScaleStep > minimumScale ? c->scale * kScaleStep : minimumScale;
            if (nextScale < c->scale) {
                c->previousScale = c->scale;
                c->scale = nextScale;
                c->baselineAverage = averageFrameTime;
                c->evaluating = true;
                c->evaluationFrames = 0;
                c->evaluationTime = 0.0f;
            }
        }
        ControllerClearWindow(c);
    }

    return c->scale;
}

// --- Host wiring ---

static void OnRenderFrameUpdate(float frameTimeSeconds) {
    if (!sHostReady) {
        return;
    }
    const bool enabled = CVarGetInteger(CVAR_MASTER, 1) != 0 && CVarGetInteger(CVAR_ADAPTIVE_RESOLUTION, 1) != 0;
    SOHResolutionState state = { sizeof(SOHResolutionState) };
    if (!sApi->GetResolutionState(&state)) {
        return;
    }
    const bool gate = enabled && !state.advancedEnabled && !state.lowResEnabled && !state.debuggerActive;
    const float effective = ControllerUpdate(&sController, state.configuredScale, frameTimeSeconds, state.targetFps,
                                             gate, state.sceneNum);
    if (gate && effective < state.configuredScale - 0.0001f) {
        sApi->RequestResolutionScale(CLAIM_OWNER, 100, effective);
    } else {
        // Releasing restores the player's configured scale in the host.
        sApi->ReleaseResolutionScale(CLAIM_OWNER);
    }
}

void ReDemakeAdaptiveResolution_Init(const SOHModApi* api) {
    sApi = api;
    if (sApi == NULL || !SOH_MOD_API_HAS(sApi, RegisterMenuWidget)) {
        return;
    }
    sHostReady = SOH_MOD_API_HAS(sApi, RequestResolutionScale) && SOH_MOD_API_HAS(sApi, HasHook) &&
                 sApi->HasHook("OnRenderFrameUpdate");

    ReDemakeMenu_Place(RM_GENERAL, 1);
    SOHModMenuWidget group = { sizeof(SOHModMenuWidget) };
    group.section = RM_SECTION;
    group.sidebar = sRmSidebar;
    group.column = sRmColumn;
    group.type = SOH_MOD_MENU_SEPARATOR_TEXT;
    group.label = "Performance";
    sApi->RegisterMenuWidget(&group);
    SOHModMenuWidget widget = { sizeof(SOHModMenuWidget) };
    widget.section = RM_SECTION;
    widget.sidebar = sRmSidebar;
    widget.column = sRmColumn;
    widget.type = SOH_MOD_MENU_CHECKBOX;
    widget.label = "Adaptive Internal Resolution";
    widget.cvar = CVAR_ADAPTIVE_RESOLUTION;
    widget.tooltip = "Lowers the render resolution only after sustained missed refresh intervals, and keeps the "
                     "lower scale only when it measurably improves frame time. Your configured Internal Resolution "
                     "is restored when you change scene. Needs a 25+ FPS target and is disabled while Advanced "
                     "Resolution is on.";
    widget.defaultInt = 1;
    sApi->RegisterMenuWidget(&widget);

    if (sHostReady) {
        sApi->RegisterHookByName("OnRenderFrameUpdate", (void*)OnRenderFrameUpdate);
    } else if (SOH_MOD_API_HAS(sApi, Log)) {
        sApi->Log("[ReDemake] Adaptive Resolution inactive (host lacks the resolution claim)");
    }
}
