#include "DualScreen.h"
#include "DualScreenPolicy.h"
#include "soh/cvar_prefixes.h"
#include <libultraship/bridge/consolevariablebridge.h>
#include <imgui.h>

#ifdef __ANDROID__
#include "soh/ShipInit.hpp"
#include "soh/Enhancements/game-interactor/GameInteractor.h"
#include "soh/Enhancements/controls/ControllerHud.h"
#include "soh/ModApi/CustomItemRegistry/CustomItemRegistry.h"
#include "soh/ModApi/ModQuests/ModQuests.h"
#include <ship/Context.h>
#include <ship/window/Window.h>
#include <ship/window/gui/Gui.h>
#include <ship/window/gui/GuiWindow.h>
#include <fast/Fast3dWindow.h>
#include <fast/interpreter.h>
#include <jni.h>
#include <array>
#include <atomic>
#include <mutex>
#include <cstring>
#include <string>
#include <chrono>
extern "C" {
#include "global.h"
#include "soh/Enhancements/game-interactor/GameInteractor_Hooks.h"
#include "textures/icon_item_24_static/icon_item_24_static.h"
#include "soh/unbound/SceneDB.h"
void ModLayout_EquipDashboardCell(PlayState*, int);
void Player_DrawDashboardDoll(PlayState*, int, s16);
void* KaleidoScope_LowerFloorTexture(int index);
void* KaleidoScope_LowerPageTile(int items, int tile);
#include "overlays/misc/ovl_kaleido_scope/z_kaleido_scope.h"
extern PlayState* gPlayState;
u8 BombArrows_HandleEquipCommit(PlayState*, u16, u16*, u16*);
}
namespace Fast {
void SetAlphaCaptureTarget(int id);
void ReadAlphaCapture(int width, int height, uint8_t* pixels);
}
namespace {
constexpr int Width = 1280, Height = 960;
std::atomic<bool> surface{ false }, enabled{ false }, focusRequest{ false }, focused{ false }, releaseInput{ false };
std::atomic<bool> controllerFocus{ false };
std::atomic<bool> gameSupported{ false };
std::atomic<int> menuFocusWaitFrames{ 0 };
bool hudTarget = false, capturing = false, readPending = false;
std::atomic<int> requestedPage{0}, dollYaw{32300};
int capturedPage = 0, dollFramebuffer = -1, pendingGear = -1, gearScene = -1;
constexpr int DollWidth = 256, DollHeight = 448;
std::array<uint16_t, DollWidth * DollHeight> dollPixels{};
int framebuffer = -1, mapFramebuffer = -1;
struct MapBounds { int x, y, w, h; };
MapBounds mapBounds{};
int dungeonItemIndex = -1;
std::atomic<int> floorRequest{-1};
int floorScene = -1;
int previewFloor = -1;

int FloorLabel(int dungeon, int slot) {
    if (!gMapData || dungeon < 0 || dungeon > SCENE_ICE_CAVERN || slot < 0 || slot >= 8) return 0;
    if (!(gSaveContext.sceneFlags[dungeon].floors & (1u << slot)) && !CHECK_DUNGEON_ITEM(DUNGEON_MAP, dungeon))
        return 0;
    return gMapData->floorID[dungeon][slot];
}

int DungeonItemIndex(int scene) {
    if (scene >= SCENE_DEKU_TREE_BOSS && scene <= SCENE_SHADOW_TEMPLE_BOSS)
        return scene - SCENE_DEKU_TREE_BOSS;
    if (scene == SCENE_GANONDORF_BOSS || scene == SCENE_GANONS_TOWER_COLLAPSE_EXTERIOR ||
        scene == SCENE_GANONS_TOWER_COLLAPSE_INTERIOR || scene == SCENE_INSIDE_GANONS_CASTLE_COLLAPSE)
        return SCENE_GANONS_TOWER;
    if (scene >= SCENE_DEKU_TREE && scene <= SCENE_INSIDE_GANONS_CASTLE)
        return scene;
    return -1;
}
constexpr int MapScale = 2;
constexpr int MapWidth = 320 * MapScale, MapHeight = 240 * MapScale;
std::array<uint8_t, MapWidth * MapHeight * 4> mapPixels{};
std::string sceneName;
std::array<uint16_t, Width * Height> rawPixels{};
std::array<jint, Width * Height> pixels{};
std::array<jint, 49> status{};
bool waitingForFirstControl = false;
bool openingCutscene = false;
std::array<std::string, 7> labels;
std::mutex snapshotMutex, commandMutex;
int pendingSlot = -1, pendingButton = -1, pendingScene = -1;
uint32_t eligible = 0, targets = 0;
int result = 0;
bool Supported() {
    const char* quest = ModQuests_GetActive();
    return !quest || !quest[0] || std::strcmp(quest, "new-master-quest") == 0 || std::strcmp(quest, "missinglink") == 0;
}
bool Safe() {
    return gPlayState && gSaveContext.gameMode == GAMEMODE_NORMAL && Supported() && gPlayState->pauseCtx.state == 0 &&
           gPlayState->pauseCtx.debugState == 0 && gPlayState->transitionMode == TRANS_MODE_OFF &&
           gPlayState->transitionTrigger == TRANS_TRIGGER_OFF && !GameInteractor::IsGameplayPaused() &&
           !GET_PLAYER(gPlayState)->actor.parent;
}
void Update() {
    enabled = CVarGetInteger(CVAR_SETTING("DualScreen.Enabled"), 0) != 0;
    gameSupported = gPlayState && gSaveContext.gameMode == GAMEMODE_NORMAL && Supported();
    if (waitingForFirstControl && gameSupported) {
        if (gSaveContext.cutsceneIndex >= 0xFFF0 || gPlayState->csCtx.state != CS_STATE_IDLE) {
            openingCutscene = true;
        } else if (gPlayState->transitionMode == TRANS_MODE_OFF && gPlayState->transitionTrigger == TRANS_TRIGGER_OFF &&
                   GET_PLAYER(gPlayState) && !Play_InCsMode(gPlayState)) {
            waitingForFirstControl = openingCutscene = false;
        }
    }
    const auto gui = Ship::Context::GetRawInstance()->GetWindow()->GetGui();
    const bool available = enabled && surface && Safe() && !gui->IsMenuInputCaptured();
    bool menuFocusAccepted = false;
    if (menuFocusWaitFrames > 0) {
        if (available) {
            menuFocusAccepted = true;
            menuFocusWaitFrames = 0;
        } else
            --menuFocusWaitFrames;
    }
    if (!available && menuFocusWaitFrames <= 0 && focusRequest.exchange(false) && controllerFocus.exchange(false))
        releaseInput = true;
    focused = available && focusRequest;
    eligible = targets = 0;
    if (available) {
        for (int slot = 0; slot < 24; ++slot) {
            const int item = gSaveContext.inventory.items[slot];
            // Quest items and masks retain their existing age rules. Magic arrows need the bow.
            const bool ageAllowed = CHECK_AGE_REQ_SLOT(slot);
            const bool arrow = item == ITEM_ARROW_FIRE || item == ITEM_ARROW_ICE || item == ITEM_ARROW_LIGHT;
            if (item != ITEM_NONE && item != ITEM_CUSTOM && ageAllowed && (!arrow || INV_CONTENT(ITEM_BOW) == ITEM_BOW))
                eligible |= 1u << slot;
        }
        targets = 7; // C-left, C-down, C-right
        if (ControllerHud_DpadEquipsEnabled()) {
            const uint16_t allowed = ControllerHud_AssignableDpadButtons();
            const uint16_t masks[] = { BTN_DUP, BTN_DDOWN, BTN_DLEFT, BTN_DRIGHT };
            for (int i = 0; i < 4; ++i)
                if (allowed & masks[i])
                    targets |= 1u << (i + 3);
        }
    }
    {
        std::lock_guard lock(commandMutex);
        if (pendingGear >= 0) {
            if (available && requestedPage == 2 && gPlayState->sceneNum == gearScene)
                ModLayout_EquipDashboardCell(gPlayState, pendingGear);
            pendingGear = -1;
        }
        if (pendingSlot >= 0) {
            result = -1;
            if (DualScreenPolicy::CanAssign(focused, gPlayState && pendingScene == gPlayState->sceneNum, eligible,
                                            targets, pendingSlot, pendingButton)) {
                const int destination = pendingButton - 1;
                u16 item = gSaveContext.inventory.items[pendingSlot];
                const bool arrow = item == ITEM_ARROW_FIRE || item == ITEM_ARROW_ICE || item == ITEM_ARROW_LIGHT;
                u16 inventorySlot =
                    arrow && !CVarGetInteger(CVAR_ENHANCEMENT("SeparateArrows"), 0) ? SLOT_BOW : pendingSlot;
                if (arrow)
                    item = ITEM_BOW_ARROW_FIRE + (item == ITEM_ARROW_FIRE ? 0 : item == ITEM_ARROW_ICE ? 1 : 2);
                if (!BombArrows_HandleEquipCommit(gPlayState, pendingButton, &item, &inventorySlot))
                    DualScreenPolicy::SwapDuplicate(inventorySlot, destination, gSaveContext.equips.buttonItems,
                                                    gSaveContext.equips.cButtonSlots, [&](int button) {
                                                        CustomItemRegistry_CopyEquippedKey(pendingButton, button);
                                                        if (gSaveContext.equips.buttonItems[button] != ITEM_NONE)
                                                            Interface_LoadItemIcon2(gPlayState, button);
                                                    });
                CustomItemRegistry_Unequip(pendingButton);
                gSaveContext.equips.buttonItems[pendingButton] = item;
                gSaveContext.equips.cButtonSlots[destination] = inventorySlot;
                Interface_LoadItemIcon1(gPlayState, pendingButton);
                result = 1;
            }
            pendingSlot = pendingButton = -1;
        }
    }
    std::lock_guard lock(snapshotMutex);
    status[0] = enabled ? (CVarGetInteger(CVAR_SETTING("DualScreen.ControllerShortcut"), 0) ? 3 : 1) : 0;
    status[32] = CVarGetInteger(CVAR_SETTING("DualScreen.Guide"), 1);
    const char* quest = ModQuests_GetActive();
    status[33] = quest && !strcmp(quest, "missinglink") ? 3 : quest && !strcmp(quest, "new-master-quest") ? 2 : IS_MASTER_QUEST ? 1 : 0;
    status[38] = openingCutscene;
    status[34] = gSaveContext.fileNum;
    status[35] = gSaveContext.equips.equipment;
    status[36] = gSaveContext.inventory.equipment;
    status[1] = available;
    status[2] = focused;
    status[3] = eligible;
    status[4] = targets;
    status[5] = result;
    status[6] = gPlayState && gSaveContext.gameMode == GAMEMODE_NORMAL && Supported() ? gPlayState->sceneNum : -1;
    sceneName = status[6] >= 0 ? SceneDB_GetDisplayName(status[6]) : "";
    if (menuFocusAccepted)
        ++status[8];
    for (int i = 0; i < 7; ++i)
        labels[i] = ControllerHud_SlotLabel(i + 1);
}
void ResetSession(int32_t) {
    waitingForFirstControl = true;
    openingCutscene = false;
    floorRequest = floorScene = previewFloor = -1;
    requestedPage = 0;
    dollYaw = 32300;
    focusRequest = focused = false;
    menuFocusWaitFrames = 0;
    releaseInput = true;
    {
        std::lock_guard lock(snapshotMutex);
        ++status[37]; // Distinguish a new save load from a room transition.
        status[7] = 0;
        readPending = false;
    }
    std::lock_guard lock(commandMutex);
    pendingSlot = pendingButton = pendingGear = -1;
}
RegisterShipInitFunc init([] {
    // Missing Link draws counter shadows in its world pass, before the HUD capture starts.
    auto routeCounter = [](GIVanillaBehavior, bool* should, va_list) {
        if (DualScreen_UsingBottom() && !hudTarget && !CVarGetInteger(CVAR_SETTING("DualScreen.ShowTopHud"), 0))
            *should = false;
    };
    for (auto counter : { VB_RENDER_RUPEE_COUNTER, VB_RENDER_KEY_COUNTER })
        GameInteractor::Instance->RegisterGameHookForID<GameInteractor::OnVanillaBehavior>(counter, routeCounter);
    GameInteractor::Instance->RegisterGameHook<GameInteractor::OnGameFrameUpdate>(Update);
    GameInteractor::Instance->RegisterGameHook<GameInteractor::OnLoadGame>(ResetSession);
    GameInteractor::Instance->RegisterGameHook<GameInteractor::OnExitGame>(ResetSession);
});
} // namespace
extern "C" int DualScreen_HudTarget() {
    return hudTarget;
}
extern "C" int DualScreen_UsingBottom() {
    return enabled && surface && gameSupported;
}
extern "C" int DualScreen_MirrorHud() {
    return capturing && CVarGetInteger(CVAR_SETTING("DualScreen.ShowTopHud"), 0);
}
extern "C" int DualScreen_ShowMap() {
    return CVarGetInteger(CVAR_SETTING("DualScreen.LiveMap"), 1);
}
extern "C" int DualScreen_IsAssigning() {
    return focusRequest && controllerFocus && surface && enabled;
}
extern "C" void DualScreen_FilterPad(OSContPad* pad) {
    if (DualScreen_IsAssigning() || releaseInput) {
        if (!DualScreen_IsAssigning() && pad->button == 0)
            releaseInput = false;
        pad->button = 0;
        pad->stick_x = pad->stick_y = pad->right_stick_x = pad->right_stick_y = 0;
    }
}
extern "C" void DualScreen_Bottom(PlayState* play) {
    if (!capturing)
        return;
    hudTarget = true;
    OPEN_DISPS(play->state.gfxCtx);
    gsSPSetFB(OVERLAY_DISP++, framebuffer);
    gSPViewport(OVERLAY_DISP++, &play->interfaceCtx.view.vp);
    gDPSetScissor(OVERLAY_DISP++, G_SC_NON_INTERLACE, 0, 0, 320, 240);
    CLOSE_DISPS(play->state.gfxCtx);
}
extern "C" void DualScreen_Top(PlayState* play) {
    if (!capturing)
        return;
    hudTarget = false;
    OPEN_DISPS(play->state.gfxCtx);
    gsSPResetFB(OVERLAY_DISP++);
    gSPViewport(OVERLAY_DISP++, &play->interfaceCtx.view.vp);
    const auto& viewport = play->interfaceCtx.view.viewport;
    gDPSetScissor(OVERLAY_DISP++, G_SC_NON_INTERLACE, viewport.leftX, viewport.topY, viewport.rightX, viewport.bottomY);
    CLOSE_DISPS(play->state.gfxCtx);
}
extern "C" void DualScreen_MapBounds(int x, int y, int w, int h) {
    if (hudTarget) mapBounds = { x, y, w, h };
}
extern "C" void DualScreen_DrawMap(PlayState* play) {
    if (capturedPage != 0 || previewFloor >= 0) return;
    OPEN_DISPS(play->state.gfxCtx);
    gsSPSetFB(OVERLAY_DISP++, mapFramebuffer);
    // Compass arrows use projected vertices, unlike the map texture rectangle.
    gSPViewport(OVERLAY_DISP++, &play->interfaceCtx.view.vp);
    gDPSetScissor(OVERLAY_DISP++, G_SC_NON_INTERLACE, 0, 0, 320, 240);
    CLOSE_DISPS(play->state.gfxCtx);
    mapBounds = {};
    Minimap_Draw(play);
    DualScreen_Bottom(play);
}
extern "C" void DualScreen_BeginHud(PlayState* play) {
    mapBounds = {};
    capturing = enabled && surface && Supported() && gSaveContext.gameMode == GAMEMODE_NORMAL;
    if (!capturing)
        return;
    if (framebuffer < 0) {
        auto window = std::dynamic_pointer_cast<Fast::Fast3dWindow>(Ship::Context::GetRawInstance()->GetWindow());
        auto interpreter = window ? window->GetInterpreterWeak().lock() : nullptr;
        if (!interpreter) {
            capturing = false;
            return;
        }
        framebuffer = interpreter->CreateFixedScaledFrameBuffer(Width, Height, 320, 240);
        mapFramebuffer = interpreter->CreateFixedScaledFrameBuffer(MapWidth, MapHeight, 320, 240);
        Fast::SetAlphaCaptureTarget(mapFramebuffer);
    }
    DualScreen_Bottom(play);
    // Pause pages move the HUD and suppress the minimap. Keep the last gameplay snapshot.
    if (play->pauseCtx.state || play->pauseCtx.debugState) return;
    OPEN_DISPS(play->state.gfxCtx);
    gDPPipeSync(OVERLAY_DISP++);
    gDPSetCycleType(OVERLAY_DISP++, G_CYC_FILL);
    gDPSetFillColor(OVERLAY_DISP++, 0x10851085);
    gDPFillRectangle(OVERLAY_DISP++, 0, 0, 319, 239);
    gDPPipeSync(OVERLAY_DISP++);
    Gfx_SetupDL_39Overlay(play->state.gfxCtx);
    gDPSetCombineMode(OVERLAY_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    const bool items = focused && requestedPage != 0;
    capturedPage = requestedPage == 2 ? 2 : items ? 1 : 0;
    if (capturedPage == 2) {
        if (dollFramebuffer < 0) {
            auto window = std::dynamic_pointer_cast<Fast::Fast3dWindow>(Ship::Context::GetRawInstance()->GetWindow());
            if (auto interpreter = window->GetInterpreterWeak().lock())
                dollFramebuffer = interpreter->CreateFixedScaledFrameBuffer(DollWidth, DollHeight, 64, 112);
        }
        if (dollFramebuffer >= 0) Player_DrawDashboardDoll(play, dollFramebuffer, dollYaw);
    }
    dungeonItemIndex = DungeonItemIndex(play->sceneNum);
    if (floorScene != play->sceneNum || capturedPage != 0 || !DualScreen_ShowMap()) floorRequest = -1;
    floorScene = play->sceneNum;
    const int slot = floorRequest.load();
    previewFloor = FloorLabel(dungeonItemIndex, slot) ? slot : -1;
    gDPSetPrimColor(OVERLAY_DISP++, 0, 0, capturedPage == 2 ? 164 : items ? 228 : 188, capturedPage == 2 ? 201 : items ? 208 : 206, capturedPage == 2 ? 146 : items ? 132 : 245, 255);
    for (int tile = 0; tile < 15; ++tile) {
        const int x = 64 + tile / 5 * 64, y = 80 + tile % 5 * 26;
        gDPLoadTextureBlock(OVERLAY_DISP++, KaleidoScope_LowerPageTile(capturedPage, tile), G_IM_FMT_IA, G_IM_SIZ_8b,
                            80, 32, 0, G_TX_CLAMP, G_TX_CLAMP, 0, 0, 0, 0);
        gSPWideTextureRectangle(OVERLAY_DISP++, x*4, y*4, (x+64)*4, (y+26)*4, G_TX_RENDERTILE, 0, 0, 1280, 1260);
    }
    if (!capturedPage && dungeonItemIndex < 0) {
        // The overworld map doesn't use the pause menu's floor selector. Sample the center parchment
        // at the same height so the active texture pack supplies the fill.
        for (int row = 0; row < 5; ++row) {
            const int tileY = 80 + row * 26;
            const int top = std::max(96, tileY), bottom = std::min(202, tileY + 26);
            gDPLoadTextureBlock(OVERLAY_DISP++, KaleidoScope_LowerPageTile(false, 5 + row), G_IM_FMT_IA, G_IM_SIZ_8b,
                                80, 32, 0, G_TX_CLAMP, G_TX_CLAMP, 0, 0, 0, 0);
            gSPWideTextureRectangle(OVERLAY_DISP++, 73*4, top*4, 126*4, bottom*4, G_TX_RENDERTILE,
                                    0, (top - tileY)*1260/32, 1280, 1260);
        }
    }
    if (!capturedPage && dungeonItemIndex < 0) {
        // Replace the inset slot strip with parchment from the same row of the active map artwork.
        for (int row = 1; row < 5; ++row) {
            const int tileY = 80 + row * 26;
            const int top = std::max(118, tileY), bottom = std::min(194, tileY + 26);
            gDPLoadTextureBlock(OVERLAY_DISP++, KaleidoScope_LowerPageTile(false, 5 + row), G_IM_FMT_IA, G_IM_SIZ_8b,
                                80, 32, 0, G_TX_CLAMP, G_TX_CLAMP, 0, 0, 0, 0);
            gSPWideTextureRectangle(OVERLAY_DISP++, 213*4, top*4, 239*4, bottom*4, G_TX_RENDERTILE,
                                    32*32, (top - tileY)*1260/32, 1280, 1260);
        }
    } else if (!capturedPage) {
        if (previewFloor >= 0) {
            const int base = gMapData->dgnMinimapTexIndexBase[dungeonItemIndex] +
                             gMapData->floorTexIndexOffset[dungeonItemIndex][previewFloor];
            auto* palette = static_cast<u8*>(Graph_Alloc(play->state.gfxCtx, 32));
            memset(palette, 0, 32);
            if (CHECK_DUNGEON_ITEM(DUNGEON_MAP, dungeonItemIndex)) palette[31] = 1;
            for (int i = 0; i < std::min<int>(14, gMapData->maxPaletteCount[dungeonItemIndex]); ++i) {
                int room = gMapData->paletteRoom[dungeonItemIndex][previewFloor][i];
                if (room < 0 || room >= 32 || !(gSaveContext.sceneFlags[dungeonItemIndex].rooms & (1u << room))) continue;
                int ink = gMapData->roomPalette[dungeonItemIndex][room];
                if (ink >= 0 && ink < 16) { palette[2*ink] = 2; palette[2*ink+1] = 0xbf; }
            }
            gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 255, 255, 255, 255);
            gDPLoadTLUT_pal16(OVERLAY_DISP++, 0, palette);
            gDPSetTextureLUT(OVERLAY_DISP++, G_TT_RGBA16);
            bool mirror = CVarGetInteger(CVAR_ENHANCEMENT("MirroredWorld"), 0);
            for (int half = 0; half < 2; ++half) {
                void* texture = KaleidoScope_LowerFloorTexture(base + half);
                if (!texture) continue;
                int x = 127 + (mirror ? 1-half : half)*42;
                gDPLoadTextureBlock_4b(OVERLAY_DISP++, texture, G_IM_FMT_CI, 48, 85, 0,
                                       G_TX_CLAMP, G_TX_CLAMP, 0, 0, 0, 0);
                gSPWideTextureRectangle(OVERLAY_DISP++, x*4, 111*4, (x+42)*4, 185*4, G_TX_RENDERTILE,
                                        mirror ? 47*32 : 0, 0, mirror ? -1170 : 1170, 1176);
            }
            gDPSetTextureLUT(OVERLAY_DISP++, G_TT_NONE);
        }
        static const void* icons[] = { gQuestIconDungeonBossKeyTex, gQuestIconDungeonCompassTex, gQuestIconDungeonMapTex };
        gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 255, 255, 255, 255);
        for (int i = 0; i < 3; ++i) {
            if (!CHECK_DUNGEON_ITEM(i, dungeonItemIndex)) continue;
            const int x = 216, y = 123 + i * 24, size = 19;
            gDPLoadTextureBlock(OVERLAY_DISP++, icons[i], G_IM_FMT_RGBA, G_IM_SIZ_32b, 24, 24, 0,
                                G_TX_CLAMP, G_TX_CLAMP, 0, 0, 0, 0);
            gSPWideTextureRectangle(OVERLAY_DISP++, x*4, y*4, (x+size)*4, (y+size)*4, G_TX_RENDERTILE,
                                    0, 0, (24 << 10) / size, (24 << 10) / size);
        }
    }
    {
        std::lock_guard lock(snapshotMutex);
        status[30] = (gSaveContext.healthCapacity > 0xA0 ? 10 : 0) + (gSaveContext.isMagicAcquired ? 8 : 0);
        for (int i = 0; i < 7; ++i) {
            int16_t x = 0, y = 0, size = 0;
            if (!ControllerHud_PlateRect(i + 1, &x, &y, &size)) {
                static constexpr int xs[] = { C_LEFT_BUTTON_X, C_DOWN_BUTTON_X, C_RIGHT_BUTTON_X,
                                              DPAD_UP_X, DPAD_DOWN_X, DPAD_LEFT_X, DPAD_RIGHT_X };
                static constexpr int ys[] = { C_LEFT_BUTTON_Y, C_DOWN_BUTTON_Y, C_RIGHT_BUTTON_Y,
                                              DPAD_UP_Y, DPAD_DOWN_Y, DPAD_LEFT_Y, DPAD_RIGHT_Y };
                x = xs[i]; y = ys[i]; size = i < 3 ? 24 : 16;
            }
            status[9+i*3] = x;
            status[10+i*3] = y;
            status[11+i*3] = size;
        }
    }
    CLOSE_DISPS(play->state.gfxCtx);
}
extern "C" void DualScreen_EndHud(PlayState* play) {
    if (!capturing)
        return;
    if (play->pauseCtx.state || play->pauseCtx.debugState) {
        DualScreen_Top(play);
        capturing = false;
        readPending = false;
        return;
    }
    OPEN_DISPS(play->state.gfxCtx);
    if (capturedPage == 2) {
        Gfx_SetupDL_39Overlay(play->state.gfxCtx);
        gDPSetCombineMode(OVERLAY_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        for (int cell = 0; cell < 12; ++cell) {
            int row = cell / 3, col = cell % 3;
            if (!CHECK_OWNED_EQUIP(row, col)) continue;
            int item = ITEM_SWORD_KOKIRI + cell;
            if (item == ITEM_SWORD_BGS && !gSaveContext.bgsFlag && CHECK_OWNED_EQUIP_ALT(EQUIP_TYPE_SWORD, EQUIP_INV_SWORD_BROKENGIANTKNIFE)) item = ITEM_SWORD_KNIFE;
            int x = 166 + col * 25, y = 99 + row * 24;
            int tint = CHECK_AGE_REQ_EQUIP(row, col + 1) ? 255 : 100;
            gDPSetPrimColor(OVERLAY_DISP++, 0, 0, tint, tint, tint, 255);
            gDPLoadTextureBlock(OVERLAY_DISP++, gItemIcons[item], G_IM_FMT_RGBA, G_IM_SIZ_32b, 32, 32, 0, G_TX_CLAMP, G_TX_CLAMP, 0, 0, 0, 0);
            gSPWideTextureRectangle(OVERLAY_DISP++, x*4, y*4, (x+21)*4, (y+21)*4, G_TX_RENDERTILE, 0, 0, (32<<10)/21, (32<<10)/21);
        }
    } else if (capturedPage == 1) {
        Gfx_SetupDL_39Overlay(play->state.gfxCtx);
        gDPSetCombineMode(OVERLAY_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        for (int slot = 0; slot < 24; ++slot) {
            const int item = gSaveContext.inventory.items[slot];
            if (item == ITEM_NONE || item == ITEM_CUSTOM)
                continue;
            const int x = 84 + (slot % 6) * 26, y = 99 + (slot / 6) * 25;
            gDPSetPrimColor(OVERLAY_DISP++, 0, 0, 255, 255, 255, (eligible & (1u << slot)) ? 255 : 80);
            const char* icon = static_cast<const char*>(gItemIcons[item]);
            GameInteractor_ExecuteOnKaleidoResolveItemIcon(play, item, &icon);
            gDPLoadTextureBlock(OVERLAY_DISP++, icon, G_IM_FMT_RGBA, G_IM_SIZ_32b, 32, 32, 0, G_TX_CLAMP,
                                G_TX_CLAMP, 0, 0, 0, 0);
            gSPWideTextureRectangle(OVERLAY_DISP++, x * 4, y * 4, (x + 22) * 4, (y + 22) * 4, G_TX_RENDERTILE, 0, 0,
                                    (32 << 10) / 22, (32 << 10) / 22);
        }
    }
    CLOSE_DISPS(play->state.gfxCtx);
    readPending = true;
    DualScreen_Top(play);
    capturing = false;
}
extern "C" void DualScreen_PublishFrame() {
    if (!readPending)
        return;
    readPending = false;
    static auto lastRead = std::chrono::steady_clock::time_point{};
    const auto now = std::chrono::steady_clock::now();
    if (now - lastRead < std::chrono::milliseconds(33))
        return;
    lastRead = now;
    // Read once after interpolation finishes, rather than stalling the GPU on every interpolated frame.
    auto window = std::dynamic_pointer_cast<Fast::Fast3dWindow>(Ship::Context::GetRawInstance()->GetWindow());
    auto interpreter = window ? window->GetInterpreterWeak().lock() : nullptr;
    if (!interpreter)
        return;
    interpreter->GetCurrentRenderingAPI()->ReadFramebufferToCPU(framebuffer, Width, Height, rawPixels.data());
    // Composite the map and its compass markers from the same top-down readback.
    // Sampling the Android render target as an ordinary game texture gave a black quad.
    const auto [mx, my, mw, mh] = mapBounds;
    if (capturedPage == 2 && dollFramebuffer >= 0) {
        interpreter->GetCurrentRenderingAPI()->ReadFramebufferToCPU(dollFramebuffer, DollWidth, DollHeight, dollPixels.data());
        for (int y = 0; y < 384; ++y)
            for (int x = 0; x < 220; ++x) {
                uint16_t pixel = dollPixels[(y*DollHeight/384)*DollWidth + x*DollWidth/220];
                if (pixel >> 1) rawPixels[(100*4+y)*Width + 104*4+x] = pixel;
            }
    }
    if (!capturedPage && previewFloor < 0 && mw > 0 && mh > 0) {
        Fast::ReadAlphaCapture(MapWidth, MapHeight, mapPixels.data());
        // Dungeon artwork starts its item column at x=213. Keep a gutter to its left.
        const int mapLeft = dungeonItemIndex >= 0 ? 126 : 78, mapRight = dungeonItemIndex >= 0 ? 209 : 242;
        const float scale = std::min(static_cast<float>(mapRight - mapLeft) / mw, 94.f / mh) * 4;
        const int w = mw * scale, h = mh * scale;
        const int left = ((mapLeft + mapRight) * 4 - w) / 2, top = 151 * 4 - h / 2;
        for (int y = 0; y < h; ++y) {
            const int sy = my * MapScale + y * (mh * MapScale) / h;
            if (sy < 0 || sy >= MapHeight) continue;
            for (int x = 0; x < w; ++x) {
                const int sx = mx * MapScale + x * (mw * MapScale) / w;
                if (sx < 0 || sx >= MapWidth) continue;
                const auto* rgba = &mapPixels[(sy * MapWidth + sx) * 4];
                if (!rgba[3]) continue;
                auto& dst = rawPixels[(top + y) * Width + left + x];
                // RGB is already premultiplied by the GPU; add the visible portion of the page.
                auto channel = [&](int index, int shift) {
                    return std::min(31, (rgba[index] * 31 + ((dst >> shift) & 31) * (255 - rgba[3]) + 127) / 255);
                };
                dst = (channel(0, 11) << 11) | (channel(1, 6) << 6) | (channel(2, 1) << 1) | 1;
            }
        }
    }
    std::lock_guard lock(snapshotMutex);
    for (int y = 0; y < Height; ++y)
        for (int x = 0; x < Width; ++x) {
            // The engine's offscreen OpenGL framebuffers invert Y while drawing, so CPU rows are already top-down.
            const uint16_t v = rawPixels[y * Width + x];
            const int r = (v >> 11) & 31, g = (v >> 6) & 31, b = (v >> 1) & 31;
            pixels[y * Width + x] = 0xff000000u | ((r * 255 / 31) << 16) | ((g * 255 / 31) << 8) | (b * 255 / 31);
        }
    status[39] = VREG(30);
    status[40] = previewFloor;
    for (int slot = 0; slot < 8; ++slot)
        status[41 + slot] = DualScreen_ShowMap() ? FloorLabel(dungeonItemIndex, slot) : 0;
    status[31] = capturedPage;
    ++status[7];
    readPending = false;
}
extern "C" JNIEXPORT jintArray JNICALL Java_com_dishii_soh_MainActivity_dualScreenState(JNIEnv* env, jobject) {
    std::lock_guard lock(snapshotMutex);
    auto array = env->NewIntArray(status.size());
    if (array)
        env->SetIntArrayRegion(array, 0, status.size(), status.data());
    return array;
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_dishii_soh_MainActivity_dualScreenPixels(JNIEnv* env, jobject,
                                                                                        jintArray array) {
    if (!array || env->GetArrayLength(array) != Width * Height)
        return false;
    std::lock_guard lock(snapshotMutex);
    if (!status[7])
        return false;
    env->SetIntArrayRegion(array, 0, pixels.size(), pixels.data());
    return !env->ExceptionCheck();
}
extern "C" JNIEXPORT jobjectArray JNICALL Java_com_dishii_soh_MainActivity_dualScreenLabels(JNIEnv* env, jobject) {
    const auto stringClass = env->FindClass("java/lang/String");
    if (!stringClass)
        return nullptr;
    auto array = env->NewObjectArray(8, stringClass, nullptr);
    if (!array)
        return nullptr;
    std::lock_guard lock(snapshotMutex);
    for (int i = 0; i < 7; ++i) {
        auto label = env->NewStringUTF(labels[i].c_str());
        if (!label)
            return nullptr;
        env->SetObjectArrayElement(array, i, label);
        env->DeleteLocalRef(label);
    }
    auto name = env->NewStringUTF(sceneName.c_str());
    if (name) env->SetObjectArrayElement(array, 7, name);
    return array;
}
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_dualScreenSurface(JNIEnv*, jobject, jboolean ready) {
    surface = ready;
    if (!ready) {
        focusRequest = focused = false;
        menuFocusWaitFrames = 0;
        releaseInput = true;
    }
}
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_dualScreenFocus(JNIEnv*, jobject, jboolean value, jboolean controller) {
    if (controllerFocus.exchange(value && controller) && !controller)
        releaseInput = true;
    focusRequest = value;
    if (!value) {
        focused = false;
        menuFocusWaitFrames = 0;
    }
}
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_dualScreenFloor(JNIEnv*, jobject, jint slot) { floorRequest = slot; }
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_dualScreenPage(JNIEnv*, jobject, jint page) { requestedPage = page; }
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_dualScreenRotate(JNIEnv*, jobject, jint delta) { dollYaw.fetch_add(delta); }
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_dualScreenGear(JNIEnv*, jobject, jint cell, jint scene) {
    std::lock_guard lock(commandMutex);
    pendingGear = cell;
    gearScene = scene;
}
extern "C" JNIEXPORT void JNICALL Java_com_dishii_soh_MainActivity_dualScreenAssign(JNIEnv*, jobject, jint slot,
                                                                                    jint button, jint scene) {
    std::lock_guard lock(commandMutex);
    pendingSlot = slot;
    pendingButton = button;
    pendingScene = scene;
}
#else
extern "C" int DualScreen_MirrorHud() { return 0; }
extern "C" int DualScreen_HudTarget() {
    return 0;
}
extern "C" int DualScreen_UsingBottom() {
    return 0;
}
extern "C" int DualScreen_ShowMap() {
    return 1;
}
extern "C" int DualScreen_IsAssigning() {
    return 0;
}
extern "C" void DualScreen_FilterPad(OSContPad*) {
}
extern "C" void DualScreen_BeginHud(struct PlayState*) {
}
extern "C" void DualScreen_Top(struct PlayState*) {
}
extern "C" void DualScreen_Bottom(struct PlayState*) {
}
extern "C" void DualScreen_EndHud(struct PlayState*) {
}
extern "C" void DualScreen_PublishFrame() {
}
#endif

void DrawDualScreenOptions() {
#ifdef __ANDROID__
    bool value = CVarGetInteger(CVAR_SETTING("DualScreen.Enabled"), 0);
    bool changed = ImGui::Checkbox("Enable Dual Screen", &value);
    if (changed)
        CVarSetInteger(CVAR_SETTING("DualScreen.Enabled"), value);
    ImGui::BeginDisabled(!value);
    bool topHud = CVarGetInteger(CVAR_SETTING("DualScreen.ShowTopHud"), 0);
    if (ImGui::Checkbox("Show HUD on top screen", &topHud)) {
        CVarSetInteger(CVAR_SETTING("DualScreen.ShowTopHud"), topHud);
        changed = true;
    }
    bool guide = CVarGetInteger(CVAR_SETTING("DualScreen.Guide"), 1);
    if (ImGui::Checkbox("Show Guide tab", &guide)) {
        CVarSetInteger(CVAR_SETTING("DualScreen.Guide"), guide);
        changed = true;
    }
    bool map = CVarGetInteger(CVAR_SETTING("DualScreen.LiveMap"), 1);
    if (ImGui::Checkbox("Show live map", &map)) {
        CVarSetInteger(CVAR_SETTING("DualScreen.LiveMap"), map);
        changed = true;
    }
    int shortcut = CVarGetInteger(CVAR_SETTING("DualScreen.ControllerShortcut"), 0);
    if (ImGui::Combo("Controller shortcut", &shortcut, "Menu / touch only\0L3\0")) {
        CVarSetInteger(CVAR_SETTING("DualScreen.ControllerShortcut"), shortcut);
        changed = true;
    }
    if (shortcut)
        ImGui::TextWrapped("L3 replaces its gameplay action while dual-screen mode is active. Leave this off to retain "
                           "L3 for Manual Jump.");
    ImGui::BeginDisabled(!surface || !Safe());
    if (ImGui::Button("Navigate Lower Screen")) {
        controllerFocus = true;
        focusRequest = true;
        menuFocusWaitFrames = 10;
        const auto gui = Ship::Context::GetRawInstance()->GetWindow()->GetGui();
        if (gui->GetMenu())
            gui->GetMenu()->Hide();
    }
    ImGui::EndDisabled();
    ImGui::TextWrapped("Touch Items to assign while playing, or choose Navigate Lower Screen "
                       "to pause and assign with the controller. A confirms; B goes back.");
    ImGui::TextWrapped("Supports Ocarina of Time, Master Quest, New Master Quest and The Missing Link.");
    ImGui::EndDisabled();
    ImGui::TextWrapped(surface ? "Lower display connected."
                               : "Waiting for a second display. The regular HUD stays available.");
    if (changed)
        Ship::Context::GetRawInstance()->GetWindow()->GetGui()->SaveConsoleVariablesNextFrame();
#endif
}
