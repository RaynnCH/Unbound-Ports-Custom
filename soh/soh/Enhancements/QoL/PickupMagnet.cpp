#include <libultraship/bridge/consolevariablebridge.h>

#include <cmath>

#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/ShipInit.hpp"
#include "soh/cvar_prefixes.h"

extern "C" {
#include "functions.h"
#include "macros.h"
#include "variables.h"
#include "z64.h"
#include "z64save.h"
extern PlayState* gPlayState;
extern SaveContext gSaveContext;
}

static constexpr int32_t CVAR_PICKUP_MAGNET_DEFAULT = 1;
#define CVAR_PICKUP_MAGNET_NAME CVAR_ENHANCEMENT("PickupMagnet")
#define CVAR_PICKUP_MAGNET_VALUE CVarGetInteger(CVAR_PICKUP_MAGNET_NAME, CVAR_PICKUP_MAGNET_DEFAULT)

// Vanilla pickup reach is 30 units (see EnItem00_Update); the magnet only
// closes the gap from a little further out, it never collects by itself.
static constexpr float kMagnetRadius = 140.0f;
static constexpr float kMagnetStopDistance = 24.0f;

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
    if (gPlayState == nullptr || gPlayState->gameOverCtx.state != GAMEOVER_INACTIVE) {
        return;
    }

    EnItem00* item = static_cast<EnItem00*>(refActor);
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
    if (player == nullptr || Player_InBlockingCsMode(gPlayState, player)) {
        return;
    }

    const float dx = player->actor.world.pos.x - item->actor.world.pos.x;
    const float dz = player->actor.world.pos.z - item->actor.world.pos.z;
    const float dy = player->actor.world.pos.y - item->actor.world.pos.y;
    const float distXZ = std::sqrt(dx * dx + dz * dz);
    if (distXZ <= kMagnetStopDistance || distXZ > kMagnetRadius || dy < -60.0f || dy > 60.0f) {
        return;
    }

    // Ease in: fast at the edge of the radius, gentle near Link, so drops
    // glide instead of snapping. Height is left to gravity/bg-check.
    float step = (distXZ - kMagnetStopDistance) * 0.12f;
    step = step < 1.5f ? 1.5f : (step > 7.0f ? 7.0f : step);
    item->actor.world.pos.x += dx / distXZ * step;
    item->actor.world.pos.z += dz / distXZ * step;
}

static void RegisterPickupMagnet() {
    COND_ID_HOOK(OnActorUpdate, ACTOR_EN_ITEM00, CVAR_PICKUP_MAGNET_VALUE, OnItem00Update);
}

static RegisterShipInitFunc initFunc(RegisterPickupMagnet, { CVAR_PICKUP_MAGNET_NAME });
