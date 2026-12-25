#pragma once
#include "z64.h"

#ifdef __cplusplus
extern "C" {
#endif

// Ground run speed multiplier while sprinting (1.0 when not sprinting).
float Sprint_GetRunFactor(Player* player);
// Extra leg-cadence multiplier applied on top of the speed-driven run animation (1.0 when not sprinting).
float Sprint_GetAnimFactor(Player* player);

// Extra field of view (degrees) for the main camera while sprinting, 0 when not sprinting.
float Sprint_GetFovBoost(void);
// Footstep sound speed multiplier while sprinting (1.0 when not sprinting).
float Sprint_GetStepFactor(Player* player);
// Draws the stamina bar (ImGui foreground), call once per frame from a GUI window.
void Sprint_DrawStaminaBar(void);
// Draws a small diagram of the chosen stamina layout (menu preview).
void Sprint_DrawLayoutPreview(void);

// Tiredness 0..1 while out of stamina (slumped, panting pose) and the matching speed multiplier (1.0 when not tired).
float Sprint_GetTired(Player* player);
float Sprint_GetTiredFactor(Player* player);

// Sprint pose strength, 0..1 (eased in and out together with the speed wind-up).
float Sprint_GetPose(Player* player);
// Combined forward torso lean in radians (sprint + winded + tired) and extra head pitch in binang (positive = down).
float Sprint_GetTorsoLean(Player* player);
float Sprint_GetHeadPitch(Player* player);

// Pose amounts, measured against Link's real skeleton (run data FK analysis): angles in binang (65536 = 360 deg).
// Remake sprint pose (reference: tap A to start, hold A to keep running faster than roll speed): a deeper forward
// lean than a normal run, head kept level, elbows bent tight and pumping close to the body instead of
// flaring out. Angles are tuned by eye against the reference, not measured from it.
#define SPRINT_LEAN_RAD (34.0f * 3.14159265f / 180.0f) // extra forward torso lean
#define SPRINT_HEAD_PITCH 4005                         // 22 deg, head compensation (keeps the head level)
#define SPRINT_ELBOW_BEND 9466                         // 52 deg extra elbow flex (tight arm pump)
#define SPRINT_ELBOW_OUT 728                           // 4 deg elbows out (close to the body)
#define SPRINT_TWIST_RAD (10.0f * 3.14159265f / 180.0f) // torso counter-twist over the stride cycle

// Stride and arm swing are widened by scaling the run animation's swing around its own mean pose. The means are the
// circular means of the recorded run cycle (the run animation is shared by both ages).
#define SPRINT_STRIDE 1.42f    // +42% thigh swing -> long remake stride
#define SPRINT_ARM_SWING 1.58f // +58% arm swing, countering the stride
#define SPRINT_MEAN_THIGH_R_Z (-4426)
#define SPRINT_MEAN_THIGH_L_Z (-3435)
#define SPRINT_MEAN_SHOULDER_L_Z (-30414)
#define SPRINT_MEAN_SHOULDER_R_Z (-30623)
#define SPRINT_MEAN_SHOULDER_L_X (-2460)
#define SPRINT_MEAN_SHOULDER_R_X 1373

// Scales (value - mean) by k, wrapping correctly around the s16 angle circle.
static inline s16 Sprint_Widen(s16 value, s16 mean, float k) {
    return (s16)(mean + (s16)(((s16)(value - mean)) * k));
}

#ifdef __cplusplus
}
#endif
