#include <libultraship/bridge.h>
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/OTRGlobals.h"
#include "soh/ShipInit.hpp"
#include "soh/cvar_prefixes.h"
#include "Sprint.h"
#include "soh/Enhancements/controls/TouchHud.h"

extern "C" {
#include "functions.h"
#include "variables.h"
#include "macros.h"
extern PlayState* gPlayState;
void Player_Action_Roll(Player* player, PlayState* play);
}

#define CVAR_SPRINT CVAR_ENHANCEMENT("Sprint")
#define CVAR_SPRINT_MODE CVAR_ENHANCEMENT("SprintMode") // 0 = toggle, 1 = hold, 2 = hold A after a roll,
                                                        // 3 = tap A (roll) to start, hold A to keep sprinting
// Settings (ReDemake > Sprint). Defaults are the remake sprint: clearly faster than a roll, with a
// strong pose, wider view, heavy dust and heavy steps (see MigrateSprintRemakeV2 for existing configs).
#define CVAR_SPRINT_SPEED CVAR_ENHANCEMENT("SprintSpeed")                   // top speed, percent (default 165, above roll speed)
#define CVAR_SPRINT_SENSITIVITY CVAR_ENHANCEMENT("SprintSensitivity")       // stick push needed to start, percent
#define CVAR_SPRINT_STAMINA CVAR_ENHANCEMENT("SprintStamina")               // sprint uses stamina
#define CVAR_SPRINT_STAMINA_SEC CVAR_ENHANCEMENT("SprintStaminaSeconds")    // full stamina lasts this long
#define CVAR_SPRINT_RECOVER_SEC CVAR_ENHANCEMENT("SprintStaminaRecovery")   // seconds to refill from empty
#define CVAR_SPRINT_BAR CVAR_ENHANCEMENT("SprintStaminaBar")                // show the stamina bar
#define CVAR_SPRINT_CAMERA CVAR_ENHANCEMENT("SprintCamera")                 // widen the field of view
#define CVAR_SPRINT_FOV CVAR_ENHANCEMENT("SprintFovBoost")                  // degrees added at full sprint
#define CVAR_SPRINT_STEPS CVAR_ENHANCEMENT("SprintStepSound")               // footstep intensity, percent
#define CVAR_SPRINT_SURFACE CVAR_ENHANCEMENT("SprintSurfaceDust")           // dust colour follows the floor
#define CVAR_SPRINT_SLOPE CVAR_ENHANCEMENT("SprintSlope")                   // uphill slows, downhill speeds up
#define CVAR_SPRINT_WINDUP CVAR_ENHANCEMENT("SprintWindUp")                 // frames to reach top speed (default 6)
#define CVAR_SPRINT_WINDDOWN CVAR_ENHANCEMENT("SprintWindDown")             // frames to slow back down (default 8)
#define CVAR_SPRINT_POSE CVAR_ENHANCEMENT("SprintPose")                     // lean + wider arm/leg swing
#define CVAR_SPRINT_POSE_STRENGTH CVAR_ENHANCEMENT("SprintPoseIntensity")   // pose strength, percent
#define CVAR_SPRINT_DUST CVAR_ENHANCEMENT("SprintDust")                     // kicked-up dust
#define CVAR_SPRINT_DUST_AMOUNT CVAR_ENHANCEMENT("SprintDustAmount")        // 0 light, 1 normal, 2 heavy
#define CVAR_SPRINT_TIRED CVAR_ENHANCEMENT("SprintTired")                   // tired animation + slowdown when out of stamina
#define CVAR_SPRINT_WINDED CVAR_ENHANCEMENT("SprintWinded")                 // heavy breathing after a long sprint
#define CVAR_SPRINT_TIRED_SLOW CVAR_ENHANCEMENT("SprintTiredSlowdown")      // percent slower while tired (default 30)
#define CVAR_SPRINT_BLOCK_TARGET CVAR_ENHANCEMENT("SprintBlockTarget")      // no sprint while Z-targeting
#define CVAR_SPRINT_BLOCK_SHIELD CVAR_ENHANCEMENT("SprintBlockShield")      // no sprint with the shield raised
#define CVAR_SPRINT_BLOCK_CARRY CVAR_ENHANCEMENT("SprintBlockCarry")        // no sprint while carrying an object

constexpr float kRunSpeedRef = 9.0f;       // reference top run speed used for the start threshold
constexpr float kGameFps = 20.0f;          // the player update runs at the game's 20 Hz tick

static bool sToggled = false;
static bool sRolledHeld = false; // mode 2: A was held through a roll
static bool sTapPending = false; // mode 3: A pressed while running, waiting to see the roll start
static int sTapPendingFrames = 0;
static bool sTapArmed = false;   // mode 3: tap confirmed (rolling), sprint starts as the roll ends
static int sTapGraceFrames = 0;  // mode 3: sprint kept alive after a tap, holding A keeps it going
static int sTapLostFrames = 0;   // mode 3: ticks the sprint conditions have been missing (flicker tolerance)
static float sPoseBlend = 1.0f;  // 0 during a roll, eases back in over ~3 ticks so the pose reads at once
// Mode 3 tuning (20 Hz ticks): a tap alone sprints for this long after the roll; holding A has no limit.
constexpr int kTapGraceFrames = 60;   // 3 s: a tap alone must be long enough to see and feel the sprint
constexpr int kTapPendingFrames = 10; // window for the A press to turn into a roll (context actions expire)
constexpr int kTapLostFrames = 10;    // one tick without ground/movement must not kill an armed sprint
constexpr float kRollChainMinSpeed = 4.5f; // roll entered while moving, not a standstill roll
constexpr float kTapStartSpeed = 2.5f;     // mode 3 ignores the sensitivity slider: any real run can start it
constexpr float kTapSustainSpeed = 2.0f;   // ...and any continued movement keeps it alive
static bool sActive = false;
static int sStillFrames = 0;
static int sDustTimer = 0;
static float sRamp = 0.0f; // 0..1 wind-up toward full sprint speed
static float sTired = 0.0f; // 0..1, rises while out of stamina, falls once it has recovered
static float sStamina = 1.0f; // 0..1
static bool sExhausted = false; // ran out of stamina: sprint stays off until it has recovered a bit
static float sSlope = 1.0f; // smoothed slope speed factor
static float sAccel = 0.0f; // 0..1, high while the sprint is still speeding up (extra forward lean)
static float sExertion = 0.0f; // 0..1, builds while sprinting and fades while resting (drives the heavy breathing)
static float sBreathPhase = 0.0f; // radians, advanced every tick; faster breathing when more worn out

static bool SprintEnabled() {
    return CVarGetInteger(CVAR_SPRINT, 0) != 0;
}

static void ClearSprint() {
    sToggled = false;
    sRolledHeld = false;
    sTapPending = false;
    sTapPendingFrames = 0;
    sTapArmed = false;
    sTapGraceFrames = 0;
    sTapLostFrames = 0;
    sPoseBlend = 1.0f;
    sActive = false;
    sStillFrames = 0;
    sDustTimer = 0;
    sRamp = 0.0f;
    sTired = 0.0f;
    sSlope = 1.0f;
    sAccel = 0.0f;
    sExertion = 0.0f;
    sBreathPhase = 0.0f;
}

static bool CanSprintNow(Player* player) {
    constexpr u32 blocked = PLAYER_STATE1_ON_HORSE | PLAYER_STATE1_IN_WATER | PLAYER_STATE1_CLIMBING_LEDGE |
                            PLAYER_STATE1_CLIMBING_LADDER | PLAYER_STATE1_FIRST_PERSON | PLAYER_STATE1_TALKING |
                            PLAYER_STATE1_IN_CUTSCENE;
    u32 extra = 0;
    if (CVarGetInteger(CVAR_SPRINT_BLOCK_TARGET, 0)) {
        extra |= PLAYER_STATE1_HOSTILE_LOCK_ON | PLAYER_STATE1_FRIENDLY_ACTOR_FOCUS | PLAYER_STATE1_PARALLEL;
    }
    if (CVarGetInteger(CVAR_SPRINT_BLOCK_SHIELD, 0)) {
        extra |= PLAYER_STATE1_SHIELDING;
    }
    if (CVarGetInteger(CVAR_SPRINT_BLOCK_CARRY, 0)) {
        extra |= PLAYER_STATE1_CARRYING_ACTOR;
    }
    return (player->stateFlags1 & (blocked | extra)) == 0 && player->currentBoots != PLAYER_BOOTS_IRON &&
           (player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) != 0;
}


// Speed factor from the ground's slope along the direction Link runs: uphill slows, downhill speeds up a little.
static float SlopeTarget(Player* player) {
    CollisionPoly* poly = player->actor.floorPoly;
    if (poly == nullptr || !CVarGetInteger(CVAR_SPRINT_SLOPE, 1)) {
        return 1.0f;
    }
    float nx = COLPOLY_GET_NORMAL(poly->normal.x);
    float ny = COLPOLY_GET_NORMAL(poly->normal.y);
    float nz = COLPOLY_GET_NORMAL(poly->normal.z);
    if (ny < 0.3f) {
        return 1.0f;
    }
    s16 yaw = player->actor.world.rot.y;
    float grade = -(nx * Math_SinS(yaw) + nz * Math_CosS(yaw)) / ny; // > 0 when the ground rises ahead
    return std::clamp(1.0f - grade * 0.5f, 0.75f, 1.15f);
}

// Dust colour from the floor surface id. floorSfxOffset is an SFX offset, not
// a surface id; reading it as one produced pink/green dust on plain dirt.
static void DustColors(Player* player, Color_RGBA8* prim, Color_RGBA8* env) {
    *prim = { 215, 190, 155, 255 };
    *env = { 150, 118, 84, 255 }; // dirt, same family as the game's own dust
    if (!CVarGetInteger(CVAR_SPRINT_SURFACE, 1) || gPlayState == nullptr || player->actor.floorPoly == nullptr) {
        return;
    }
    switch (func_80041F10(&gPlayState->colCtx, player->actor.floorPoly, player->actor.floorBgId)) {
        case 1: // sand
            *prim = { 232, 214, 170, 255 };
            *env = { 198, 172, 118, 255 };
            break;
        case 2: // concrete
        case 13: // iron
            *prim = { 205, 205, 208, 255 };
            *env = { 132, 132, 140, 255 };
            break;
        case 8: // grass: muted green-brown, never saturated
            *prim = { 196, 205, 160, 255 };
            *env = { 112, 132, 88, 255 };
            break;
        case 12: // ice
            *prim = { 225, 238, 248, 255 };
            *env = { 170, 198, 224, 255 };
            break;
        default: // ground / dirt / everything else stays neutral brown
            break;
    }
}

static void UpdateSprint() {
    if (gPlayState == nullptr || !SprintEnabled()) {
        ClearSprint();
        return;
    }
    Player* player = GET_PLAYER(gPlayState);
    Input* input = &gPlayState->state.input[0];
    const bool held = CHECK_BTN_ALL(input->cur.button, BTN_CUSTOM_SPRINT);
    const bool pressed = CHECK_BTN_ALL(input->press.button, BTN_CUSTOM_SPRINT);
    // "Stick sensitivity": how fast Link must already be moving (as a share of a full run) before sprint starts.
    const float startSpeed = std::clamp(CVarGetInteger(CVAR_SPRINT_SENSITIVITY, 35), 10, 90) / 100.0f * kRunSpeedRef;
    const bool moving = player->linearVelocity > startSpeed;
    const bool allowed = CanSprintNow(player);

    const int sprintMode = CVarGetInteger(CVAR_SPRINT_MODE, 0);
    const bool rolling = player->actionFunc == Player_Action_Roll;
    if (sprintMode == 3) {
        // Remake style: tap A while running and Link rolls as usual, then comes out of the roll already
        // sprinting; keep A held to keep sprinting, let go and the sprint winds down after a short grace.
        // A stays the vanilla context/roll button - nothing is suppressed - so a press that turns into
        // talking/opening/climbing instead of a roll simply expires unarmed. Tapping A again mid-sprint
        // rolls again and re-arms, so roll and sprint chain into each other without a speed dip: the
        // ramp pre-warms during the roll (pose is gated off while rolling, see Sprint_GetPose) and the
        // default top speed (165%) sits above the roll's own speed target (1.5x run, see
        // Player_Action_Roll), so Link visibly surges as he comes out of the roll.
        const bool aHeld = CHECK_BTN_ALL(input->cur.button, BTN_A);
        const bool aPressed = CHECK_BTN_ALL(input->press.button, BTN_A);
        // Deliberately not gated on `moving`/`allowed`: the sensitivity slider can demand more speed
        // than a run ever reaches, and the ground flag flickers on steps and slopes. A press that
        // turns into a context action instead of a roll still expires unarmed below.
        if (aPressed && player->linearVelocity > kTapStartSpeed) {
            sTapPending = true;
            sTapPendingFrames = kTapPendingFrames;
        }
        if (rolling && (sTapPending || ((aHeld || aPressed) && player->linearVelocity >= kRollChainMinSpeed))) {
            sTapArmed = true;
            sTapPending = false;
            sTapLostFrames = 0;
        } else if (sTapPending && --sTapPendingFrames <= 0) {
            sTapPending = false;
        }
        if (rolling && player->av2.bonked) {
            sTapArmed = false; // bonked into a wall: do not sprint out of it
            sTapGraceFrames = 0;
        }
        if (rolling && sTapArmed) {
            sTapGraceFrames = kTapGraceFrames;
            sTapLostFrames = 0;
            sActive = false; // speed/pose take over the frame the roll ends, ramp already warm
        } else if (sTapArmed && player->linearVelocity > kTapSustainSpeed && allowed) {
            sTapLostFrames = 0;
            sActive = aHeld || sTapGraceFrames > 0;
            if (!aHeld && sTapGraceFrames > 0) {
                sTapGraceFrames--;
            }
            if (!sActive) {
                sTapArmed = false;
            }
        } else {
            sActive = false;
            // Tolerate brief condition loss (ground flag flicker, a step, a slope crest) instead of
            // disarming on the first bad tick; only a real stop ends the sprint.
            if (!rolling && sTapArmed && ++sTapLostFrames > kTapLostFrames) {
                sTapArmed = false;
                sTapGraceFrames = 0;
                sTapLostFrames = 0;
            }
        }
    } else if (sprintMode == 2) {
        // Same button as the roll (A): roll as usual, keep A held and Link keeps going as a sprint.
        const bool aHeld = CHECK_BTN_ALL(input->cur.button, BTN_A);
        if (aHeld && player->actionFunc == Player_Action_Roll) {
            sRolledHeld = true;
        }
        if (!aHeld || !allowed) {
            sRolledHeld = false;
        }
        sActive = sRolledHeld && moving && allowed;
    } else if (sprintMode == 1) {
        sActive = held && moving && allowed;
    } else {
        if (pressed) {
            sToggled = !sToggled;
        }
        // Toggle ends when Link stops for a moment or can no longer sprint (water, ladders, talking...).
        sStillFrames = moving ? 0 : sStillFrames + 1;
        if (!allowed || sStillFrames > 10) {
            sToggled = false;
        }
        sActive = sToggled && moving && allowed;
    }

    sPoseBlend = rolling ? 0.0f : std::min(1.0f, sPoseBlend + 1.0f / 3.0f);

    // Stamina: drains while sprinting, refills otherwise. At zero sprint stops until a third has recovered.
    if (CVarGetInteger(CVAR_SPRINT_STAMINA, 0)) {
        const float drain = 1.0f / (std::max(1, CVarGetInteger(CVAR_SPRINT_STAMINA_SEC, 8)) * kGameFps);
        const float refill = 1.0f / (std::max(1, CVarGetInteger(CVAR_SPRINT_RECOVER_SEC, 5)) * kGameFps);
        if (sExhausted && sStamina >= 0.33f) {
            sExhausted = false;
        }
        if (sExhausted) {
            sActive = false;
            sToggled = false;
            sRolledHeld = false;
            sTapArmed = false;
            sTapGraceFrames = 0;
        }
        sStamina = sActive ? std::max(0.0f, sStamina - drain) : std::min(1.0f, sStamina + refill);
        if (sStamina <= 0.0f) {
            sExhausted = true;
            sActive = false;
            sToggled = false;
            sRolledHeld = false;
            sTapArmed = false;
            sTapGraceFrames = 0;
        }
    } else {
        sStamina = 1.0f;
        sExhausted = false;
    }

    // Tiredness follows the exhausted state (eased, so Link slumps and recovers gradually).
    sTired += ((sExhausted && CVarGetInteger(CVAR_SPRINT_TIRED, 1) ? 1.0f : 0.0f) - sTired) * 0.2f;
    if (sTired < 0.01f) {
        sTired = 0.0f;
    }

    // Ease into the sprint instead of snapping to speed; ease back out when it ends.
    {
        // 0 frames means "no easing": jump straight to the end value.
        int upFrames = std::clamp(CVarGetInteger(CVAR_SPRINT_WINDUP, 6), 0, 30);
        const int downFrames = std::clamp(CVarGetInteger(CVAR_SPRINT_WINDDOWN, 8), 0, 30);
        if (sprintMode == 3) {
            upFrames = std::min(upFrames, 6); // the roll exit must surge, not wind up a second time
        }
        // Mode 3: pre-warm the ramp during the armed roll so Link exits it at full sprint speed with no
        // dip or second wind-up. The pose stays gated off until the roll ends (Sprint_GetPose).
        const bool preWarming = sprintMode == 3 && sTapArmed && rolling;
        if (sActive || preWarming) {
            sRamp = upFrames == 0 ? 1.0f : std::min(1.0f, sRamp + 1.0f / upFrames);
        } else {
            sRamp = downFrames == 0 ? 0.0f : std::max(0.0f, sRamp - 1.0f / downFrames);
        }
    }
    sSlope += (SlopeTarget(player) - sSlope) * 0.2f;
    sAccel += ((sActive && sRamp < 0.95f ? 1.0f : 0.0f) - sAccel) * 0.25f;

    // Exertion: builds with the time spent sprinting, fades while resting. It drives panting after a long sprint,
    // whether or not the stamina limit is switched on.
    {
        const float up = 1.0f / (std::max(1, CVarGetInteger(CVAR_SPRINT_STAMINA_SEC, 8)) * kGameFps);
        const float down = 1.0f / (std::max(1, CVarGetInteger(CVAR_SPRINT_RECOVER_SEC, 5)) * kGameFps * 1.5f);
        sExertion = sActive ? std::min(1.0f, sExertion + up) : std::max(0.0f, sExertion - down);
        if (sExhausted) {
            sExertion = std::max(sExertion, 1.0f - sStamina);
        }
        // About one breath every 1.5 s when slightly winded, down to 0.7 s when worn out.
        const float period = (30.0f - 16.0f * std::max(sExertion, sTired)) / 1.0f;
        sBreathPhase += 2.0f * 3.14159265f / period;
        if (sBreathPhase > 2.0f * 3.14159265f) {
            sBreathPhase -= 2.0f * 3.14159265f;
        }
    }

    if (sActive && CVarGetInteger(CVAR_SPRINT_DUST, 1)) {
        // Kicked-up dust at the feet, a few frames apart, like the run-dust used when stopping.
        if (--sDustTimer <= 0) {
            static const int kDustInterval[] = { 5, 3, 1 }; // light, normal, heavy
            sDustTimer = kDustInterval[std::clamp(CVarGetInteger(CVAR_SPRINT_DUST_AMOUNT, 2), 0, 2)];
            // Kicked backwards off both feet, big enough to read as a trail behind Link.
            const s16 yaw = player->actor.world.rot.y;
            Vec3f vel = { -Math_SinS(yaw) * 1.6f, 0.7f, -Math_CosS(yaw) * 1.6f };
            Vec3f accel = { 0.0f, 0.12f, 0.0f };
            Color_RGBA8 prim, env;
            DustColors(player, &prim, &env);
            for (int foot = 0; foot < 2; foot++) {
                Vec3f pos = player->actor.shape.feetPos[foot == 0 ? FOOT_LEFT : FOOT_RIGHT];
                EffectSsDust_Spawn(gPlayState, 5, &pos, &vel, &accel, &prim, &env, 95, 42, 16, 0);
            }
        }
    } else {
        sDustTimer = 0;
    }
}

extern "C" float Sprint_GetRunFactor(Player* player) {
    if (sRamp <= 0.0f || player != GET_PLAYER(gPlayState)) {
        return 1.0f;
    }
    const float t = sRamp * sRamp * (3.0f - 2.0f * sRamp); // smoothstep
    const float top = std::clamp(CVarGetInteger(CVAR_SPRINT_SPEED, 165), 100, 200) / 100.0f; // 165%: above roll speed, so the roll exit surges
    return (1.0f + (top - 1.0f) * t) * (1.0f + (sSlope - 1.0f) * t);
}

// Field of view added to the main camera while sprinting (eases in and out with the sprint pose).
extern "C" float Sprint_GetFovBoost(void) {
    if (!CVarGetInteger(CVAR_SPRINT_CAMERA, 1) || sRamp <= 0.0f) {
        return 0.0f;
    }
    const float t = sRamp * sRamp * (3.0f - 2.0f * sRamp);
    return t * std::clamp(CVarGetInteger(CVAR_SPRINT_FOV, 11), 0, 15);
}

// Multiplier for the footstep sound's speed input: sprinting steps sound faster and heavier.
extern "C" float Sprint_GetStepFactor(Player* player) {
    if (sRamp <= 0.0f || gPlayState == nullptr || player != GET_PLAYER(gPlayState)) {
        return 1.0f;
    }
    return 1.0f + (std::clamp(CVarGetInteger(CVAR_SPRINT_STEPS, 50), 0, 80) / 100.0f) * sRamp;
}

// ---- Stamina display -------------------------------------------------------------------------------------------
// Displays: 0 original (bar under the magic meter), 1 Breath of the Wild (ring beside Link's head),
// 2 Skyward Sword (lime wheel at Link's feet).
#define CVAR_SPRINT_DISPLAY CVAR_ENHANCEMENT("SprintStaminaDisplay")
#define CVAR_SPRINT_HUD_SIZE CVAR_ENHANCEMENT("SprintStaminaSize")
#define CVAR_SPRINT_HUD_ALPHA CVAR_ENHANCEMENT("SprintStaminaOpacity")
#define CVAR_SPRINT_HUD_HIDE CVAR_ENHANCEMENT("SprintStaminaHideFull")
#define CVAR_SPRINT_HUD_PREVIEW CVAR_ENHANCEMENT("SprintStaminaPreview")

static ImU32 StaminaColor(float v, bool exhausted, int style, float alpha) {
    auto mix = [](int a, int b, float t) { return (int)(a + (b - a) * t); };
    int r, g, b;
    if (exhausted) {
        // Blinks while empty so it is obvious sprint is off until it has recovered.
        const float blink = 0.6f + 0.4f * std::sin((float)ImGui::GetTime() * 14.0f);
        return IM_COL32(230, 60, 50, (int)(255 * alpha * blink));
    }
    if (style == 0) { // Breath of the Wild: green, then yellow when it runs low
        if (v > 0.35f) {
            r = 120; g = 225; b = 80;
        } else {
            const float t = v / 0.35f;
            r = mix(235, 120, t); g = mix(190, 225, t); b = mix(50, 80, t);
        }
    } else { // Skyward Sword: continuous green -> yellow -> red
        if (v > 0.5f) {
            const float t = (v - 0.5f) / 0.5f;
            r = mix(240, 150, t); g = mix(210, 225, t); b = mix(60, 60, t);
        } else {
            const float t = v / 0.5f;
            r = mix(230, 240, t); g = mix(70, 210, t); b = mix(60, 60, t);
        }
    }
    return IM_COL32(r, g, b, (int)(255 * alpha));
}

// Breath of the Wild: bright ring with a dark centre dot and a thin outer track, empties clockwise.
static void DrawWheelBotW(ImDrawList* dl, ImVec2 c, float R, float v, bool exhausted, float alpha) {
    const float pi = 3.14159265f;
    const float thick = R * 0.34f;
    const float r = R - thick * 0.5f;
    dl->AddCircleFilled(c, R + 2.0f, IM_COL32(0, 0, 0, (int)(95 * alpha)), 40);
    dl->AddCircle(c, R + 2.0f, IM_COL32(210, 240, 200, (int)(120 * alpha)), 40, 1.5f);
    dl->PathClear();
    dl->PathArcTo(c, r, 0.0f, 2.0f * pi, 48);
    dl->PathStroke(IM_COL32(15, 25, 15, (int)(200 * alpha)), ImDrawFlags_Closed, thick);
    if (v > 0.001f) {
        dl->PathClear();
        dl->PathArcTo(c, r, -pi * 0.5f, -pi * 0.5f + 2.0f * pi * std::min(1.0f, v), 48);
        dl->PathStroke(StaminaColor(v, exhausted, 0, alpha), 0, thick);
    }
    dl->AddCircleFilled(c, R - thick - 1.0f, IM_COL32(5, 8, 5, (int)(235 * alpha)), 32);
    dl->AddCircleFilled(c, R * 0.2f, StaminaColor(v, exhausted, 0, alpha), 16);
}

// Skyward Sword: round gauge like a lime slice: gold rim, wedges that shrink like a pie, pale centre.
static void DrawWheelSkyward(ImDrawList* dl, ImVec2 c, float R, float v, bool exhausted, float alpha) {
    const float pi = 3.14159265f;
    const float rim = R * 0.14f;
    const float inner = R - rim;
    dl->AddCircleFilled(c, R, IM_COL32(150, 130, 40, (int)(235 * alpha)), 40); // gold rim
    dl->AddCircleFilled(c, inner, IM_COL32(20, 40, 20, (int)(210 * alpha)), 40); // empty part
    if (v > 0.001f) {
        dl->PathClear();
        dl->PathArcTo(c, inner * 0.5f, -pi * 0.5f, -pi * 0.5f + 2.0f * pi * std::min(1.0f, v), 40);
        dl->PathStroke(StaminaColor(v, exhausted, 1, alpha), 0, inner);
    }
    for (int i = 0; i < 8; i++) { // wedge separators
        const float a = -pi * 0.5f + 2.0f * pi * i / 8.0f;
        dl->AddLine(ImVec2(c.x + std::cos(a) * inner * 0.18f, c.y + std::sin(a) * inner * 0.18f),
                    ImVec2(c.x + std::cos(a) * inner, c.y + std::sin(a) * inner),
                    IM_COL32(235, 250, 190, (int)(150 * alpha)), 1.5f);
    }
    dl->AddCircleFilled(c, inner * 0.2f, IM_COL32(235, 250, 200, (int)(230 * alpha)), 16);
    dl->AddCircle(c, R, IM_COL32(60, 50, 10, (int)(230 * alpha)), 40, 1.5f);
}

static void DrawStaminaBarShape(ImDrawList* dl, ImVec2 p, float w, float h, float v, bool exhausted, float alpha) {
    dl->AddRectFilled(ImVec2(p.x - 2, p.y - 2), ImVec2(p.x + w + 2, p.y + h + 2), IM_COL32(0, 0, 0, (int)(150 * alpha)),
                      h * 0.5f + 2);
    if (v > 0.001f) {
        dl->AddRectFilled(p, ImVec2(p.x + w * std::min(1.0f, v), p.y + h), StaminaColor(v, exhausted, 0, alpha),
                          h * 0.5f);
    }
}

static bool ProjectToScreen(PlayState* play, Vec3f pos, ImVec2* out) {
    Vec3f dst;
    f32 w = 0.0f;
    SkinMatrix_Vec3fMtxFMultXYZW(&play->viewProjectionMtxF, &pos, &dst, &w);
    if (w <= 0.01f) {
        return false;
    }
    const ImVec2 sz = ImGui::GetIO().DisplaySize;
    out->x = (dst.x / w * 0.5f + 0.5f) * sz.x;
    out->y = (0.5f - dst.y / w * 0.5f) * sz.y;
    return true;
}

// Draws the stamina display chosen in ReDemake > Sprint.
extern "C" void Sprint_DrawStaminaBar(void) {
    static float sFade = 0.0f;
    if (TouchMenu_PauseActive()) {
        return; // native touch pause: no gameplay HUD (fade resumes after unpause)
    }
    const bool preview = CVarGetInteger(CVAR_SPRINT_HUD_PREVIEW, 0) != 0;
    const int display = std::clamp(CVarGetInteger(CVAR_SPRINT_DISPLAY, 0), 0, 2);
    const bool use = SprintEnabled() && CVarGetInteger(CVAR_SPRINT_STAMINA, 0) && CVarGetInteger(CVAR_SPRINT_BAR, 1);
    if (!use || gPlayState == nullptr) {
        sFade = 0.0f;
        return;
    }
    const bool full = sStamina >= 0.999f && !sExhausted;
    const bool wanted = preview || !full || !CVarGetInteger(CVAR_SPRINT_HUD_HIDE, 1);
    sFade += ((wanted ? 1.0f : 0.0f) - sFade) * 0.15f;
    if (sFade < 0.02f) {
        return;
    }
    const float v = preview ? 0.65f : sStamina;
    const bool exhausted = !preview && sExhausted;
    const float alpha = sFade * std::clamp(CVarGetInteger(CVAR_SPRINT_HUD_ALPHA, 90), 20, 100) / 100.0f;
    const float scale = std::clamp(CVarGetInteger(CVAR_SPRINT_HUD_SIZE, 100), 50, 200) / 100.0f;
    const ImVec2 sz = ImGui::GetIO().DisplaySize;
    const float H = sz.y;
    ImDrawList* dl = ImGui::GetForegroundDrawList();

    if (display == 0) { // original: a bar just under the magic meter
        const float w = H * 0.17f * scale, h = H * 0.011f * scale;
        DrawStaminaBarShape(dl, ImVec2(H * 0.09f, H * 0.225f), w, h, v, exhausted, alpha);
        return;
    }

    // Anchor on Link's feet position on the ground plus a fixed height, never on animated limbs: the head and feet
    // swing with turns, strides and leaning, which would make the display wander around him.
    Player* player = GET_PLAYER(gPlayState);
    Vec3f base = player->actor.world.pos;
    Vec3f top = base;
    top.y += LINK_IS_ADULT ? 64.0f : 44.0f;
    ImVec2 sf, sh;
    if (!ProjectToScreen(gPlayState, base, &sf) || !ProjectToScreen(gPlayState, top, &sh)) {
        return;
    }
    // Link's height on screen: the wheel keeps a fixed size, but its distance from him follows the camera zoom.
    const float u = std::max(H * 0.08f, std::fabs(sf.y - sh.y));
    ImVec2 c;
    float R;
    if (display == 1) { // Breath of the Wild: beside the head, always on the right of the screen
        R = H * 0.030f * scale;
        c = ImVec2(sh.x + u * 0.30f + R, sh.y - R * 0.2f);
        DrawWheelBotW(dl, c, R, v, exhausted, alpha);
    } else { // Skyward Sword: at the feet, to the left of the screen and a little in front
        R = H * 0.032f * scale;
        c = ImVec2(sf.x - u * 0.22f - R * 0.6f, sf.y + R * 0.7f);
        DrawWheelSkyward(dl, c, R, v, exhausted, alpha);
    }
}

// Small diagram in the menu showing where the chosen display sits.
extern "C" void Sprint_DrawLayoutPreview(void) {
    const int display = std::clamp(CVarGetInteger(CVAR_SPRINT_DISPLAY, 0), 0, 2);
    const float w = std::min(ImGui::GetContentRegionAvail().x, 320.0f), h = w * 0.5625f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(w, h));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(30, 45, 35, 255), 4.0f);
    dl->AddRectFilled(ImVec2(p.x, p.y + h * 0.78f), ImVec2(p.x + w, p.y + h), IM_COL32(60, 85, 50, 255), 0.0f);
    for (int i = 0; i < 6; i++) { // hearts
        dl->AddCircleFilled(ImVec2(p.x + w * (0.06f + i * 0.03f), p.y + h * 0.07f), w * 0.011f, IM_COL32(220, 60, 60, 255));
    }
    dl->AddRectFilled(ImVec2(p.x + w * 0.05f, p.y + h * 0.13f), ImVec2(p.x + w * 0.30f, p.y + h * 0.17f),
                      IM_COL32(60, 190, 80, 255), 2.0f); // magic meter
    const ImVec2 link(p.x + w * 0.5f, p.y + h * 0.62f);
    dl->AddRectFilled(ImVec2(link.x - w * 0.03f, link.y - h * 0.12f), ImVec2(link.x + w * 0.03f, link.y + h * 0.16f),
                      IM_COL32(70, 160, 70, 255), 3.0f);
    dl->AddCircleFilled(ImVec2(link.x, link.y - h * 0.17f), w * 0.028f, IM_COL32(235, 200, 160, 255));
    const float v = 0.65f;
    if (display == 0) {
        DrawStaminaBarShape(dl, ImVec2(p.x + w * 0.05f, p.y + h * 0.215f), w * 0.22f, h * 0.022f, v, false, 1.0f);
    } else if (display == 1) {
        DrawWheelBotW(dl, ImVec2(link.x + w * 0.10f, link.y - h * 0.19f), w * 0.04f, v, false, 1.0f);
    } else {
        DrawWheelSkyward(dl, ImVec2(link.x - w * 0.08f, link.y + h * 0.19f), w * 0.042f, v, false, 1.0f);
    }
}

// Heavy breathing after a long sprint, 0..1 (smooth, only starts once clearly worn out, fades while sprinting).
static float Winded(Player* player) {
    if (gPlayState == nullptr || player != GET_PLAYER(gPlayState) || !CVarGetInteger(CVAR_SPRINT_WINDED, 1) ||
        sExertion <= 0.25f) {
        return 0.0f;
    }
    const float t = std::clamp((sExertion - 0.25f) / 0.6f, 0.0f, 1.0f) * (1.0f - sRamp);
    return t * t * (3.0f - 2.0f * t);
}

// Forward lean of the torso in radians, from every source: sprint (stronger while speeding up and uphill),
// being winded afterwards and being out of stamina. The head follows through Sprint_GetHeadPitch.
extern "C" float Sprint_GetTorsoLean(Player* player) {
    constexpr float kDeg = 3.14159265f / 180.0f;
    const float pose = Sprint_GetPose(player);
    const float tired = Sprint_GetTired(player);
    const float winded = Winded(player) * (1.0f - tired);
    const float breath = std::sin(sBreathPhase);
    float lean = 0.0f;
    if (pose > 0.0f) {
        const float uphill = std::clamp(1.0f - sSlope, 0.0f, 0.25f) * 1.2f; // up to +30% on a steep rise
        lean += pose * SPRINT_LEAN_RAD * (1.0f + 0.3f * sAccel + uphill);
    }
    lean += winded * (6.0f + 3.0f * breath) * kDeg;
    lean += tired * (14.0f + 3.5f * breath) * kDeg;
    return lean;
}

// Extra head pitch (binang, positive = down): the head stays level during the sprint lean, hangs when winded or tired.
extern "C" float Sprint_GetHeadPitch(Player* player) {
    const float pose = Sprint_GetPose(player);
    const float tired = Sprint_GetTired(player);
    const float winded = Winded(player) * (1.0f - tired);
    const float breath = std::sin(sBreathPhase);
    return -pose * SPRINT_HEAD_PITCH * (1.0f + 0.3f * sAccel) + winded * (900.0f + 250.0f * breath) +
           tired * (2400.0f + 300.0f * breath);
}

extern "C" float Sprint_GetPose(Player* player) {
    // No sprint pose during a roll: the ramp pre-warms there (mode 3 chain), but leaning/widening the
    // limbs would distort the roll animation. The pose eases in with the ramp once the roll ends.
    if (sRamp <= 0.0f || gPlayState == nullptr || player != GET_PLAYER(gPlayState) ||
        player->actionFunc == Player_Action_Roll || !CVarGetInteger(CVAR_SPRINT_POSE, 1)) {
        return 0.0f;
    }
    return sRamp * sRamp * (3.0f - 2.0f * sRamp) * sPoseBlend *
           (std::clamp(CVarGetInteger(CVAR_SPRINT_POSE_STRENGTH, 115), 25, 150) / 100.0f);
}

// Tiredness 0..1 (out of stamina): used for the slumped, panting pose.
extern "C" float Sprint_GetTired(Player* player) {
    if (sTired <= 0.0f || gPlayState == nullptr || player != GET_PLAYER(gPlayState)) {
        return 0.0f;
    }
    return sTired * sTired * (3.0f - 2.0f * sTired);
}

// Speed multiplier while tired (1.0 normally); applied on top of the normal run speed.
extern "C" float Sprint_GetTiredFactor(Player* player) {
    const float t = Sprint_GetTired(player);
    if (t <= 0.0f) {
        return 1.0f;
    }
    return 1.0f - t * std::clamp(CVarGetInteger(CVAR_SPRINT_TIRED_SLOW, 30), 0, 60) / 100.0f;
}

extern "C" float Sprint_GetAnimFactor(Player* player) {
    if (sRamp <= 0.0f || player != GET_PLAYER(gPlayState)) {
        return 1.0f;
    }
    // Run playback already scales with velocity. Play the cycle at only 35% of the speed bonus
    // (165% movement -> ~123% cadence) and let the widened stride (SPRINT_STRIDE) cover the ground:
    // cadence x stride ~= 1.23 x 1.42 ~= 1.75, close to the 1.65x ground speed, so the feet neither
    // skate nor look sped up; divide out the velocity scaling already in the playback speed.
    float run = Sprint_GetRunFactor(player);
    return (1.0f + (run - 1.0f) * 0.35f) / run;
}

// One-time upgrade for configs that already applied the ReDemake profile before the tap-A sprint
// existed: their stored SprintMode=2 / SprintSpeed=130 (and the old subtle FOV/dust/step/pose
// values) survive an APK update, so the new sprint never triggers and nothing looks different.
// Runs once (marker CVar), only for profile users, and never overrides later manual choices.
static void MigrateSprintRemakeV2() {
    const bool remakeUser = CVarGetInteger(CVAR_SETTING("TouchControls.ProfileApplied"), 0) ||
                            CVarGetInteger(CVAR_SETTING("TouchControls.Style"), 0) == 4;
    if (!remakeUser || CVarGetInteger(CVAR_ENHANCEMENT("SprintRemakeV2"), 0)) {
        return;
    }
    CVarSetInteger(CVAR_ENHANCEMENT("SprintRemakeV2"), 1);
    CVarSetInteger(CVAR_SPRINT, 1);
    CVarSetInteger(CVAR_SPRINT_MODE, 3);
    CVarSetInteger(CVAR_SPRINT_SPEED, 165);
    CVarSetInteger(CVAR_SPRINT_WINDUP, 6);
    CVarSetInteger(CVAR_SPRINT_WINDDOWN, 8);
    CVarSetInteger(CVAR_SPRINT_FOV, 11);
    CVarSetInteger(CVAR_SPRINT_STEPS, 50);
    CVarSetInteger(CVAR_SPRINT_DUST_AMOUNT, 2);
    CVarSetInteger(CVAR_SPRINT_POSE_STRENGTH, 115);
    CVarSetInteger(CVAR_SPRINT_POSE, 1);
    CVarSetInteger(CVAR_SPRINT_CAMERA, 1);
    CVarSetInteger(CVAR_SPRINT_DUST, 1);
}

static void RegisterSprint() {
    MigrateSprintRemakeV2();
    ClearSprint();
    COND_HOOK(OnPlayerUpdate, SprintEnabled(), UpdateSprint);
    COND_HOOK(OnPlayDestroy, true, ClearSprint);
}

static RegisterShipInitFunc initFunc(RegisterSprint, { CVAR_SPRINT });
