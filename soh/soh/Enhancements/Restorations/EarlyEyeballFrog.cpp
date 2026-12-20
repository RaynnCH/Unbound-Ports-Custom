#include <libultraship/bridge/consolevariablebridge.h>

#include "soh/cvar_prefixes.h"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ShipInit.hpp"

static constexpr const char* CVAR_EARLY_EYEBALL_FROG = CVAR_ENHANCEMENT("EarlyEyeballFrog");

extern "C" {
#include "src/overlays/actors/ovl_En_Kz/z_en_kz.h"
}

static void RegisterEarlyEyeballFrog() {
    COND_VB_SHOULD(VB_GIVE_EYEBALL_FROG_EARLY, CVarGetInteger(CVAR_EARLY_EYEBALL_FROG, 0), { *should = true; });
    COND_VB_SHOULD(VB_KING_ZORA_1PT0_TIMER, CVarGetInteger(CVAR_EARLY_EYEBALL_FROG, 0), {
        EnKz* kingZora = va_arg(args, EnKz*);
        *should = kingZora->interactInfo.talkState == NPC_TALK_STATE_ITEM_GIVEN;
    });
}

static RegisterShipInitFunc initFunc(RegisterEarlyEyeballFrog, { CVAR_EARLY_EYEBALL_FROG });
