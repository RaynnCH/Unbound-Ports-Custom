#include "Resolution.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <string>

#include <libultraship/bridge/consolevariablebridge.h>
#include <libultraship/bridge/gfxdebuggerbridge.h>
#include <ship/Context.h>
#include <ship/window/Window.h>

#include "soh/OTRGlobals.h"
#include "soh/cvar_prefixes.h"

extern "C" {
#include "z64.h"
extern PlayState* gPlayState;
}

namespace {

struct ResolutionClaim {
    int32_t priority;
    float scale;
};

std::map<std::string, ResolutionClaim> sClaims;
float sAppliedScale = -1.0f;
float sFrameTimeSeconds = 0.0f;

float ConfiguredScale() {
    const float scale = CVarGetFloat(CVAR_INTERNAL_RESOLUTION, 1.0f);
    return std::isfinite(scale) ? std::clamp(scale, 0.5f, 2.0f) : 1.0f;
}

bool ClaimsBlocked() {
    return CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".Enabled", 0) != 0 ||
           CVarGetInteger(CVAR_LOW_RES_MODE, 0) != 0 || GfxDebuggerIsDebugging();
}

std::optional<ResolutionClaim> WinningClaim() {
    std::optional<ResolutionClaim> winner;
    for (const auto& [owner, claim] : sClaims) {
        if (!winner || claim.priority > winner->priority ||
            (claim.priority == winner->priority && claim.scale < winner->scale)) {
            winner = claim;
        }
    }
    return winner;
}

} // namespace

extern "C" bool Resolution_GetState(SOHResolutionState* state) {
    if (state == nullptr || state->structSize < sizeof(SOHResolutionState)) {
        return false;
    }
    state->configuredScale = ConfiguredScale();
    state->effectiveScale = sAppliedScale >= 0.0f ? sAppliedScale : state->configuredScale;
    state->frameTimeSeconds = sFrameTimeSeconds;
    state->targetFps = OTRGlobals::Instance != nullptr ? OTRGlobals::Instance->GetInterpolationFPS() : 0;
    state->sceneNum = gPlayState != nullptr ? gPlayState->sceneNum : -1;
    state->advancedEnabled = CVarGetInteger(CVAR_PREFIX_ADVANCED_RESOLUTION ".Enabled", 0) != 0;
    state->lowResEnabled = CVarGetInteger(CVAR_LOW_RES_MODE, 0) != 0;
    state->debuggerActive = GfxDebuggerIsDebugging();
    state->claimActive = WinningClaim().has_value();
    return true;
}

extern "C" bool Resolution_Request(const char* owner, int32_t priority, float scale) {
    if (owner == nullptr || owner[0] == '\0' || !std::isfinite(scale)) {
        return false;
    }
    sClaims[owner] = ResolutionClaim{ priority, std::clamp(scale, 0.5f, 2.0f) };
    return true;
}

extern "C" void Resolution_Release(const char* owner) {
    if (owner != nullptr) {
        sClaims.erase(owner);
    }
}

void Resolution_NoteRenderFrame(float frameTimeSeconds) {
    if (std::isfinite(frameTimeSeconds) && frameTimeSeconds > 0.0f) {
        sFrameTimeSeconds = frameTimeSeconds;
    }
}

void Resolution_Apply() {
    auto* context = Ship::Context::GetRawInstance();
    if (context == nullptr || context->GetWindow() == nullptr) {
        return;
    }
    if (ClaimsBlocked()) {
        // Advanced Resolution / N64 mode / the debugger own the framebuffer.
        // Forget what we applied so the configured scale is re-applied when
        // they let go, instead of leaving a stale claim scale behind.
        sAppliedScale = -1.0f;
        return;
    }
    const float configured = ConfiguredScale();
    const auto winner = WinningClaim();
    // The player's slider always caps a claim: lowering it takes effect at
    // once, and releasing the last claim restores it exactly.
    const float desired = winner ? std::min(winner->scale, configured) : configured;
    if (std::fabs(desired - sAppliedScale) > 0.0001f) {
        context->GetWindow()->SetResolutionMultiplier(desired);
        sAppliedScale = desired;
    }
}
