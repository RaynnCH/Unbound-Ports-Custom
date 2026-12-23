#include <libultraship/bridge/consolevariablebridge.h>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ShipInit.hpp"
#include "soh/cvar_prefixes.h"

extern "C" {
#include "functions.h"
#include "macros.h"
#include "variables.h"
extern PlayState* gPlayState;
}

static constexpr int32_t CVAR_FASTER_SPIN_CHARGE_DEFAULT = 1;
#define CVAR_FASTER_SPIN_CHARGE_NAME CVAR_ENHANCEMENT("FasterSpinCharge")
#define CVAR_FASTER_SPIN_CHARGE_VALUE CVarGetInteger(CVAR_FASTER_SPIN_CHARGE_NAME, CVAR_FASTER_SPIN_CHARGE_DEFAULT)

static void UpdateFasterSpinCharge() {
    if (gPlayState == nullptr) {
        return;
    }
    Player* player = GET_PLAYER(gPlayState);
    if (player == nullptr) {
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

static void RegisterFasterSpinCharge() {
    COND_HOOK(OnPlayerUpdate, CVAR_FASTER_SPIN_CHARGE_VALUE, UpdateFasterSpinCharge);
}

static RegisterShipInitFunc initFunc(RegisterFasterSpinCharge, { CVAR_FASTER_SPIN_CHARGE_NAME });
