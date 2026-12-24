#include "rm_compat933.h"
#include "z_kaleido_scope.h"
#include "soh/Enhancements/controls/TouchHud.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "textures/icon_item_24_static/icon_item_24_static.h"
#include "textures/icon_item_nes_static/icon_item_nes_static.h"
#include "textures/icon_item_ger_static/icon_item_ger_static.h"
#include "textures/icon_item_fra_static/icon_item_fra_static.h"
#include "textures/icon_item_jpn_static/icon_item_jpn_static.h"
#include "textures/icon_item_field_static/icon_item_field_static.h"
#include "textures/icon_item_dungeon_static/icon_item_dungeon_static.h"
#include "textures/icon_item_nes_static/icon_item_nes_static.h"

#include <libultraship/bridge/gfxbridge.h>

static bool KaleidoScope_MapTextureUsable(const void* texture) {
    uintptr_t address = (uintptr_t)texture;

    // Same convention as z_kaleido_scope_PAL.c: odd addresses are segmented addresses to the renderer,
    // so only even, plausible pointers may be handed to a texture load.
    return (address >= 0x10000) && ((address & 1) == 0) && (((const u8*)texture)[0] != '\0');
}

static s32 KaleidoScope_MapSafeLanguage(void) {
    return (gSaveContext.language < LANGUAGE_MAX) ? gSaveContext.language : LANGUAGE_ENG;
}

// gMapData is NULL between Map_Destroy and Map_Init, and unk_25A / mapIndex
// index its floor tables (and dungeonItems[20]) by dungeon. Every dereference
// below must pass this first, especially on the cold first Map open.
static bool KaleidoScope_MapDataUsable(InterfaceContext* interfaceCtx) {
    return gMapData != NULL && gSaveContext.mapIndex < 20 && interfaceCtx->unk_25A >= 0 &&
           interfaceCtx->unk_25A < 20;
}

void KaleidoScope_DrawDungeonMap(PlayState* play, GraphicsContext* gfxCtx) {
    static void* dungeonItemTexs[] = {
        gQuestIconDungeonBossKeyTex,
        gQuestIconDungeonCompassTex,
        gQuestIconDungeonMapTex,
    };
    static void* dungeonTitleTexs[] = {
        gPauseDekuTitleENGTex, gPauseDodongoTitleENGTex,   gPauseJabuTitleENGTex,   gPauseForestTitleENGTex,
        gPauseFireTitleENGTex, gPauseWaterTitleENGTex,     gPauseSpiritTitleENGTex, gPauseShadowTitleENGTex,
        gPauseBotWTitleENGTex, gPauseIceCavernTitleENGTex,

        gPauseDekuTitleGERTex, gPauseDodongoTitleGERTex,   gPauseJabuTitleGERTex,   gPauseForestTitleGERTex,
        gPauseFireTitleGERTex, gPauseWaterTitleGERTex,     gPauseSpiritTitleGERTex, gPauseShadowTitleGERTex,
        gPauseBotWTitleGERTex, gPauseIceCavernTitleGERTex,

        gPauseDekuTitleFRATex, gPauseDodongoTitleFRATex,   gPauseJabuTitleFRATex,   gPauseForestTitleFRATex,
        gPauseFireTitleFRATex, gPauseWaterTitleFRATex,     gPauseSpiritTitleFRATex, gPauseShadowTitleFRATex,
        gPauseBotWTitleFRATex, gPauseIceCavernTitleFRATex,

        gPauseDekuTitleJPNTex, gPauseDodongoTitleJPNTex,   gPauseJabuTitleJPNTex,   gPauseForestTitleJPNTex,
        gPauseFireTitleJPNTex, gPauseWaterTitleJPNTex,     gPauseSpiritTitleJPNTex, gPauseShadowTitleJPNTex,
        gPauseBotWTitleJPNTex, gPauseIceCavernTitleJPNTex,
    };
    static void* floorIconTexs[] = {
        gDungeonMapBlankFloorButtonTex, gDungeonMap8FButtonTex, gDungeonMap7FButtonTex, gDungeonMap6FButtonTex,
        gDungeonMap5FButtonTex,         gDungeonMap4FButtonTex, gDungeonMap3FButtonTex, gDungeonMap2FButtonTex,
        gDungeonMap1FButtonTex,         gDungeonMapB1ButtonTex, gDungeonMapB2ButtonTex, gDungeonMapB3ButtonTex,
        gDungeonMapB4ButtonTex,         gDungeonMapB5ButtonTex, gDungeonMapB6ButtonTex, gDungeonMapB7ButtonTex,
        gDungeonMapB8ButtonTex,
    };
    static u16 mapBgPulseColors[][3] = {
        { 0 / 8, 80 / 8, 255 / 8 },
        { 0 / 8, 200 / 8, 140 / 8 },
    };
    static s16 mapBgPulseR = 0 / 8;
    static s16 mapBgPulseG = 200 / 8;
    static s16 mapBgPulseB = 140 / 8;
    static u16 mapBgPulseTimer = 20;
    static u16 mapBgPulseStage = 0;
    InterfaceContext* interfaceCtx = &play->interfaceCtx;
    PauseContext* pauseCtx = &play->pauseCtx;
    Input* input = &play->state.input[0];
    s16 i;
    s16 j;
    s16 oldCursorPoint;
    s16 stepR;
    s16 stepG;
    s16 stepB;
    u16 rgba16;

    // Cold first Map open after loading: the frame-arena vertices may not
    // exist yet (TabbedRemake skips InitVertices, Tabbed opening draws the final
    // page during the fade) and mapIndex indexes dungeonItems[20]. Drawing
    // nothing for one frame beats dereferencing a stale/NULL vertex array
    // or reading past the dungeon tables.
    if (!KaleidoScope_PauseVtxUsable(pauseCtx->mapPageVtx) || gSaveContext.mapIndex >= 20) {
        return;
    }
    if (pauseCtx->cursorPoint[PAUSE_MAP] < 0 || pauseCtx->cursorPoint[PAUSE_MAP] > 10) {
        pauseCtx->cursorPoint[PAUSE_MAP] = pauseCtx->dungeonMapSlot;
    }
    if (pauseCtx->dungeonMapSlot < 3 || pauseCtx->dungeonMapSlot > 10) {
        pauseCtx->dungeonMapSlot = 3;
        if (pauseCtx->cursorPoint[PAUSE_MAP] < 0 || pauseCtx->cursorPoint[PAUSE_MAP] > 10) {
            pauseCtx->cursorPoint[PAUSE_MAP] = pauseCtx->dungeonMapSlot;
        }
    }

    OPEN_DISPS(gfxCtx);

    if ((pauseCtx->state == 6) && (pauseCtx->unk_1E4 == 0) && (pauseCtx->pageIndex == PAUSE_MAP)) {
        bool dpad = CVarGetInteger(CVAR_SETTING("DPadOnPause"), 0);
        pauseCtx->cursorColorSet = 0;
        oldCursorPoint = pauseCtx->cursorPoint[PAUSE_MAP];

        if (pauseCtx->cursorSpecialPos == 0) {
            if ((pauseCtx->stickRelX > 30) || (dpad && CHECK_BTN_ALL(input->press.button, BTN_DRIGHT))) {
                if (pauseCtx->cursorX[PAUSE_MAP] != 0) {
                    KaleidoScope_MoveCursorToSpecialPos(play, PAUSE_CURSOR_PAGE_RIGHT);
                } else {
                    pauseCtx->cursorX[PAUSE_MAP] = 1;
                    pauseCtx->cursorPoint[PAUSE_MAP] = 0;
                    if (!CHECK_DUNGEON_ITEM(DUNGEON_KEY_BOSS, gSaveContext.mapIndex)) {
                        pauseCtx->cursorPoint[PAUSE_MAP]++;
                        if (!CHECK_DUNGEON_ITEM(DUNGEON_COMPASS, gSaveContext.mapIndex)) {
                            pauseCtx->cursorPoint[PAUSE_MAP]++;
                            if (!CHECK_DUNGEON_ITEM(DUNGEON_MAP, gSaveContext.mapIndex)) {
                                KaleidoScope_MoveCursorToSpecialPos(play, PAUSE_CURSOR_PAGE_RIGHT);
                            }
                        }
                    }
                }
            } else if ((pauseCtx->stickRelX < -30) || (dpad && CHECK_BTN_ALL(input->press.button, BTN_DLEFT))) {
                if (pauseCtx->cursorX[PAUSE_MAP] == 0) {
                    KaleidoScope_MoveCursorToSpecialPos(play, PAUSE_CURSOR_PAGE_LEFT);
                } else {
                    pauseCtx->cursorX[PAUSE_MAP] = 0;
                    pauseCtx->cursorPoint[PAUSE_MAP] = pauseCtx->dungeonMapSlot;
                    osSyncPrintf("kscope->cursor_point=%d\n", pauseCtx->cursorPoint[PAUSE_MAP]);
                    if (KaleidoScope_MapDataUsable(interfaceCtx) && pauseCtx->cursorPoint[PAUSE_MAP] >= 3 &&
                        pauseCtx->cursorPoint[PAUSE_MAP] <= 10) {
                        R_MAP_TEX_INDEX =
                            R_MAP_TEX_INDEX_BASE +
                            gMapData->floorTexIndexOffset[gSaveContext.mapIndex][pauseCtx->cursorPoint[PAUSE_MAP] - 3];
                        KaleidoScope_UpdateDungeonMap(play);
                    }
                }
            }

            if (pauseCtx->cursorPoint[PAUSE_MAP] < 3) {
                if ((pauseCtx->stickRelY > 30) || (dpad && CHECK_BTN_ALL(input->press.button, BTN_DUP))) {
                    if (pauseCtx->cursorPoint[PAUSE_MAP] != 0) {
                        for (i = pauseCtx->cursorPoint[PAUSE_MAP] - 1; i >= 0; i--) {
                            if (CHECK_DUNGEON_ITEM(i, gSaveContext.mapIndex)) {
                                pauseCtx->cursorPoint[PAUSE_MAP] = i;
                                break;
                            }
                        }
                    }
                } else {
                    if ((pauseCtx->stickRelY < -30) || (dpad && CHECK_BTN_ALL(input->press.button, BTN_DDOWN))) {
                        if (pauseCtx->cursorPoint[PAUSE_MAP] != 2) {
                            for (i = pauseCtx->cursorPoint[PAUSE_MAP] + 1; i < 3; i++) {
                                if (CHECK_DUNGEON_ITEM(i, gSaveContext.mapIndex)) {
                                    pauseCtx->cursorPoint[PAUSE_MAP] = i;
                                    break;
                                }
                            }
                        }
                    }
                }
            } else {
                if ((pauseCtx->stickRelY > 30) || (dpad && CHECK_BTN_ALL(input->press.button, BTN_DUP))) {
                    if (pauseCtx->cursorPoint[PAUSE_MAP] >= 4) {
                        for (i = pauseCtx->cursorPoint[PAUSE_MAP] - 3 - 1; i >= 0; i--) {
                            if ((gSaveContext.sceneFlags[gSaveContext.mapIndex].floors & gBitFlags[i]) ||
                                (CHECK_DUNGEON_ITEM(DUNGEON_MAP, gSaveContext.mapIndex) &&
                                 KaleidoScope_MapDataUsable(interfaceCtx) &&
                                 (gMapData->floorID[interfaceCtx->unk_25A][i] != 0))) {
                                pauseCtx->cursorPoint[PAUSE_MAP] = i + 3;
                                break;
                            }
                        }
                    }
                } else if ((pauseCtx->stickRelY < -30) || (dpad && CHECK_BTN_ALL(input->press.button, BTN_DDOWN))) {
                    if (pauseCtx->cursorPoint[PAUSE_MAP] != 10) {
                        for (i = pauseCtx->cursorPoint[PAUSE_MAP] - 3 + 1; i < 8; i++) { // floorID rows are [8]; i=8..10 read the next row
                            if ((gSaveContext.sceneFlags[gSaveContext.mapIndex].floors & gBitFlags[i]) ||
                                (CHECK_DUNGEON_ITEM(DUNGEON_MAP, gSaveContext.mapIndex) &&
                                 KaleidoScope_MapDataUsable(interfaceCtx) &&
                                 (gMapData->floorID[interfaceCtx->unk_25A][i] != 0))) {
                                pauseCtx->cursorPoint[PAUSE_MAP] = i + 3;
                                break;
                            }
                        }
                    }
                }

                i = R_MAP_TEX_INDEX;
                if (KaleidoScope_MapDataUsable(interfaceCtx) && pauseCtx->cursorPoint[PAUSE_MAP] >= 3 &&
                    pauseCtx->cursorPoint[PAUSE_MAP] <= 10) {
                    R_MAP_TEX_INDEX =
                        R_MAP_TEX_INDEX_BASE +
                        gMapData->floorTexIndexOffset[gSaveContext.mapIndex][pauseCtx->cursorPoint[PAUSE_MAP] - 3];
                }
                pauseCtx->dungeonMapSlot = pauseCtx->cursorPoint[PAUSE_MAP];
                if (i != R_MAP_TEX_INDEX) {
                    KaleidoScope_UpdateDungeonMap(play);
                }
            }
        } else if (pauseCtx->cursorSpecialPos == PAUSE_CURSOR_PAGE_LEFT) {
            if ((pauseCtx->stickRelX > 30) || (dpad && CHECK_BTN_ALL(input->press.button, BTN_DRIGHT))) {
                pauseCtx->nameDisplayTimer = 0;
                pauseCtx->cursorSpecialPos = 0;
                pauseCtx->cursorSlot[PAUSE_MAP] = pauseCtx->cursorPoint[PAUSE_MAP] = pauseCtx->dungeonMapSlot;
                pauseCtx->cursorX[PAUSE_MAP] = 0;
                j = 72 + (pauseCtx->cursorSlot[PAUSE_MAP] * 4);
                KaleidoScope_SetCursorVtx(pauseCtx, j, pauseCtx->mapPageVtx);
                Audio_PlaySfxGeneral(NA_SE_SY_CURSOR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                     &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
            }
        } else {
            if ((pauseCtx->stickRelX < -30) || (dpad && CHECK_BTN_ALL(input->press.button, BTN_DLEFT))) {
                pauseCtx->nameDisplayTimer = 0;
                pauseCtx->cursorSpecialPos = 0;
                pauseCtx->cursorX[PAUSE_MAP] = 1;
                pauseCtx->cursorPoint[PAUSE_MAP] = 0;
                if (!CHECK_DUNGEON_ITEM(DUNGEON_KEY_BOSS, gSaveContext.mapIndex)) {
                    pauseCtx->cursorPoint[PAUSE_MAP]++;
                    if (!CHECK_DUNGEON_ITEM(DUNGEON_COMPASS, gSaveContext.mapIndex)) {
                        pauseCtx->cursorPoint[PAUSE_MAP]++;
                        if (!CHECK_DUNGEON_ITEM(DUNGEON_MAP, gSaveContext.mapIndex)) {
                            pauseCtx->cursorX[PAUSE_MAP] = 0;
                            pauseCtx->cursorSlot[PAUSE_MAP] = pauseCtx->cursorPoint[PAUSE_MAP] =
                                pauseCtx->dungeonMapSlot;
                            if (KaleidoScope_MapDataUsable(interfaceCtx) &&
                                pauseCtx->cursorPoint[PAUSE_MAP] >= 3 && pauseCtx->cursorPoint[PAUSE_MAP] <= 10) {
                                R_MAP_TEX_INDEX =
                                    R_MAP_TEX_INDEX_BASE +
                                    gMapData->floorTexIndexOffset[gSaveContext.mapIndex]
                                                                 [pauseCtx->cursorPoint[PAUSE_MAP] - 3];
                                KaleidoScope_UpdateDungeonMap(play);
                            }
                        }
                    }
                } else {
                    pauseCtx->cursorSlot[PAUSE_MAP] = pauseCtx->cursorPoint[PAUSE_MAP];
                }

                osSyncPrintf("kscope->cursor_point====%d\n", pauseCtx->cursorPoint[PAUSE_MAP]);
                j = 72 + (pauseCtx->cursorSlot[PAUSE_MAP] * 4);
                KaleidoScope_SetCursorVtx(pauseCtx, j, pauseCtx->mapPageVtx);
                Audio_PlaySfxGeneral(NA_SE_SY_CURSOR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                     &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
            }
        }

        if (oldCursorPoint != pauseCtx->cursorPoint[PAUSE_MAP]) {
            Audio_PlaySfxGeneral(NA_SE_SY_CURSOR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                 &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
        }
    }

    if (pauseCtx->cursorSpecialPos == 0) {
        if (pauseCtx->cursorPoint[PAUSE_MAP] < 3) {
            pauseCtx->cursorItem[PAUSE_MAP] = ITEM_KEY_BOSS + pauseCtx->cursorPoint[PAUSE_MAP];
        } else {
            pauseCtx->cursorItem[PAUSE_MAP] = PAUSE_ITEM_NONE;
        }

        pauseCtx->cursorSlot[PAUSE_MAP] = pauseCtx->cursorPoint[PAUSE_MAP];

        j = 72 + (pauseCtx->cursorSlot[PAUSE_MAP] * 4);
        KaleidoScope_SetCursorVtx(pauseCtx, j, pauseCtx->mapPageVtx);

        if (pauseCtx->cursorX[PAUSE_MAP] == 0) {
            pauseCtx->mapPageVtx[j + 0].v.ob[0] = pauseCtx->mapPageVtx[j + 2].v.ob[0] =
                pauseCtx->mapPageVtx[j + 0].v.ob[0] - 2;
            pauseCtx->mapPageVtx[j + 1].v.ob[0] = pauseCtx->mapPageVtx[j + 3].v.ob[0] =
                pauseCtx->mapPageVtx[j + 1].v.ob[0] + 4;
            pauseCtx->mapPageVtx[j + 0].v.ob[1] = pauseCtx->mapPageVtx[j + 1].v.ob[1] =
                pauseCtx->mapPageVtx[j + 0].v.ob[1] + 2;
            pauseCtx->mapPageVtx[j + 2].v.ob[1] = pauseCtx->mapPageVtx[j + 3].v.ob[1] =
                pauseCtx->mapPageVtx[j + 2].v.ob[1] - 4;
        }
    }

    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, pauseCtx->alpha);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA, G_CC_MODULATEIA);

    gSPVertex(POLY_OPA_DISP++, &pauseCtx->mapPageVtx[68], 16, 0);

    if (gSaveContext.mapIndex < 10) {
        gDPLoadTextureBlock(POLY_OPA_DISP++,
                            dungeonTitleTexs[gSaveContext.mapIndex + (10 * KaleidoScope_MapSafeLanguage())],
                            G_IM_FMT_IA, G_IM_SIZ_8b, 96, 16, 0, G_TX_WRAP | G_TX_NOMIRROR,
                            G_TX_WRAP | G_TX_NOMIRROR, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);

        gSP1Quadrangle(POLY_OPA_DISP++, 0, 2, 3, 1, 0);
    }

    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);

    for (i = 0, j = 4; i < 3; i++, j += 4) {
        if (CHECK_DUNGEON_ITEM(i, gSaveContext.mapIndex)) {
            gDPLoadTextureBlock(POLY_OPA_DISP++, dungeonItemTexs[i], G_IM_FMT_RGBA, G_IM_SIZ_32b, 24, 24, 0,
                                G_TX_WRAP | G_TX_NOMIRROR, G_TX_WRAP | G_TX_NOMIRROR, G_TX_NOMASK, G_TX_NOMASK,
                                G_TX_NOLOD, G_TX_NOLOD);

            gSP1Quadrangle(POLY_OPA_DISP++, j, j + 2, j + 3, j + 1, 0);
        }
    }

    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 200, pauseCtx->alpha);

    gSPVertex(POLY_OPA_DISP++, &pauseCtx->mapPageVtx[84], 32, 0);

    for (i = j = 0; i < 8; i++, j += 4) {
        if ((gSaveContext.sceneFlags[gSaveContext.mapIndex].floors & gBitFlags[i]) ||
            CHECK_DUNGEON_ITEM(DUNGEON_MAP, gSaveContext.mapIndex)) {
            if ((i != (pauseCtx->dungeonMapSlot - 3)) && KaleidoScope_MapDataUsable(interfaceCtx) &&
                (gMapData->floorID[interfaceCtx->unk_25A][i] < ARRAY_COUNT(floorIconTexs))) {
                gDPLoadTextureBlock(POLY_OPA_DISP++, floorIconTexs[gMapData->floorID[interfaceCtx->unk_25A][i]],
                                    G_IM_FMT_IA, G_IM_SIZ_8b, 24, 16, 0, G_TX_WRAP | G_TX_NOMIRROR,
                                    G_TX_WRAP | G_TX_NOMIRROR, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);

                gSP1Quadrangle(POLY_OPA_DISP++, j, j + 2, j + 3, j + 1, 0);
            }
        }
    }

    j = (pauseCtx->dungeonMapSlot - 3) * 4;

    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 150, 150, 255, pauseCtx->alpha);

    if (KaleidoScope_MapDataUsable(interfaceCtx) && (pauseCtx->dungeonMapSlot >= 3) &&
        (pauseCtx->dungeonMapSlot <= 10) &&
        (gMapData->floorID[interfaceCtx->unk_25A][pauseCtx->dungeonMapSlot - 3] < ARRAY_COUNT(floorIconTexs))) {
        gDPLoadTextureBlock(POLY_OPA_DISP++,
                            floorIconTexs[gMapData->floorID[interfaceCtx->unk_25A][pauseCtx->dungeonMapSlot - 3]],
                            G_IM_FMT_IA, G_IM_SIZ_8b, 24, 16, 0, G_TX_WRAP | G_TX_NOMIRROR,
                            G_TX_WRAP | G_TX_NOMIRROR, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);

        gSP1Quadrangle(POLY_OPA_DISP++, j, j + 2, j + 3, j + 1, 0);
    }

    pauseCtx->mapPageVtx[124].v.ob[0] = pauseCtx->mapPageVtx[126].v.ob[0] = pauseCtx->mapPageVtx[124].v.ob[0] + 2;
    pauseCtx->mapPageVtx[125].v.ob[0] = pauseCtx->mapPageVtx[127].v.ob[0] = pauseCtx->mapPageVtx[124].v.ob[0] + 19;
    pauseCtx->mapPageVtx[124].v.ob[1] = pauseCtx->mapPageVtx[125].v.ob[1] = pauseCtx->mapPageVtx[124].v.ob[1] - 2;
    pauseCtx->mapPageVtx[126].v.ob[1] = pauseCtx->mapPageVtx[127].v.ob[1] = pauseCtx->mapPageVtx[124].v.ob[1] - 19;

    gSPVertex(POLY_OPA_DISP++, &pauseCtx->mapPageVtx[116], 12, 0);

    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, pauseCtx->alpha);

    pauseCtx->mapPageVtx[116].v.ob[1] = pauseCtx->mapPageVtx[117].v.ob[1] = pauseCtx->offsetY - (VREG(30) * 14) + 49;
    pauseCtx->mapPageVtx[118].v.ob[1] = pauseCtx->mapPageVtx[119].v.ob[1] = pauseCtx->mapPageVtx[116].v.ob[1] - 16;

    gDPLoadTextureBlock(POLY_OPA_DISP++, gDungeonMapLinkHeadTex, G_IM_FMT_RGBA, G_IM_SIZ_16b, 16, 16, 0,
                        G_TX_WRAP | G_TX_NOMIRROR, G_TX_WRAP | G_TX_NOMIRROR, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                        G_TX_NOLOD);

    gSP1Quadrangle(POLY_OPA_DISP++, 0, 2, 3, 1, 0);

    if (CHECK_DUNGEON_ITEM(DUNGEON_COMPASS, gSaveContext.mapIndex) && KaleidoScope_MapDataUsable(interfaceCtx) &&
        (gMapData->skullFloorIconY[gSaveContext.mapIndex] != -99)) {
        pauseCtx->mapPageVtx[120].v.ob[1] = pauseCtx->mapPageVtx[121].v.ob[1] =
            gMapData->skullFloorIconY[gSaveContext.mapIndex] + pauseCtx->offsetY;
        pauseCtx->mapPageVtx[122].v.ob[1] = pauseCtx->mapPageVtx[123].v.ob[1] = pauseCtx->mapPageVtx[120].v.ob[1] - 16;

        gDPLoadTextureBlock(POLY_OPA_DISP++, gDungeonMapSkullTex, G_IM_FMT_RGBA, G_IM_SIZ_16b, 16, 16, 0,
                            G_TX_WRAP | G_TX_NOMIRROR, G_TX_WRAP | G_TX_NOMIRROR, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                            G_TX_NOLOD);

        gSP1Quadrangle(POLY_OPA_DISP++, 4, 6, 7, 5, 0);
    }

    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, pauseCtx->alpha);

    if (GET_GS_FLAGS(gSaveContext.mapIndex) == gAreaGsFlags[gSaveContext.mapIndex]) {
        KaleidoScope_DrawQuadTextureRGBA32(gfxCtx, gQuestIconGoldSkulltulaTex, 24, 24, 8);
    }

    // Unique index for both pulse phases
    uint8_t palettePulseIdx = (mapBgPulseStage ? 40 : 20) - mapBgPulseTimer;

    if ((play->sceneNum >= SCENE_DEKU_TREE) && (play->sceneNum <= SCENE_TREASURE_BOX_SHOP)) {
        stepR = (mapBgPulseR - mapBgPulseColors[mapBgPulseStage][0]) / mapBgPulseTimer;
        stepG = (mapBgPulseG - mapBgPulseColors[mapBgPulseStage][1]) / mapBgPulseTimer;
        stepB = (mapBgPulseB - mapBgPulseColors[mapBgPulseStage][2]) / mapBgPulseTimer;
        mapBgPulseR -= stepR;
        mapBgPulseG -= stepG;
        mapBgPulseB -= stepB;

        rgba16 = ((mapBgPulseR & 0x1F) << 11) | ((mapBgPulseG & 0x1F) << 6) | ((mapBgPulseB & 0x1F) << 1) | 1;
        interfaceCtx->mapPalette[28] = (rgba16 & 0xFF00) >> 8;
        interfaceCtx->mapPalette[29] = rgba16 & 0xFF;

        interfaceCtx->mapPalettesPulse[palettePulseIdx][28] = (rgba16 & 0xFF00) >> 8;
        interfaceCtx->mapPalettesPulse[palettePulseIdx][29] = rgba16 & 0xFF;

        mapBgPulseTimer--;
        if (mapBgPulseTimer == 0) {
            mapBgPulseStage ^= 1;
            mapBgPulseTimer = 20;
        }
    }

    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetTextureFilter(POLY_OPA_DISP++, G_TF_POINT);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, pauseCtx->alpha);

    // Use a unique palette address per frame so the renderer/shader can cache all variations
    gDPLoadTLUT_pal16(POLY_OPA_DISP++, 0, interfaceCtx->mapPalettesPulse[palettePulseIdx]);
    gDPSetTextureLUT(POLY_OPA_DISP++, G_TT_RGBA16);

    u8 mirroredWorld = CVarGetInteger(CVAR_ENHANCEMENT("MirroredWorld"), 0);
    u8 mirrorMode = mirroredWorld ? G_TX_MIRROR : G_TX_NOMIRROR;
    // Offset the U value of each vertex to be in the mirror boundary for the map textures
    if (mirroredWorld) {
        for (size_t i = 0; i < 8; i++) {
            pauseCtx->mapPageVtx[60 + i].v.tc[0] += MAP_48x85_TEX_WIDTH << 5;
        }
    }

    gSPVertex(POLY_OPA_DISP++, &pauseCtx->mapPageVtx[60], 8, 0);

    if (KaleidoScope_MapTextureUsable(interfaceCtx->mapSegmentName[0])) {
        gDPLoadTextureBlock_4b(POLY_OPA_DISP++, interfaceCtx->mapSegmentName[0], G_IM_FMT_CI, MAP_48x85_TEX_WIDTH,
                               MAP_48x85_TEX_HEIGHT, 0, G_TX_WRAP | mirrorMode, G_TX_WRAP | G_TX_NOMIRROR,
                               G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);

        // Swap vertices to render left half on the right and vice-versa
        if (mirroredWorld) {
            gSP1Quadrangle(POLY_OPA_DISP++, 4, 6, 7, 5, 0);
        } else {
            gSP1Quadrangle(POLY_OPA_DISP++, 0, 2, 3, 1, 0);
        }
    }

    if (KaleidoScope_MapTextureUsable(interfaceCtx->mapSegmentName[1])) {
        gDPLoadTextureBlock_4b(POLY_OPA_DISP++, interfaceCtx->mapSegmentName[1], G_IM_FMT_CI, MAP_48x85_TEX_WIDTH,
                               MAP_48x85_TEX_HEIGHT, 0, G_TX_WRAP | mirrorMode, G_TX_WRAP | G_TX_NOMIRROR,
                               G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);

        if (mirroredWorld) {
            gSP1Quadrangle(POLY_OPA_DISP++, 0, 2, 3, 1, 0);
        } else {
            gSP1Quadrangle(POLY_OPA_DISP++, 4, 6, 7, 5, 0);
        }
    }

    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetTextureFilter(POLY_OPA_DISP++, G_TF_BILERP);

    CLOSE_DISPS(gfxCtx);

    // MapView pins (Link's floor + destination marker) over the map image.
    KaleidoScope_MapViewDrawDungeonPins(play, gfxCtx);
}

void KaleidoScope_DrawWorldMap(PlayState* play, GraphicsContext* gfxCtx) {
    static void* cloudTexs[] = {
        gWorldMapCloud16Tex, gWorldMapCloud15Tex, gWorldMapCloud14Tex, gWorldMapCloud13Tex,
        gWorldMapCloud12Tex, gWorldMapCloud11Tex, gWorldMapCloud10Tex, gWorldMapCloud9Tex,
        gWorldMapCloud8Tex,  gWorldMapCloud7Tex,  gWorldMapCloud6Tex,  gWorldMapCloud5Tex,
        gWorldMapCloud4Tex,  gWorldMapCloud3Tex,  gWorldMapCloud2Tex,  gWorldMapCloud1Tex,
    };
    static u16 cloudFlagNums[] = {
        0x05, 0x00, 0x13, 0x0E, 0x0F, 0x01, 0x02, 0x10, 0x12, 0x03, 0x07, 0x08, 0x09, 0x0C, 0x0B, 0x06,
    };
    static s16 pointPulsePrimColor[] = { 0, 0, 255 };
    static s16 pointPrimColors[][3] = {
        { 0, 0, 255 },
        { 255, 255, 0 },
    };
    static s16 pointPulseEnvColor[] = { 255, 255, 0 };
    static s16 pointEnvColors[][3] = {
        { 255, 255, 0 },
        { 0, 0, 255 },
    };
    static s16 pointPulseStage = 1;
    static s16 pointPulseTimer = 20;
    static s16 D_8082A5B8[] = { 64, 64, 64, 28 };
    static s16 areaBoxPosX[] = {
        -41, 19, 44, 40, 49, 51, -49, 83, 80, -67, 50, -109, -76, -86, -10, -6, 19, 24, 11, -17, 37, -6,
    };
    static s16 areaBoxWidths[] = {
        96, 32, 32, 48, 48, 32, 48, 32, 32, 32, 16, 32, 32, 16, 32, 32, 32, 32, 32, 32, 16, 32,
    };
    static s16 areaBoxPosY[] = {
        30, 36, 35, 26, 7, 11, -31, 30, 38, 23, 2, 42, 40, 32, 38, 50, 57, 58, 56, 12, 36, 50,
    };
    static s16 areaBoxHeights[] = {
        59, 19, 13, 19, 38, 17, 38, 17, 13, 26, 16, 26, 26, 16, 19, 17, 26, 13, 17, 17, 16, 17,
    };
    static void* areaBoxTexs[] = {
        gWorldMapAreaBox7Tex, gWorldMapAreaBox1Tex, gWorldMapAreaBox4Tex, gWorldMapAreaBox6Tex, gWorldMapAreaBox2Tex,
        gWorldMapAreaBox3Tex, gWorldMapAreaBox2Tex, gWorldMapAreaBox3Tex, gWorldMapAreaBox4Tex, gWorldMapAreaBox5Tex,
        gWorldMapAreaBox8Tex, gWorldMapAreaBox5Tex, gWorldMapAreaBox5Tex, gWorldMapAreaBox8Tex, gWorldMapAreaBox1Tex,
        gWorldMapAreaBox3Tex, gWorldMapAreaBox5Tex, gWorldMapAreaBox4Tex, gWorldMapAreaBox3Tex, gWorldMapAreaBox3Tex,
        gWorldMapAreaBox8Tex, gWorldMapAreaBox3Tex,
    };
    static void* currentPosTitleTexs[] = {
        gPauseCurrentPositionENGTex,
        gPauseCurrentPositionGERTex,
        gPauseCurrentPositionFRATex,
        gPauseCurrentPositionJPNTex,
    };
    static u16 D_8082A6D4 = 0;
    PauseContext* pauseCtx = &play->pauseCtx;
    Input* input = &play->state.input[0];
    s16 i;
    s16 j;
    s16 t;
    s16 k;
    s16 oldCursorPoint;
    s16 stepR;
    s16 stepG;
    s16 stepB;
    bool dpad = CVarGetInteger(CVAR_SETTING("DPadOnPause"), 0);
    u8 mirroredWorld = CVarGetInteger(CVAR_ENHANCEMENT("MirroredWorld"), 0);
    u8 mirrorMode = mirroredWorld ? G_TX_MIRROR : G_TX_NOMIRROR;

    // Same cold-open guard as the dungeon map, plus a clamped world-map
    // cursor: a stale cursorPoint past 11 read worldMapPoints out of bounds
    // and the skip-hidden-points loops below could walk off the array.
    if (!KaleidoScope_PauseVtxUsable(pauseCtx->mapPageVtx)) {
        return;
    }
    if (pauseCtx->cursorPoint[PAUSE_WORLD_MAP] < 0 || pauseCtx->cursorPoint[PAUSE_WORLD_MAP] > 11) {
        pauseCtx->cursorPoint[PAUSE_WORLD_MAP] = 10; // highlighted on pause open
    }

    OPEN_DISPS(gfxCtx);

    if ((pauseCtx->state == 6) && (pauseCtx->unk_1E4 == 0) && (pauseCtx->pageIndex == PAUSE_MAP)) {
        pauseCtx->cursorColorSet = 0;
        oldCursorPoint = pauseCtx->cursorPoint[PAUSE_WORLD_MAP];

        if (pauseCtx->cursorSpecialPos == 0) {
            if ((!mirroredWorld &&
                 ((pauseCtx->stickRelX > 30) || (dpad && CHECK_BTN_ALL(input->press.button, BTN_DRIGHT)))) ||
                (mirroredWorld &&
                 ((pauseCtx->stickRelX < -30) || (dpad && CHECK_BTN_ALL(input->press.button, BTN_DLEFT))))) {
                D_8082A6D4 = 0;

                do {
                    pauseCtx->cursorPoint[PAUSE_WORLD_MAP]++;
                    if (pauseCtx->cursorPoint[PAUSE_WORLD_MAP] > 11) {
                        pauseCtx->cursorPoint[PAUSE_WORLD_MAP] = 11;
                        KaleidoScope_MoveCursorToSpecialPos(play, !mirroredWorld ? PAUSE_CURSOR_PAGE_RIGHT
                                                                                 : PAUSE_CURSOR_PAGE_LEFT);
                        break;
                    }
                } while (pauseCtx->worldMapPoints[pauseCtx->cursorPoint[PAUSE_WORLD_MAP]] == 0);
            } else if ((!mirroredWorld &&
                        ((pauseCtx->stickRelX < -30) || (dpad && CHECK_BTN_ALL(input->press.button, BTN_DLEFT)))) ||
                       (mirroredWorld &&
                        ((pauseCtx->stickRelX > 30) || (dpad && CHECK_BTN_ALL(input->press.button, BTN_DRIGHT))))) {
                D_8082A6D4 = 0;

                do {
                    pauseCtx->cursorPoint[PAUSE_WORLD_MAP]--;
                    if (pauseCtx->cursorPoint[PAUSE_WORLD_MAP] < 0) {
                        pauseCtx->cursorPoint[PAUSE_WORLD_MAP] = 0;
                        KaleidoScope_MoveCursorToSpecialPos(play, !mirroredWorld ? PAUSE_CURSOR_PAGE_LEFT
                                                                                 : PAUSE_CURSOR_PAGE_RIGHT);
                        break;
                    }
                } while (pauseCtx->worldMapPoints[pauseCtx->cursorPoint[PAUSE_WORLD_MAP]] == 0);
            } else {
                D_8082A6D4++;
            }

            pauseCtx->cursorItem[PAUSE_MAP] = pauseCtx->cursorPoint[PAUSE_WORLD_MAP];
            pauseCtx->cursorSlot[PAUSE_MAP] = pauseCtx->cursorPoint[PAUSE_WORLD_MAP] + 0x1F;
            KaleidoScope_SetCursorVtx(pauseCtx, pauseCtx->cursorSlot[PAUSE_MAP] * 4, pauseCtx->mapPageVtx);
        } else {
            pauseCtx->cursorItem[PAUSE_MAP] = gSaveContext.worldMapArea + 0x18;
            if (pauseCtx->cursorSpecialPos == PAUSE_CURSOR_PAGE_LEFT) {
                if ((pauseCtx->stickRelX > 30) || (dpad && CHECK_BTN_ALL(input->press.button, BTN_DRIGHT))) {
                    pauseCtx->cursorSpecialPos = 0;

                    if (!mirroredWorld) {
                        pauseCtx->cursorPoint[PAUSE_WORLD_MAP] = 0;
                        while (pauseCtx->cursorPoint[PAUSE_WORLD_MAP] < 11 &&
                               pauseCtx->worldMapPoints[pauseCtx->cursorPoint[PAUSE_WORLD_MAP]] == 0) {
                            pauseCtx->cursorPoint[PAUSE_WORLD_MAP]++;
                        }
                    } else {
                        pauseCtx->cursorPoint[PAUSE_WORLD_MAP] = 11;
                        while (pauseCtx->cursorPoint[PAUSE_WORLD_MAP] > 0 &&
                               pauseCtx->worldMapPoints[pauseCtx->cursorPoint[PAUSE_WORLD_MAP]] == 0) {
                            pauseCtx->cursorPoint[PAUSE_WORLD_MAP]--;
                        }
                    }

                    pauseCtx->cursorItem[PAUSE_MAP] = pauseCtx->cursorPoint[PAUSE_WORLD_MAP];
                    pauseCtx->cursorSlot[PAUSE_MAP] = pauseCtx->cursorPoint[PAUSE_WORLD_MAP] + 0x1F;
                    KaleidoScope_SetCursorVtx(pauseCtx, pauseCtx->cursorSlot[PAUSE_MAP] * 4, pauseCtx->mapPageVtx);
                    Audio_PlaySfxGeneral(NA_SE_SY_CURSOR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                         &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
                    D_8082A6D4 = 0;
                }
            } else {
                if ((pauseCtx->stickRelX < -30) || (dpad && CHECK_BTN_ALL(input->press.button, BTN_DLEFT))) {
                    pauseCtx->cursorSpecialPos = 0;

                    if (!mirroredWorld) {
                        pauseCtx->cursorPoint[PAUSE_WORLD_MAP] = 11;
                        while (pauseCtx->cursorPoint[PAUSE_WORLD_MAP] > 0 &&
                               pauseCtx->worldMapPoints[pauseCtx->cursorPoint[PAUSE_WORLD_MAP]] == 0) {
                            pauseCtx->cursorPoint[PAUSE_WORLD_MAP]--;
                        }
                    } else {
                        pauseCtx->cursorPoint[PAUSE_WORLD_MAP] = 0;
                        while (pauseCtx->cursorPoint[PAUSE_WORLD_MAP] < 11 &&
                               pauseCtx->worldMapPoints[pauseCtx->cursorPoint[PAUSE_WORLD_MAP]] == 0) {
                            pauseCtx->cursorPoint[PAUSE_WORLD_MAP]++;
                        }
                    }

                    pauseCtx->cursorItem[PAUSE_MAP] = pauseCtx->cursorPoint[PAUSE_WORLD_MAP];
                    pauseCtx->cursorSlot[PAUSE_MAP] = pauseCtx->cursorPoint[PAUSE_WORLD_MAP] + 0x1F;
                    KaleidoScope_SetCursorVtx(pauseCtx, pauseCtx->cursorSlot[PAUSE_MAP] * 4, pauseCtx->mapPageVtx);
                    Audio_PlaySfxGeneral(NA_SE_SY_CURSOR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                         &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
                    D_8082A6D4 = 0;
                }
            }
        }

        if (pauseCtx->worldMapPoints[pauseCtx->cursorPoint[PAUSE_WORLD_MAP]] == 0) {
            pauseCtx->cursorItem[PAUSE_MAP] = PAUSE_ITEM_NONE;
        }

        if (oldCursorPoint != pauseCtx->cursorPoint[PAUSE_WORLD_MAP]) {
            Audio_PlaySfxGeneral(NA_SE_SY_CURSOR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                 &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
        }
    }

    // Use matrix scaling to flip the entire overworld map for mirror world
    if (mirroredWorld) {
        // Invert culling to counter act the matrix flip
        gSPSetExtraGeometryMode(POLY_OPA_DISP++, G_EX_INVERT_CULLING);
        Matrix_Push();
        Matrix_Scale(-1.0f, 1.0f, 1.0f, MTXMODE_APPLY);
        gSPMatrix(POLY_OPA_DISP++, MATRIX_NEWMTX(gfxCtx), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
        Matrix_Pop();
    }

    gDPPipeSync(POLY_OPA_DISP++);

    if ((HREG(15) == 0) && KaleidoScope_MapTextureUsable(gWorldMapImageTLUT) &&
        KaleidoScope_MapTextureUsable(gWorldMapImageTex)) {
        gDPSetTextureFilter(POLY_OPA_DISP++, G_TF_POINT);

        gDPLoadTLUT_pal256(POLY_OPA_DISP++, gWorldMapImageTLUT);
        gDPSetTextureLUT(POLY_OPA_DISP++, G_TT_RGBA16);

        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, pauseCtx->alpha);
        gSPVertex(POLY_OPA_DISP++, &pauseCtx->mapPageVtx[188], 32, 0);

        for (j = t = i = 0; i < 8; i++, t++, j += 4) {
            gDPLoadMultiTile(POLY_OPA_DISP++, gWorldMapImageTex, 0, G_TX_RENDERTILE, G_IM_FMT_CI, G_IM_SIZ_8b, 216, 128,
                             0, t * 9, 216 - 1, (t + 1) * 9 - 1, 0, G_TX_WRAP | G_TX_NOMIRROR,
                             G_TX_WRAP | G_TX_NOMIRROR, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
            gDPSetTileSize(POLY_OPA_DISP++, G_TX_RENDERTILE, 0, 0, (216 - 1) << G_TEXTURE_IMAGE_FRAC,
                           (9 - 1) << G_TEXTURE_IMAGE_FRAC);

            gSP1Quadrangle(POLY_OPA_DISP++, j, j + 2, j + 3, j + 1, 0);
        }

        gSPVertex(POLY_OPA_DISP++, &pauseCtx->mapPageVtx[220], 28, 0);

        for (j = i = 0; i < 6; i++, t++, j += 4) {
            gDPLoadMultiTile(POLY_OPA_DISP++, gWorldMapImageTex, 0, G_TX_RENDERTILE, G_IM_FMT_CI, G_IM_SIZ_8b, 216, 128,
                             0, t * 9, 216 - 1, (t + 1) * 9 - 1, 0, G_TX_WRAP | G_TX_NOMIRROR,
                             G_TX_WRAP | G_TX_NOMIRROR, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
            gDPSetTileSize(POLY_OPA_DISP++, G_TX_RENDERTILE, 0, 0, (216 - 1) << G_TEXTURE_IMAGE_FRAC,
                           (9 - 1) << G_TEXTURE_IMAGE_FRAC);

            gSP1Quadrangle(POLY_OPA_DISP++, j, j + 2, j + 3, j + 1, 0);
        }

        gDPLoadMultiTile(POLY_OPA_DISP++, gWorldMapImageTex, 0, G_TX_RENDERTILE, G_IM_FMT_CI, G_IM_SIZ_8b, 216, 128, 0,
                         t * 9, 216 - 1, (t * 9 + 2) - 1, 0, G_TX_WRAP | G_TX_NOMIRROR, G_TX_WRAP | G_TX_NOMIRROR,
                         G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
        gDPSetTileSize(POLY_OPA_DISP++, G_TX_RENDERTILE, 0, 0, (216 - 1) << G_TEXTURE_IMAGE_FRAC,
                       (2 - 1) << G_TEXTURE_IMAGE_FRAC);

        gSP1Quadrangle(POLY_OPA_DISP++, j, j + 2, j + 3, j + 1, 0);
    } else if ((HREG(15) == 1) && KaleidoScope_MapTextureUsable(gWorldMapImageTex) &&
               KaleidoScope_MapTextureUsable(gWorldMapImageTLUT)) {
        Gfx* gfx = POLY_OPA_DISP;

        gSPLoadUcodeL(gfx++, ucode_s2dex);

        Room_DrawBackground2D(&gfx, gWorldMapImageTex, gWorldMapImageTLUT, 216, 128, G_IM_FMT_CI, G_IM_SIZ_8b,
                              G_TT_RGBA16, 256, HREG(13) / 100.0f, HREG(14) / 100.0f);

        gSPLoadUcode(gfx++, SysUcode_GetUCode());

        POLY_OPA_DISP = gfx;
    }

    if (HREG(15) == 2) {
        HREG(15) = 1;
        HREG(14) = 6100;
        HREG(13) = 5300;
    }

    if (ZREG(38) == 0) {
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetTextureFilter(POLY_OPA_DISP++, G_TF_BILERP);

        Gfx_SetupDL_42Opa(gfxCtx);

        gDPSetCombineLERP(POLY_OPA_DISP++, 1, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0, 1, 0, PRIMITIVE, 0, TEXEL0, 0,
                          PRIMITIVE, 0);
        // Soft fog: translucent clouds, never a solid grey slab over unexplored areas.
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 228, 232, 238, (u8)(pauseCtx->alpha * 115 / 255));

        for (k = 0; k < 15; k += 8) {
            gSPVertex(POLY_OPA_DISP++, &pauseCtx->mapPageVtx[60 + k * 4], 32, 0);

            for (j = i = 0; i < 8; i++, j += 4) {
                if (!(gSaveContext.worldMapAreaData & gBitFlags[cloudFlagNums[k + i]]) &&
                    KaleidoScope_MapTextureUsable(cloudTexs[k + i])) {
                    gDPLoadTextureBlock_4b(POLY_OPA_DISP++, cloudTexs[k + i], G_IM_FMT_I, D_8082AAEC[k + i],
                                           D_8082AB2C[k + i], 0, G_TX_WRAP | G_TX_NOMIRROR, G_TX_WRAP | G_TX_NOMIRROR,
                                           G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);

                    gSP1Quadrangle(POLY_OPA_DISP++, j, j + 2, j + 3, j + 1, 0);
                }
            }
        }
    }

    if ((gSaveContext.worldMapArea >= 0) && (gSaveContext.worldMapArea < 22)) {
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetTextureFilter(POLY_OPA_DISP++, G_TF_POINT);

        pauseCtx->mapPageVtx[172].v.ob[0] = pauseCtx->mapPageVtx[174].v.ob[0] =
            areaBoxPosX[((void)0, gSaveContext.worldMapArea)];

        pauseCtx->mapPageVtx[173].v.ob[0] = pauseCtx->mapPageVtx[175].v.ob[0] =
            pauseCtx->mapPageVtx[172].v.ob[0] + areaBoxWidths[((void)0, gSaveContext.worldMapArea)];

        pauseCtx->mapPageVtx[172].v.ob[1] = pauseCtx->mapPageVtx[173].v.ob[1] =
            areaBoxPosY[((void)0, gSaveContext.worldMapArea)] + pauseCtx->offsetY;

        pauseCtx->mapPageVtx[174].v.ob[1] = pauseCtx->mapPageVtx[175].v.ob[1] =
            pauseCtx->mapPageVtx[172].v.ob[1] - areaBoxHeights[((void)0, gSaveContext.worldMapArea)];

        pauseCtx->mapPageVtx[173].v.tc[0] = pauseCtx->mapPageVtx[175].v.tc[0] =
            areaBoxWidths[((void)0, gSaveContext.worldMapArea)] << 5;

        pauseCtx->mapPageVtx[174].v.tc[1] = pauseCtx->mapPageVtx[175].v.tc[1] =
            areaBoxHeights[((void)0, gSaveContext.worldMapArea)] << 5;

        gSPVertex(POLY_OPA_DISP++, &pauseCtx->mapPageVtx[172], 4, 0);

        gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 100, 255, 255, pauseCtx->alpha);

        gDPLoadTextureBlock_4b(POLY_OPA_DISP++, areaBoxTexs[((void)0, (gSaveContext.worldMapArea))], G_IM_FMT_IA,
                               areaBoxWidths[((void)0, (gSaveContext.worldMapArea))],
                               areaBoxHeights[((void)0, (gSaveContext.worldMapArea))], 0, G_TX_WRAP | G_TX_NOMIRROR,
                               G_TX_WRAP | G_TX_NOMIRROR, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);

        gSP1Quadrangle(POLY_OPA_DISP++, 0, 2, 3, 1, 0);

        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetTextureFilter(POLY_OPA_DISP++, G_TF_BILERP);
    }

    stepR = ABS(pointPulsePrimColor[0] - pointPrimColors[pointPulseStage][0]) / pointPulseTimer;
    stepG = ABS(pointPulsePrimColor[1] - pointPrimColors[pointPulseStage][1]) / pointPulseTimer;
    stepB = ABS(pointPulsePrimColor[2] - pointPrimColors[pointPulseStage][2]) / pointPulseTimer;
    if (pointPulsePrimColor[0] >= pointPrimColors[pointPulseStage][0]) {
        pointPulsePrimColor[0] -= stepR;
    } else {
        pointPulsePrimColor[0] += stepR;
    }
    if (pointPulsePrimColor[1] >= pointPrimColors[pointPulseStage][1]) {
        pointPulsePrimColor[1] -= stepG;
    } else {
        pointPulsePrimColor[1] += stepG;
    }
    if (pointPulsePrimColor[2] >= pointPrimColors[pointPulseStage][2]) {
        pointPulsePrimColor[2] -= stepB;
    } else {
        pointPulsePrimColor[2] += stepB;
    }

    stepR = ABS(pointPulseEnvColor[0] - pointEnvColors[pointPulseStage][0]) / pointPulseTimer;
    stepG = ABS(pointPulseEnvColor[1] - pointEnvColors[pointPulseStage][1]) / pointPulseTimer;
    stepB = ABS(pointPulseEnvColor[2] - pointEnvColors[pointPulseStage][2]) / pointPulseTimer;
    if (pointPulseEnvColor[0] >= pointEnvColors[pointPulseStage][0]) {
        pointPulseEnvColor[0] -= stepR;
    } else {
        pointPulseEnvColor[0] += stepR;
    }
    if (pointPulseEnvColor[1] >= pointEnvColors[pointPulseStage][1]) {
        pointPulseEnvColor[1] -= stepG;
    } else {
        pointPulseEnvColor[1] += stepG;
    }
    if (pointPulseEnvColor[2] >= pointEnvColors[pointPulseStage][2]) {
        pointPulseEnvColor[2] -= stepB;
    } else {
        pointPulseEnvColor[2] += stepB;
    }

    pointPulseTimer--;
    if (pointPulseTimer == 0) {
        pointPulsePrimColor[0] = pointPrimColors[pointPulseStage][0];
        pointPulsePrimColor[1] = pointPrimColors[pointPulseStage][1];
        pointPulsePrimColor[2] = pointPrimColors[pointPulseStage][2];
        pointPulseEnvColor[0] = pointEnvColors[pointPulseStage][0];
        pointPulseEnvColor[1] = pointEnvColors[pointPulseStage][1];
        pointPulseEnvColor[2] = pointEnvColors[pointPulseStage][2];
        pointPulseStage ^= 1;
        pointPulseTimer = 20;
    }

    Gfx_SetupDL_42Opa(gfxCtx);

    gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0, PRIMITIVE,
                      ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0);

    if (KaleidoScope_MapTextureUsable(gWorldMapDotTex)) {
        gDPLoadTextureBlock(POLY_OPA_DISP++, gWorldMapDotTex, G_IM_FMT_IA, G_IM_SIZ_8b, 8, 8, 0,
                            G_TX_WRAP | G_TX_NOMIRROR, G_TX_WRAP | G_TX_NOMIRROR, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                            G_TX_NOLOD);
    }

    for (j = t = i = 0; i < 12; i++, t++, j += 4) {
        if (pauseCtx->worldMapPoints[i] != 0) {
            gDPPipeSync(POLY_OPA_DISP++);

            if (pauseCtx->worldMapPoints[i] == 1) {
                gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, pointPrimColors[0][0], pointPrimColors[0][1],
                                pointPrimColors[0][2], pauseCtx->alpha);
                gDPSetEnvColor(POLY_OPA_DISP++, pointEnvColors[0][0], pointEnvColors[0][1], pointEnvColors[0][2], 0);
            } else {
                gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, pointPulsePrimColor[0], pointPulsePrimColor[1],
                                pointPulsePrimColor[2], pauseCtx->alpha);
                gDPSetEnvColor(POLY_OPA_DISP++, pointPulseEnvColor[0], pointPulseEnvColor[1], pointPulseEnvColor[2], 0);
            }

            gSPVertex(POLY_OPA_DISP++, &pauseCtx->mapPageVtx[124 + i * 4], 4, 0);

            gSP1Quadrangle(POLY_OPA_DISP++, 0, 2, 3, 1, 0);
        }
    }

    if (pauseCtx->cursorSpecialPos == 0) {
        KaleidoScope_DrawCursor(play, PAUSE_MAP);
    }

    if (mirroredWorld) {
        // Offset U value for current position area name texture into mirror boundary
        for (i = 0; i < 4; i++) {
            pauseCtx->mapPageVtx[176 + 4 + i].v.tc[0] += 80 << 5;
        }
        // Offset U value for "current position" texture into mirror boundary
        for (i = 0; i < 4; i++) {
            pauseCtx->mapPageVtx[176 + 8 + i].v.tc[0] += 64 << 5;
        }
    }

    gSPVertex(POLY_OPA_DISP++, &pauseCtx->mapPageVtx[176], 16, 0);

    if ((pauseCtx->tradeQuestLocation != 0xFF) && KaleidoScope_MapTextureUsable(gWorldMapArrowTex)) {
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, pointPulsePrimColor[0], 0, pauseCtx->alpha);

        gDPLoadTextureBlock(POLY_OPA_DISP++, gWorldMapArrowTex, G_IM_FMT_IA, G_IM_SIZ_8b, 8, 8, 0,
                            G_TX_WRAP | G_TX_NOMIRROR, G_TX_WRAP | G_TX_NOMIRROR, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                            G_TX_NOLOD);

        gSP1Quadrangle(POLY_OPA_DISP++, 0, 2, 3, 1, 0);
    }

    // Tabbed pause: the MapView chip already names the current area once, in
    // the Settings language; the vanilla name + CURRENT POSITION textures
    // (save-language only) would repeat it in English underneath.
    if (CVarGetInteger(CVAR_ENHANCEMENT("TabbedPauseMenu"), 0) == 0 && (gSaveContext.worldMapArea >= 0) &&
        (gSaveContext.worldMapArea < 22)) {
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0,
                          PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 150, 255, 255, pauseCtx->alpha);
        gDPSetEnvColor(POLY_OPA_DISP++, 0, 0, 0, 0);

        POLY_OPA_DISP = KaleidoScope_QuadTextureIA8(POLY_OPA_DISP, pauseCtx->nameSegment + 0x400, 80, 32, 4);
    }

    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineLERP(POLY_OPA_DISP++, 1, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0, 1, 0, PRIMITIVE, 0, TEXEL0, 0,
                      PRIMITIVE, 0);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 0, 0, 0, pauseCtx->alpha);

    if (CVarGetInteger(CVAR_ENHANCEMENT("TabbedPauseMenu"), 0) == 0 &&
        KaleidoScope_MapTextureUsable(currentPosTitleTexs[KaleidoScope_MapSafeLanguage()])) {
        gDPLoadTextureBlock_4b(POLY_OPA_DISP++, currentPosTitleTexs[KaleidoScope_MapSafeLanguage()], G_IM_FMT_I, 64, 8,
                               0, G_TX_WRAP | mirrorMode, G_TX_WRAP | G_TX_NOMIRROR, G_TX_NOMASK, G_TX_NOMASK,
                               G_TX_NOLOD, G_TX_NOLOD);

        gSP1Quadrangle(POLY_OPA_DISP++, 8, 10, 11, 9, 0);
    }

    gDPPipeSync(POLY_OPA_DISP++);

    CLOSE_DISPS(gfxCtx);

    // MapView pins (Link's area + destination marker) over the map image,
    // still under the mirrored-world matrix flip so they mirror with it.
    KaleidoScope_MapViewDrawWorldPins(play, gfxCtx);

    OPEN_DISPS(gfxCtx);
    if (mirroredWorld) {
        // Revert the inversion
        gSPClearExtraGeometryMode(POLY_OPA_DISP++, G_EX_INVERT_CULLING);
    }
    CLOSE_DISPS(gfxCtx);
}

// ---------------------------------------------------------------------------------------------------------------
// MapView: native map interface shared by the Tabbed and TabbedRemake pause Map pages.
//
// The vanilla map only steps a cursor between 12 world points (or dungeon
// floors) with the stick. MapView adds what a native game map has: a clear
// "you are here" pin + current area name, zoom in/out (tappable +/- buttons,
// pinch, C-up/C-down), pan while zoomed (drag, stick, D-pad), a destination
// marker (tap the map, or A/OK on the selected place; tap it again or the
// flag button to clear), and a tappable area/floor list.
//
// Pins are drawn in map (vertex) space inside DrawWorldMap/DrawDungeonMap, so
// they stay glued to the map under the zoom/pan matrix. The buttons, list and
// info strip are screen-space (TabBarFill + tab font, same helpers as TabbedRemake).
// Zoom/pan itself is applied by the two matrix call sites (Tabbed PAUSE_MAP
// page and TabbedRemakeDrawMapContent) through KaleidoScope_MapViewTransform; the
// inactive-page preview and the opening/closing states always use identity.
//
// Screen<->map conversion for taps uses the empirical page projection the
// touch hit-tests already rely on (TOUCH_PAGE_TO_SCREEN in
// z_kaleido_scope_PAL.c: screen = centre + vertex * 1.03 at scale 0.78).
// The centres below are the one place to calibrate on device if a tap lands
// offset from where the marker appears: the marker itself is exact, only
// the tap inverse uses them.
// ---------------------------------------------------------------------------------------------------------------

#define MAPVIEW_K 1.03f              // screen units per map vertex unit at zoom 1
#define MAPVIEW_CENTER_X_TABBED 244.0f // page centre 160 + sidebar shift (64 translate units)
#define MAPVIEW_CENTER_X_TABBED_REMAKE 160.0f
#define MAPVIEW_CENTER_Y 120.0f
#define MAPVIEW_ZOOM_MIN 1.0f
#define MAPVIEW_ZOOM_MAX 3.0f
#define MAPVIEW_BTN_COUNT 5 // zoom in, zoom out, centre on Link, marker, area list

s16 OTRGetRectDimensionFromLeftEdge(f32 v);
s16 OTRGetRectDimensionFromRightEdge(f32 v);
int QuestLog_IsOpen(void);

static bool sMapViewDungeon = false;
static bool sMapViewDungeonKnown = false;
static f32 sMapViewZoom = 1.0f;
static f32 sMapViewPanX = 0.0f; // screen units
static f32 sMapViewPanY = 0.0f;
static bool sMapViewListOpen = false;
static s32 sMapViewListIndex = 0;
// Destination marker, kept across pause sessions (not in the save file).
// World and dungeon markers are separate so one never shows on the other map.
static bool sMapViewWorldMarker = false;
static f32 sMapViewWorldMarkerX = 0.0f;
static f32 sMapViewWorldMarkerY = 0.0f;
static s32 sMapViewWorldMarkerPoint = -1;
static bool sMapViewDungeonMarker = false;
static f32 sMapViewDungeonMarkerX = 0.0f;
static f32 sMapViewDungeonMarkerY = 0.0f;
static s32 sMapViewDungeonMarkerMap = -1;
static s32 sMapViewDungeonMarkerSlot = -1;

// World-map point centres in map vertex space (the 8x8 dot quads built by
// func_80823A0C page 4, entries 16..27: top-left + 4, top - 4).
static const s16 sMapViewPointX[12] = { -89, -63, -52, -29, -6, 5, 18, 28, 39, 62, 78, 93 };
static const s16 sMapViewPointY[12] = { 27, 23, 11, -53, 4, 34, 3, 43, 26, -3, -13, 21 };
static const char* sMapViewPointNames[12] = {
    "Haunted Wasteland", "Gerudo's Fortress", "Gerudo Valley", "Lake Hylia",
    "Lon Lon Ranch",     "Market",            "Hyrule Field",  "Death Mountain",
    "Kakariko Village",  "Lost Woods",        "Kokiri Forest", "Zora's Domain",
};
// Current-position area names, indexed by gSaveContext.worldMapArea (same
// order as the position-name textures in z_kaleido_scope_PAL.c).
static const char* sMapViewAreaNames[22] = {
    "Hyrule Field",       "Kakariko Village",   "Graveyard",        "Zora's River",
    "Kokiri Forest",      "Sacred Forest Meadow", "Lake Hylia",     "Zora's Domain",
    "Zora's Fountain",    "Gerudo Valley",      "Lost Woods",       "Desert Colossus",
    "Gerudo's Fortress",  "Haunted Wasteland",  "Market",           "Hyrule Castle",
    "Death Mountain Trail", "Death Mountain Crater", "Goron City",  "Lon Lon Ranch",
    "???",                "Ganon's Castle",
};
// Current-area highlight box centres (areaBoxPos/Widths/Heights in
// DrawWorldMap, centre = pos + size/2, Y down from the top edge).
static const s16 sMapViewAreaCenterX[22] = { 7, 35, 60, 64, 73, 67, -25, 99, 96, -51, 58,
                                             -93, -60, -78, 6, 10, 35, 40, 27,  -1, 45, 10 };
static const s16 sMapViewAreaCenterY[22] = { 1, 27, 29, 17, -12, 3, -50, 22, 32, 10, -6,
                                             29, 27, 24, 29, 42, 44, 52, 43, 4, 28, 42 };
static const char* sMapViewDungeonNames[10] = {
    "Inside the Deku Tree", "Dodongo's Cavern", "Inside Jabu-Jabu's Belly", "Forest Temple",
    "Fire Temple",          "Water Temple",     "Spirit Temple",            "Shadow Temple",
    "Bottom of the Well",   "Ice Cavern",
};
static const char* sMapViewFloorNames[17] = { "",   "8F", "7F", "6F", "5F", "4F", "3F", "2F", "1F",
                                              "B1", "B2", "B3", "B4", "B5", "B6", "B7", "B8" };

// Region collectibles, in the spirit of a hand-drawn remake world map: every
// region shows its Gold Skulltulas and Heart Pieces. Skulltula counts are
// live from the save (GET_GS_FLAGS vs gAreaGsFlags, the same pair the
// dungeon map uses for its completion mark), so collected/total is exact.
// Heart Pieces have no per-region tracking in the save, so only the region
// total is shown; the totals below are the original quest distribution and
// sum to 36 with the Ice Cavern piece counted on the dungeon map.
// Point -> GS area index (order of gAreaGsFlags / the save editor mapping):
// Wasteland/Colossus, Fortress, Valley, Lake, Lon Lon, Castle Town, Field,
// Death Mountain/Goron, Kakariko, Lost Woods, Kokiri, Zora River/Fountain.
static const s8 sMapViewPointGsArea[12] = { 21, 20, 19, 18, 11, 14, 10, 15, 16, 13, 12, 17 };
// Heart Piece totals per point (Kakariko includes the Graveyard, Death
// Mountain includes Goron City and the Crater, Zora's Domain includes the
// River and Fountain, Haunted Wasteland includes Desert Colossus).
static const s8 sMapViewPointHeartPieces[12] = { 1, 2, 2, 3, 1, 3, 2, 4, 8, 2, 0, 7 };
// Current area (worldMapArea) -> GS area index, -1 = none.
static const s8 sMapViewAreaGsArea[22] = { 10, 16, 16, 17, 12, 13, 18, 17, 17, 19, 13,
                                           21, 20, 21, 14, 14, 15, 15, 15, 11, -1, 14 };

static s32 MapViewPopCount8(u32 v) {
    s32 n = 0;

    v &= 0xFF;
    while (v != 0) {
        n += (s32)(v & 1);
        v >>= 1;
    }
    return n;
}

// Collected/total Gold Skulltulas for a GS area index (0..21).
static void MapViewGsCounts(s32 gsArea, s32* collected, s32* total) {
    if (gsArea < 0 || gsArea > 21) {
        *collected = 0;
        *total = 0;
        return;
    }
    *total = MapViewPopCount8(gAreaGsFlags[gsArea]);
    *collected = MapViewPopCount8((u32)GET_GS_FLAGS(gsArea) & gAreaGsFlags[gsArea]);
}

static const char* MapViewText(const char* en, const char* id) {
    // Languages setting (4 = Indonesian); gSaveContext.language never holds it.
    return (CVarGetInteger(CVAR_SETTING("Languages"), LANGUAGE_ENG) == LANGUAGE_INDONESIAN_SETTING) ? id : en;
}

const char* RemakeHud_BindingLabel(int mask, const char* fallback);

// Indonesian place names, same order as the English tables above. Proper
// nouns with no Indonesian form (Gerudo, Kakariko, Zora, Kokiri, Hyrule)
// stay; descriptive names translate so the Map never mixes languages.
static const char* sMapViewPointNamesId[12] = {
    "Gurun Berhantu", "Benteng Gerudo", "Lembah Gerudo", "Danau Hylia",
    "Peternakan Lon Lon", "Pasar", "Padang Hyrule", "Gunung Kematian",
    "Desa Kakariko", "Hutan Tersesat", "Hutan Kokiri", "Wilayah Zora",
};
static const char* sMapViewAreaNamesId[22] = {
    "Padang Hyrule", "Desa Kakariko", "Pemakaman", "Sungai Zora",
    "Hutan Kokiri", "Padang Hutan Suci", "Danau Hylia", "Wilayah Zora",
    "Air Mancur Zora", "Lembah Gerudo", "Hutan Tersesat", "Gurun Colossus",
    "Benteng Gerudo", "Gurun Berhantu", "Pasar", "Istana Hyrule",
    "Jalur Gunung Kematian", "Kawah Gunung Kematian", "Kota Goron", "Peternakan Lon Lon",
    "???", "Istana Ganon",
};
static const char* sMapViewDungeonNamesId[10] = {
    "Dalam Pohon Deku", "Gua Dodongo", "Perut Jabu-Jabu", "Kuil Hutan",
    "Kuil Api", "Kuil Air", "Kuil Roh", "Kuil Bayangan",
    "Dasar Sumur", "Gua Es",
};

static const char* MapViewPointName(s32 i) {
    return MapViewText(sMapViewPointNames[i], sMapViewPointNamesId[i]);
}
static const char* MapViewAreaName(s32 i) {
    return MapViewText(sMapViewAreaNames[i], sMapViewAreaNamesId[i]);
}
static const char* MapViewDungeonName(s32 i) {
    return MapViewText(sMapViewDungeonNames[i], sMapViewDungeonNamesId[i]);
}

static void MapViewSfx(u16 sfxId) {
    Audio_PlaySfxGeneral(sfxId, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale, &gSfxDefaultFreqAndVolScale,
                         &gSfxDefaultReverb);
}

static f32 MapViewCenterX(s32 mode) {
    return (mode == 1) ? MAPVIEW_CENTER_X_TABBED_REMAKE : MAPVIEW_CENTER_X_TABBED;
}

// Map-space centre the zoom scales around (world image centre / dungeon
// image centre in vertex space).
static void MapViewMapCenter(f32* cx, f32* cy) {
    if (sMapViewDungeon) {
        *cx = 12.0f;
        *cy = -14.0f;
    } else {
        *cx = 0.0f;
        *cy = -9.0f;
    }
}

static void MapViewClampPan(void) {
    f32 maxX = (sMapViewZoom - 1.0f) * 115.0f;
    f32 maxY = (sMapViewZoom - 1.0f) * 75.0f;

    if (sMapViewPanX > maxX) {
        sMapViewPanX = maxX;
    } else if (sMapViewPanX < -maxX) {
        sMapViewPanX = -maxX;
    }
    if (sMapViewPanY > maxY) {
        sMapViewPanY = maxY;
    } else if (sMapViewPanY < -maxY) {
        sMapViewPanY = -maxY;
    }
}

static void MapViewResetView(void) {
    sMapViewZoom = 1.0f;
    sMapViewPanX = 0.0f;
    sMapViewPanY = 0.0f;
    sMapViewListOpen = false;
}

void KaleidoScope_MapViewSetDungeon(bool dungeon) {
    if (!sMapViewDungeonKnown || sMapViewDungeon != dungeon) {
        // World <-> dungeon is a different map: a zoomed pan from one must
        // not carry into the other. Markers are kept per map.
        MapViewResetView();
        sMapViewDungeon = dungeon;
        sMapViewDungeonKnown = true;
    }
}

bool KaleidoScope_MapViewListOpen(void) {
    return sMapViewListOpen;
}

void KaleidoScope_MapViewCloseList(void) {
    sMapViewListOpen = false;
}

// Scale + translate offsets for the map matrix call sites. Translate units
// reach the screen unscaled by the page scale, so screen pan converts by
// 0.78 / MAPVIEW_K; the centre terms keep the map centre fixed while the
// scale grows around the page origin.
void KaleidoScope_MapViewTransform(f32* scale, f32* transY, f32* transZ) {
    f32 cx;
    f32 cy;

    MapViewMapCenter(&cx, &cy);
    *scale = 0.78f * sMapViewZoom;
    *transZ = sMapViewPanX * (0.78f / MAPVIEW_K) - 0.78f * (sMapViewZoom - 1.0f) * cx;
    *transY = -sMapViewPanY * (0.78f / MAPVIEW_K) - 0.78f * (sMapViewZoom - 1.0f) * cy;
}

static void MapViewSetZoom(f32 zoom, f32 anchorX, f32 anchorY, s32 mode) {
    f32 old = sMapViewZoom;

    if (zoom < MAPVIEW_ZOOM_MIN) {
        zoom = MAPVIEW_ZOOM_MIN;
    } else if (zoom > MAPVIEW_ZOOM_MAX) {
        zoom = MAPVIEW_ZOOM_MAX;
    }
    if (zoom == old) {
        return;
    }
    // Keep the map point under the anchor (button centre / pinch centroid /
    // screen centre) stationary.
    sMapViewPanX = (anchorX - MapViewCenterX(mode)) - ((anchorX - MapViewCenterX(mode)) - sMapViewPanX) * (zoom / old);
    sMapViewPanY = (anchorY - MAPVIEW_CENTER_Y) - ((anchorY - MAPVIEW_CENTER_Y) - sMapViewPanY) * (zoom / old);
    sMapViewZoom = zoom;
    MapViewClampPan();
}

static void MapViewZoomStep(s32 dir, s32 mode) {
    static const f32 levels[] = { 1.0f, 1.5f, 2.25f, 3.0f };
    s32 i;
    f32 target = (dir > 0) ? MAPVIEW_ZOOM_MAX : MAPVIEW_ZOOM_MIN;

    for (i = 0; i < 4; i++) {
        if (dir > 0 && levels[i] > sMapViewZoom + 0.01f) {
            target = levels[i];
            break;
        }
        if (dir < 0 && levels[i] < sMapViewZoom - 0.01f) {
            target = levels[i];
        }
    }
    MapViewSetZoom(target, MapViewCenterX(mode), MAPVIEW_CENTER_Y, mode);
}

// Pan so a map-space point sits at the screen centre, zooming in at least
// to minZoom. Used by the area list and the centre-on-Link button.
static void MapViewCenterOn(f32 mapX, f32 mapY, f32 minZoom, s32 mode) {
    f32 cx;
    f32 cy;

    if (sMapViewZoom < minZoom) {
        MapViewSetZoom(minZoom, MapViewCenterX(mode), MAPVIEW_CENTER_Y, mode);
    }
    MapViewMapCenter(&cx, &cy);
    if (!sMapViewDungeon && CVarGetInteger(CVAR_ENHANCEMENT("MirroredWorld"), 0) != 0) {
        mapX = 2.0f * cx - mapX;
    }
    sMapViewPanX = -(mapX - cx) * MAPVIEW_K * sMapViewZoom;
    sMapViewPanY = (mapY - cy) * MAPVIEW_K * sMapViewZoom;
    MapViewClampPan();
}

static bool MapViewMarkerActive(void) {
    return sMapViewDungeon ? sMapViewDungeonMarker : sMapViewWorldMarker;
}

static void MapViewClearMarker(void) {
    if (sMapViewDungeon) {
        sMapViewDungeonMarker = false;
        sMapViewDungeonMarkerMap = -1;
        sMapViewDungeonMarkerSlot = -1;
    } else {
        sMapViewWorldMarker = false;
        sMapViewWorldMarkerPoint = -1;
    }
}

// Marker at the currently selected place: the world point under the cursor,
// or the centre of the dungeon floor being viewed.
static void MapViewToggleMarkerAtCursor(PlayState* play) {
    PauseContext* pauseCtx = &play->pauseCtx;

    if (sMapViewDungeon) {
        s32 slot = pauseCtx->dungeonMapSlot;

        if (slot < 3 || slot > 10) {
            slot = 3;
        }
        if (sMapViewDungeonMarker && sMapViewDungeonMarkerMap == (s32)gSaveContext.mapIndex &&
            sMapViewDungeonMarkerSlot == slot) {
            MapViewClearMarker();
            MapViewSfx(NA_SE_SY_CANCEL);
        } else {
            sMapViewDungeonMarker = true;
            sMapViewDungeonMarkerX = 12.0f;
            sMapViewDungeonMarkerY = -14.0f;
            sMapViewDungeonMarkerMap = (s32)gSaveContext.mapIndex;
            sMapViewDungeonMarkerSlot = slot;
            MapViewSfx(NA_SE_SY_DECIDE);
        }
        return;
    }
    {
        s32 point = pauseCtx->cursorPoint[PAUSE_WORLD_MAP];

        if (point < 0 || point > 11 || pauseCtx->worldMapPoints[point] == 0) {
            MapViewSfx(NA_SE_SY_ERROR);
            return;
        }
        if (sMapViewWorldMarker && sMapViewWorldMarkerPoint == point) {
            MapViewClearMarker();
            MapViewSfx(NA_SE_SY_CANCEL);
        } else {
            sMapViewWorldMarker = true;
            sMapViewWorldMarkerX = sMapViewPointX[point];
            sMapViewWorldMarkerY = sMapViewPointY[point];
            sMapViewWorldMarkerPoint = point;
            MapViewSfx(NA_SE_SY_DECIDE);
        }
    }
}

static void MapViewSelectPoint(PlayState* play, s32 point, s32 mode) {
    PauseContext* pauseCtx = &play->pauseCtx;

    if (point < 0 || point > 11 || pauseCtx->worldMapPoints[point] == 0) {
        MapViewSfx(NA_SE_SY_ERROR);
        return;
    }
    pauseCtx->cursorSpecialPos = 0;
    pauseCtx->cursorPoint[PAUSE_WORLD_MAP] = (s16)point;
    pauseCtx->cursorItem[PAUSE_MAP] = (u16)point;
    pauseCtx->cursorSlot[PAUSE_MAP] = (s16)(point + 0x1F);
    pauseCtx->nameDisplayTimer = 0;
    MapViewCenterOn(sMapViewPointX[point], sMapViewPointY[point], 1.5f, mode);
    MapViewSfx(NA_SE_SY_CURSOR);
}

static bool MapViewFloorAvailable(PlayState* play, s32 i) {
    InterfaceContext* interfaceCtx = &play->interfaceCtx;

    if (i < 0 || i >= 8 || gSaveContext.mapIndex >= 20) {
        return false;
    }
    if (gSaveContext.sceneFlags[gSaveContext.mapIndex].floors & gBitFlags[i]) {
        return true;
    }
    return CHECK_DUNGEON_ITEM(DUNGEON_MAP, gSaveContext.mapIndex) && KaleidoScope_MapDataUsable(interfaceCtx) &&
           gMapData->floorID[interfaceCtx->unk_25A][i] != 0;
}

static void MapViewSelectFloor(PlayState* play, s32 i) {
    PauseContext* pauseCtx = &play->pauseCtx;
    InterfaceContext* interfaceCtx = &play->interfaceCtx;
    s32 oldTexIndex;

    if (!MapViewFloorAvailable(play, i) || !KaleidoScope_MapDataUsable(interfaceCtx)) {
        MapViewSfx(NA_SE_SY_ERROR);
        return;
    }
    pauseCtx->cursorSpecialPos = 0;
    pauseCtx->cursorX[PAUSE_MAP] = 0;
    pauseCtx->cursorPoint[PAUSE_MAP] = (s16)(i + 3);
    pauseCtx->cursorSlot[PAUSE_MAP] = pauseCtx->cursorPoint[PAUSE_MAP];
    pauseCtx->cursorItem[PAUSE_MAP] = PAUSE_ITEM_NONE;
    pauseCtx->dungeonMapSlot = pauseCtx->cursorPoint[PAUSE_MAP];
    oldTexIndex = R_MAP_TEX_INDEX;
    R_MAP_TEX_INDEX = R_MAP_TEX_INDEX_BASE + gMapData->floorTexIndexOffset[gSaveContext.mapIndex][i];
    if (oldTexIndex != R_MAP_TEX_INDEX) {
        KaleidoScope_UpdateDungeonMap(play);
    }
    MapViewSfx(NA_SE_SY_CURSOR);
}

static s32 MapViewListCount(void) {
    return sMapViewDungeon ? 8 : 12;
}

static void MapViewListSelect(PlayState* play, s32 index, s32 mode) {
    if (sMapViewDungeon) {
        MapViewSelectFloor(play, index);
    } else {
        MapViewSelectPoint(play, index, mode);
    }
}

// Centre the view on Link's current area (world) or reset to the full
// dungeon map. Also the recovery path if pan/zoom ever feels lost.
static void MapViewCenterOnLink(s32 mode) {
    if (sMapViewDungeon) {
        MapViewResetView();
    } else if (gSaveContext.worldMapArea >= 0 && gSaveContext.worldMapArea < 22) {
        MapViewCenterOn(sMapViewAreaCenterX[gSaveContext.worldMapArea],
                        sMapViewAreaCenterY[gSaveContext.worldMapArea], 1.5f, mode);
    } else {
        MapViewResetView();
    }
    MapViewSfx(NA_SE_SY_CURSOR);
}

// ---------------------------------------------------------------------------------------------------------------
// Overlay geometry: one source for drawing and hit-testing (screen units).
// mode 0 = Tabbed (sidebar on the left, tab bar on top), 1 = TabbedRemake (content
// frame). Buttons sit in a column at the right edge; the area list replaces
// them while open; the info strip runs along the bottom of the map area.
// ---------------------------------------------------------------------------------------------------------------
static void MapViewButtonRect(s32 mode, s32 index, s32* x0, s32* y0, s32* x1, s32* y1) {
    s32 right = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);
    s32 top = (mode == 1) ? 58 : 30;

    *x1 = right - 6;
    *x0 = *x1 - 24;
    *y0 = top + index * 28;
    *y1 = *y0 + 24;
}

static void MapViewListRect(s32 mode, s32* x0, s32* y0, s32* x1, s32* y1) {
    s32 right = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);
    s32 top = (mode == 1) ? 42 : 28;

    *x1 = right - 6;
    *x0 = *x1 - 154;
    *y0 = top;
    *y1 = top + 16 + MapViewListCount() * 11 + 15;
}

static void MapViewStripRect(s32 mode, s32* x0, s32* y0, s32* x1, s32* y1) {
    s32 left = OTRGetRectDimensionFromLeftEdge(0);
    s32 right = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);

    if (mode == 1) {
        *x0 = left + 12;
        *x1 = right - 12;
        *y0 = 186;
        *y1 = 204;
    } else {
        // Own row inside the map frame, above the footer hints (221+):
        // the old 218..234 strip parchment covered Select/Save.
        *x0 = 112;
        *x1 = right - 10;
        *y0 = 196;
        *y1 = 212;
    }
}

static void MapViewFill(PlayState* play, s32 x0, s32 y0, s32 x1, s32 y1, u8 r, u8 g, u8 b, u8 a) {
    if (x1 > x0 && y1 > y0) {
        KaleidoScope_TabBarFill(play, x0, y0, x1, y1, r, g, b, a);
    }
}

static void MapViewBorder(PlayState* play, s32 x0, s32 y0, s32 x1, s32 y1, u8 r, u8 g, u8 b, u8 a) {
    MapViewFill(play, x0, y0, x1, y0 + 1, r, g, b, a);
    MapViewFill(play, x0, y1 - 1, x1, y1, r, g, b, a);
    MapViewFill(play, x0, y0, x0 + 1, y1, r, g, b, a);
    MapViewFill(play, x1 - 1, y0, x1, y1, r, g, b, a);
}

// Warm parchment panel: layered tan bands, dark gold-brown border and
// corner diamonds. Original code-drawn styling (no copied artwork), shared
// by the chip, buttons, region list and info strip.
static void MapViewParchment(PlayState* play, s32 x0, s32 y0, s32 x1, s32 y1, u8 alpha) {
    s32 h = y1 - y0;
    s32 band;

    for (band = 0; band < 4; band++) {
        s32 by0 = y0 + h * band / 4;
        s32 by1 = y0 + h * (band + 1) / 4;
        // Light at the top settling into a deeper sepia at the bottom.
        MapViewFill(play, x0, by0, x1, by1, (u8)(216 - band * 14), (u8)(182 - band * 16), (u8)(128 - band * 14),
                    (u8)(alpha * 238 / 255));
    }
    MapViewBorder(play, x0, y0, x1, y1, 96, 66, 34, alpha);
    MapViewBorder(play, x0 + 2, y0 + 2, x1 - 2, y1 - 2, 150, 112, 62, (u8)(alpha * 160 / 255));
    // Corner studs.
    MapViewFill(play, x0 + 3, y0 + 3, x0 + 6, y0 + 6, 96, 66, 34, alpha);
    MapViewFill(play, x1 - 6, y0 + 3, x1 - 3, y0 + 6, 96, 66, 34, alpha);
    MapViewFill(play, x0 + 3, y1 - 6, x0 + 6, y1 - 3, 96, 66, 34, alpha);
    MapViewFill(play, x1 - 6, y1 - 6, x1 - 3, y1 - 3, 96, 66, 34, alpha);
}

static void MapViewTextFit(PlayState* play, const char* str, s32 cx, s32 y, s32 maxW, s32 sc, u8 r, u8 g, u8 b,
                           u8 a) {
    s32 wq = KaleidoScope_FontWidthQ(str, -1, sc);

    if (wq > maxW * 4 && wq > 0) {
        sc = sc * maxW * 4 / wq;
        if (sc < 42) {
            sc = 42;
        }
    }
    KaleidoScope_FontDrawCentered(play, str, cx * 4, y, sc, r, g, b, a);
}

static const char* MapViewCurrentName(PlayState* play, char* buf, s32 bufSize) {
    if (sMapViewDungeon) {
        s32 slot = play->pauseCtx.dungeonMapSlot;
        const char* floor = "";
        InterfaceContext* interfaceCtx = &play->interfaceCtx;

        if (KaleidoScope_MapDataUsable(interfaceCtx) && slot >= 3 && slot <= 10 &&
            gMapData->floorID[interfaceCtx->unk_25A][slot - 3] < ARRAY_COUNT(sMapViewFloorNames)) {
            floor = sMapViewFloorNames[gMapData->floorID[interfaceCtx->unk_25A][slot - 3]];
        }
        snprintf(buf, bufSize, "%s %s",
                 (gSaveContext.mapIndex < 10) ? MapViewDungeonName(gSaveContext.mapIndex)
                                              : MapViewText("Dungeon", "Dungeon"),
                 floor);
        return buf;
    }
    if (gSaveContext.worldMapArea >= 0 && gSaveContext.worldMapArea < 22) {
        return MapViewAreaName(gSaveContext.worldMapArea);
    }
    return "Hyrule";
}

void KaleidoScope_MapViewDrawOverlay(PlayState* play, s32 mode) {
    PauseContext* pauseCtx = &play->pauseCtx;
    u8 alpha = (pauseCtx->alpha > 255) ? 255 : (u8)pauseCtx->alpha;
    s32 left = OTRGetRectDimensionFromLeftEdge(0);
    s32 right = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);
    s32 i;
    char buf[128];
    char nameBuf[64];
    const char* current = MapViewCurrentName(play, nameBuf, sizeof(nameBuf));
    // Parchment ink colours.
    const u8 inkR = 62, inkG = 42, inkB = 22;
    const u8 dimR = 122, dimG = 98, dimB = 66;

    OPEN_DISPS(play->state.gfxCtx);
    KaleidoScope_SetupFillState(play);

    // Map frame only: no HYRULE cartouche (the tab already says Map/Peta)
    // and a small compass in the top-right corner, clear of the chip.
    {
        s32 fx0 = (mode == 1) ? left + 12 : 108;
        s32 fx1 = right - 6;
        s32 fy0 = (mode == 1) ? 38 : 26;
        s32 fy1 = (mode == 1) ? 204 : 214;
        s32 ccx = fx1 - 14;
        s32 ccy = fy0 + 14;

        MapViewBorder(play, fx0, fy0, fx1, fy1, 96, 66, 34, alpha);
        MapViewBorder(play, fx0 + 2, fy0 + 2, fx1 - 2, fy1 - 2, 190, 150, 84, (u8)(alpha * 170 / 255));
        MapViewFill(play, ccx - 1, ccy - 8, ccx + 2, ccy, 170, 60, 44, alpha);
        MapViewFill(play, ccx - 1, ccy, ccx + 2, ccy + 7, 96, 66, 34, alpha);
        MapViewFill(play, ccx - 7, ccy - 1, ccx, ccy + 2, 96, 66, 34, alpha);
        MapViewFill(play, ccx, ccy - 1, ccx + 8, ccy + 2, 96, 66, 34, alpha);
        MapViewFill(play, ccx - 2, ccy - 2, ccx + 3, ccy + 3, 236, 200, 116, alpha);
        MapViewTextFit(play, "N", ccx, ccy - 18, 12, 54, inkR, inkG, inkB, alpha);
    }

    // One label only: the selected/hovered point. Labelling all twelve
    // regions at once stacked Gerudo/Market/Kakariko/Lost Woods/Kokiri
    // over each other and over the chip; the list (C-left) names them all.
    if (!sMapViewDungeon && !sMapViewListOpen) {
        f32 mcx;
        f32 mcy;
        bool mirrored = CVarGetInteger(CVAR_ENHANCEMENT("MirroredWorld"), 0) != 0;
        s32 sel = pauseCtx->cursorPoint[PAUSE_WORLD_MAP];

        MapViewMapCenter(&mcx, &mcy);
        if (sel >= 0 && sel <= 11 && pauseCtx->worldMapPoints[sel] != 0 && pauseCtx->cursorSpecialPos == 0) {
            f32 mx = sMapViewPointX[sel];
            f32 sx;
            f32 sy;
            s32 labelW;
            s32 lx0;
            s32 ly0;
            s32 frameL = (mode == 1) ? left + 12 : 108;
            s32 frameR = right - 6;

            if (mirrored) {
                mx = 2.0f * mcx - mx;
            }
            sx = MapViewCenterX(mode) + sMapViewPanX + (mx - mcx) * MAPVIEW_K * sMapViewZoom;
            sy = MAPVIEW_CENTER_Y + sMapViewPanY - (sMapViewPointY[sel] - mcy) * MAPVIEW_K * sMapViewZoom;
            labelW = KaleidoScope_FontWidthQ(MapViewPointName(sel), -1, 54) / 4 + 10;
            lx0 = (s32)sx - labelW / 2;
            ly0 = (s32)sy - 18;
            if (lx0 < frameL + 3) {
                lx0 = frameL + 3;
            }
            if (lx0 + labelW > frameR - 3) {
                lx0 = frameR - 3 - labelW;
            }
            if (ly0 < 56) {
                ly0 = (s32)sy + 8; // below the point, clear of the chip row
            }
            if (ly0 > 182) {
                ly0 = 182;
            }
            MapViewFill(play, lx0 - 2, ly0 - 2, lx0 + labelW + 2, ly0 + 14, 236, 200, 116, alpha);
            MapViewFill(play, lx0, ly0, lx0 + labelW, ly0 + 12, 240, 220, 172, alpha);
            MapViewBorder(play, lx0, ly0, lx0 + labelW, ly0 + 12, 120, 88, 48, alpha);
            MapViewTextFit(play, MapViewPointName(sel), lx0 + labelW / 2, ly0 + 2, labelW - 4, 54, inkR, inkG,
                           inkB, alpha);
        }
    }

    // Current-position chip, top-left of the map area: region name plus its
    // collectible counts, like the region panel on a remake world map.
    {
        s32 cx0 = (mode == 1) ? left + 20 : 112;
        s32 cy0 = (mode == 1) ? 42 : 30;
        s32 cw = 158;
        s32 gsGot = 0;
        s32 gsTotal = 0;
        s32 heartPieces = -1;

        if (sMapViewDungeon) {
            if (gSaveContext.mapIndex < 10) {
                MapViewGsCounts(gSaveContext.mapIndex, &gsGot, &gsTotal);
                heartPieces = (gSaveContext.mapIndex == 9) ? 1 : 0; // Ice Cavern piece
            }
        } else if (gSaveContext.worldMapArea >= 0 && gSaveContext.worldMapArea < 22) {
            MapViewGsCounts(sMapViewAreaGsArea[gSaveContext.worldMapArea], &gsGot, &gsTotal);
        }
        MapViewParchment(play, cx0, cy0, cx0 + cw, cy0 + 27, alpha);
        // Link pin dot in the chip.
        MapViewFill(play, cx0 + 7, cy0 + 6, cx0 + 12, cy0 + 11, 46, 160, 84, alpha);
        MapViewFill(play, cx0 + 8, cy0 + 11, cx0 + 11, cy0 + 14, 46, 160, 84, alpha);
        snprintf(buf, sizeof(buf), "%s: %s", MapViewText("You are here", "Kamu di sini"), current);
        MapViewTextFit(play, buf, cx0 + cw / 2 + 6, cy0 + 3, cw - 24, 64, inkR, inkG, inkB, alpha);
        if (gsTotal > 0 && heartPieces >= 0) {
            snprintf(buf, sizeof(buf), "Skulltula %d/%d  -  %s %d", gsGot, gsTotal,
                     MapViewText("Heart Pieces", "Kepingan Hati"), heartPieces);
        } else if (gsTotal > 0) {
            snprintf(buf, sizeof(buf), "Skulltula %d/%d", gsGot, gsTotal);
        } else {
            snprintf(buf, sizeof(buf), "Skulltula %d/100", gSaveContext.inventory.gsTokens);
        }
        MapViewTextFit(play, buf, cx0 + cw / 2 + 6, cy0 + 15, cw - 24, 54, dimR, dimG, dimB, alpha);
    }

    if (sMapViewListOpen) {
        s32 x0, y0, x1, y1;

        MapViewListRect(mode, &x0, &y0, &x1, &y1);
        MapViewParchment(play, x0, y0, x1, y1, alpha);
        MapViewTextFit(play, sMapViewDungeon ? MapViewText("Floors", "Lantai") : MapViewText("Regions", "Region"),
                       (x0 + x1) / 2, y0 + 3, x1 - x0 - 12, 72, inkR, inkG, inkB, alpha);
        for (i = 0; i < MapViewListCount(); i++) {
            s32 ry0 = y0 + 16 + i * 11;
            bool usable;
            bool selected;
            bool isCurrent = false;
            const char* label;
            char floorBuf[32];
            char countBuf[32];

            countBuf[0] = '\0';
            if (sMapViewDungeon) {
                InterfaceContext* interfaceCtx = &play->interfaceCtx;
                const char* floor = "?";

                usable = MapViewFloorAvailable(play, i);
                selected = (pauseCtx->dungeonMapSlot == i + 3);
                isCurrent = (VREG(30) == i);
                if (KaleidoScope_MapDataUsable(interfaceCtx) &&
                    gMapData->floorID[interfaceCtx->unk_25A][i] < ARRAY_COUNT(sMapViewFloorNames) &&
                    gMapData->floorID[interfaceCtx->unk_25A][i] != 0) {
                    floor = sMapViewFloorNames[gMapData->floorID[interfaceCtx->unk_25A][i]];
                }
                snprintf(floorBuf, sizeof(floorBuf), "%s%s", floor,
                         isCurrent ? MapViewText("  (Link)", "  (Link)") : "");
                label = usable ? floorBuf : "???";
            } else {
                s32 gsGot;
                s32 gsTotal;

                usable = pauseCtx->worldMapPoints[i] != 0;
                selected = (pauseCtx->cursorPoint[PAUSE_WORLD_MAP] == i);
                // The point nearest Link's current area is the current region.
                if (gSaveContext.worldMapArea >= 0 && gSaveContext.worldMapArea < 22 &&
                    sMapViewAreaGsArea[gSaveContext.worldMapArea] == sMapViewPointGsArea[i]) {
                    isCurrent = true;
                }
                label = usable ? MapViewPointName(i) : "???";
                if (usable) {
                    MapViewGsCounts(sMapViewPointGsArea[i], &gsGot, &gsTotal);
                    snprintf(countBuf, sizeof(countBuf), "%d/%d  HP %d", gsGot, gsTotal,
                             sMapViewPointHeartPieces[i]);
                }
            }
            if (i == sMapViewListIndex) {
                MapViewFill(play, x0 + 3, ry0, x1 - 3, ry0 + 11, 146, 104, 56, alpha);
            } else if (isCurrent) {
                MapViewFill(play, x0 + 3, ry0, x1 - 3, ry0 + 11, 196, 158, 96, (u8)(alpha * 200 / 255));
            }
            if (selected) {
                MapViewFill(play, x0 + 5, ry0 + 4, x0 + 9, ry0 + 9, 62, 42, 22, alpha);
            }
            if (!sMapViewDungeon && sMapViewWorldMarker && sMapViewWorldMarkerPoint == i) {
                // Destination flag at the row's right edge.
                MapViewFill(play, x1 - 12, ry0 + 3, x1 - 11, ry0 + 11, 200, 52, 40, alpha);
                MapViewFill(play, x1 - 11, ry0 + 3, x1 - 6, ry0 + 7, 200, 52, 40, alpha);
            }
            if (countBuf[0] != '\0') {
                // Region name left, collectible counts right.
                s32 nameW = KaleidoScope_FontWidthQ(label, -1, 58) / 4;

                KaleidoScope_FontDraw(play, label, -1, (x0 + 13) * 4, ry0 + 2, 58,
                                      (i == sMapViewListIndex) ? 255 : inkR, (i == sMapViewListIndex) ? 246 : inkG,
                                      (i == sMapViewListIndex) ? 222 : inkB, alpha);
                (void)nameW;
                MapViewTextFit(play, countBuf, x1 - 34, ry0 + 2, 52, 54,
                               (i == sMapViewListIndex) ? 255 : dimR, (i == sMapViewListIndex) ? 246 : dimG,
                               (i == sMapViewListIndex) ? 222 : dimB, alpha);
            } else if (usable) {
                MapViewTextFit(play, label, (x0 + x1) / 2 + 4, ry0 + 2, x1 - x0 - 24, 64,
                               (i == sMapViewListIndex) ? 255 : inkR, (i == sMapViewListIndex) ? 246 : inkG,
                               (i == sMapViewListIndex) ? 222 : inkB, alpha);
            } else {
                MapViewTextFit(play, label, (x0 + x1) / 2 + 4, ry0 + 2, x1 - x0 - 24, 64, dimR, dimG, dimB, alpha);
            }
        }
        // Footer: honest totals. Skulltula tokens are exact from the save;
        // Heart Pieces only track the current set of four in the save, so
        // the per-region numbers above are region totals, not collected.
        {
            s32 fy = y0 + 16 + MapViewListCount() * 11 + 2;
            s32 pieces = (s32)(((u32)gSaveContext.inventory.questItems & 0xF0000000u) >> 28);

            MapViewFill(play, x0 + 8, fy - 2, x1 - 8, fy - 1, 120, 88, 48, alpha);
            if (sMapViewDungeon) {
                s32 gsGot = 0;
                s32 gsTotal = 0;

                if (gSaveContext.mapIndex < 10) {
                    MapViewGsCounts(gSaveContext.mapIndex, &gsGot, &gsTotal);
                }
                snprintf(buf, sizeof(buf), "Skulltula %d/%d", gsGot, gsTotal);
            } else {
                snprintf(buf, sizeof(buf), "%s %d/100  -  %s %d/4", MapViewText("Skulltula", "Skulltula"),
                         gSaveContext.inventory.gsTokens, MapViewText("Heart Pieces", "Kepingan Hati"), pieces);
            }
            MapViewTextFit(play, buf, (x0 + x1) / 2, fy, x1 - x0 - 14, 54, dimR, dimG, dimB, alpha);
        }
    }
    // No vertical button column: pause is gamepad-only, and the parchment
    // +/-/flag/list squares read as touch buttons. Every action stays on
    // the gamepad (C-buttons + A) and is named in the strip below.

    // Hint strip: gamepad controls only. Position is named once (chip),
    // the selected region once (its label); this row never repeats them.
    {
        s32 x0, y0, x1, y1;

        MapViewStripRect(mode, &x0, &y0, &x1, &y1);
        if (sMapViewListOpen) {
            snprintf(buf, sizeof(buf), "%s %s  -  %s %s", RemakeHud_BindingLabel(BTN_A, "A"),
                     MapViewText("Go", "Ke sana"), RemakeHud_BindingLabel(BTN_B, "B"),
                     MapViewText("Close", "Tutup"));
        } else {
            // A Marker lives in the footer; repeating it here forced tiny text.
            snprintf(buf, sizeof(buf), "%s/%s %s  -  %s %s  -  %s %s  -  %d%%",
                     RemakeHud_BindingLabel(BTN_CUP, "C-Up"), RemakeHud_BindingLabel(BTN_CDOWN, "C-Down"),
                     MapViewText("Zoom", "Zoom"), RemakeHud_BindingLabel(BTN_CLEFT, "C-Left"),
                     sMapViewDungeon ? MapViewText("Floors", "Lantai") : MapViewText("Regions", "Region"),
                     RemakeHud_BindingLabel(BTN_CRIGHT, "C-Right"), MapViewText("Position", "Posisi"),
                     (s32)(sMapViewZoom * 100.0f + 0.5f));
        }
        {
            // Parchment sized to the text, centred: a full-width strip left
            // empty parchment covering the south of the map on wide screens.
            s32 textW = KaleidoScope_FontWidthQ(buf, -1, 80) / 4 + 22;
            s32 cx = (x0 + x1) / 2;
            s32 px0 = cx - textW / 2;
            s32 px1 = px0 + textW;
            if (px0 < x0) {
                px0 = x0;
            }
            if (px1 > x1) {
                px1 = x1;
            }
            MapViewParchment(play, px0, y0, px1, y1, (u8)(alpha * 205 / 255));
            MapViewTextFit(play, buf, cx, y0 + 3, x1 - x0 - 14, 80, inkR, inkG, inkB, alpha);
        }
    }

    gDPPipeSync(POLY_OPA_DISP++);
    CLOSE_DISPS(play->state.gfxCtx);
}

// ---------------------------------------------------------------------------------------------------------------
// Pins in map space. Drawn inside DrawWorldMap/DrawDungeonMap under the map
// matrix (zoom/pan included), sized inversely to zoom so they keep a
// constant screen size like a native map pin.
// ---------------------------------------------------------------------------------------------------------------
static void MapViewPinQuad(GraphicsContext* gfxCtx, f32 x0, f32 y0, f32 x1, f32 y1, u8 r, u8 g, u8 b, u8 a) {
    Vtx* vtx = Graph_Alloc(gfxCtx, 4 * sizeof(Vtx));
    s32 i;

    if (vtx == NULL) {
        return;
    }
    vtx[0].v.ob[0] = (s16)x0;
    vtx[0].v.ob[1] = (s16)y1;
    vtx[1].v.ob[0] = (s16)x1;
    vtx[1].v.ob[1] = (s16)y1;
    vtx[2].v.ob[0] = (s16)x0;
    vtx[2].v.ob[1] = (s16)y0;
    vtx[3].v.ob[0] = (s16)x1;
    vtx[3].v.ob[1] = (s16)y0;
    for (i = 0; i < 4; i++) {
        vtx[i].v.ob[2] = 0;
        vtx[i].v.flag = 0;
        vtx[i].v.tc[0] = 0;
        vtx[i].v.tc[1] = 0;
        vtx[i].v.cn[0] = r;
        vtx[i].v.cn[1] = g;
        vtx[i].v.cn[2] = b;
        vtx[i].v.cn[3] = a;
    }
    OPEN_DISPS(gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, r, g, b, a);
    gSPVertex(POLY_OPA_DISP++, vtx, 4, 0);
    gSP1Quadrangle(POLY_OPA_DISP++, 0, 2, 3, 1, 0);
    CLOSE_DISPS(gfxCtx);
}

// Pulsing diamond ring + dot: Link's position.
static void MapViewDrawLinkPin(PlayState* play, GraphicsContext* gfxCtx, f32 x, f32 y) {
    u8 alpha = (play->pauseCtx.alpha > 255) ? 255 : (u8)play->pauseCtx.alpha;
    f32 pulse = 1.0f + 0.25f * ((play->state.frames % 40) / 40.0f);
    f32 r = 7.0f * pulse / sMapViewZoom;
    f32 t = 1.6f / sMapViewZoom;
    f32 d = 2.2f / sMapViewZoom;
    s32 i;

    // Four diagonal bars forming the diamond outline.
    for (i = 0; i < 4; i++) {
        f32 sx = (i == 0 || i == 3) ? -1.0f : 1.0f;
        f32 sy = (i < 2) ? 1.0f : -1.0f;
        s32 step;

        for (step = 0; step < 5; step++) {
            f32 f = step / 5.0f;
            f32 px = x + sx * r * f;
            f32 py = y + sy * r * (1.0f - f);

            MapViewPinQuad(gfxCtx, px - t, py - t, px + t, py + t, 80, 255, 140, alpha);
        }
    }
    MapViewPinQuad(gfxCtx, x - d, y - d, x + d, y + d, 255, 255, 255, alpha);
    MapViewPinQuad(gfxCtx, x - d * 0.55f, y - d * 0.55f, x + d * 0.55f, y + d * 0.55f, 40, 200, 90, alpha);
}

// Destination flag: stem + pennant + ground dot.
static void MapViewDrawMarkerPin(PlayState* play, GraphicsContext* gfxCtx, f32 x, f32 y) {
    u8 alpha = (play->pauseCtx.alpha > 255) ? 255 : (u8)play->pauseCtx.alpha;
    f32 u = 1.0f / sMapViewZoom;

    MapViewPinQuad(gfxCtx, x - 0.8f * u, y, x + 0.8f * u, y + 11.0f * u, 255, 255, 255, alpha);
    MapViewPinQuad(gfxCtx, x + 0.8f * u, y + 6.5f * u, x + 8.5f * u, y + 11.0f * u, 255, 80, 60, alpha);
    MapViewPinQuad(gfxCtx, x - 2.4f * u, y - 1.2f * u, x + 2.4f * u, y + 1.2f * u, 255, 80, 60, alpha);
}

// Map Remake pause-map layer, drawn in map vertex space with the pins so it
// zooms/pans with the map: dark unexplored areas, procedural dungeon and
// warp icons, and the Navi story marker. Dungeon icons only appear for
// areas already visited and warp icons only for songs already learned, so
// the map never spoils a place Link has not found. All shapes are code-drawn
// quads; no Nintendo artwork is copied.
int MapRemake_PauseIconsOn(void);
int MapRemake_UnexploredDarkOn(void);
int MapRemake_NaviMarkerOn(void);
int MapRemake_NaviTargetArea(void);

// Dungeon doorway: gold frame, dark opening, stepped roof.
static void MapViewDrawDungeonIcon(GraphicsContext* gfxCtx, f32 x, f32 y, u8 alpha) {
    f32 u = 1.0f / sMapViewZoom;
    MapViewPinQuad(gfxCtx, x - 3.4f * u, y - 4.2f * u, x + 3.4f * u, y + 3.2f * u, 216, 184, 110, alpha);
    MapViewPinQuad(gfxCtx, x - 2.2f * u, y - 4.2f * u, x + 2.2f * u, y + 1.8f * u, 26, 22, 18, alpha);
    MapViewPinQuad(gfxCtx, x - 4.4f * u, y + 3.2f * u, x + 4.4f * u, y + 4.4f * u, 216, 184, 110, alpha);
    MapViewPinQuad(gfxCtx, x - 2.6f * u, y + 4.4f * u, x + 2.6f * u, y + 5.6f * u, 216, 184, 110, alpha);
    MapViewPinQuad(gfxCtx, x - 0.7f * u, y + 5.6f * u, x + 0.7f * u, y + 7.0f * u, 240, 214, 140, alpha);
}

// Warp pad: cyan diamond with a white core, like a song warp landing.
static void MapViewDrawWarpIcon(GraphicsContext* gfxCtx, f32 x, f32 y, u8 alpha) {
    f32 u = 1.0f / sMapViewZoom;
    s32 i;
    for (i = 0; i < 5; i++) {
        f32 w = (4.6f - (f32)i * 0.92f) * u;
        f32 yy = y + ((f32)i - 2.0f) * 1.7f * u;
        MapViewPinQuad(gfxCtx, x - w, yy - 0.85f * u, x + w, yy + 0.85f * u, 64, 214, 232, alpha);
    }
    MapViewPinQuad(gfxCtx, x - 1.3f * u, y - 1.3f * u, x + 1.3f * u, y + 1.3f * u, 255, 255, 255, alpha);
}

static void MapViewDrawMapRemakeLayer(PlayState* play, GraphicsContext* gfxCtx) {
    u8 alpha = (play->pauseCtx.alpha > 255) ? 255 : (u8)play->pauseCtx.alpha;
    s32 i;

    if (MapRemake_UnexploredDarkOn() && CVarGetInteger(CVAR_ENHANCEMENT("TabbedPauseMenu"), 0) == 0) {
        // Area box sizes from DrawWorldMap (same order as the centres).
        static const s16 sAreaW[22] = { 96, 32, 32, 48, 48, 32, 48, 32, 32, 32, 16,
                                        32, 32, 16, 32, 32, 32, 32, 32, 32, 16, 32 };
        static const s16 sAreaH[22] = { 59, 19, 13, 19, 38, 17, 38, 17, 13, 26, 16,
                                        26, 26, 16, 19, 17, 26, 13, 17, 17, 16, 17 };
        for (i = 0; i < 22; i++) {
            if (i == 20 || (gSaveContext.worldMapAreaData & gBitFlags[i])) {
                continue; // visited (or the unused slot) stays bright
            }
            // Soft fog over unexplored areas: three nested translucent
            // layers feather the edge instead of one hard grey rectangle
            // (which read as a glitch box over the vanilla clouds).
            {
                static const f32 sFogScale[3] = { 0.52f, 0.46f, 0.40f };
                static const u8 sFogAlpha[3] = { 26, 34, 42 };
                s32 layer;

                for (layer = 0; layer < 3; layer++) {
                    MapViewPinQuad(gfxCtx, sMapViewAreaCenterX[i] - sAreaW[i] * sFogScale[layer],
                                   sMapViewAreaCenterY[i] - sAreaH[i] * sFogScale[layer],
                                   sMapViewAreaCenterX[i] + sAreaW[i] * sFogScale[layer],
                                   sMapViewAreaCenterY[i] + sAreaH[i] * sFogScale[layer], 24, 30, 46,
                                   (u8)(alpha * sFogAlpha[layer] / 255));
                }
            }
        }
    }

    if (MapRemake_PauseIconsOn()) {
        // { worldMapArea, dx, dy } per dungeon entrance area.
        static const s8 sDungeonIcons[][3] = {
            { 4, -11, 0 },  // Deku Tree (Kokiri Forest)
            { 16, -11, 0 }, // Dodongo's Cavern (Death Mountain Trail)
            { 8, -11, 7 },  // Jabu-Jabu (Zora's Fountain)
            { 8, -11, -7 }, // Ice Cavern (Zora's Fountain)
            { 5, -11, 0 },  // Forest Temple (Sacred Forest Meadow)
            { 17, -11, 0 }, // Fire Temple (Death Mountain Crater)
            { 6, -11, 0 },  // Water Temple (Lake Hylia)
            { 11, -11, 0 }, // Spirit Temple (Desert Colossus)
            { 2, -11, 0 },  // Shadow Temple (Graveyard)
            { 1, -11, 0 },  // Bottom of the Well (Kakariko)
            { 12, -11, 0 }, // Gerudo Training Ground (Gerudo's Fortress)
            { 21, -11, 0 }, // Ganon's Castle
        };
        // { quest song, worldMapArea } per warp landing.
        static const s8 sWarpIcons[][2] = {
            { QUEST_SONG_MINUET, 5 },   // Sacred Forest Meadow
            { QUEST_SONG_BOLERO, 17 },  // Death Mountain Crater
            { QUEST_SONG_SERENADE, 6 }, // Lake Hylia
            { QUEST_SONG_REQUIEM, 11 }, // Desert Colossus
            { QUEST_SONG_NOCTURNE, 2 }, // Graveyard
            { QUEST_SONG_PRELUDE, 14 }, // Market (Temple of Time)
        };
        for (i = 0; i < (s32)ARRAY_COUNT(sDungeonIcons); i++) {
            s32 area = sDungeonIcons[i][0];
            if (gSaveContext.worldMapAreaData & gBitFlags[area]) {
                MapViewDrawDungeonIcon(gfxCtx, sMapViewAreaCenterX[area] + sDungeonIcons[i][1],
                                       sMapViewAreaCenterY[area] + sDungeonIcons[i][2], alpha);
            }
        }
        for (i = 0; i < (s32)ARRAY_COUNT(sWarpIcons); i++) {
            if (CHECK_QUEST_ITEM(sWarpIcons[i][0])) {
                s32 area = sWarpIcons[i][1];
                MapViewDrawWarpIcon(gfxCtx, sMapViewAreaCenterX[area] + 11, sMapViewAreaCenterY[area], alpha);
            }
        }
    }

    if (MapRemake_NaviMarkerOn()) {
        s32 target = MapRemake_NaviTargetArea();
        if (target >= 0 && target < 22) {
            // Pulsing Navi diamond above the objective area centre; when
            // Link is already there it rings his own pin instead.
            f32 x = sMapViewAreaCenterX[target];
            f32 y = sMapViewAreaCenterY[target] + ((target == gSaveContext.worldMapArea) ? 0.0f : 13.0f);
            f32 pulse = 1.0f + 0.30f * ((play->state.frames % 40) / 40.0f);
            f32 r = ((target == gSaveContext.worldMapArea) ? 11.0f : 6.0f) * pulse / sMapViewZoom;
            f32 t = 1.5f / sMapViewZoom;
            s32 k;
            for (k = 0; k < 4; k++) {
                f32 sx = (k == 0 || k == 3) ? -1.0f : 1.0f;
                f32 sy = (k < 2) ? 1.0f : -1.0f;
                s32 step;
                for (step = 0; step < 5; step++) {
                    f32 f = step / 5.0f;
                    MapViewPinQuad(gfxCtx, x + sx * r * f - t, y + sy * r * (1.0f - f) - t,
                                   x + sx * r * f + t, y + sy * r * (1.0f - f) + t, 140, 220, 255, alpha);
                }
            }
            if (target != gSaveContext.worldMapArea) {
                MapViewPinQuad(gfxCtx, x - 2.0f / sMapViewZoom, y - 2.0f / sMapViewZoom,
                               x + 2.0f / sMapViewZoom, y + 2.0f / sMapViewZoom, 255, 255, 255, alpha);
            }
        }
    }
}

void KaleidoScope_MapViewDrawWorldPins(PlayState* play, GraphicsContext* gfxCtx) {
    MapViewDrawMapRemakeLayer(play, gfxCtx);
    if (sMapViewWorldMarker) {
        MapViewDrawMarkerPin(play, gfxCtx, sMapViewWorldMarkerX, sMapViewWorldMarkerY);
    }
    if (gSaveContext.worldMapArea >= 0 && gSaveContext.worldMapArea < 22) {
        MapViewDrawLinkPin(play, gfxCtx, sMapViewAreaCenterX[gSaveContext.worldMapArea],
                           sMapViewAreaCenterY[gSaveContext.worldMapArea]);
    }
}

void KaleidoScope_MapViewDrawDungeonPins(PlayState* play, GraphicsContext* gfxCtx) {
    PauseContext* pauseCtx = &play->pauseCtx;
    s32 floor = VREG(30);

    if (sMapViewDungeonMarker && sMapViewDungeonMarkerMap == (s32)gSaveContext.mapIndex &&
        sMapViewDungeonMarkerSlot == pauseCtx->dungeonMapSlot) {
        MapViewDrawMarkerPin(play, gfxCtx, sMapViewDungeonMarkerX, sMapViewDungeonMarkerY);
    }
    // The pause dungeon map has no exact Link XY (the texture is static per
    // floor), so the pin sits beside the current floor's button: Link's
    // floor is unambiguous, and the chip names dungeon + floor.
    if (floor < 0) {
        floor = 0;
    } else if (floor > 7) {
        floor = 7;
    }
    MapViewDrawLinkPin(play, gfxCtx, -58.0f, 42.0f - floor * 14.0f);
}

// ---------------------------------------------------------------------------------------------------------------
// Gamepad: C-up/C-down zoom, C-left area list, C-right centre on Link,
// A/OK marker at the selected place, stick/D-pad pan while zoomed (the
// vanilla cursor stepping keeps the stick at zoom 1 and the D-pad when
// DPadOnPause is on at zoom 1). Runs before TabbedRemake/Touch input in
// KaleidoScope_Update so an open list owns B (close) instead of the save
// prompt, and consumed presses never reach the map draw's cursor stepping.
// ---------------------------------------------------------------------------------------------------------------
void KaleidoScope_MapViewUpdate(PlayState* play) {
    PauseContext* pauseCtx = &play->pauseCtx;
    Input* input = &play->state.input[0];
    s32 mode = KaleidoScope_TabbedRemakeEnabled() ? 1 : 0;
    bool focus;

    if (pauseCtx->state != 6 && pauseCtx->state != 7) {
        // Pause closed/opening: next open starts at the full map. The
        // destination marker deliberately survives.
        MapViewResetView();
        return;
    }
    if (pauseCtx->state != 6 || pauseCtx->unk_1E4 != 0 || pauseCtx->pageIndex != PAUSE_MAP ||
        QuestLog_IsOpen() || (TouchHud_GetState() & 1) != 0) {
        return;
    }
    // Focus is on the map itself, not the Tabbed sidebar / TabbedRemake rail, bar
    // or panel (those keep their own stick/D-pad/A/B meanings).
    focus = (mode == 1) ? KaleidoScope_TabbedRemakeMapInputActive() : (pauseCtx->cursorSpecialPos == 0);
    if (mode == 1 && !focus && !sMapViewListOpen) {
        // TabbedRemake rail/bar/panel own C-buttons there (item assignment schemes
        // read them); Tabbed sidebar focus has no C-button meaning, so zoom
        // stays available from it below.
        return;
    }

    if (sMapViewListOpen) {
        s32 dir = 0;

        if (CHECK_BTN_ALL(input->press.button, BTN_DUP) || pauseCtx->stickRelY > 30) {
            dir = -1;
        } else if (CHECK_BTN_ALL(input->press.button, BTN_DDOWN) || pauseCtx->stickRelY < -30) {
            dir = 1;
        }
        if (dir != 0) {
            sMapViewListIndex = (sMapViewListIndex + dir + MapViewListCount()) % MapViewListCount();
            MapViewSfx(NA_SE_SY_CURSOR);
        }
        if (CHECK_BTN_ALL(input->press.button, BTN_A)) {
            input->press.button &= ~BTN_A;
            input->cur.button &= ~BTN_A;
            MapViewListSelect(play, sMapViewListIndex, mode);
            sMapViewListOpen = false;
        } else if (CHECK_BTN_ALL(input->press.button, BTN_B) || CHECK_BTN_ALL(input->press.button, BTN_CLEFT)) {
            input->press.button &= ~(BTN_B | BTN_CLEFT);
            input->cur.button &= ~(BTN_B | BTN_CLEFT);
            sMapViewListOpen = false;
            MapViewSfx(NA_SE_SY_CANCEL);
        }
        // The list owns navigation while open: the map cursor must not step
        // underneath it in the draw.
        pauseCtx->stickRelX = 0;
        pauseCtx->stickRelY = 0;
        input->press.button &= ~(BTN_DUP | BTN_DDOWN | BTN_DLEFT | BTN_DRIGHT);
        return;
    }

    if (CHECK_BTN_ALL(input->press.button, BTN_CUP)) {
        input->press.button &= ~BTN_CUP;
        MapViewZoomStep(1, mode);
        MapViewSfx(NA_SE_SY_CURSOR);
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_CDOWN)) {
        input->press.button &= ~BTN_CDOWN;
        MapViewZoomStep(-1, mode);
        MapViewSfx(NA_SE_SY_CURSOR);
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_CLEFT)) {
        input->press.button &= ~BTN_CLEFT;
        sMapViewListOpen = true;
        sMapViewListIndex = sMapViewDungeon ? (pauseCtx->dungeonMapSlot - 3)
                                            : pauseCtx->cursorPoint[PAUSE_WORLD_MAP];
        if (sMapViewListIndex < 0 || sMapViewListIndex >= MapViewListCount()) {
            sMapViewListIndex = 0;
        }
        MapViewSfx(NA_SE_SY_CURSOR);
        return;
    }
    if (CHECK_BTN_ALL(input->press.button, BTN_CRIGHT)) {
        input->press.button &= ~BTN_CRIGHT;
        MapViewCenterOnLink(mode);
    }
    if (focus && CHECK_BTN_ALL(input->press.button, BTN_A)) {
        // A/OK on the map places/clears the marker at the selected place.
        // Consumed so no vanilla handler also reacts to the same press.
        input->press.button &= ~BTN_A;
        input->cur.button &= ~BTN_A;
        MapViewToggleMarkerAtCursor(play);
    }

    if (focus && sMapViewZoom > 1.01f) {
        // Stick pans (dragging the map with the stick direction), D-pad
        // pans in steps. Both are consumed so the draw does not also step
        // the point/floor cursor; tap the list or zoom back out to step.
        f32 panX = 0.0f;
        f32 panY = 0.0f;

        if (pauseCtx->stickRelX > 12 || pauseCtx->stickRelX < -12) {
            panX = -pauseCtx->stickRelX * 0.045f; // stick right = view right = map left
        }
        if (pauseCtx->stickRelY > 12 || pauseCtx->stickRelY < -12) {
            panY = pauseCtx->stickRelY * 0.045f; // stick up = view up = map down
        }
        if (CHECK_BTN_ALL(input->cur.button, BTN_DLEFT)) {
            panX += 2.2f;
        }
        if (CHECK_BTN_ALL(input->cur.button, BTN_DRIGHT)) {
            panX -= 2.2f;
        }
        if (CHECK_BTN_ALL(input->cur.button, BTN_DUP)) {
            panY += 2.2f;
        }
        if (CHECK_BTN_ALL(input->cur.button, BTN_DDOWN)) {
            panY -= 2.2f;
        }
        if (panX != 0.0f || panY != 0.0f) {
            sMapViewPanX += panX;
            sMapViewPanY += panY;
            MapViewClampPan();
            pauseCtx->stickRelX = 0;
            pauseCtx->stickRelY = 0;
            input->press.button &= ~(BTN_DUP | BTN_DDOWN | BTN_DLEFT | BTN_DRIGHT);
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Touch: one/two-pointer gesture on the Map page. Tap a button, list row or
// the map itself (place/select/clear marker); drag pans while zoomed;
// pinch zooms around the centroid. Events outside the map UI (tab bar,
// sidebar, TabbedRemake rail/hints) are not consumed, so the existing Tabbed/TabbedRemake
// gesture handling (tab swipe, sidebar taps, Back/OK) keeps working.
// Returns true when the event was consumed.
// ---------------------------------------------------------------------------------------------------------------
static s32 sMapViewPtrId[2] = { -1, -1 };
static f32 sMapViewPtrX[2];
static f32 sMapViewPtrY[2];
static f32 sMapViewDownX;
static f32 sMapViewDownY;
static f32 sMapViewMaxDev;
static bool sMapViewPinching = false;
static f32 sMapViewPinchDist = 0.0f;
static bool sMapViewDragging = false;

static bool MapViewInRect(f32 x, f32 y, s32 x0, s32 y0, s32 x1, s32 y1) {
    return x >= x0 && x < x1 && y >= y0 && y < y1;
}

// Is this point on MapView's own UI or the map area (vs tab bar / sidebar /
// TabbedRemake rail and hints, which belong to the existing handlers)?
static bool MapViewOwnsPoint(s32 mode, f32 x, f32 y) {
    s32 left = OTRGetRectDimensionFromLeftEdge(0);
    s32 right = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);
    s32 x0, y0, x1, y1;

    if (sMapViewListOpen) {
        MapViewListRect(mode, &x0, &y0, &x1, &y1);
        return true; // tap outside closes, tap inside selects: both ours
    }
    if (mode == 1) {
        // TabbedRemake content frame, minus the A/B hints row below it.
        return x >= left + 12 && x < right - 12 && y >= 38 && y < 204;
    }
    // Tabbed: right of the sidebar, below the tab bar.
    return x >= 108 && y >= 26 && y < 218;
}

static void MapViewScreenToMap(s32 mode, f32 x, f32 y, f32* mapX, f32* mapY) {
    f32 cx;
    f32 cy;

    MapViewMapCenter(&cx, &cy);
    *mapX = cx + (x - MapViewCenterX(mode) - sMapViewPanX) / (MAPVIEW_K * sMapViewZoom);
    *mapY = cy - (y - MAPVIEW_CENTER_Y - sMapViewPanY) / (MAPVIEW_K * sMapViewZoom);
    if (!sMapViewDungeon && CVarGetInteger(CVAR_ENHANCEMENT("MirroredWorld"), 0) != 0) {
        *mapX = 2.0f * cx - *mapX;
    }
}

static void MapViewTapMap(PlayState* play, s32 mode, f32 x, f32 y) {
    PauseContext* pauseCtx = &play->pauseCtx;
    f32 mapX;
    f32 mapY;

    MapViewScreenToMap(mode, x, y, &mapX, &mapY);
    if (sMapViewDungeon) {
        // Tap near the existing marker on this floor clears it; anywhere
        // else on the dungeon image (re)places it.
        if (sMapViewDungeonMarker && sMapViewDungeonMarkerMap == (s32)gSaveContext.mapIndex &&
            sMapViewDungeonMarkerSlot == pauseCtx->dungeonMapSlot) {
            f32 dx = mapX - sMapViewDungeonMarkerX;
            f32 dy = mapY - sMapViewDungeonMarkerY;

            if (dx * dx + dy * dy < 100.0f) {
                MapViewClearMarker();
                MapViewSfx(NA_SE_SY_CANCEL);
                return;
            }
        }
        if (mapX < -40.0f || mapX > 64.0f || mapY < -61.0f || mapY > 32.0f) {
            return; // outside the dungeon image (floor buttons keep vanilla taps)
        }
        sMapViewDungeonMarker = true;
        sMapViewDungeonMarkerX = mapX;
        sMapViewDungeonMarkerY = mapY;
        sMapViewDungeonMarkerMap = (s32)gSaveContext.mapIndex;
        sMapViewDungeonMarkerSlot = pauseCtx->dungeonMapSlot;
        MapViewSfx(NA_SE_SY_DECIDE);
        return;
    }
    if (mapX < -112.0f || mapX > 112.0f || mapY < -81.0f || mapY > 62.0f) {
        return;
    }
    if (sMapViewWorldMarker) {
        f32 dx = mapX - sMapViewWorldMarkerX;
        f32 dy = mapY - sMapViewWorldMarkerY;

        if (dx * dx + dy * dy < 100.0f) {
            MapViewClearMarker();
            MapViewSfx(NA_SE_SY_CANCEL);
            return;
        }
    }
    // Near a visited place: select it and mark it in one tap. Elsewhere:
    // a free marker exactly where tapped.
    {
        s32 best = -1;
        f32 bestDist = 196.0f; // within 14 map units
        s32 i;

        for (i = 0; i < 12; i++) {
            f32 dx;
            f32 dy;
            f32 dist;

            if (pauseCtx->worldMapPoints[i] == 0) {
                continue;
            }
            dx = mapX - sMapViewPointX[i];
            dy = mapY - sMapViewPointY[i];
            dist = dx * dx + dy * dy;
            if (dist < bestDist) {
                bestDist = dist;
                best = i;
            }
        }
        sMapViewWorldMarker = true;
        if (best >= 0) {
            sMapViewWorldMarkerX = sMapViewPointX[best];
            sMapViewWorldMarkerY = sMapViewPointY[best];
            sMapViewWorldMarkerPoint = best;
            pauseCtx->cursorSpecialPos = 0;
            pauseCtx->cursorPoint[PAUSE_WORLD_MAP] = (s16)best;
            pauseCtx->cursorItem[PAUSE_MAP] = (u16)best;
            pauseCtx->cursorSlot[PAUSE_MAP] = (s16)(best + 0x1F);
            pauseCtx->nameDisplayTimer = 0;
        } else {
            sMapViewWorldMarkerX = mapX;
            sMapViewWorldMarkerY = mapY;
            sMapViewWorldMarkerPoint = -1;
        }
        MapViewSfx(NA_SE_SY_DECIDE);
    }
}

static bool MapViewTap(PlayState* play, s32 mode, f32 x, f32 y) {
    s32 x0, y0, x1, y1;
    s32 i;

    if (sMapViewListOpen) {
        MapViewListRect(mode, &x0, &y0, &x1, &y1);
        if (MapViewInRect(x, y, x0, y0, x1, y1)) {
            s32 row = (s32)((y - (y0 + 16)) / 11);

            if (row >= 0 && row < MapViewListCount()) {
                sMapViewListIndex = row;
                MapViewListSelect(play, row, mode);
                sMapViewListOpen = false;
            }
        } else {
            sMapViewListOpen = false;
            MapViewSfx(NA_SE_SY_CANCEL);
        }
        return true;
    }
    // The button column is not drawn (gamepad-only pause); its old rects
    // must not remain invisible tap targets either.
    for (i = 0; i < 0; i++) {
        MapViewButtonRect(mode, i, &x0, &y0, &x1, &y1);
        if (MapViewInRect(x, y, x0 - 2, y0 - 2, x1 + 2, y1 + 2)) {
            switch (i) {
                case 0:
                    MapViewZoomStep(1, mode);
                    MapViewSfx(NA_SE_SY_CURSOR);
                    break;
                case 1:
                    MapViewZoomStep(-1, mode);
                    MapViewSfx(NA_SE_SY_CURSOR);
                    break;
                case 2:
                    MapViewCenterOnLink(mode);
                    break;
                case 3:
                    if (MapViewMarkerActive()) {
                        MapViewClearMarker();
                        MapViewSfx(NA_SE_SY_CANCEL);
                    } else {
                        MapViewToggleMarkerAtCursor(play);
                    }
                    break;
                default:
                    sMapViewListOpen = true;
                    sMapViewListIndex = sMapViewDungeon ? (play->pauseCtx.dungeonMapSlot - 3)
                                                        : play->pauseCtx.cursorPoint[PAUSE_WORLD_MAP];
                    if (sMapViewListIndex < 0 || sMapViewListIndex >= MapViewListCount()) {
                        sMapViewListIndex = 0;
                    }
                    MapViewSfx(NA_SE_SY_CURSOR);
                    break;
            }
            return true;
        }
    }
    MapViewTapMap(play, mode, x, y);
    return true;
}

// Returns 0 = not consumed, 1 = consumed, 2/3 = horizontal swipe at zoom 1
// (left/right) for the caller's tab-switch handling.
s32 KaleidoScope_MapViewPointer(PlayState* play, s32 mode, f32 x, f32 y, s32 phase, s32 pointerId) {
    PauseContext* pauseCtx = &play->pauseCtx;
    s32 slot;

    if (pauseCtx->state != 6 || pauseCtx->unk_1E4 != 0 || pauseCtx->pageIndex != PAUSE_MAP) {
        sMapViewPtrId[0] = sMapViewPtrId[1] = -1;
        sMapViewPinching = false;
        sMapViewDragging = false;
        return 0;
    }
    if (phase == 0) { // down
        if (sMapViewPtrId[0] < 0) {
            if (!MapViewOwnsPoint(mode, x, y)) {
                return 0;
            }
            sMapViewPtrId[0] = pointerId;
            sMapViewPtrX[0] = x;
            sMapViewPtrY[0] = y;
            sMapViewDownX = x;
            sMapViewDownY = y;
            sMapViewMaxDev = 0.0f;
            sMapViewDragging = false;
            return 1;
        }
        if (sMapViewPtrId[1] < 0 && pointerId != sMapViewPtrId[0]) {
            f32 dx;
            f32 dy;

            sMapViewPtrId[1] = pointerId;
            sMapViewPtrX[1] = x;
            sMapViewPtrY[1] = y;
            dx = sMapViewPtrX[0] - x;
            dy = sMapViewPtrY[0] - y;
            sMapViewPinchDist = sqrtf(dx * dx + dy * dy);
            sMapViewPinching = sMapViewPinchDist > 8.0f;
            sMapViewDragging = false;
            return 1;
        }
        return 1; // extra fingers on the map are swallowed, not tab swipes
    }
    slot = (pointerId == sMapViewPtrId[0]) ? 0 : (pointerId == sMapViewPtrId[1]) ? 1 : -1;
    if (slot < 0) {
        return 0;
    }
    if (phase == 1) { // move
        f32 dx = x - sMapViewPtrX[slot];
        f32 dy = y - sMapViewPtrY[slot];

        sMapViewPtrX[slot] = x;
        sMapViewPtrY[slot] = y;
        if (sMapViewPinching && sMapViewPtrId[0] >= 0 && sMapViewPtrId[1] >= 0) {
            f32 ddx = sMapViewPtrX[0] - sMapViewPtrX[1];
            f32 ddy = sMapViewPtrY[0] - sMapViewPtrY[1];
            f32 dist = sqrtf(ddx * ddx + ddy * ddy);

            if (dist > 8.0f && sMapViewPinchDist > 8.0f) {
                MapViewSetZoom(sMapViewZoom * (dist / sMapViewPinchDist),
                               (sMapViewPtrX[0] + sMapViewPtrX[1]) * 0.5f,
                               (sMapViewPtrY[0] + sMapViewPtrY[1]) * 0.5f, mode);
                sMapViewPinchDist = dist;
            }
            return 1;
        }
        if (slot == 0) {
            f32 devX = x - sMapViewDownX;
            f32 devY = y - sMapViewDownY;
            f32 dev = sqrtf(devX * devX + devY * devY);

            if (dev > sMapViewMaxDev) {
                sMapViewMaxDev = dev;
            }
            if (sMapViewZoom > 1.01f && sMapViewMaxDev > 6.0f) {
                // Drag pans the map with the finger.
                sMapViewDragging = true;
                sMapViewPanX += dx;
                sMapViewPanY += dy;
                MapViewClampPan();
            }
        }
        return 1;
    }
    // up / cancel
    {
        bool wasPinching = sMapViewPinching;
        bool wasDragging = sMapViewDragging;

        sMapViewPtrId[slot] = -1;
        if (sMapViewPtrId[0] < 0 && sMapViewPtrId[1] < 0) {
            f32 dx = x - sMapViewDownX;
            f32 dy = y - sMapViewDownY;

            sMapViewPinching = false;
            sMapViewDragging = false;
            if (phase == 2 && !wasPinching && !wasDragging && sMapViewZoom <= 1.01f && !sMapViewListOpen &&
                (dx >= 40.0f || dx <= -40.0f) && (dx >= 2.0f * dy || dx <= -2.0f * dy) &&
                (dx >= -2.0f * dy || dx <= 2.0f * dy)) {
                // Tab swipe from the map at zoom 1, same thresholds as the
                // Tabbed/TabbedRemake gesture handlers.
                if ((dx < 0.0f ? -dx : dx) >= 2.0f * (dy < 0.0f ? -dy : dy)) {
                    return (dx < 0.0f) ? 2 : 3;
                }
            }
            if (phase == 2 && !wasPinching && !wasDragging && sMapViewMaxDev <= 14.0f) {
                MapViewTap(play, mode, sMapViewDownX, sMapViewDownY);
            }
        } else if (wasPinching) {
            // One pinch finger lifted: the other must not become a tap/drag.
            sMapViewMaxDev = 999.0f;
            sMapViewDragging = true;
        }
        return 1;
    }
}
