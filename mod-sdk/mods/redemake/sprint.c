// Sprint, ported from Shipwright-Android gameplay-overhaul-933
// (soh/soh/Enhancements/Sprint). The state machine, modes, stamina and
// speed ramp follow the source; speed is applied through the host's
// VB_PLAYER_MODIFY_RUN_SPEED exactly like SpeedModifiers does. Pose/FOV/
// dust hooks do not exist in the mod API yet, so those source options are
// registered but only speed, stamina and the bar act (see parity notes).
#include "soh/ModApi/ModApi.h"
#include "redemake_menu.h"
#include "macros.h"
#include "functions.h"
#include "variables.h"

#include <libultraship/bridge/consolevariablebridge.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void Player_Action_Roll(Player* player, PlayState* play);
void func_8083DF68(Player* player, f32 arg1, s16 arg2);
void func_8083DDC8(Player* player, PlayState* play);

#define CVAR_MASTER "gMods.ReDemake.Enabled"
#define CVAR_SPRINT "gMods.ReDemake.Sprint"
#define CVAR_SPRINT_MODE "gMods.ReDemake.SprintMode" // 0 toggle, 1 hold, 2 hold A after roll, 3 tap A + hold
#define CVAR_SPRINT_SPEED "gMods.ReDemake.SprintSpeed"
#define CVAR_SPRINT_WINDUP "gMods.ReDemake.SprintWindUp"
#define CVAR_SPRINT_WINDDOWN "gMods.ReDemake.SprintWindDown"
#define CVAR_SPRINT_STAMINA "gMods.ReDemake.SprintStamina"
#define CVAR_SPRINT_STAMINA_SEC "gMods.ReDemake.SprintStaminaSeconds"
#define CVAR_SPRINT_RECOVER_SEC "gMods.ReDemake.SprintStaminaRecovery"
#define CVAR_SPRINT_BAR "gMods.ReDemake.SprintStaminaBar"
#define CVAR_SPRINT_BLOCK_TARGET "gMods.ReDemake.SprintBlockTarget"
#define CVAR_SPRINT_BLOCK_SHIELD "gMods.ReDemake.SprintBlockShield"
#define CVAR_SPRINT_BLOCK_CARRY "gMods.ReDemake.SprintBlockCarry"

static const SOHModApi* sApi;
static bool sToggled;
static bool sRolledHeld;
static bool sTapArmed;
static int sTapGraceFrames;
static bool sActive;
static float sRamp;    // 0..1 wind-up toward full sprint speed
static float sStamina; // 0..1
static bool sExhausted;

static bool SprintEnabled(void) {
    return CVarGetInteger(CVAR_MASTER, 1) != 0 && CVarGetInteger(CVAR_SPRINT, 0) != 0;
}

static bool CanSprintNow(Player* player) {
    u32 blocked = PLAYER_STATE1_ON_HORSE | PLAYER_STATE1_IN_WATER | PLAYER_STATE1_CLIMBING_LEDGE |
                  PLAYER_STATE1_CLIMBING_LADDER | PLAYER_STATE1_FIRST_PERSON | PLAYER_STATE1_TALKING |
                  PLAYER_STATE1_IN_CUTSCENE;
    if (CVarGetInteger(CVAR_SPRINT_BLOCK_TARGET, 0)) {
        blocked |= PLAYER_STATE1_HOSTILE_LOCK_ON | PLAYER_STATE1_FRIENDLY_ACTOR_FOCUS | PLAYER_STATE1_PARALLEL;
    }
    if (CVarGetInteger(CVAR_SPRINT_BLOCK_SHIELD, 0)) {
        blocked |= PLAYER_STATE1_SHIELDING;
    }
    if (CVarGetInteger(CVAR_SPRINT_BLOCK_CARRY, 0)) {
        blocked |= PLAYER_STATE1_CARRYING_ACTOR;
    }
    return (player->stateFlags1 & blocked) == 0 && player->currentBoots != PLAYER_BOOTS_IRON &&
           (player->actor.bgCheckFlags & BGCHECKFLAG_GROUND) != 0;
}

static void OnPlayerUpdateSprint(void) {
    PlayState* play = gPlayState;
    if (play == NULL) {
        return;
    }
    Player* player = GET_PLAYER(play);
    if (player == NULL) {
        return;
    }
    Input* input = &play->state.input[0];
    int mode = CVarGetInteger(CVAR_SPRINT_MODE, 3);
    bool moving = player->linearVelocity > 2.0f;
    bool want = false;

    if (!SprintEnabled() || !CanSprintNow(player)) {
        sToggled = sRolledHeld = sTapArmed = false;
        sTapGraceFrames = 0;
    } else if (mode == 0) { // tap sprint button (BTN_CUSTOM_MODIFIER1 slot via A) toggles
        if (CHECK_BTN_ALL(input->press.button, BTN_A) && !moving) {
            sToggled = !sToggled;
        }
        if (!moving) {
            sToggled = false;
        }
        want = sToggled && moving;
    } else if (mode == 1) { // hold A
        want = CHECK_BTN_ALL(input->cur.button, BTN_A) && moving;
    } else if (mode == 2) { // hold A after a roll
        if (player->actionFunc == Player_Action_Roll) {
            sRolledHeld = CHECK_BTN_ALL(input->cur.button, BTN_A);
        }
        if (!CHECK_BTN_ALL(input->cur.button, BTN_A) || !moving) {
            sRolledHeld = false;
        }
        want = sRolledHeld && moving;
    } else { // mode 3: tap A (roll) to start, hold A to keep going
        if (CHECK_BTN_ALL(input->press.button, BTN_A) && player->linearVelocity > 2.5f) {
            sTapArmed = true;
            sTapGraceFrames = 60; // 3 s at 20 Hz, as the source
        }
        if (sTapArmed && moving) {
            if (CHECK_BTN_ALL(input->cur.button, BTN_A)) {
                want = true;
            } else if (sTapGraceFrames > 0) {
                sTapGraceFrames--;
                want = true;
            } else {
                sTapArmed = false;
            }
        }
        if (!moving && !(player->actionFunc == Player_Action_Roll)) {
            sTapArmed = false;
            sTapGraceFrames = 0;
            want = false;
        }
    }

    // Stamina (source defaults: off; 10 s drain, 5 s recovery).
    if (CVarGetInteger(CVAR_SPRINT_STAMINA, 0)) {
        float drain = 1.0f / (20.0f * (float)CVarGetInteger(CVAR_SPRINT_STAMINA_SEC, 10));
        float recover = 1.0f / (20.0f * (float)CVarGetInteger(CVAR_SPRINT_RECOVER_SEC, 5));
        if (want && !sExhausted) {
            sStamina -= drain;
            if (sStamina <= 0.0f) {
                sStamina = 0.0f;
                sExhausted = true;
            }
        } else {
            sStamina += recover;
            if (sStamina >= 1.0f) {
                sStamina = 1.0f;
            }
            if (sExhausted && sStamina > 0.25f) {
                sExhausted = false;
            }
        }
        if (sExhausted) {
            want = false;
        }
    } else {
        sStamina = 1.0f;
        sExhausted = false;
    }

    sActive = want;
    int windUp = CVarGetInteger(CVAR_SPRINT_WINDUP, 6);
    int windDown = CVarGetInteger(CVAR_SPRINT_WINDDOWN, 8);
    if (want) {
        sRamp += windUp > 0 ? 1.0f / (float)windUp : 1.0f;
        if (sRamp > 1.0f) {
            sRamp = 1.0f;
        }
    } else {
        sRamp -= windDown > 0 ? 1.0f / (float)windDown : 1.0f;
        if (sRamp < 0.0f) {
            sRamp = 0.0f;
        }
    }
}

static float SprintRunFactor(void) {
    if (!SprintEnabled() || sRamp <= 0.0f) {
        return 1.0f;
    }
    float top = (float)CVarGetInteger(CVAR_SPRINT_SPEED, 165) / 100.0f;
    return 1.0f + (top - 1.0f) * sRamp;
}

static void VbModifyRunSpeed(bool* should, va_list args) {
    Player* player = va_arg(args, Player*);
    f32* speedTarget = va_arg(args, f32*);
    s16* yawTarget = va_arg(args, s16*);
    float factor = SprintRunFactor();
    if (factor == 1.0f) {
        return;
    }
    *speedTarget *= factor;
    func_8083DF68(player, *speedTarget, *yawTarget);
    func_8083DDC8(player, gPlayState);
    *should = false;
}

static void OnInterfaceDrawEndSprint(PlayState* play) {
    if (!SprintEnabled() || !CVarGetInteger(CVAR_SPRINT_STAMINA, 0) ||
        !CVarGetInteger(CVAR_SPRINT_BAR, 1) || sStamina >= 1.0f) {
        return;
    }
    // Stamina bar, bottom centre in 320x240 overlay space.
    GraphicsContext* gfxCtx = play->state.gfxCtx;
    OPEN_DISPS(gfxCtx);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetCycleType(OVERLAY_DISP++, G_CYC_FILL);
    gDPSetFillColor(OVERLAY_DISP++, GPACK_RGBA5551(0, 0, 0, 160) << 16 | GPACK_RGBA5551(0, 0, 0, 160));
    gDPFillRectangle(OVERLAY_DISP++, 110, 222, 210, 228);
    gDPSetFillColor(OVERLAY_DISP++,
                    GPACK_RGBA5551(80, 220, 80, 255) << 16 | GPACK_RGBA5551(80, 220, 80, 255));
    gDPFillRectangle(OVERLAY_DISP++, 111, 223, 111 + (int)(98.0f * sStamina), 227);
    gDPPipeSync(OVERLAY_DISP++);
    CLOSE_DISPS(gfxCtx);
}

static void AddCheckbox(const char* label, const char* cvar, int32_t def, const char* tooltip) {
    SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
    w.section = RM_SECTION;
    w.sidebar = sRmSidebar;
    w.column = sRmColumn;
    w.type = SOH_MOD_MENU_CHECKBOX;
    w.label = label;
    w.cvar = cvar;
    w.defaultInt = def;
    w.tooltip = tooltip;
    sApi->RegisterMenuWidget(&w);
}

static void AddSlider(const char* label, const char* cvar, int32_t def, float min, float max, const char* tooltip) {
    SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
    w.section = RM_SECTION;
    w.sidebar = sRmSidebar;
    w.column = sRmColumn;
    w.type = SOH_MOD_MENU_INT_SLIDER;
    w.label = label;
    w.cvar = cvar;
    w.defaultInt = def;
    w.minFloat = min;
    w.maxFloat = max;
    w.tooltip = tooltip;
    sApi->RegisterMenuWidget(&w);
}

static void AddSeparator(const char* label) {
    SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
    w.section = RM_SECTION;
    w.sidebar = sRmSidebar;
    w.column = sRmColumn;
    w.type = SOH_MOD_MENU_SEPARATOR_TEXT;
    w.label = label;
    sApi->RegisterMenuWidget(&w);
}

void ReDemakeSprint_Init(const SOHModApi* api) {
    sApi = api;
    sStamina = 1.0f;
    ReDemakeMenu_Place(RM_SPRINT, 0);
    AddSeparator("General");
    AddCheckbox("Enable Sprint", CVAR_SPRINT, 0,
                "Lets Link sprint on the ground. Everything below only appears while this is on.");
    {
        static const char* const modes[] = { "Tap The Sprint Button To Toggle", "Hold The Sprint Button",
                                             "Hold A After Rolling", "Tap A To Sprint, Hold A To Keep Going" };
        SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
        w.section = RM_SECTION;
        w.sidebar = sRmSidebar;
        w.column = sRmColumn;
        w.type = SOH_MOD_MENU_COMBOBOX;
        w.label = "How To Sprint";
        w.cvar = CVAR_SPRINT_MODE;
        w.defaultInt = 3;
        w.values = modes;
        w.valueCount = 4;
        w.tooltip = "Tap A To Sprint, Hold A To Keep Going: tap A while running - Link rolls and comes out of it "
                    "already sprinting faster than the roll for about 3 seconds; keep A held to keep sprinting "
                    "without a time limit, let go to wind down.";
        sApi->RegisterMenuWidget(&w);
    }
    AddSeparator("Speed");
    AddSlider("Top Speed", CVAR_SPRINT_SPEED, 165, 100, 180,
              "Top sprint speed. Above about 165% wall and ledge collisions become less reliable.");
    AddSlider("Speed-Up Time (frames)", CVAR_SPRINT_WINDUP, 6, 0, 30,
              "How long Link takes to reach top speed when a sprint starts (20 frames per second).");
    AddSlider("Slow-Down Time (frames)", CVAR_SPRINT_WINDDOWN, 8, 0, 30,
              "How long Link takes to slow back to a normal run when the sprint ends.");
    AddSeparator("Stamina");
    AddCheckbox("Use Stamina", CVAR_SPRINT_STAMINA, 0, "Sprinting drains stamina; empty stamina ends the sprint.");
    AddSlider("Stamina Duration (seconds)", CVAR_SPRINT_STAMINA_SEC, 10, 1, 60, "Full stamina lasts this long.");
    AddSlider("Recovery Time (seconds)", CVAR_SPRINT_RECOVER_SEC, 5, 1, 60, "Seconds to refill from empty.");
    AddCheckbox("Show Stamina Bar", CVAR_SPRINT_BAR, 1, "Show the stamina bar while it is not full.");
    AddSeparator("Restrictions");
    AddCheckbox("No Sprint While Targeting", CVAR_SPRINT_BLOCK_TARGET, 0, "No sprint while Z-targeting.");
    AddCheckbox("No Sprint With Shield Raised", CVAR_SPRINT_BLOCK_SHIELD, 0, "No sprint with the shield raised.");
    AddCheckbox("No Sprint While Carrying", CVAR_SPRINT_BLOCK_CARRY, 0, "No sprint while carrying an object.");

    SOH_REGISTER_HOOK(sApi, OnPlayerUpdate, OnPlayerUpdateSprint);
    SOH_REGISTER_HOOK(sApi, OnInterfaceDrawEnd, OnInterfaceDrawEndSprint);
    sApi->RegisterVB(VB_PLAYER_MODIFY_RUN_SPEED, VbModifyRunSpeed);
}
