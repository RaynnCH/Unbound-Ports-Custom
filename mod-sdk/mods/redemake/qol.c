// ReDemake QoL module for redemake.o2r.
//
// Port of the QoL batch from build/gameplay-overhaul-933 (wt-qol commit
// 46737d2): PickupMagnet, FasterSpinCharge, KingZora1pt0, ThirdPersonAim,
// StreamedMusic, RemakeGamepadPreset. No sprint, no ragdoll.
//
// Merge instructions: add this file to mod-sdk/mods/redemake/ next to
// redemake.c, call ReDemakeQoL_Init(sApi) from ModInit, and list
// ReDemakeQoL_RequiredHooks in ModGetRequirements. The sidebar
// (Enhancements > ReDemake) and the master toggle
// (gMods.ReDemake.Enabled, default on) stay owned by redemake.c; every
// feature here is gated on master && its own gMods.ReDemake.* CVar.
//
// Host support (generic hooks/services, implemented in the host; this file
// still loads and stays inert feature-by-feature on an older host):
//   - PickupMagnet:      OnActorUpdate for ACTOR_EN_ITEM00. 1:1 port.
//   - FasterSpinCharge:  OnPlayerUpdate. 1:1 port.
//   - KingZora1pt0:      VB_GIVE_EYEBALL_FROG_EARLY + VB_KING_ZORA_1PT0_TIMER
//                        + VB_KING_ZORA_1PT0 (talk/attention) in the host;
//                        the last is compiled in via the manifest definition
//                        REDEMAKE_HOST_VB_KING_ZORA_1PT0.
//   - ThirdPersonAim:    toggles/sliders, VB_CHANGE_AIMING_CAMERA,
//                        VB_PLAYER_AIM_WITH_LEFT_STICK,
//                        VB_PLAYER_FIRST_PERSON_DECELERATE / _ALIGN_YAW
//                        (walk-while-aiming), converge math, ammo/score and
//                        the reticle are mod-side; the camera and the
//                        aim-direction rewrite use OnCameraResolveFreeAim +
//                        OnPlayerResolveAimDirection (detected at init; inert
//                        without them instead of half-working).
//   - StreamedMusic:     VB_AUDIO_SPLIT_BGM_CHANNELS + the host's
//                        streamed-sequence registry; compiled in via the
//                        manifest definition
//                        REDEMAKE_HOST_VB_AUDIO_SPLIT_BGM_CHANNELS. The source
//                        has no toggle (always-on bugfix); here it is a
//                        toggle defaulting on, per the per-feature rule.
//   - RemakeGamepadPreset: UI (CUSTOM widget + ModUI buttons/modal) and the
//                        CVar writes are mod-side; writing SDL gamepad
//                        mappings goes through the host.gamepad.* services,
//                        looked up at click time.
//
// The generic host additions, as implemented (kept as the exact spec):
//
// 1. Hook OnCameraResolveFreeAim
//      DEFINE_HOOK(OnCameraResolveFreeAim,
//                  (Camera* camera, bool* useFreeCamera, float* shoulder,
//                   float* distScale, float* fov, float* transitionSpeed));
//    Fired at the top of Camera_Parallel1 (z_camera.c), before any vanilla
//    parallel math. Defaults: *useFreeCamera=false, *shoulder=0,
//    *distScale=1, *fov=65, *transitionSpeed=25. If a subscriber sets
//    *useFreeCamera, the host sets camera->play->manualCamera=true and runs
//    the Camera_Free body with these parameters, then returns from
//    Camera_Parallel1:
//      - at.x/at.z target offset by the shoulder vector exactly as wt-qol
//        46737d2 does in Camera_Free (shoulder = Player_GetHeight(player) *
//        *shoulder; shoulderX = -Math_CosS(play->camX) * shoulder;
//        shoulderZ = Math_SinS(play->camX) * shoulder), at.y unchanged;
//      - distTarget *= *distScale; speedScaler = *transitionSpeed;
//      - camera->fov lerps to *fov instead of the hardcoded 65.
//    With *useFreeCamera=false Camera_Free/Parallel1 behave exactly as today
//    (shoulder 0, scale 1, fov 65, speed from FreeLook.TransitionSpeed), so
//    the parameters can live in Camera_Free unconditionally.
//
// 2. Hook OnPlayerResolveAimDirection
//      DEFINE_HOOK(OnPlayerResolveAimDirection,
//                  (PlayState* play, Player* player, s16* aimYaw));
//    Fired in func_8084ABD8 (z_player.c) after the vanilla stick/gyro/touch
//    math, replacing the final return computation:
//        s16 aimYaw = func_80836AB8(this, (play->shootingGalleryStatus != 0)
//                                         || weaponAim);
//        GameInteractor_ExecuteOnPlayerResolveAimDirection(play, this,
//                                                          &aimYaw);
//        this->unk_6AE_rotFlags |= UNK6AE_ROT_FOCUS_Y;
//        return aimYaw - arg3;
//    Subscribers may rewrite player->actor.focus.rot.x/y and
//    player->upperLimbRot.x and adjust *aimYaw. This is the exact point
//    where wt-qol 46737d2 rewrites the aim (third-person branch) and applies
//    the first-person deviation (upperLimbRot.x += pitchDev, aimYaw +=
//    yawDev), so no behaviour has to move.
//
// 3. Vanilla behaviour VB_KING_ZORA_1PT0 (append before VB_MOD_BASE in
//    GIVanillaBehavior.h, no args, default false) plus the three
//    GameInteractor_Should(VB_KING_ZORA_1PT0, ...) call sites in
//    ovl_En_Kz/z_en_kz.c from wt-qol 46737d2, verbatim. Compiled in via the
//    manifest definition REDEMAKE_HOST_VB_KING_ZORA_1PT0.
//
// 4. Vanilla behaviour VB_AUDIO_SPLIT_BGM_CHANNELS (append before
//    VB_MOD_BASE, default true, args: int32_t playerIdx, int32_t seqId,
//    int32_t isStreamed, uint16_t* channelBits) plus the streamed-sequence
//    registry from wt-qol StreamedMusic.{cpp,h} in the host:
//      - audio_load.c AudioLoad_Init records isStreamed (sDat->numFonts ==
//        -1, read before numFonts is rewritten) for both the custom-sequence
//        loop and the other-sequence loop, keyed by the assigned seqNumber;
//      - Audio_SplitBgmChannels (code_800EC960.c) computes channelBits as
//        today (it is a stop mask), zeroes it when the seq player is not
//        enabled (empty player about to receive the enemy sequence), then
//        asks GameInteractor_Should(VB_AUDIO_SPLIT_BGM_CHANNELS, true,
//        bgmPlayers[i], seqPlayers[bgmPlayers[i]].seqId, isStreamed,
//        &channelBits); a false answer zeroes channelBits (unstop all).
//    Compiled in via the manifest definition
//    REDEMAKE_HOST_VB_AUDIO_SPLIT_BGM_CHANNELS.
//
// 5. Host services for gamepad mappings (PublishService, looked up at click
//    time so this file compiles and loads on today's host):
//      "host.gamepad.applyBindings":
//        bool (*)(uint8_t port, const SOHGamepadBinding* bindings,
//                 uint32_t count)
//        SOHGamepadBinding is defined below. For each entry the host clears
//        the SDL-gamepad mappings of `button` on that port
//        (ClearAllButtonMappingsForDeviceType(PhysicalDeviceType::
//        SDLGamepad)); unless flags & SOH_GAMEPAD_BINDING_CLEAR_ONLY it then
//        adds an SDLButtonToButtonMapping (sdlButton >= 0) or an
//        SDLAxisDirectionToButtonMapping (sdlAxis >= 0, axisDirection +-1),
//        SaveToConfig + SaveButtonMappingIdsToConfig, and sets
//        gControllers.Port<port+1>.HasConfig=1. Returns false when there is
//        no controller on the port. This is exactly the Apply() body of
//        wt-qol RemakeGamepadPreset.cpp, parameterised.
//      "host.gamepad.getSdlButton":
//        int32_t (*)(uint8_t port, uint32_t button)
//        The SDL_GameControllerButton currently bound to `button` on that
//        port (first SDL-gamepad mapping, "P<port>-B<bit>-SDLB<sdl>" id), or
//        -1. Only used for the ocarina B4/Back clash warning.
//
// Known parity deltas that remain even with the host additions above:
//   - Reticle is drawn with overlay Gfx rects in 320x240 space, not ImGui:
//     ring/dot/ammo/score match in position and size, text is a tiny
//     uppercase bitmap font ("HITS"/"POINTS"), fade steps per draw call
//     instead of by real dt, and it cannot hide under the SohMenu or the
//     item carousel (no mod-visible state for either; pause still hides it).
//   - If the player also enables MoveInFirstPerson + RightStickAim, the
//     built-in FirstPerson VB callback moves Link before this module's
//     VB_PLAYER_FIRST_PERSON_DECELERATE callback runs its own walk step
//     (mod VBs run after built-ins). In the source the third-person branch
//     pre-empts that VB entirely. Both settings default off.
//   - The gamepad/ocarina preset buttons live in Enhancements > ReDemake;
//     the source also puts the ocarina preset in the input editor panel,
//     which mods cannot draw into. The ocarina staff preview
//     (RemakeHud_DrawOcarinaPreview) belongs to the HUD module.
//   - ThirdPersonAim sub-toggles/sliders stay visible when the feature
//     toggle is off (the source hides them with a PreFunc; mod widgets have
//     no visibility callback).
//   - BTN_CUSTOM_SHOW_OCARINA_SONGS (0x04000000) and BTN_CUSTOM_MAP
//     (0x02000000) do not exist in the host yet; the preset entries using
//     them are compiled in only with -DREDEMAKE_HOST_CUSTOM_BUTTONS once the
//     host defines those buttons with the source values.

#include "soh/ModApi/ModApi.h"
#include "redemake_menu.h"
#include "soh/ModApi/ModMenu/ModUI.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "functions.h"
#include "macros.h"
#include "variables.h"
#include "z64save.h"

// Exported by the host (libultraship CVar bridge / game globals). Declared
// here instead of including bridge headers so the module also builds against
// an SDK artifact without libultraship headers.
int32_t CVarGetInteger(const char* name, int32_t defaultValue);
float CVarGetFloat(const char* name, float defaultValue);
void CVarSetInteger(const char* name, int32_t value);

// z_player.c internals used by the source feature code. Plain C, exported;
// signatures copied from the host source.
s32 func_8002DD6C(Player* player); // holds slingshot/bow (aimable ranged)
s32 func_8002DD78(Player* player); // holds bow/slingshot for side-walk anim
s32 func_80834380(PlayState* play, Player* player, s32* itemPtr, s32* typePtr);
s16 func_80836AB8(Player* player, s32 poseFromFocus);
LinkAnimationHeader* func_8083356C(Player* player);
void Player_AnimPlayLoop(PlayState* play, Player* player, LinkAnimationHeader* anim);
LinkAnimationHeader* Player_GetIdleAnim(Player* player);
void Player_PlaySteppingSfx(Player* player, f32 pitchAdjustment);
s32 Player_DecelerateToZero(Player* player);
s32 Player_GetMovementSpeedAndYaw(Player* player, f32* outSpeedTarget, s16* outYawTarget, f32 speedMode,
                                  PlayState* play);
bool GameInteractor_Should(GIVanillaBehavior flag, uint32_t result, ...);
int16_t OTRGetRectDimensionFromLeftEdge(float v);
int16_t OTRGetRectDimensionFromRightEdge(float v);

#define CVAR_MASTER "gMods.ReDemake.Enabled"
#define CVAR_PICKUP_MAGNET "gMods.ReDemake.PickupMagnet"
#define CVAR_FASTER_SPIN_CHARGE "gMods.ReDemake.FasterSpinCharge"
#define CVAR_KING_ZORA_1PT0 "gMods.ReDemake.KingZora1pt0"
#define CVAR_STREAMED_MUSIC "gMods.ReDemake.StreamedMusic"
#define CVAR_THIRD_PERSON_AIM "gMods.ReDemake.ThirdPersonAim"
#define CVAR_TPA_RETICLE "gMods.ReDemake.ThirdPersonAimReticle"
#define CVAR_TPA_AMMO "gMods.ReDemake.ThirdPersonAimAmmo"
#define CVAR_TPA_PARALLAX "gMods.ReDemake.ThirdPersonAimParallax"
#define CVAR_TPA_FIRST_PERSON "gMods.ReDemake.ThirdPersonAimFirstPerson"
#define CVAR_TPA_GALLERY "gMods.ReDemake.ThirdPersonAimGallery"
#define CVAR_TPA_HORSE_LOOP "gMods.ReDemake.ThirdPersonAimHorseLoop"
#define CVAR_TPA_SPEED "gMods.ReDemake.ThirdPersonAimSpeed"
#define CVAR_TPA_ZOOM "gMods.ReDemake.ThirdPersonAimZoom"
#define CVAR_TPA_SHOULDER "gMods.ReDemake.ThirdPersonAimShoulder"
#define CVAR_TPA_FOV "gMods.ReDemake.ThirdPersonAimFov"
#define CVAR_TPA_RETICLE_SIZE "gMods.ReDemake.ThirdPersonAimReticleSize"
#define CVAR_TPA_RETICLE_OPACITY "gMods.ReDemake.ThirdPersonAimReticleOpacity"
// Hidden in the source menu too; read with the source defaults.
#define CVAR_TPA_TRANSITION_SPEED "gMods.ReDemake.ThirdPersonAimTransitionSpeed"
#define CVAR_TPA_PARALLAX_RANGE "gMods.ReDemake.ThirdPersonAimParallaxRange"

// Host CVars the preset / King Zora toggle write through to.
#define CVAR_HOST_EARLY_EYEBALL_FROG "gEnhancements.EarlyEyeballFrog"
#define CVAR_HOST_FREE_LOOK "gSettings.FreeLook.Enabled"
#define CVAR_HOST_RIGHT_STICK_AIM "gSettings.Controls.RightStickAim"
#define CVAR_HOST_CUSTOM_OCARINA "gSettings.CustomOcarina.Enabled"
#define CVAR_HOST_CUSTOM_OCARINA_DPAD "gSettings.CustomOcarina.Dpad"

static const SOHModApi* sApi;
static bool sThirdPersonAimHostReady;

static bool FeatureEnabled(const char* cvar, int32_t defaultValue) {
    return CVarGetInteger(CVAR_MASTER, 1) != 0 && CVarGetInteger(cvar, defaultValue) != 0;
}

static void AddCheckbox(const char* label, const char* cvar, int32_t defaultValue, const char* tooltip,
                        SOHModMenuCallback onChange) {
    SOHModMenuWidget widget = { sizeof(SOHModMenuWidget) };
    widget.section = RM_SECTION;
    widget.sidebar = sRmSidebar;
    widget.column = sRmColumn;
    widget.type = SOH_MOD_MENU_CHECKBOX;
    widget.label = label;
    widget.cvar = cvar;
    widget.tooltip = tooltip;
    widget.defaultInt = defaultValue;
    widget.onChange = onChange;
    sApi->RegisterMenuWidget(&widget);
}

static void AddFloatSlider(const char* label, const char* cvar, float defaultValue, float minValue, float maxValue,
                           const char* tooltip) {
    SOHModMenuWidget widget = { sizeof(SOHModMenuWidget) };
    widget.section = RM_SECTION;
    widget.sidebar = sRmSidebar;
    widget.column = sRmColumn;
    widget.type = SOH_MOD_MENU_FLOAT_SLIDER;
    widget.label = label;
    widget.cvar = cvar;
    widget.tooltip = tooltip;
    widget.defaultFloat = defaultValue;
    widget.minFloat = minValue;
    widget.maxFloat = maxValue;
    sApi->RegisterMenuWidget(&widget);
}

static void AddGroup(const char* label) {
    SOHModMenuWidget widget = { sizeof(SOHModMenuWidget) };
    widget.section = RM_SECTION;
    widget.sidebar = sRmSidebar;
    widget.column = sRmColumn;
    widget.type = SOH_MOD_MENU_SEPARATOR_TEXT;
    widget.label = label;
    sApi->RegisterMenuWidget(&widget);
}

static void AddCustomWidget(const char* label, SOHModMenuCallback draw) {
    SOHModMenuWidget widget = { sizeof(SOHModMenuWidget) };
    widget.section = RM_SECTION;
    widget.sidebar = sRmSidebar;
    widget.column = sRmColumn;
    widget.type = SOH_MOD_MENU_CUSTOM;
    widget.label = label;
    widget.onChange = draw;
    sApi->RegisterMenuWidget(&widget);
}

// ---------------------------------------------------------------------------
// PickupMagnet (1:1 port of Enhancements/QoL/PickupMagnet.cpp)
// ---------------------------------------------------------------------------

// Vanilla pickup reach is 30 units (see EnItem00_Update); the magnet only
// closes the gap from a little further out, it never collects by itself.
#define MAGNET_RADIUS 140.0f
#define MAGNET_STOP_DISTANCE 24.0f

static bool IsMagnetDrop(s16 params) {
    switch (params) {
        case ITEM00_RUPEE_GREEN:
        case ITEM00_RUPEE_BLUE:
        case ITEM00_RUPEE_RED:
        case ITEM00_RUPEE_PURPLE:
        case ITEM00_RUPEE_ORANGE:
        case ITEM00_HEART:
        case ITEM00_BOMBS_A:
        case ITEM00_BOMBS_B:
        case ITEM00_ARROWS_SMALL:
        case ITEM00_ARROWS_MEDIUM:
        case ITEM00_ARROWS_LARGE:
        case ITEM00_NUTS:
        case ITEM00_STICK:
        case ITEM00_MAGIC_SMALL:
        case ITEM00_MAGIC_LARGE:
        case ITEM00_SEEDS:
        case ITEM00_BOMBCHU:
            return true;
        default:
            // Keys, heart pieces/containers, shields, tunics and SoH give-item
            // entries are placed rewards, never magnetised.
            return false;
    }
}

static bool ResourceAlreadyFull(s16 params) {
    switch (params) {
        case ITEM00_HEART:
            return gSaveContext.health >= gSaveContext.healthCapacity;
        case ITEM00_MAGIC_SMALL:
        case ITEM00_MAGIC_LARGE:
            return gSaveContext.magicLevel == 0 ||
                   gSaveContext.magic >= gSaveContext.magicLevel * MAGIC_NORMAL_METER;
        case ITEM00_RUPEE_GREEN:
        case ITEM00_RUPEE_BLUE:
        case ITEM00_RUPEE_RED:
        case ITEM00_RUPEE_PURPLE:
        case ITEM00_RUPEE_ORANGE:
            return gSaveContext.rupees >= CUR_CAPACITY(UPG_WALLET);
        default:
            return false;
    }
}

static void OnItem00Update(void* refActor) {
    if (!FeatureEnabled(CVAR_PICKUP_MAGNET, 1)) {
        return;
    }
    if (gPlayState == NULL || gPlayState->gameOverCtx.state != GAMEOVER_INACTIVE) {
        return;
    }

    EnItem00* item = (EnItem00*)refActor;
    // Timed drops count down from 220; placed collectibles sit at -1 and the
    // brief collected state at 15, so this range is only live enemy/pot/grass
    // drops. A collectible flag means a placed, save-tracked pickup.
    if (item->unk_15A <= 41 || item->unk_154 > 0 || item->collectibleFlag != 0) {
        return;
    }
    if (!IsMagnetDrop(item->actor.params) || ResourceAlreadyFull(item->actor.params)) {
        return;
    }

    Player* player = GET_PLAYER(gPlayState);
    if (player == NULL || Player_InBlockingCsMode(gPlayState, player)) {
        return;
    }

    const float dx = player->actor.world.pos.x - item->actor.world.pos.x;
    const float dz = player->actor.world.pos.z - item->actor.world.pos.z;
    const float dy = player->actor.world.pos.y - item->actor.world.pos.y;
    const float distXZ = sqrtf(dx * dx + dz * dz);
    if (distXZ <= MAGNET_STOP_DISTANCE || distXZ > MAGNET_RADIUS || dy < -60.0f || dy > 60.0f) {
        return;
    }

    // Ease in: fast at the edge of the radius, gentle near Link, so drops
    // glide instead of snapping. Height is left to gravity/bg-check.
    float step = (distXZ - MAGNET_STOP_DISTANCE) * 0.12f;
    step = step < 1.5f ? 1.5f : (step > 7.0f ? 7.0f : step);
    item->actor.world.pos.x += dx / distXZ * step;
    item->actor.world.pos.z += dz / distXZ * step;
}

// ---------------------------------------------------------------------------
// FasterSpinCharge (1:1 port of Enhancements/QoL/FasterSpinCharge.cpp)
// ---------------------------------------------------------------------------

static void OnPlayerUpdateSpinCharge(void) {
    if (!FeatureEnabled(CVAR_FASTER_SPIN_CHARGE, 1) || gPlayState == NULL) {
        return;
    }
    Player* player = GET_PLAYER(gPlayState);
    if (player == NULL) {
        return;
    }

    // Vanilla charge (func_80844E3C) steps unk_858 by 0.02 per frame and a
    // spin attack needs 0.85. Adding the same step again here doubles the
    // charge rate without touching the release, damage or magic cost. The
    // state flag keeps this off the fishing reel, which reuses unk_858.
    if ((player->stateFlags1 & PLAYER_STATE1_CHARGING_SPIN_ATTACK) && player->unk_858 < 0.85f) {
        player->unk_858 += 0.02f;
        if (player->unk_858 > 0.85f) {
            player->unk_858 = 0.85f;
        }
    }
}

// ---------------------------------------------------------------------------
// KingZora1pt0
//
// The host already registers VB_GIVE_EYEBALL_FROG_EARLY and
// VB_KING_ZORA_1PT0_TIMER from its built-in EarlyEyeballFrog enhancement,
// gated on gEnhancements.EarlyEyeballFrog. Mod VB callbacks run after the
// built-ins, so registering the same VBs here gives this toggle the final
// say when it is on; the onChange sync keeps the host CVar (and its menu
// checkbox, still labelled "Early Eyeball Frog") in step when toggled here.
// The talk/attention part answers VB_KING_ZORA_1PT0 (spec item 3).
// ---------------------------------------------------------------------------

// EnKz layout from ovl_En_Kz/z_en_kz.h; replicated to avoid including the
// actor header (it pulls in libultraship/global.h).
typedef struct {
    Actor actor;
    char unk_14C[0x1E0 - 0x14C];
    NpcInteractInfo interactInfo; // 0x1E0
} ReDemakeEnKz;

static void OnKingZoraToggleChanged(void) {
    CVarSetInteger(CVAR_HOST_EARLY_EYEBALL_FROG, CVarGetInteger(CVAR_KING_ZORA_1PT0, 0));
}

static void VbGiveEyeballFrogEarly(bool* should, va_list args) {
    (void)args;
    if (FeatureEnabled(CVAR_KING_ZORA_1PT0, 0)) {
        *should = true;
    }
}

static void VbKingZoraTimer(bool* should, va_list args) {
    ReDemakeEnKz* kingZora = va_arg(args, ReDemakeEnKz*);
    if (FeatureEnabled(CVAR_KING_ZORA_1PT0, 0)) {
        *should = kingZora->interactInfo.talkState == NPC_TALK_STATE_ITEM_GIVEN;
    }
}

#ifdef REDEMAKE_HOST_VB_KING_ZORA_1PT0
static void VbKingZora1pt0(bool* should, va_list args) {
    (void)args;
    if (FeatureEnabled(CVAR_KING_ZORA_1PT0, 0)) {
        *should = true;
    }
}
#endif

// ---------------------------------------------------------------------------
// StreamedMusic
//
// A streamed track is one note held for the whole song: once its channel is
// stopped by the BGM channel split, nothing issues the note again. The fix
// is to never split a streamed sequence. That decision point is inside
// Audio_SplitBgmChannels, so it answers the host VB (spec item 4); there is
// no mod-side interception point (raising channel notePriority from the
// game thread would race the audio thread and distort voice allocation).
// ---------------------------------------------------------------------------

#ifdef REDEMAKE_HOST_VB_AUDIO_SPLIT_BGM_CHANNELS
static void VbAudioSplitBgmChannels(bool* should, va_list args) {
    (void)va_arg(args, int32_t); // playerIdx
    (void)va_arg(args, int32_t); // seqId
    int32_t isStreamed = va_arg(args, int32_t);
    (void)va_arg(args, uint16_t*); // channelBits (stop mask)
    if (isStreamed && FeatureEnabled(CVAR_STREAMED_MUSIC, 1)) {
        *should = false; // host zeroes the stop mask: unstop every channel
    }
}
#endif

// ---------------------------------------------------------------------------
// ThirdPersonAim
//
// Camera stays behind Link (free camera driven by right stick / mouse /
// touch) and Link's aim follows the camera, BOTW/Remake style. Mod-side
// pieces below are ported from wt-qol 46737d2 (z_player.c, z_camera.c,
// ThirdPersonAimReticle.cpp). Two pieces need the generic host hooks from
// spec items 1-2; sThirdPersonAimHostReady gates every gameplay callback so
// the feature stays completely inert on a host without them.
// ---------------------------------------------------------------------------

static bool ThirdPersonAimEnabled(void) {
    return sThirdPersonAimHostReady && FeatureEnabled(CVAR_THIRD_PERSON_AIM, 1);
}

static bool PlayerUseThirdPersonAim(Player* player) {
    // Shooting gallery (Market / Kakariko): keep the vanilla aiming there,
    // the third-person camera locks up in that room. The gallery toggle
    // forces third-person aim in the gallery.
    if (gPlayState != NULL && gPlayState->shootingGalleryStatus != 0 &&
        !CVarGetInteger(CVAR_TPA_GALLERY, 0)) {
        return false;
    }
    return ThirdPersonAimEnabled() && func_8002DD6C(player) &&
           !(player->stateFlags1 & PLAYER_STATE1_ON_HORSE);
}

// First-person aim assist: the places where the game keeps its own
// first-person aim (shooting gallery and aiming a bow from horseback) also
// get the on-screen reticle and the shot correction.
static bool PlayerUseFirstPersonAimAssist(Player* player) {
    if (!ThirdPersonAimEnabled() || !CVarGetInteger(CVAR_TPA_FIRST_PERSON, 1) ||
        !func_8002DD6C(player) || PlayerUseThirdPersonAim(player)) {
        return false;
    }
    if (gPlayState != NULL && gPlayState->shootingGalleryStatus != 0) {
        return true;
    }
    return (player->stateFlags1 & PLAYER_STATE1_ON_HORSE) != 0;
}

static bool PlayerAllowsMidairAim(Player* player) {
    return GameInteractor_Should(VB_PLAYER_ALLOW_MIDAIR_AIM, false, player);
}

// True while Link is aiming with third-person aim (or first-person assist),
// and never while the game is paused. Read by the reticle.
static bool PlayerIsThirdPersonAiming(void) {
    if (gPlayState == NULL || gPlayState->pauseCtx.state != 0) {
        return false;
    }
    Player* player = GET_PLAYER(gPlayState);
    return player != NULL && (PlayerUseThirdPersonAim(player) || PlayerUseFirstPersonAimAssist(player)) &&
           player->unk_6AD == 2 && player->csAction == 0;
}

// Ammo the HUD would show for the weapon in hand, or -1 for none.
static int32_t PlayerGetThirdPersonAimAmmo(void) {
    if (gPlayState == NULL) {
        return -1;
    }
    Player* player = GET_PLAYER(gPlayState);
    if (player == NULL || Player_HoldsHookshot(player) || !func_8002DD6C(player)) {
        return -1;
    }
    s32 item;
    s32 type;
    s32 ammo = func_80834380(gPlayState, player, &item, &type);
    if (gSaveContext.minigameState != 1 && gPlayState->shootingGalleryStatus > 0) {
        // the HUD shows one less than the internal counter
        ammo = gPlayState->shootingGalleryStatus > 1 ? gPlayState->shootingGalleryStatus - 1 : 0;
    }
    return ammo < 0 ? 0 : ammo;
}

// Minigame counter shown under the ammo, or -1 for none.
// kind: 1 = targets hit in the shooting gallery, 2 = horseback archery points.
static int32_t PlayerGetThirdPersonAimScore(int32_t* kind) {
    *kind = 0;
    if (gPlayState == NULL) {
        return -1;
    }
    if (gSaveContext.minigameState == 1) {
        *kind = 2;
        return gSaveContext.minigameScore;
    }
    if (gPlayState->shootingGalleryStatus != 0) {
        for (s32 i = 0; i < ACTORCAT_MAX; i++) {
            for (Actor* actor = gPlayState->actorCtx.actorLists[i].head; actor != NULL; actor = actor->next) {
                if (actor->id == ACTOR_EN_SYATEKI_ITM) {
                    // EnSyatekiItm.hitCount at 0x156 (z_en_syateki_itm.h)
                    *kind = 1;
                    return *(s16*)((char*)actor + 0x156);
                }
            }
        }
    }
    return -1;
}

// Makes the shot land on the point under the reticle (center of the screen).
// The camera sits over Link's shoulder, so a shot fired parallel to the
// camera lands to the right of the reticle. Casts a ray from the camera
// through the center of the screen, finds what it hits (level geometry, or
// the first enemy / targetable actor close to the ray) and aims from where
// the shot starts toward that point. Returns false when there is nothing to
// correct, otherwise the yaw/pitch (focus.rot convention) that sends the
// shot to the point under the reticle, never turning more than maxDeviation
// away from the camera direction.
static bool PlayerAimConvergeAngles(Player* player, PlayState* play, Camera* aimCam, s16 maxDeviation,
                                    s16* outYaw, s16* outPitch) {
    static const u8 sCategories[] = { ACTORCAT_ENEMY, ACTORCAT_BOSS, ACTORCAT_PROP, ACTORCAT_NPC,
                                      ACTORCAT_MISC };
    Vec3f eye = aimCam->eye;
    Vec3f dir;
    Vec3f origin;
    Vec3f rayStart;
    Vec3f rayEnd;
    Vec3f hit;
    Vec3f target;
    CollisionPoly* poly;
    s32 bgId;

    dir.x = aimCam->at.x - eye.x;
    dir.y = aimCam->at.y - eye.y;
    dir.z = aimCam->at.z - eye.z;
    float len = sqrtf(SQ(dir.x) + SQ(dir.y) + SQ(dir.z));
    if (len < 1.0f) {
        return false;
    }
    dir.x /= len;
    dir.y /= len;
    dir.z /= len;

    // Where the shot starts: the arrow / seed Link is holding, or his hand
    // while nothing is loaded yet.
    if (player->heldActor != NULL) {
        origin = player->heldActor->world.pos;
    } else {
        origin = player->bodyPartsPos[PLAYER_BODYPART_R_HAND];
    }

    float range = CVarGetFloat(CVAR_TPA_PARALLAX_RANGE, 3000.0f);
    if (range < 200.0f) {
        range = 200.0f;
    }

    // Only things in front of where the shot starts count (the camera is
    // behind Link).
    float tMin = (origin.x - eye.x) * dir.x + (origin.y - eye.y) * dir.y + (origin.z - eye.z) * dir.z + 30.0f;
    if (tMin < 0.0f) {
        tMin = 0.0f;
    }
    if (tMin >= range) {
        return false;
    }
    float tBest = range;

    // Level geometry: same test that arrows and seeds use to hit walls/floors.
    rayStart.x = eye.x + dir.x * tMin;
    rayStart.y = eye.y + dir.y * tMin;
    rayStart.z = eye.z + dir.z * tMin;
    rayEnd.x = eye.x + dir.x * range;
    rayEnd.y = eye.y + dir.y * range;
    rayEnd.z = eye.z + dir.z * range;
    if (BgCheck_ProjectileLineTest(&play->colCtx, &rayStart, &rayEnd, &hit, &poly, true, true, true, true,
                                   &bgId)) {
        tBest = sqrtf(SQ(hit.x - eye.x) + SQ(hit.y - eye.y) + SQ(hit.z - eye.z));
    }

    // Actors: enemies and bosses always, anything else only if the game lets
    // Link target it.
    for (s32 i = 0; i < ARRAY_COUNT(sCategories); i++) {
        for (Actor* actor = play->actorCtx.actorLists[sCategories[i]].head; actor != NULL;
             actor = actor->next) {
            if (actor == &player->actor || actor == player->heldActor || actor->update == NULL) {
                continue;
            }
            if (i >= 2 && !(actor->flags & ACTOR_FLAG_ATTENTION_ENABLED)) {
                continue;
            }
            float dx = actor->focus.pos.x - eye.x;
            float dy = actor->focus.pos.y - eye.y;
            float dz = actor->focus.pos.z - eye.z;
            float t = dx * dir.x + dy * dir.y + dz * dir.z;
            if (t < tMin || t >= tBest) {
                continue;
            }
            // closest the ray gets to the actor's focus point within ~30 units
            if (SQ(dx) + SQ(dy) + SQ(dz) - SQ(t) < SQ(30.0f)) {
                tBest = t;
            }
        }
    }

    target.x = eye.x + dir.x * tBest;
    target.y = eye.y + dir.y * tBest;
    target.z = eye.z + dir.z * tBest;

    // Same angle convention as z_player.c: focus.rot.x > 0 aims down.
    s16 camYaw = Camera_GetCamDirYaw(aimCam);
    s16 camPitch = Math_Vec3f_Pitch(&eye, &aimCam->at);
    s16 yaw = Math_Vec3f_Yaw(&origin, &target);
    s16 pitch = Math_Vec3f_Pitch(&origin, &target);

    *outYaw = camYaw + CLAMP((s16)(yaw - camYaw), -maxDeviation, maxDeviation);
    *outPitch = CLAMP(camPitch + CLAMP((s16)(pitch - camPitch), -maxDeviation, maxDeviation), -14000, 14000);
    return true;
}

static void PlayerThirdPersonAimConverge(Player* player, PlayState* play, Camera* aimCam) {
    s16 yaw;
    s16 pitch;
    // never turn more than ~34 degrees away from the camera direction
    if (PlayerAimConvergeAngles(player, play, aimCam, 0x1800, &yaw, &pitch)) {
        player->actor.focus.rot.y = yaw;
        player->actor.focus.rot.x = pitch;
    }
}

// First-person aim assist deviation. In first person the camera follows
// Link's aim (focus.rot), so the aim itself must stay untouched or the
// camera would turn with it. The deviation is applied only to the pose of
// Link's upper body, which is what the arrow and the seed take their
// direction from. The parallax is small here, so the limit is ~11 degrees.
static void PlayerFirstPersonAimDeviation(Player* player, PlayState* play, s16* yawDev, s16* pitchDev) {
    // Horseback: the riding animation moves Link's torso while Epona runs, so
    // the arrow does not leave exactly along the pose we ask for. Here the
    // deviation is a feedback loop: each frame we compare the direction the
    // nocked arrow actually points (its world.rot, taken from the bow hand)
    // with the direction that reaches the point under the reticle, and
    // correct the deviation by the difference.
    static struct {
        Actor* arrow;
        u32 frame;
        s16 yaw;
        s16 pitch;
    } sHorseAimLoop = { NULL, 0, 0, 0 };
    Camera* aimCam = Play_GetCamera(play, CAM_ID_MAIN);
    s16 yaw;
    s16 pitch;

    *yawDev = 0;
    *pitchDev = 0;

    if (PlayerAimConvergeAngles(player, play, aimCam, 0x0800, &yaw, &pitch)) {
        *yawDev = (s16)(yaw - Camera_GetCamDirYaw(aimCam));
        *pitchDev = (s16)(pitch - Math_Vec3f_Pitch(&aimCam->eye, &aimCam->at));

        if ((player->stateFlags1 & PLAYER_STATE1_ON_HORSE) && player->heldActor != NULL &&
            player->heldActor->id == ACTOR_EN_ARROW && CVarGetInteger(CVAR_TPA_HORSE_LOOP, 1)) {
            Actor* arrow = player->heldActor;

            if (sHorseAimLoop.arrow == arrow && play->gameplayFrames - sHorseAimLoop.frame <= 2) {
                s16 errYaw = (s16)(yaw - arrow->world.rot.y);
                s16 errPitch = (s16)(pitch - arrow->world.rot.x);

                *yawDev = CLAMP((s32)sHorseAimLoop.yaw + (s32)(errYaw * 0.8f), -0x2000, 0x2000);
                *pitchDev = CLAMP((s32)sHorseAimLoop.pitch + (s32)(errPitch * 0.8f), -0x2000, 0x2000);
            }

            sHorseAimLoop.arrow = arrow;
            sHorseAimLoop.frame = play->gameplayFrames;
            sHorseAimLoop.yaw = *yawDev;
            sHorseAimLoop.pitch = *pitchDev;
        } else {
            sHorseAimLoop.arrow = NULL;
        }
    } else {
        sHorseAimLoop.arrow = NULL;
    }
}

// Host hook (spec item 2): rewrite the aim after the vanilla stick math.
static void OnPlayerResolveAimDirection(PlayState* play, Player* player, s16* aimYaw) {
    if (player->unk_6AD != 2) {
        return;
    }
    bool midairAim = PlayerAllowsMidairAim(player);

    if (PlayerUseThirdPersonAim(player) && !midairAim) {
        // Aim follows the camera. Midair aim (target feature) keeps the
        // stick/gyro weapon-aim path.
        Camera* aimCam = Play_GetCamera(play, CAM_ID_MAIN);

        // focus.rot.x > 0 aims down (vanilla stick-up = aim down).
        player->actor.focus.rot.x = CLAMP(-Camera_GetCamDirPitch(aimCam), -14000, 14000);
        player->actor.focus.rot.y = Camera_GetCamDirYaw(aimCam);

        // Make the shot land under the reticle instead of parallel to the
        // camera.
        if (CVarGetInteger(CVAR_TPA_PARALLAX, 1)) {
            PlayerThirdPersonAimConverge(player, play, aimCam);
        }
        *aimYaw = func_80836AB8(player, play->shootingGalleryStatus != 0);
    } else if (PlayerUseFirstPersonAimAssist(player) && CVarGetInteger(CVAR_TPA_PARALLAX, 1)) {
        // Shot lands under the reticle in first person too. The source only
        // applies this on the pose-from-focus path (gallery / weapon aim);
        // func_8084ABD8 is only reached in first person, and assist implies
        // gallery or horseback bow, so the same frames are covered.
        s16 yawDev;
        s16 pitchDev;
        PlayerFirstPersonAimDeviation(player, play, &yawDev, &pitchDev);
        player->upperLimbRot.x += pitchDev;
        *aimYaw += yawDev;
    }
}

// Host hook (spec item 1): while aiming in third person, Camera_Parallel1
// behaves as the free camera, shifted over Link's shoulder and zoomed in.
// The zoom fades in/out smoothly because camera dist/fov interpolate.
static void OnCameraResolveFreeAim(Camera* camera, bool* useFreeCamera, float* shoulder, float* distScale,
                                   float* fov, float* transitionSpeed) {
    Player* player = camera->player;
    if (player == NULL || !PlayerUseThirdPersonAim(player)) {
        return;
    }
    if (!(player->stateFlags1 & PLAYER_STATE1_FIRST_PERSON) || player->unk_6AD != 2) {
        return;
    }
    *useFreeCamera = true;
    *shoulder = CVarGetFloat(CVAR_TPA_SHOULDER, 0.35f);
    *distScale = CVarGetFloat(CVAR_TPA_ZOOM, 0.6f);
    *fov = CVarGetFloat(CVAR_TPA_FOV, 60.0f);
    *transitionSpeed = CVarGetFloat(CVAR_TPA_TRANSITION_SPEED, 15.0f);
}

// Use the "parallel" (Z-target without actor) camera while aiming in third
// person, only if the current camera setting allows it.
static void VbChangeAimingCamera(bool* should, va_list args) {
    (void)should;
    (void)va_arg(args, s8*); // heldItemAction
    s32* camMode = va_arg(args, s32*);
    if (gPlayState == NULL) {
        return;
    }
    Player* player = GET_PLAYER(gPlayState);
    if (player != NULL && PlayerUseThirdPersonAim(player) &&
        Camera_CheckValidMode(Play_GetCamera(gPlayState, CAM_ID_MAIN), CAM_MODE_TARGET) != 0) {
        *camMode = CAM_MODE_TARGET;
    }
}

// Left stick moves Link while aiming instead of aiming.
static void VbAimWithLeftStick(bool* should, va_list args) {
    Player* player = va_arg(args, Player*);
    if (PlayerUseThirdPersonAim(player)) {
        *should = false;
    }
}

// Link can walk while aiming. He always faces where the camera points and
// moves relative to the camera with the left stick, using the bow side-walk
// animation. Runs from VB_PLAYER_FIRST_PERSON_DECELERATE, the same point
// where the source runs it in Player_Action_8084B1D8 (non-water branch).
static void PlayerThirdPersonAimMove(Player* player, PlayState* play) {
    f32 speedTarget;
    s16 yawTarget;
    LinkAnimationHeader* walkAnim = func_8083356C(player);
    s32 savedAimMode = player->unk_6AD;

    // Player_GetMovementSpeedAndYaw forces speed 0 whenever unk_6AD != 0
    // (any item-aiming state), so read the stick as if Link was not aiming,
    // then restore the state. SPEED_MODE_LINEAR is 0.0f in z_player.c.
    player->unk_6AD = 0;
    s32 hasStickInput = Player_GetMovementSpeedAndYaw(player, &speedTarget, &yawTarget, 0.0f, play);
    player->unk_6AD = savedAimMode;

    if (hasStickInput) {
        speedTarget *= CVarGetFloat(CVAR_TPA_SPEED, 0.5f);
        Math_StepToF(&player->linearVelocity, speedTarget, 1.5f);
        player->yaw = yawTarget;

        if (player->skelAnime.animation != walkAnim) {
            Player_AnimPlayLoop(play, player, walkAnim);
        }
    } else {
        // Keep sliding in the last direction while slowing down, then face
        // forward again.
        if (Player_DecelerateToZero(player)) {
            player->yaw = player->actor.shape.rot.y;

            if (player->skelAnime.animation == walkAnim) {
                Player_AnimPlayLoop(play, player, Player_GetIdleAnim(player));
            }
        }
    }

    // The first-person action never advances skelAnime by itself, which left
    // the legs frozen. While walking (or still sliding to a stop) advance
    // the side-walk animation like Player_Action_80840DE4 does, with the
    // playback speed following Link's speed.
    if (player->skelAnime.animation == walkAnim) {
        f32 frames;
        f32 coeff;
        s32 direction;

        if (func_8002DD78(player)) { // walkAnim is gPlayerAnim_link_bow_side_walk
            frames = 24.0f;
            coeff = -1.0f;
        } else {
            frames = 29.0f;
            coeff = 1.0f;
        }

        player->skelAnime.mode = 0;
        LinkAnimation_SetUpdateFunction(&player->skelAnime);
        player->skelAnime.animLength = frames;
        player->skelAnime.endFrame = frames - 1.0f;

        direction = (s16)(player->yaw - player->actor.shape.rot.y) >= 0 ? 1 : -1;
        player->skelAnime.playSpeed = direction * (player->linearVelocity * coeff);

        LinkAnimation_Update(play, &player->skelAnime);

        if (LinkAnimation_OnFrame(&player->skelAnime, 0.0f) ||
            LinkAnimation_OnFrame(&player->skelAnime, frames * 0.5f)) {
            Player_PlaySteppingSfx(player, player->linearVelocity);
        }
    }
}

static void VbFirstPersonDecelerate(bool* should, va_list args) {
    Player* player = va_arg(args, Player*);
    if (gPlayState == NULL || (player->stateFlags1 & PLAYER_STATE1_IN_WATER)) {
        return; // source keeps the vanilla water decelerate
    }
    if (PlayerUseThirdPersonAim(player) && player->unk_6AD == 2 && !PlayerAllowsMidairAim(player)) {
        PlayerThirdPersonAimMove(player, gPlayState);
        *should = false;
    }
}

// Third-person aim keeps its own movement direction in `yaw`.
static void VbFirstPersonAlignYaw(bool* should, va_list args) {
    Player* player = va_arg(args, Player*);
    if (PlayerUseThirdPersonAim(player) && player->unk_6AD == 2 && !PlayerAllowsMidairAim(player)) {
        *should = false;
    }
}

// --- Reticle ---------------------------------------------------------------
// Ring with a dot in the center of the screen; with the over-the-shoulder
// camera the screen center is exactly the direction Link aims. Drawn with
// overlay Gfx rects in 320x240 space (see parity deltas in the file header).

static float sReticleFade; // 0 = invisible, 1 = fully visible
static int32_t sReticleAmmo = -1; // last shown values stay during fade-out
static int32_t sReticleScore = -1;
static int32_t sReticleScoreKind;

static void ReticleRect(PlayState* play, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint8_t r, uint8_t g,
                        uint8_t b, uint8_t a) {
    if (x2 <= x1 || y2 <= y1) {
        return;
    }
    OPEN_DISPS(play->state.gfxCtx);
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, r, g, b, a);
    gSPWideTextureRectangle(OVERLAY_DISP++, x1 << 2, y1 << 2, x2 << 2, y2 << 2, G_TX_RENDERTILE, 0, 0, 0, 0);
    CLOSE_DISPS(play->state.gfxCtx);
}

// Tiny 3x5 bitmap font: digits and the letters of HITS / POINTS.
static const char* ReticleGlyph(char c) {
    switch (c) {
        case '0': return "111101101101111";
        case '1': return "010110010010111";
        case '2': return "111001111100111";
        case '3': return "111001111001111";
        case '4': return "101101111001001";
        case '5': return "111100111001111";
        case '6': return "111100111101111";
        case '7': return "111001010010010";
        case '8': return "111101111101111";
        case '9': return "111101111001111";
        case 'H': return "101101111101101";
        case 'I': return "111010010010111";
        case 'T': return "111010010010010";
        case 'S': return "111100111001111";
        case 'P': return "111101111100100";
        case 'O': return "111101101101111";
        case 'N': return "101111111111101";
        case 'E': return "111100111100111";
        default: return "000000000000000";
    }
}

// Draws text with a dark outline, cell = pixel size of one glyph cell.
// Returns the text width in pixels.
static int32_t ReticleText(PlayState* play, int16_t x, int16_t y, int16_t cell, const char* text, uint8_t r,
                           uint8_t g, uint8_t b, uint8_t alpha, uint8_t shadowAlpha) {
    int32_t width = 0;
    for (const char* p = text; *p != '\0'; p++) {
        if (*p == ' ') {
            width += 2 * cell;
            continue;
        }
        const char* glyph = ReticleGlyph(*p);
        for (int32_t pass = 0; pass < 2; pass++) {
            uint8_t cr = pass == 0 ? 0 : r;
            uint8_t cg = pass == 0 ? 0 : g;
            uint8_t cb = pass == 0 ? 0 : b;
            uint8_t ca = pass == 0 ? shadowAlpha : alpha;
            int16_t grow = pass == 0 ? 1 : 0;
            for (int32_t row = 0; row < 5; row++) {
                for (int32_t col = 0; col < 3; col++) {
                    if (glyph[row * 3 + col] == '1') {
                        int16_t px = (int16_t)(x + width + col * cell);
                        int16_t py = (int16_t)(y + row * cell);
                        ReticleRect(play, (int16_t)(px - grow), (int16_t)(py - grow),
                                    (int16_t)(px + cell + grow), (int16_t)(py + cell + grow), cr, cg, cb, ca);
                    }
                }
            }
        }
        width += 4 * cell;
    }
    return width;
}

static void OnInterfaceDrawEndReticle(PlayState* play) {
    bool enabled = ThirdPersonAimEnabled() && CVarGetInteger(CVAR_TPA_RETICLE, 1) != 0;
    bool aiming = enabled && PlayerIsThirdPersonAiming();

    if (aiming) {
        if (CVarGetInteger(CVAR_TPA_AMMO, 1)) {
            sReticleAmmo = PlayerGetThirdPersonAimAmmo();
            sReticleScore = sReticleAmmo >= 0 ? PlayerGetThirdPersonAimScore(&sReticleScoreKind) : -1;
        } else {
            sReticleAmmo = -1;
            sReticleScore = -1;
            sReticleScoreKind = 0;
        }
    }

    float target = aiming ? 1.0f : 0.0f;
    sReticleFade += (target - sReticleFade) * 0.35f;
    if (sReticleFade < 0.01f) {
        sReticleFade = 0.0f;
        return;
    }

    float opacity = CVarGetFloat(CVAR_TPA_RETICLE_OPACITY, 0.9f);
    opacity = opacity < 0.0f ? 0.0f : (opacity > 1.0f ? 1.0f : opacity);
    float alphaF = opacity * sReticleFade;
    uint8_t alpha = (uint8_t)(alphaF * 255.0f);
    uint8_t shadowAlpha = (uint8_t)(alphaF * 190.0f);

    const float cx = SCREEN_WIDTH / 2.0f;
    const float cy = SCREEN_HEIGHT / 2.0f;
    float sizePercent = CVarGetFloat(CVAR_TPA_RETICLE_SIZE, 1.6f);
    float radius = SCREEN_HEIGHT * sizePercent * 0.01f;
    if (radius < 4.0f) {
        radius = 4.0f;
    }
    float thickness = SCREEN_HEIGHT * 0.002f;
    if (thickness < 1.5f) {
        thickness = 1.5f;
    }

    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetCycleType(OVERLAY_DISP++, G_CYC_1CYCLE);
    gDPSetCombineMode(OVERLAY_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPSetOtherMode(OVERLAY_DISP++,
                    G_AD_DISABLE | G_CD_DISABLE | G_CK_NONE | G_TC_FILT | G_TF_BILERP | G_TT_NONE | G_TL_TILE |
                        G_TD_CLAMP | G_TP_NONE | G_CYC_1CYCLE | G_PM_NPRIMITIVE,
                    G_AC_NONE | G_ZS_PRIM | G_RM_CLD_SURF | G_RM_CLD_SURF2);
    CLOSE_DISPS(play->state.gfxCtx);

    // Ring: dark outline underneath, white on top, as 48 segment rects.
    for (int32_t pass = 0; pass < 2; pass++) {
        float half = pass == 0 ? thickness * 1.2f : thickness * 0.5f;
        uint8_t c = pass == 0 ? 0 : 255;
        uint8_t a = pass == 0 ? shadowAlpha : alpha;
        for (int32_t i = 0; i < 48; i++) {
            float angle = (float)i / 48.0f * 6.28318531f;
            int16_t px = (int16_t)(cx + cosf(angle) * radius);
            int16_t py = (int16_t)(cy + sinf(angle) * radius);
            ReticleRect(play, (int16_t)(px - half), (int16_t)(py - half), (int16_t)(px + half + 1),
                        (int16_t)(py + half + 1), c, c, c, a);
        }
    }
    // Center dot.
    float dotShadow = thickness * 1.9f;
    float dotWhite = thickness * 1.2f;
    ReticleRect(play, (int16_t)(cx - dotShadow), (int16_t)(cy - dotShadow), (int16_t)(cx + dotShadow + 1),
                (int16_t)(cy + dotShadow + 1), 0, 0, 0, shadowAlpha);
    ReticleRect(play, (int16_t)(cx - dotWhite), (int16_t)(cy - dotWhite), (int16_t)(cx + dotWhite + 1),
                (int16_t)(cy + dotWhite + 1), 255, 255, 255, alpha);

    // Ammo next to the ring, minigame counter just below it.
    if (sReticleAmmo >= 0) {
        char buf[32];
        int16_t cell = 2; // ~10px tall, source size is 3.4% of screen height
        int16_t x = (int16_t)(cx + radius + 5);
        int16_t y = (int16_t)(cy - 5);
        uint8_t r = sReticleAmmo == 0 ? 255 : 255;
        uint8_t g = sReticleAmmo == 0 ? 90 : 255;
        uint8_t b = sReticleAmmo == 0 ? 90 : 255;
        snprintf(buf, sizeof(buf), "%d", sReticleAmmo);
        ReticleText(play, x, y, cell, buf, r, g, b, alpha, shadowAlpha);

        if (sReticleScore >= 0 && sReticleScoreKind != 0) {
            snprintf(buf, sizeof(buf), "%s %d", sReticleScoreKind == 1 ? "HITS" : "POINTS", sReticleScore);
            ReticleText(play, x, (int16_t)(y + 12), 1, buf, 255, 255, 255, alpha, shadowAlpha);
        }
    }
}

// ---------------------------------------------------------------------------
// RemakeGamepadPreset
//
// Gamepad layout preset for Modern Item Switching (ported from ReDemake's
// "Apply Remake Layout") plus the ocarina note preset. UI and CVar writes
// are mod-side; writing the SDL mappings goes through the generic host
// services from spec item 5, looked up at click time.
// ---------------------------------------------------------------------------

// SOHGamepadBinding + SOH_GAMEPAD_BINDING_CLEAR_ONLY come from the host
// header (ModApi/ModGamepad/ModGamepad.h, via ModApi.h).

typedef bool (*SOHApplyGamepadBindingsFunc)(uint8_t port, const SOHGamepadBinding* bindings, uint32_t count);
typedef int32_t (*SOHGetSdlButtonFunc)(uint8_t port, uint32_t button);

// SDL_GameControllerButton / SDL_GameControllerAxis values (stable SDL ABI).
enum {
    REDEMAKE_SDL_BUTTON_A = 0,
    REDEMAKE_SDL_BUTTON_B = 1,
    REDEMAKE_SDL_BUTTON_X = 2,
    REDEMAKE_SDL_BUTTON_Y = 3,
    REDEMAKE_SDL_BUTTON_BACK = 4,
    REDEMAKE_SDL_BUTTON_START = 6,
    REDEMAKE_SDL_BUTTON_LEFTSTICK = 7,
    REDEMAKE_SDL_BUTTON_LEFTSHOULDER = 9,
    REDEMAKE_SDL_BUTTON_RIGHTSHOULDER = 10,
    REDEMAKE_SDL_AXIS_TRIGGERLEFT = 4,
    REDEMAKE_SDL_AXIS_TRIGGERRIGHT = 5,
};

// Custom buttons from Enhancements/OTRGlobals.h in the host. The last two do
// not exist in the host yet (source values shown); see the file header.
#define REDEMAKE_BTN_OCARINA_NOTE_D4 0x00010000u
#define REDEMAKE_BTN_OCARINA_NOTE_F4 0x00020000u
#define REDEMAKE_BTN_OCARINA_NOTE_A4 0x00040000u
#define REDEMAKE_BTN_OCARINA_NOTE_B4 0x00080000u
#define REDEMAKE_BTN_OCARINA_NOTE_D5 0x00100000u
#ifdef REDEMAKE_HOST_CUSTOM_BUTTONS
#define REDEMAKE_BTN_CUSTOM_MAP 0x02000000u
#define REDEMAKE_BTN_SHOW_OCARINA_SONGS 0x04000000u
#endif

// Layout of the Xbox/PlayStation controller diagram.
static const SOHGamepadBinding kGamepadPreset[] = {
    { BTN_CLEFT, REDEMAKE_SDL_BUTTON_LEFTSHOULDER, -1, 0, 0 },  // LB: item carousel / previous item
    { BTN_CRIGHT, REDEMAKE_SDL_BUTTON_RIGHTSHOULDER, -1, 0, 0 }, // RB: item carousel / next item
    { BTN_B, REDEMAKE_SDL_BUTTON_X, -1, 0, 0 },                  // X: attack (ReDemake pair is A/X, never A/Y)
    { BTN_CDOWN, REDEMAKE_SDL_BUTTON_Y, -1, 0, 0 },              // Y: jump
    { BTN_A, REDEMAKE_SDL_BUTTON_A, -1, 0, 0 },                  // A: actions
    { BTN_L, REDEMAKE_SDL_BUTTON_B, -1, 0, 0 },                  // B: put away
    { BTN_R, REDEMAKE_SDL_BUTTON_BACK, -1, 0, 0 },               // View (Back): shield (original function of R)
    { BTN_START, REDEMAKE_SDL_BUTTON_START, -1, 0, 0 },          // Menu (Start): open menu
#ifdef REDEMAKE_HOST_CUSTOM_BUTTONS
    { REDEMAKE_BTN_SHOW_OCARINA_SONGS, REDEMAKE_SDL_BUTTON_LEFTSTICK, -1, 0, 0 }, // L3: Show Ocarina Songs
    // Slots that must end up with no gamepad binding so no button works twice.
    { REDEMAKE_BTN_CUSTOM_MAP, -1, -1, 0, SOH_GAMEPAD_BINDING_CLEAR_ONLY },
#endif
    { BTN_Z, -1, REDEMAKE_SDL_AXIS_TRIGGERLEFT, 1, 0 },   // LT: target / shield
    { BTN_CUP, -1, REDEMAKE_SDL_AXIS_TRIGGERRIGHT, 1, 0 }, // RT: use the focused item
};

// Ocarina note buttons of the ReDemake layout (Xbox names):
// A = LB, C-Down = RB, C-Right = Y, C-Left = X, C-Up = A.
static const SOHGamepadBinding kOcarinaPreset[] = {
    { REDEMAKE_BTN_OCARINA_NOTE_D4, REDEMAKE_SDL_BUTTON_LEFTSHOULDER, -1, 0, 0 },  // A (D4)
    { REDEMAKE_BTN_OCARINA_NOTE_F4, REDEMAKE_SDL_BUTTON_RIGHTSHOULDER, -1, 0, 0 }, // C-Down (F4)
    { REDEMAKE_BTN_OCARINA_NOTE_A4, REDEMAKE_SDL_BUTTON_Y, -1, 0, 0 },             // C-Right (A4)
    { REDEMAKE_BTN_OCARINA_NOTE_B4, REDEMAKE_SDL_BUTTON_X, -1, 0, 0 },             // C-Left (B4)
    { REDEMAKE_BTN_OCARINA_NOTE_D5, REDEMAKE_SDL_BUTTON_A, -1, 0, 0 },             // C-Up (D5)
};

static const SOHGamepadBinding kOcarinaClear[] = {
    { REDEMAKE_BTN_OCARINA_NOTE_D4, -1, -1, 0, SOH_GAMEPAD_BINDING_CLEAR_ONLY },
    { REDEMAKE_BTN_OCARINA_NOTE_F4, -1, -1, 0, SOH_GAMEPAD_BINDING_CLEAR_ONLY },
    { REDEMAKE_BTN_OCARINA_NOTE_A4, -1, -1, 0, SOH_GAMEPAD_BINDING_CLEAR_ONLY },
    { REDEMAKE_BTN_OCARINA_NOTE_B4, -1, -1, 0, SOH_GAMEPAD_BINDING_CLEAR_ONLY },
    { REDEMAKE_BTN_OCARINA_NOTE_D5, -1, -1, 0, SOH_GAMEPAD_BINDING_CLEAR_ONLY },
};

static SOHApplyGamepadBindingsFunc FindApplyBindings(void) {
    if (!SOH_MOD_API_HAS(sApi, FindService)) {
        return NULL;
    }
    return (SOHApplyGamepadBindingsFunc)sApi->FindService("host.gamepad.applyBindings");
}

static int32_t LiveSdlButtonFor(uint32_t button) {
    if (!SOH_MOD_API_HAS(sApi, FindService)) {
        return -1;
    }
    SOHGetSdlButtonFunc get = (SOHGetSdlButtonFunc)sApi->FindService("host.gamepad.getSdlButton");
    return get != NULL ? get(0, button) : -1;
}

// Returns: 1 applied, 0 no controller on port 1, -1 host has no service.
static int32_t ApplyGamepadPreset(void) {
    SOHApplyGamepadBindingsFunc apply = FindApplyBindings();
    if (apply == NULL) {
        return -1;
    }
    if (!apply(0, kGamepadPreset, ARRAY_COUNT(kGamepadPreset))) {
        return 0;
    }
    CVarSetInteger(CVAR_HOST_FREE_LOOK, 1);
    CVarSetInteger(CVAR_HOST_RIGHT_STICK_AIM, 1);
    return 1;
}

static int32_t ApplyOcarinaPreset(void) {
    SOHApplyGamepadBindingsFunc apply = FindApplyBindings();
    if (apply == NULL) {
        return -1;
    }
    if (!apply(0, kOcarinaPreset, ARRAY_COUNT(kOcarinaPreset))) {
        return 0;
    }
    CVarSetInteger(CVAR_HOST_CUSTOM_OCARINA, 1);
    return 1;
}

// Standard preset: Customize off, notes on the vanilla A/C bindings. Gamepad
// bindings themselves are not touched; Restore also clears the dormant
// custom note bindings so no stale LB/RB survives.
static int32_t ApplyStandardOcarina(bool clearCustom) {
    if (clearCustom) {
        SOHApplyGamepadBindingsFunc apply = FindApplyBindings();
        if (apply == NULL) {
            return -1;
        }
        if (!apply(0, kOcarinaClear, ARRAY_COUNT(kOcarinaClear))) {
            return 0;
        }
    }
    CVarSetInteger(CVAR_HOST_CUSTOM_OCARINA, 0);
    return 1;
}

static const char* PresetResultMessage(int32_t result, const char* okMessage) {
    if (result > 0) {
        return okMessage;
    }
    return result == 0 ? "Could not find the controller on port 1."
                       : "This host does not support applying gamepad layouts from mods yet.";
}

// Message shown for a few seconds after a preset button. ModUI has no clock;
// count draw calls instead (menu draws once per frame).
static const char* sPresetMessage;
static int32_t sPresetMessageFrames;

static void ShowPresetMessage(const char* message) {
    sPresetMessage = message;
    sPresetMessageFrames = 240;
}

static void DrawPresetMessage(void) {
    if (sPresetMessage != NULL && sPresetMessageFrames > 0) {
        sPresetMessageFrames--;
        ModUI_TextWrapped(sPresetMessage);
    }
}

static void DrawGamepadPreset(void) {
    ModUI_TextWrapped("Sets the gamepad bindings of port 1 to the layout used by Modern Item Switching (Xbox "
                      "button names) and lets the right stick move the camera.");
    if (ModUI_Button("Apply Remake Gamepad Layout", 0, 0)) {
        ModUI_OpenPopup("Apply Remake Gamepad Layout##Confirm");
    }
    // 64 = ImGuiWindowFlags_AlwaysAutoResize, as in the source preset.
    if (ModUI_BeginPopupModal("Apply Remake Gamepad Layout##Confirm", NULL, 64)) {
        // TextUnformatted, as in the source: TextWrapped inside an
        // AlwaysAutoResize popup wraps at the unwrapped width and the modal
        // balloons past the screen. Lines are hand-wrapped short instead.
        ModUI_Text(
            "This replaces the gamepad (SDL) bindings of\n"
            "A, B, L, R, Z, Start and the four C buttons\n"
            "on port 1, and turns on Free Look and Right\n"
            "Stick Aiming. The D-Pad, the sticks and the\n"
            "keyboard bindings are not changed. Same\n"
            "layout as the original ReDemake.\n\n"
            "  LT (ZL)  ->  Z (target)\n"
            "  RT (ZR)  ->  C-Up (use focused item)\n"
            "  LB (L)   ->  C-Left (previous item)\n"
            "  RB (R)   ->  C-Right (next item)\n"
            "  X  ->  B (attack)\n"
            "  Y  ->  C-Down (jump)\n"
            "  A  ->  A (actions)\n"
            "  B  ->  L (put away)\n"
            "  Menu (Start)  ->  Start\n"
            "  L3 (LS click)  ->  Show Ocarina Songs\n\n"
            "While the carousel is open, D-Pad left /\n"
            "right also pick the previous / next item.\n"
            "To undo, use Set Defaults in the\n"
            "controller editor.");
        ModUI_Spacing();
        if (ModUI_Button("Apply", 0, 0)) {
            ShowPresetMessage(PresetResultMessage(ApplyGamepadPreset(), "Remake gamepad layout applied."));
            ModUI_CloseCurrentPopup();
        }
        ModUI_SameLine(0, -1);
        if (ModUI_Button("Cancel", 0, 0)) {
            ModUI_CloseCurrentPopup();
        }
        ModUI_EndPopup();
    }
    DrawPresetMessage();
}

static void DrawOcarinaPreset(void) {
    bool custom = CVarGetInteger(CVAR_HOST_CUSTOM_OCARINA, 0) != 0;
    float availWidth = 0, availHeight = 0;
    ModUI_GetContentRegionAvailable(&availWidth, &availHeight);
    // ~86 label chars + button padding/spacing, at roughly half the line
    // height per char; below that the buttons stack instead of clipping.
    bool oneLine = availWidth > 46.0f * ModUI_GetTextLineHeightWithSpacing();
    ModUI_TextWrapped("Ocarina button preset (applies immediately, pitch first on every disc):");
    if (ModUI_Button("Apply Standard Ocarina Layout", 0, 0)) {
        ShowPresetMessage(PresetResultMessage(
            ApplyStandardOcarina(false),
            "Standard ocarina layout applied: D4 A, F4 C-Down, A4 C-Right, B4 C-Left, D5 C-Up."));
    }
    if (ModUI_IsItemHovered()) {
        ModUI_SetTooltip("Turns Customize Ocarina Controls off. Notes follow the vanilla bindings:\n"
                         "D4: A   F4: C-Down   A4: C-Right   B4: C-Left   D5: C-Up\n"
                         "No gamepad binding is changed; the staff glyph follows the live A/C binding.");
    }
    if (oneLine) ModUI_SameLine(0, -1);
    if (ModUI_Button("Apply ReDemake Ocarina Layout", 0, 0)) {
        ShowPresetMessage(PresetResultMessage(ApplyOcarinaPreset(),
                                              "ReDemake ocarina layout applied: D4 LB, F4 RB, A4 Y, B4 X, D5 A."));
    }
    if (ModUI_IsItemHovered()) {
        ModUI_SetTooltip("Turns on Customize Ocarina Controls and sets the gamepad notes on port 1:\n"
                         "D4: LB   F4: RB   A4: Y   B4: X   D5: A\n"
                         "Only the gamepad bindings of the five notes change. Back stays on the B button, "
                         "so pair this with Apply Remake Gamepad Layout (B = put away).");
    }
    if (oneLine) ModUI_SameLine(0, -1);
    if (ModUI_Button("Restore Ocarina Layout", 0, 0)) {
        ShowPresetMessage(PresetResultMessage(ApplyStandardOcarina(true),
                                              "Ocarina layout restored to Standard; custom note bindings cleared."));
    }
    if (ModUI_IsItemHovered()) {
        ModUI_SetTooltip("Back to the Standard layout and clears the custom note gamepad bindings.");
    }
    if (custom && LiveSdlButtonFor(BTN_B) >= 0 &&
        LiveSdlButtonFor(BTN_B) == LiveSdlButtonFor(REDEMAKE_BTN_OCARINA_NOTE_B4)) {
        ModUI_TextWrapped("Warning: the B4 note and Back share the same physical button, so that note also "
                          "puts the ocarina away. Apply Remake Gamepad Layout (B = put away) or rebind B4.");
    }
    if (CVarGetInteger(CVAR_HOST_CUSTOM_OCARINA_DPAD, 0) != 0) {
        ModUI_TextWrapped("D-pad ocarina is on: D-Pad Up plays D5, so the song menu stays in the pause Quest tab.");
    }
    DrawPresetMessage();
}

// ---------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------

// Hooks this module registers that exist on today's host. List these in
// ModGetRequirements. The two future ThirdPersonAim hooks are deliberately
// not listed: the mod must still load on a host without them.
const char* const ReDemakeQoL_RequiredHooks[] = {
    "OnActorUpdate",
    "OnPlayerUpdate",
    "OnInterfaceDrawEnd",
};
const uint32_t ReDemakeQoL_RequiredHookCount = ARRAY_COUNT(ReDemakeQoL_RequiredHooks);

void ReDemakeQoL_Init(const SOHModApi* api) {
    sApi = api;
    if (sApi == NULL || !SOH_MOD_API_HAS(sApi, RegisterMenuWidget)) {
        return;
    }

    sThirdPersonAimHostReady = SOH_MOD_API_HAS(sApi, HasHook) && sApi->HasHook("OnCameraResolveFreeAim") &&
                               sApi->HasHook("OnPlayerResolveAimDirection");

    ReDemakeMenu_Place(RM_GAMEPLAY, 0);
    AddGroup("Gameplay");
    AddCheckbox("Pickup Magnet", CVAR_PICKUP_MAGNET, 1,
                "Dropped rupees, hearts, magic and ammo glide toward Link when he is close, like a modern "
                "remake. Placed collectibles, keys and heart pieces never move, and drops you cannot use yet "
                "(full hearts, magic or wallet) stay where they fell.",
                NULL);
    AddCheckbox("Faster Spin Attack Charge", CVAR_FASTER_SPIN_CHARGE, 1,
                "Charges a spin attack twice as fast while holding the sword button. Damage, magic cost and "
                "the quick-spin input are unchanged.",
                NULL);
    AddCheckbox("1.0 King Zora", CVAR_KING_ZORA_1PT0, 0,
                "Restores King Zora to his NTSC 1.0/1.1 functionality.\n"
                "This allows for multiple glitches including \"Early Eyeball Frog\" "
                "(which allows you to obtain the eyeball frog from King Zora instead of the "
                "Zora Tunic by Holding Shield) and Text Transfer Glitch.\n"
                "However this reintroduces harmful glitches with King Zora as well that "
                "cause him to temporaraly become non-functional.",
                OnKingZoraToggleChanged);
    AddCheckbox("Streamed Music Fix", CVAR_STREAMED_MUSIC, 1,
                "Streamed custom music keeps playing when the game splits BGM channels for enemy or "
                "minigame music, instead of stopping for good.",
                NULL);

#ifndef REDEMAKE_AIM_IN_HUD_MODULE
    ReDemakeMenu_Place(RM_AIM, 0);
    AddGroup("Third-Person Aim");
    AddCheckbox("Third Person Aim", CVAR_THIRD_PERSON_AIM, 1,
                "While aiming the slingshot or bow, the camera moves over Link's shoulder, Link walks while "
                "aiming, and the shot lands under the reticle.",
                NULL);
    AddCheckbox("Aim Reticle", CVAR_TPA_RETICLE, 1,
                "Draws a ring with a dot at the center of the screen while aiming.", NULL);
    AddCheckbox("Show Ammo Next To Reticle", CVAR_TPA_AMMO, 1,
                "Shows the remaining ammo (and the score in the shooting gallery) next to the reticle.", NULL);
    AddCheckbox("Shot Lands Under Reticle", CVAR_TPA_PARALLAX, 1,
                "Corrects the shot so it lands under the reticle instead of parallel to the camera.", NULL);
    AddCheckbox("First-Person Aim Assist", CVAR_TPA_FIRST_PERSON, 1,
                "Applies the same correction to first-person aiming (shooting gallery, bow on horseback).",
                NULL);
    AddCheckbox("Third Person Aim In Shooting Gallery", CVAR_TPA_GALLERY, 0,
                "Uses third-person aim in the shooting gallery too. Off by default because the gallery room "
                "forces a fixed camera.",
                NULL);
    AddCheckbox("Third Person Aim On Horseback", CVAR_TPA_HORSE_LOOP, 1,
                "Allows third-person aim while riding.", NULL);
    ReDemakeMenu_Place(RM_AIM, 1);
    AddGroup("Aim Tuning");
    AddFloatSlider("Aim Walk Speed", CVAR_TPA_SPEED, 0.5f, 0.1f, 1.0f,
                   "How fast Link walks while aiming, relative to normal.");
    AddFloatSlider("Camera Zoom", CVAR_TPA_ZOOM, 0.6f, 0.3f, 1.0f,
                   "Camera distance while aiming, relative to normal (lower is closer).");
    AddFloatSlider("Shoulder Offset", CVAR_TPA_SHOULDER, 0.35f, 0.0f, 0.8f,
                   "How far the camera shifts to Link's left while aiming.");
    AddFloatSlider("Aim Field Of View", CVAR_TPA_FOV, 60.0f, 40.0f, 80.0f, "Field of view while aiming.");
    AddFloatSlider("Reticle Size", CVAR_TPA_RETICLE_SIZE, 1.6f, 0.5f, 3.0f, "Size of the reticle.");
    AddFloatSlider("Reticle Opacity", CVAR_TPA_RETICLE_OPACITY, 0.9f, 0.2f, 1.0f, "Opacity of the reticle.");

#endif // REDEMAKE_AIM_IN_HUD_MODULE (aim widgets)

    ReDemakeMenu_Place(RM_CONTROLS, 0);
    AddGroup("Gamepad Preset");
    AddCustomWidget("Gamepad Layout Preset", DrawGamepadPreset);
    ReDemakeMenu_Place(RM_OCARINA, 0);
    AddGroup("Ocarina Preset");
    AddCustomWidget("Ocarina Layout Preset", DrawOcarinaPreset);

    SOH_REGISTER_HOOK_FOR_ID(sApi, OnActorUpdate, ACTOR_EN_ITEM00, OnItem00Update);
    SOH_REGISTER_HOOK(sApi, OnPlayerUpdate, OnPlayerUpdateSpinCharge);
#ifndef REDEMAKE_AIM_IN_HUD_MODULE
    SOH_REGISTER_HOOK(sApi, OnInterfaceDrawEnd, OnInterfaceDrawEndReticle);
#endif

    sApi->RegisterVB(VB_GIVE_EYEBALL_FROG_EARLY, VbGiveEyeballFrogEarly);
    sApi->RegisterVB(VB_KING_ZORA_1PT0_TIMER, VbKingZoraTimer);
#ifdef REDEMAKE_HOST_VB_KING_ZORA_1PT0
    sApi->RegisterVB(VB_KING_ZORA_1PT0, VbKingZora1pt0);
#endif
#ifdef REDEMAKE_HOST_VB_AUDIO_SPLIT_BGM_CHANNELS
    sApi->RegisterVB(VB_AUDIO_SPLIT_BGM_CHANNELS, VbAudioSplitBgmChannels);
#endif

#ifndef REDEMAKE_AIM_IN_HUD_MODULE
    sApi->RegisterVB(VB_CHANGE_AIMING_CAMERA, VbChangeAimingCamera);
    sApi->RegisterVB(VB_PLAYER_AIM_WITH_LEFT_STICK, VbAimWithLeftStick);
    sApi->RegisterVB(VB_PLAYER_FIRST_PERSON_DECELERATE, VbFirstPersonDecelerate);
    sApi->RegisterVB(VB_PLAYER_FIRST_PERSON_ALIGN_YAW, VbFirstPersonAlignYaw);

#endif // REDEMAKE_AIM_IN_HUD_MODULE (aim VBs)
    if (sThirdPersonAimHostReady) {
        sApi->RegisterHookByName("OnCameraResolveFreeAim", (void*)OnCameraResolveFreeAim);
        sApi->RegisterHookByName("OnPlayerResolveAimDirection", (void*)OnPlayerResolveAimDirection);
    } else if (SOH_MOD_API_HAS(sApi, Log)) {
        sApi->Log("[ReDemake] QoL loaded; Third Person Aim inactive (host lacks "
                  "OnCameraResolveFreeAim/OnPlayerResolveAimDirection)");
    }
}
