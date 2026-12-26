#include "file_choose.h"

#include <string.h>
#include "soh/Fleet/FleetRuntimeBridge.h"
#include "soh/Fleet/FleetGame.h"
#include <stdio.h>

#include "textures/title_static/title_static.h"
#include "textures/parameter_static/parameter_static.h"
#include <textures/icon_item_static/icon_item_static.h>
#include <textures/icon_item_24_static/icon_item_24_static.h>
#include <textures/icon_item_dungeon_static/icon_item_dungeon_static.h>
#include <textures/parameter_static/parameter_static.h>
#include "textures/message_static/message_static.h"
#include "soh/frame_interpolation.h"
#include <soh/GameVersions.h>
#include "objects/object_mag/object_mag.h"
#include "objects/gameplay_keep/gameplay_keep.h"
#include "soh_assets.h"
#include "soh/Enhancements/boss-rush/BossRush.h"
#include "soh/Enhancements/speedrun/Speedrun.h"
#include "soh/Enhancements/FileSelectEnhancements.h"
#include "soh/Enhancements/game-interactor/GameInteractor_Hooks.h"
#include <assert.h>
#include "z64save.h"
#include "variables.h"
#include "soh/SaveManager.h"
#include "soh/OTRGlobals.h"
#include "soh/ResourceManagerHelpers.h"
#include "soh/ShipUtils.h"
#include "soh/ModApi/ModQuests/ModQuests.h"
#include <libultraship/bridge/consolevariablebridge.h>

// Controller icon style (RemakeControlsOverlay.cpp)
int RemakeHud_Style(void);
int RemakeHud_IconsActive(void);
int RemakeHud_Icon(int kind, int x, int y, int size, int alpha);
int RemakeHud_Text(const char* text, int x, int y, int height, int alpha, int r, int g, int b);
void RemakeHud_BeginFrame(void);
// HD vector layer (RemakeControlsOverlay.cpp): queued in 320x240 units,
// rasterized at the real window resolution.
void RemakeFs_Begin(void);
void RemakeFs_Rect(float x0, float y0, float x1, float y1, float radius, int r, int g, int b, int a);
void RemakeFs_Border(float x0, float y0, float x1, float y1, float radius, int r, int g, int b, int a);
void RemakeFs_Tri(float x0, float y0, float x1, float y1, float x2, float y2, int r, int g, int b, int a);
void RemakeFs_Circle(float cx, float cy, float radius, int filled, int r, int g, int b, int a);
void RemakeFs_Line(float x0, float y0, float x1, float y1, float width, int r, int g, int b, int a);
void RemakeFs_Text(const char* text, float x, float y, float height, int align, int r, int g, int b, int a);
float RemakeFs_TextWidth(const char* text, float height);
#include "soh/Enhancements/controls/TouchHud.h"

static bool FileChoose_RemakeMode(FileChooseContext* this);
static bool FileChoose_Interactive(FileChooseContext* this);
// Selected options row (FS_SETTING_*), one static per nameset file.
int FileChoose_OptionsSelectedSettingPAL(void);
int FileChoose_OptionsSelectedSettingNES(void);
void FileChoose_OptionsSetSettingPAL(int row);
void FileChoose_OptionsSetSettingNES(int row);

#define MIN_QUEST (ResourceMgr_GameHasOriginal() ? QUEST_NORMAL : QUEST_MASTER)
// SOH [Unbound] mod quest i is quest QUEST_MOD + i
#define MAX_QUEST (ModQuests_Count() > 0 ? QUEST_MOD + (s8)ModQuests_Count() - 1 : QUEST_SPEEDRUN_MASTER)

// #region SOH [Enhancement] - Hide Quest Modes
// Step from quest in the given direction (1 or -1) to the next visible quest, wrapping around at the ends
static s8 NextVisibleQuest(s8 quest, s8 dir) {
    // Try each quest at most once, so this can't loop forever if every quest is hidden
    for (int32_t tries = MAX_QUEST - MIN_QUEST + 1; tries > 0; --tries) {
        quest += dir;
        if (quest > MAX_QUEST) {
            quest = MIN_QUEST;
        } else if (quest < MIN_QUEST) {
            quest = MAX_QUEST;
        }
        if (!SohFileSelect_IsQuestHidden(quest)) {
            break;
        }
    }

    return quest;
}
// #endregion

void Sram_InitDebugSave(void);
void Sram_InitBossRushSave();

void FileChoose_DrawTextureI8(GraphicsContext* gfxCtx, const void* texture, s16 texWidth, s16 texHeight, s16 rectLeft,
                              s16 rectTop, s16 rectWidth, s16 rectHeight, s16 dsdx, s16 dtdy) {
    OPEN_DISPS(gfxCtx);
    gDPLoadTextureBlock(POLY_OPA_DISP++, texture, G_IM_FMT_I, G_IM_SIZ_8b, texWidth, texHeight, 0,
                        G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                        G_TX_NOLOD);

    gSPTextureRectangle(POLY_OPA_DISP++, rectLeft << 2, rectTop << 2, (rectLeft + rectWidth) << 2,
                        (rectTop + rectHeight) << 2, G_TX_RENDERTILE, 0, 0, dsdx, dtdy);

    CLOSE_DISPS(gfxCtx);
}

void FileChoose_DrawImageRGBA32(GraphicsContext* gfxCtx, s16 centerX, s16 centerY, const char* source, u32 width,
                                u32 height) {
    u8* curTexture;
    s32 textureCount;
    u32 rectLeft;
    u32 rectTop;
    u32 textureHeight;
    s32 remainingSize;
    s32 textureSize;
    s32 pad;
    s32 i;

    OPEN_DISPS(gfxCtx);

    rectLeft = centerX - (width / 2);
    rectTop = centerY - (height / 2);

    gDPSetTileCustom(POLY_OPA_DISP++, G_IM_FMT_RGBA, G_IM_SIZ_32b, width, height, 0, G_TX_NOMIRROR | G_TX_CLAMP,
                     G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);

    gDPSetTextureImage(POLY_OPA_DISP++, G_IM_FMT_RGBA, G_IM_SIZ_32b, width, source);

    gDPLoadSync(POLY_OPA_DISP++);
    gDPLoadTile(POLY_OPA_DISP++, G_TX_LOADTILE, 0, 0, (width - 1) << 2, (height - 1) << 2);

    gSPTextureRectangle(POLY_OPA_DISP++, rectLeft << 2, rectTop << 2, (rectLeft + (s32)width) << 2,
                        (rectTop + height) << 2, G_TX_RENDERTILE, 0, 0, 1 << 10, 1 << 10);
    CLOSE_DISPS(gfxCtx);
}

// Same image scaled into a dstWidth x dstHeight rect centred at (centerX, centerY).
static void FileChoose_DrawImageRGBA32Scaled(GraphicsContext* gfxCtx, s16 centerX, s16 centerY, const char* source,
                                             u32 width, u32 height, s32 dstWidth, s32 dstHeight) {
    OPEN_DISPS(gfxCtx);
    // Point sampling keeps the scaled quest logo crisp instead of bilinear-blurred.
    gDPSetTextureFilter(POLY_OPA_DISP++, G_TF_POINT);
    gDPSetTileCustom(POLY_OPA_DISP++, G_IM_FMT_RGBA, G_IM_SIZ_32b, width, height, 0, G_TX_NOMIRROR | G_TX_CLAMP,
                     G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
    gDPSetTextureImage(POLY_OPA_DISP++, G_IM_FMT_RGBA, G_IM_SIZ_32b, width, source);
    gDPLoadSync(POLY_OPA_DISP++);
    gDPLoadTile(POLY_OPA_DISP++, G_TX_LOADTILE, 0, 0, (width - 1) << 2, (height - 1) << 2);
    gSPTextureRectangle(POLY_OPA_DISP++, (centerX - dstWidth / 2) << 2, (centerY - dstHeight / 2) << 2,
                        (centerX - dstWidth / 2 + dstWidth) << 2, (centerY - dstHeight / 2 + dstHeight) << 2,
                        G_TX_RENDERTILE, 0, 0, (s32)(width * 1024 / dstWidth), (s32)(height * 1024 / dstHeight));
    CLOSE_DISPS(gfxCtx);
}

void FileChoose_DrawTextRec(GraphicsContext* gfxCtx, s32 r, s32 g, s32 b, s32 a, f32 x, f32 y, f32 z, s32 s, s32 t,
                            f32 dx, f32 dy) {
    f32 unk;
    s32 ulx, uly, lrx, lry;
    f32 w, h;
    s32 dsdx, dtdy;

    OPEN_DISPS(gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, r, g, b, a);

    w = 8.0f * z;
    h = 12.0f * z;
    unk = (1.0f / z) * 1024;
    dsdx = unk * dx;
    dtdy = dy * unk;

    ulx = (x - w) * 4.0f;
    uly = (y - h) * 4.0f;
    lrx = (x + w) * 4.0f;
    lry = (y + h) * 4.0f;
    gSPTextureRectangle(POLY_OPA_DISP++, ulx, uly, lrx, lry, G_TX_RENDERTILE, s, t, dsdx, dtdy);
    CLOSE_DISPS(gfxCtx);
}

static s16 sUnused = 106;

static s16 sScreenFillAlpha = 255;

static Gfx sScreenFillSetupDL[] = {
    gsDPPipeSync(),
    gsSPClearGeometryMode(G_ZBUFFER | G_SHADE | G_CULL_BOTH | G_FOG | G_LIGHTING | G_TEXTURE_GEN |
                          G_TEXTURE_GEN_LINEAR | G_LOD | G_SHADING_SMOOTH),
    gsDPSetOtherMode(G_AD_DISABLE | G_CD_MAGICSQ | G_CK_NONE | G_TC_FILT | G_TF_BILERP | G_TT_NONE | G_TL_TILE |
                         G_TD_CLAMP | G_TP_NONE | G_CYC_1CYCLE | G_PM_1PRIMITIVE,
                     G_AC_NONE | G_ZS_PIXEL | G_RM_CLD_SURF | G_RM_CLD_SURF2),
    gsDPSetCombineMode(G_CC_PRIMITIVE, G_CC_PRIMITIVE),
    gsSPEndDisplayList(),
};

static s16 sFileInfoBoxPartWidths[] = { 36, 36, 36, 36, 24 };

s16 sWindowContentColors[2][3] = {
    { 100, 150, 255 }, // blue
    { 100, 100, 100 }, // gray
};

static int FileChoose_IsSaveCompatible(const SaveFileMetaInfo* restrict meta) {
    bool valid = true;
    if (meta->requiresMasterQuest) {
        valid = valid && ResourceMgr_GameHasMasterQuest();
    }
    if (meta->requiresOriginal) {
        valid = valid && ResourceMgr_GameHasOriginal();
    }
    return valid && ModQuests_CanOpenFile(meta->modQuest);
}

// SOH [Unbound] a mod quest's file plays as Original Quest and remembers its quest
static void FileChoose_ChooseQuest(FileChooseContext* this) {
    s8 quest = this->questType[this->buttonIndex];

    if (quest >= QUEST_MOD) {
        gSaveContext.ship.quest.id = QUEST_NORMAL;
        ModQuests_ChooseModQuest(quest - QUEST_MOD);
        return;
    }
    gSaveContext.ship.quest.id = quest;
    ModQuests_ChooseGameQuest();
}

static s16 FileChoose_GetTextLineWidth(const char* text) {
    s16 width = 0;

    for (const char* character = text; *character != '\0'; character++) {
        width += (s16)(Ship_GetCharFontWidth(*character) * (R_TEXT_CHAR_SCALE / 100.0f));
    }
    return width;
}

// SOH [Unbound] a mod quest's 160x160 logo, or the Ocarina of Time logo with the quest's name under it
static void FileChoose_DrawModQuestLogo(FileChooseContext* this, u32 index, s16 dy) {
    const char* logo = ModQuests_GetLogo(index);
    const char* name = ModQuests_GetName(index);

    OPEN_DISPS(this->state.gfxCtx);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, this->logoAlpha);
    CLOSE_DISPS(this->state.gfxCtx);

    if (logo != NULL) {
        FileChoose_DrawImageRGBA32(this->state.gfxCtx, 160, 135 + dy, logo, 160, 160);
        return;
    }
    FileChoose_DrawTextureI8(this->state.gfxCtx, gTitleTheLegendOfTextTex, 72, 8, 156, 108 + dy, 72, 8, 1024, 1024);
    FileChoose_DrawTextureI8(this->state.gfxCtx, gTitleOcarinaOfTimeTMTextTex, 96, 8, 154, 163 + dy, 96, 8, 1024, 1024);
    FileChoose_DrawImageRGBA32(this->state.gfxCtx, 160, 135 + dy, gTitleZeldaShieldLogoTex, 160, 160);
    Interface_DrawTextLine(this->state.gfxCtx, (char*)name, 160 - FileChoose_GetTextLineWidth(name) / 2, 176 + dy, 255, 255,
                           255, this->logoAlpha, 1.0f, true);
}

void FileChoose_SetView(FileChooseContext* this, f32 eyeX, f32 eyeY, f32 eyeZ) {
    Vec3f eye;
    Vec3f lookAt;
    Vec3f up;

    lookAt.x = lookAt.y = lookAt.z = 0.0f;
    up.x = up.z = 0.0f;

    eye.x = eyeX;
    eye.y = eyeY;
    eye.z = eyeZ;

    up.y = 1.0f;

    func_800AA358(&this->view, &eye, &lookAt, &up);
    func_800AAA50(&this->view, 0x7F);
}

Gfx* FileChoose_QuadTextureIA8(Gfx* gfx, void* texture, s16 width, s16 height, s16 point) {
    gDPLoadTextureBlock(gfx++, texture, G_IM_FMT_IA, G_IM_SIZ_8b, width, height, 0, G_TX_NOMIRROR | G_TX_WRAP,
                        G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);

    gSP1Quadrangle(gfx++, point, point + 2, point + 3, point + 1, 0);

    return gfx;
}

void FileChoose_InitModeUpdate(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;

    if (this->menuMode == FS_MENU_MODE_INIT) {
        this->menuMode = FS_MENU_MODE_CONFIG;
        this->configMode = CM_FADE_IN_START;
        this->nextTitleLabel = FS_TITLE_OPEN_FILE;
    }
}

void FileChoose_InitModeDraw(GameState* thisx) {
}

/**
 * Fade in the menu window and title label.
 * If a file is occupied fade in the name, name box, and connector.
 * Fade in the copy erase and options button according to the window alpha.
 */
void FileChoose_FadeInMenuElements(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    s16 i;

    this->titleAlpha[0] += VREG(1);
    this->windowAlpha += VREG(2);

    for (i = 0; i < 3; i++) {
        this->fileButtonAlpha[i] = this->windowAlpha;

        if (Save_GetSaveMetaInfo(i)->valid) {
            this->nameBoxAlpha[i] = this->nameAlpha[i] = this->windowAlpha;
            this->connectorAlpha[i] += VREG(1);
            if (this->connectorAlpha[i] >= 255) {
                this->connectorAlpha[i] = 255;
            }
        }
    }

    this->actionButtonAlpha[FS_BTN_ACTION_COPY] = this->actionButtonAlpha[FS_BTN_ACTION_ERASE] =
        this->optionButtonAlpha = this->windowAlpha;
}

/**
 * Converts a numerical value to ones-tens-hundreds digits
 */
void FileChoose_SplitNumber(u16 value, s16* hundreds, s16* tens, s16* ones) {
    *hundreds = 0;
    *tens = 0;
    *ones = value;

    while (true) {
        if ((*ones - 100) < 0) {
            break;
        }
        (*hundreds)++;
        *ones -= 100;
    }

    while (true) {
        if ((*ones - 10) < 0) {
            break;
        }
        (*tens)++;
        *ones -= 10;
    }
}

/**
 * Reduce the alpha of the black screen fill to create a fade in effect.
 * Additionally, slide the window from the right to the center of the screen.
 * Update function for `CM_FADE_IN_START`
 */
void FileChoose_StartFadeIn(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;

    FileChoose_FadeInMenuElements(&this->state);
    sScreenFillAlpha -= 40;
    this->windowPosX -= 20;

    if (this->windowPosX <= -94) {
        this->windowPosX = -94;
        this->configMode = CM_FADE_IN_END;
        sScreenFillAlpha = 0;
    }
}

/**
 * Finish fading in the remaining menu elements.
 * Fade in the controls text at the bottom of the screen.
 * Update function for `CM_FADE_IN_END`
 */
void FileChoose_FinishFadeIn(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;

    this->controlsAlpha += VREG(1);
    FileChoose_FadeInMenuElements(&this->state);

    if (this->titleAlpha[0] >= 255) {
        this->titleAlpha[0] = 255;
        this->controlsAlpha = 255;
        this->windowAlpha = 200;
        this->configMode = CM_MAIN_MENU;
        GameInteractor_ExecuteOnPresentFileSelect();
    }
}

void SpriteLoad(FileChooseContext* this, Sprite* sprite) {
    OPEN_DISPS(this->state.gfxCtx);

    /*
     * Due to macro expansion and the token-pasting operator (##), we cannot pass sprite->im_siz in directly.
     * Instead we must call gDPLoadTextureBlock with the raw IM_SIZ define name itself to properly expand the correct
     * defines internally.
     */

    if (sprite->im_siz == G_IM_SIZ_4b) {
        gDPLoadTextureBlock(POLY_OPA_DISP++, sprite->tex, sprite->im_fmt, G_IM_SIZ_32b, sprite->width, sprite->height,
                            0, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK,
                            G_TX_NOLOD, G_TX_NOLOD);
    } else if (sprite->im_siz == G_IM_SIZ_8b) {
        gDPLoadTextureBlock(POLY_OPA_DISP++, sprite->tex, sprite->im_fmt, G_IM_SIZ_8b, sprite->width, sprite->height, 0,
                            G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                            G_TX_NOLOD);
    } else if (sprite->im_siz == G_IM_SIZ_16b) {
        gDPLoadTextureBlock(POLY_OPA_DISP++, sprite->tex, sprite->im_fmt, G_IM_SIZ_16b, sprite->width, sprite->height,
                            0, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK,
                            G_TX_NOLOD, G_TX_NOLOD);
    } else {
        gDPLoadTextureBlock(POLY_OPA_DISP++, sprite->tex, sprite->im_fmt, G_IM_SIZ_32b, sprite->width, sprite->height,
                            0, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK,
                            G_TX_NOLOD, G_TX_NOLOD);
    }

    CLOSE_DISPS(this->state.gfxCtx);
}

void SpriteDraw(FileChooseContext* this, Sprite* sprite, int left, int top, int width, int height) {
    int width_factor = (1 << 10) * sprite->width / width;
    int height_factor = (1 << 10) * sprite->height / height;

    OPEN_DISPS(this->state.gfxCtx);

    gSPWideTextureRectangle(POLY_OPA_DISP++, left << 2, top << 2, (left + width) << 2, (top + height) << 2,
                            G_TX_RENDERTILE, 0, 0, width_factor, height_factor);

    CLOSE_DISPS(this->state.gfxCtx);
}

void DrawSeedHashSprites(FileChooseContext* this) {
    OPEN_DISPS(this->state.gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);

    // Draw icons on the main menu, when a rando file is selected, and on name entry when quest selection is set to
    // rando
    if (this->configMode == CM_MAIN_MENU &&
        (this->selectMode != SM_CONFIRM_FILE ||
         Save_GetSaveMetaInfo(this->selectedFileIndex)->quest == QUEST_RANDOMIZER)) {

        if (this->fileInfoAlpha[this->selectedFileIndex] > 0 &&
            Save_GetSaveMetaInfo(this->selectedFileIndex)->quest == QUEST_RANDOMIZER) {
            // Use file info alpha to match fading
            gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 0xFF, 0xFF, 0xFF, this->fileInfoAlpha[this->selectedFileIndex]);

            u16 xStart = 64;
            // Draw Seed Icons for specific file
            for (unsigned int i = 0; i < 5; i++) {
                SpriteLoad(this, GetSeedTexture(Save_GetSaveMetaInfo(this->selectedFileIndex)->seedHash[i]));
                SpriteDraw(this, GetSeedTexture(Save_GetSaveMetaInfo(this->selectedFileIndex)->seedHash[i]),
                           xStart + (40 * i), 10, 24, 24);
            }
        }
    }

    // Draw Seed Icons for spoiler log:
    // 1. On Name Entry if a rando seed has been generated
    // 2. On Quest Menu if a spoiler has been dropped and the Randomizer quest option is currently hovered.
    if ((Randomizer_IsSeedGenerated() || Randomizer_IsSpoilerLoaded()) &&
        (((this->configMode == CM_NAME_ENTRY || this->configMode == CM_ROTATE_TO_NAME_ENTRY ||
           this->configMode == CM_NAME_ENTRY_TO_SETTINGS_MENU || this->configMode == CM_START_NAME_ENTRY ||
           this->configMode == CM_START_SETTINGS_MENU) ||
          this->configMode == CM_SETTINGS_MENU) &&
         gSaveContext.ship.quest.id == QUEST_RANDOMIZER)) {

        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF);
        u16 xStart = 64;
        for (unsigned int i = 0; i < 5; i++) {
            SpriteLoad(this, GetSeedTexture(GetSeedIconIndex(i)));
            SpriteDraw(this, GetSeedTexture(GetSeedIconIndex(i)), xStart + (40 * i), 10, 24, 24);
        }
    }

    gDPPipeSync(POLY_OPA_DISP++);

    CLOSE_DISPS(this->state.gfxCtx);
}

u8 generating;
int retries = 0;
bool fileSelectSpoilerFileLoaded = false;

void FileChoose_UpdateRandomizer() {
    const int fleetState = FleetGame_RandomizerGenerationState();
    const bool isGenerating = fleetState == 1 || Randomizer_IsGenerating();
    if (isGenerating && generating == 0) {
        generating = 1;
        Audio_PlaySequenceWithSeqPlayerIO(SEQ_PLAYER_BGM_MAIN, NA_BGM_HORSE, 0, 7, 1);
        return;
    } else if (!isGenerating && generating) {
        if (fleetState == 2 || Randomizer_IsSeedGenerated()) {
            Audio_PlayFanfare(NA_BGM_HORSE_GOAL);
            retries = 0;
        } else {
            Sfx_PlaySfxCentered(NA_SE_SY_OCARINA_ERROR);
        }
        Audio_PlaySequenceWithSeqPlayerIO(SEQ_PLAYER_BGM_MAIN, NA_BGM_FILE_SELECT, 0, 7, 1);
        generating = 0;
        return;
    } else if (generating) {
        return;
    }

    if (!SpoilerFileExists(CVarGetString(CVAR_GENERAL("SpoilerLog"), "")) &&
        !CVarGetInteger(CVAR_RANDOMIZER_SETTING("DontGenerateSpoiler"), 0)) {
        CVarSetString(CVAR_GENERAL("SpoilerLog"), "");
        Randomizer_SetSpoilerLoaded(false);
    }

    if (CVarGetInteger(CVAR_GENERAL("RandomizerNewFileDropped"), 0) != 0 ||
        !(Randomizer_IsSeedGenerated() || Randomizer_IsSpoilerLoaded()) &&
            SpoilerFileExists(CVarGetString(CVAR_GENERAL("SpoilerLog"), "")) && !fileSelectSpoilerFileLoaded) {
        if (CVarGetInteger(CVAR_GENERAL("RandomizerNewFileDropped"), 0) != 0) {
            if (SpoilerFileExists(CVarGetString(CVAR_GENERAL("RandomizerDroppedFile"), ""))) {
                CVarSetString(CVAR_GENERAL("SpoilerLog"), CVarGetString(CVAR_GENERAL("RandomizerDroppedFile"), ""));
                Sfx_PlaySfxCentered(NA_SE_SY_CORRECT_CHIME);
            } else {
                Sfx_PlaySfxCentered(NA_SE_SY_ERROR);
            }
        }
        const char* fileLoc = CVarGetString(CVAR_GENERAL("SpoilerLog"), "");
        CVarSetInteger(CVAR_GENERAL("RandomizerNewFileDropped"), 0);
        CVarSetString(CVAR_GENERAL("RandomizerDroppedFile"), "");
        if (!Ship_IsCStringEmpty(fileLoc)) {
            Randomizer_ParseSpoiler(fileLoc);
            fileSelectSpoilerFileLoaded = true;
        }

        if (SpoilerFileExists(CVarGetString(CVAR_GENERAL("SpoilerLog"), "")) &&
            CVarGetInteger(CVAR_RANDOMIZER_SETTING("DontGenerateSpoiler"), 0)) {
            remove(fileLoc);
        }
    }
}

static s16 sLastFileChooseButtonIndex;

/**
 * Update the cursor and wait for the player to select a button to change menus accordingly.
 * If an empty file is selected, enter the name entry config mode.
 * If an occupied file is selected, enter the `Select` menu mode.
 * If copy, erase, or options is selected, set config mode accordingly.
 * Lastly, set any warning labels if appropriate.
 * Update function for `CM_MAIN_MENU`
 */
void FileChoose_UpdateMainMenu(GameState* thisx) {
    if (FleetGame_FileSelect()) {
        return;
    }
    static u8 emptyName[] = { 0x3E, 0x3E, 0x3E, 0x3E, 0x3E, 0x3E, 0x3E, 0x3E };
    static u8 emptyNameNES[] = { 0xDF, 0xDF, 0xDF, 0xDF, 0xDF, 0xDF, 0xDF, 0xDF };
    static u8 linkName[] = { 0x15, 0x2C, 0x31, 0x2E, 0x3E, 0x3E, 0x3E, 0x3E };
    static u8 linkNameNES[] = { 0xB6, 0xCD, 0xD2, 0xCF, 0xDF, 0xDF, 0xDF, 0xDF };
    static u8 linkNameJP[] = { 0x81, 0x87, 0x61, 0xDF, 0xDF, 0xDF, 0xDF, 0xDF };

    FileChooseContext* this = (FileChooseContext*)thisx;
    Input* input = &this->state.input[0];
    bool dpad = CVarGetInteger(CVAR_SETTING("DpadInText"), 0);
    u8* defaultName;
    u8 isDefaultNameOptionSet;

    FileChoose_UpdateRandomizer();
    if (generating) {
        return;
    }

    if (CHECK_BTN_ALL(input->press.button, BTN_START) || CHECK_BTN_ALL(input->press.button, BTN_A)) {
        if (this->buttonIndex <= FS_BTN_MAIN_FILE_3) {
            const bool hasNativeSave = Save_GetSaveMetaInfo(this->buttonIndex)->valid;
            // A Fleet slot with no OoT save yet has no file info to show: Fleet opens it right away.
            if (!hasNativeSave && FleetGame_SelectFile(this->buttonIndex)) {
                return;
            }
            if (!hasNativeSave) {
                Audio_PlaySfxGeneral(NA_SE_SY_FSEL_DECIDE_L, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                     &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
                this->prevConfigMode = this->configMode;
                this->configMode = CM_ROTATE_TO_QUEST_MENU;
                this->logoAlpha = 0;
                this->kbdButton = FS_KBD_BTN_NONE;
                this->charPage = FS_CHAR_PAGE_ENG;
                this->kbdX = 0;
                this->kbdY = 0;
                this->charIndex = 0;
                this->charBgAlpha = 0;

                isDefaultNameOptionSet = CVarGetInteger(CVAR_ENHANCEMENT("LinkDefaultName"), 0);
                this->newFileNameCharCount = isDefaultNameOptionSet ? 4 : 0;
                this->nameEntryBoxPosX = 120;
                this->nameEntryBoxAlpha = 0;
                if (gSaveContext.language == LANGUAGE_JPN) { // Japanese
                    if (isDefaultNameOptionSet) {
                        // Set player name to "リンク" ("Link" in Katakana, 3 characters long) when playing in Japanese.
                        defaultName = &linkNameJP;
                        this->newFileNameCharCount = 3;
                    } else {
                        defaultName = &emptyNameNES;
                    }
                    this->charPage = FS_CHAR_PAGE_HIRA; // Default to Hiragana Keyboard
                } else if (ResourceMgr_GetGameRegion(0) == GAME_REGION_PAL) {
                    defaultName = isDefaultNameOptionSet ? &linkName : &emptyName;
                } else { // GAME_REGION_NTSC
                    defaultName = isDefaultNameOptionSet ? &linkNameNES : &emptyNameNES;
                }
                memcpy(Save_GetSaveMetaInfo(this->buttonIndex)->playerName, defaultName, 8);
            } else if (!FileChoose_IsSaveCompatible(Save_GetSaveMetaInfo(this->buttonIndex))) {
                Audio_PlaySfxGeneral(NA_SE_SY_FSEL_ERROR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                     &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
            } else if (this->n64ddFlags[this->buttonIndex] == this->n64ddFlag) {
                Audio_PlaySfxGeneral(NA_SE_SY_FSEL_DECIDE_L, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                     &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
                this->actionTimer = 8;
                this->selectMode = SM_FADE_MAIN_TO_SELECT;
                this->selectedFileIndex = this->buttonIndex;
                this->menuMode = FS_MENU_MODE_SELECT;
                this->nextTitleLabel = FS_TITLE_OPEN_FILE;
            } else if (!this->n64ddFlags[this->buttonIndex]) {
                Audio_PlaySfxGeneral(NA_SE_SY_FSEL_ERROR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                     &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
            }
        } else {
            if (this->warningLabel == FS_WARNING_NONE) {
                Audio_PlaySfxGeneral(NA_SE_SY_FSEL_DECIDE_L, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                     &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
                this->prevConfigMode = this->configMode;

                if (this->buttonIndex == FS_BTN_MAIN_COPY) {
                    this->configMode = CM_SETUP_COPY_SOURCE;
                    this->nextTitleLabel = FS_TITLE_COPY_FROM;
                } else if (this->buttonIndex == FS_BTN_MAIN_ERASE) {
                    this->configMode = CM_SETUP_ERASE_SELECT;
                    this->nextTitleLabel = FS_TITLE_ERASE_FILE;
                } else {
                    this->configMode = CM_MAIN_TO_OPTIONS;
                    this->kbdButton = 0;
                    this->kbdX = 0;
                    this->kbdY = 0;
                    this->charBgAlpha = 0;
                    this->newFileNameCharCount = 0;
                    this->nameEntryBoxPosX = 120;
                }

                sLastFileChooseButtonIndex = -1;

                this->actionTimer = 8;
            } else {
                Audio_PlaySfxGeneral(NA_SE_SY_FSEL_ERROR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                     &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
            }
        }
    } else {
        if ((ABS(this->stickRelY) > 30) || (dpad && CHECK_BTN_ANY(input->press.button, BTN_DDOWN | BTN_DUP))) {
            Audio_PlaySfxGeneral(NA_SE_SY_FSEL_CURSOR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                 &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);

            if ((this->stickRelY > 30) || (dpad && CHECK_BTN_ALL(input->press.button, BTN_DUP))) {
                this->buttonIndex--;
                if (this->buttonIndex < FS_BTN_MAIN_FILE_1) {
                    this->buttonIndex = FS_BTN_MAIN_OPTIONS;
                }
            } else {
                this->buttonIndex++;
                if (this->buttonIndex > FS_BTN_MAIN_OPTIONS) {
                    this->buttonIndex = FS_BTN_MAIN_FILE_1;
                }
            }
        }

        if (this->buttonIndex == FS_BTN_MAIN_COPY) {
            if (!Save_GetSaveMetaInfo(0)->valid && !Save_GetSaveMetaInfo(1)->valid && !Save_GetSaveMetaInfo(2)->valid) {
                this->warningButtonIndex = this->buttonIndex;
                this->warningLabel = FS_WARNING_NO_FILE_COPY;
                this->emptyFileTextAlpha = 255;
            } else if (Save_GetSaveMetaInfo(0)->valid && Save_GetSaveMetaInfo(1)->valid &&
                       Save_GetSaveMetaInfo(2)->valid) {
                this->warningButtonIndex = this->buttonIndex;
                this->warningLabel = FS_WARNING_NO_EMPTY_FILES;
                this->emptyFileTextAlpha = 255;
            } else {
                this->warningLabel = FS_WARNING_NONE;
            }
        } else if (this->buttonIndex == FS_BTN_MAIN_ERASE) {
            if (!Save_GetSaveMetaInfo(0)->valid && !Save_GetSaveMetaInfo(1)->valid && !Save_GetSaveMetaInfo(2)->valid) {
                this->warningButtonIndex = this->buttonIndex;
                this->warningLabel = FS_WARNING_NO_FILE_ERASE;
                this->emptyFileTextAlpha = 255;
            } else {
                this->warningLabel = FS_WARNING_NONE;
            }
        } else {
            this->warningLabel = FS_WARNING_NONE;
        }

        if (sLastFileChooseButtonIndex != this->buttonIndex) {
            GameInteractor_ExecuteOnUpdateFileSelectSelection(this->buttonIndex);
            sLastFileChooseButtonIndex = this->buttonIndex;
        }
    }
}

void FileChoose_UpdateStickDirectionPromptAnim(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    f32 arrowAnimTween;
    f32 new_var3;       // likely fake temp
    s32 new_var2 = 155; // likely fake temp
    f32 stickAnimTween;

    arrowAnimTween = this->arrowAnimTween;
    stickAnimTween = this->stickAnimTween;
    if (this->arrowAnimState == 0) {
        arrowAnimTween += 0.027f;
        if (arrowAnimTween > 1.0f) {
            arrowAnimTween = 1.0f;
            this->arrowAnimState = 1;
        }

    } else {
        arrowAnimTween -= 0.027f;
        if (arrowAnimTween < 0.0f) {
            arrowAnimTween = 0.0f;
            this->arrowAnimState = 0;
        }
    }

    this->arrowAnimTween = arrowAnimTween;
    if (this->stickAnimState == 0) {
        stickAnimTween += 0.027f;
        if (stickAnimTween > 1.0f) {
            stickAnimTween = 1.0f;
            this->stickAnimState = 1;
        }

    } else {
        stickAnimTween = 0.0f;
        this->stickAnimState = 0;
    }

    this->stickAnimTween = stickAnimTween;
    this->stickLeftPrompt.arrowColorR = (u8)(155 - ((s32)(75.0f * arrowAnimTween)));
    this->stickLeftPrompt.arrowColorG = (u8)(new_var2 - (s32)(55.0f * arrowAnimTween));
    new_var3 = (75.0f * arrowAnimTween);
    this->stickLeftPrompt.arrowColorB = (u8)(255 - ((s32)(75.0f * arrowAnimTween)));
    this->stickLeftPrompt.arrowColorA = (u8)(200 - ((s32)(50.0f * arrowAnimTween)));
    this->stickRightPrompt.arrowColorR = (u8)(new_var2 - (s32)new_var3);
    this->stickRightPrompt.arrowColorG = (u8)(155 - (s32)new_var3);
    this->stickRightPrompt.arrowColorB = (u8)(255 - ((s32)(75.0f * arrowAnimTween)));
    this->stickRightPrompt.arrowColorA = (u8)(200 - ((s32)(50.0f * arrowAnimTween)));
    this->stickRightPrompt.arrowTexX = 260.0f;
    this->stickLeftPrompt.arrowTexX = 63.0f;
    this->stickRightPrompt.stickTexX = 244.0f;
    this->stickLeftPrompt.stickTexX = 79.0f;
    this->stickRightPrompt.stickTexX += (8.0f * stickAnimTween);
    this->stickLeftPrompt.stickTexX -= (8.0f * stickAnimTween);
    this->stickLeftPrompt.arrowTexY = this->stickRightPrompt.arrowTexY = 135.0f;
    this->stickLeftPrompt.stickTexY = this->stickRightPrompt.stickTexY = 139.0f;
}

void FileChoose_StartQuestMenu(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;

    this->logoAlpha += 25;

    if (this->logoAlpha >= 255) {
        this->logoAlpha = 255;
        this->configMode = CM_QUEST_MENU;

        GameInteractor_ExecuteOnUpdateFileQuestSelection(this->questType[this->buttonIndex]);
    }
}

// #region SOH - list menus shared by the boss rush, randomizer and speedrun menus

// Fade out the quest logo, then switch to the menu. The menu's text starts hidden and fades in once it's open.
// Returns true on the frame the menu opens.
static bool FileChoose_StartListMenu(FileChooseContext* this, int16_t* uiAlpha, uint16_t* arrowOffset,
                                     ConfigMode menuMode) {
    this->logoAlpha -= 25;
    *uiAlpha = 0;
    *arrowOffset = 0;

    if (this->logoAlpha <= 0) {
        this->logoAlpha = 0;
        this->configMode = menuMode;
        return true;
    }
    return false;
}

void FileChoose_UpdateListMenuAnim(int16_t* uiAlpha, uint16_t* arrowOffset) {
    *uiAlpha = MIN(*uiAlpha + 25, 255);
    *arrowOffset = (*arrowOffset + 1) % 30;
}

bool FileChoose_MoveListCursor(FileChooseContext* this, uint8_t* index, uint8_t* offset, uint8_t count,
                               uint8_t visible) {
    Input* input = &this->state.input[0];
    bool dpad = CVarGetInteger(CVAR_SETTING("DpadInText"), 0);

    if (this->stickRelY < -30 || (dpad && CHECK_BTN_ANY(input->press.button, BTN_DDOWN))) {
        *index = (*index + 1) % count;
    } else if (this->stickRelY > 30 || (dpad && CHECK_BTN_ANY(input->press.button, BTN_DUP))) {
        *index = (*index + count - 1) % count;
    } else {
        return false;
    }

    // scroll just enough to keep the cursor on screen
    if (offset != NULL) {
        if (*index < *offset) {
            *offset = *index;
        } else if (*index >= *offset + visible) {
            *offset = *index - visible + 1;
        }
    }

    Audio_PlaySfxGeneral(NA_SE_SY_FSEL_CURSOR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                         &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
    return true;
}

void FileChoose_DrawListScrollArrows(FileChooseContext* this, uint8_t offset, uint8_t count, uint8_t visible,
                                     uint16_t arrowOffset) {
    const int x = 140;
    int bob = arrowOffset / 10;

    OPEN_DISPS(this->state.gfxCtx);

    if (offset > 0) {
        int y = 76 - bob;
        gDPLoadTextureBlock(POLY_OPA_DISP++, gArrowUpTex, G_IM_FMT_IA, G_IM_SIZ_16b, 16, 16, 0,
                            G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                            G_TX_NOLOD);
        gSPWideTextureRectangle(POLY_OPA_DISP++, x << 2, y << 2, (x + 8) << 2, (y + 8) << 2, G_TX_RENDERTILE, 0, 0,
                                (1 << 11), (1 << 11));
    }
    if (count - offset > visible) {
        int y = 181 + bob;
        gDPLoadTextureBlock(POLY_OPA_DISP++, gArrowDownTex, G_IM_FMT_IA, G_IM_SIZ_16b, 16, 16, 0,
                            G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                            G_TX_NOLOD);
        gSPWideTextureRectangle(POLY_OPA_DISP++, x << 2, y << 2, (x + 8) << 2, (y + 8) << 2, G_TX_RENDERTILE, 0, 0,
                                (1 << 11), (1 << 11));
    }

    CLOSE_DISPS(this->state.gfxCtx);
}

void FileChoose_DrawListCursorArrow(FileChooseContext* this, int16_t alpha, f32 x, f32 y, bool pointLeft) {
    StickDirectionPrompt* prompt = pointLeft ? &this->stickLeftPrompt : &this->stickRightPrompt;

    OPEN_DISPS(this->state.gfxCtx);

    Gfx_SetupDL_39Opa(this->state.gfxCtx);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    gDPLoadTextureBlock(POLY_OPA_DISP++, gArrowCursorTex, G_IM_FMT_IA, G_IM_SIZ_8b, 16, 24, 0,
                        G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, 4, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
    FileChoose_DrawTextRec(this->state.gfxCtx, prompt->arrowColorR, prompt->arrowColorG, prompt->arrowColorB, alpha, x,
                           y, 0.42f, 0, 0, pointLeft ? -1.0f : 1.0f, 1.0f);

    CLOSE_DISPS(this->state.gfxCtx);
}

void FileChoose_StartBossRushMenu(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    FileChoose_StartListMenu(this, &this->bossRushUIAlpha, &this->bossRushArrowOffset, CM_BOSS_RUSH_MENU);
}

void FileChoose_StartSettings(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    if (!IS_SPEEDRUN) {
        FileChoose_StartListMenu(this, &this->randomizerUIAlpha, &this->randomizerArrowOffset, CM_SETTINGS_MENU);
    } else if (FileChoose_StartListMenu(this, &this->speedrunUIAlpha, &this->speedrunArrowOffset, CM_SETTINGS_MENU)) {
        Speedrun_LoadPresetChoices(this);
    }
}
// #endregion

/**
 * Leave a quest's settings menu for the name entry keyboard, which is the last step before the file is created.
 * The name itself was already filled in when the empty file was picked on the main menu.
 */
void FileChoose_StartNameEntryFromMenu(FileChooseContext* this) {
    this->prevConfigMode = this->configMode;
    this->configMode = CM_ROTATE_TO_NAME_ENTRY;
    CVarSetInteger(CVAR_GENERAL("OnFileSelectNameEntry"), 1);
}

void FileChoose_UpdateQuestMenu(GameState* thisx) {
    FileChoose_UpdateStickDirectionPromptAnim(thisx);
    FileChooseContext* this = (FileChooseContext*)thisx;
    Input* input = &this->state.input[0];
    s8 i = 0;
    bool dpad = CVarGetInteger(CVAR_SETTING("DpadInText"), 0);

    FileChoose_UpdateRandomizer();

    // #region SOH [Enhancement] - Hide Quest Modes
    // If the current quest type was hidden after being selected (i.e., CVar changed while on the quest menu), advance
    // to the next visible one.
    if (SohFileSelect_IsQuestHidden(this->questType[this->buttonIndex])) {
        this->questType[this->buttonIndex] = NextVisibleQuest(this->questType[this->buttonIndex], 1);
    }
    // #endregion

    // #region SOH [Enhancement] - Hide Quest Modes
    if (SohFileSelect_CountVisibleQuests() > 1 &&
        (ABS(this->stickRelX) > 30 || (dpad && CHECK_BTN_ANY(input->press.button, BTN_DLEFT | BTN_DRIGHT)))) {
        // Cycle through quest types, skipping any that are hidden (i.e., Master Quest without O2R,
        // Randomizer/Boss Rush when their CVars are set).  Wraps around if past min/max.
        if (this->stickRelX > 30 || (dpad && CHECK_BTN_ANY(input->press.button, BTN_DRIGHT))) {
            this->questType[this->buttonIndex] = NextVisibleQuest(this->questType[this->buttonIndex], 1);
        } else if (this->stickRelX < -30 || (dpad && CHECK_BTN_ANY(input->press.button, BTN_DLEFT))) {
            this->questType[this->buttonIndex] = NextVisibleQuest(this->questType[this->buttonIndex], -1);
        }
        // #endregion

        Audio_PlaySfxGeneral(NA_SE_SY_FSEL_CURSOR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                             &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);

        GameInteractor_ExecuteOnUpdateFileQuestSelection(this->questType[this->buttonIndex]);
    }

    if (CHECK_BTN_ALL(input->press.button, BTN_A)) {
        FileChoose_ChooseQuest(this);

        if (this->questType[this->buttonIndex] == QUEST_BOSSRUSH) {
            Audio_PlaySfxGeneral(NA_SE_SY_FSEL_DECIDE_L, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                 &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
            this->prevConfigMode = this->configMode;
            this->configMode = CM_ROTATE_TO_BOSS_RUSH_MENU;
            return;
        } else if (IS_RANDO || IS_SPEEDRUN) {
            Audio_PlaySfxGeneral(NA_SE_SY_FSEL_DECIDE_L, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                 &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
            this->prevConfigMode = this->configMode;
            this->configMode = CM_ROTATE_TO_SETTINGS_MENU;
            return;
        } else {
            Audio_PlaySfxGeneral(NA_SE_SY_FSEL_DECIDE_L, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                 &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
            osSyncPrintf("Selected Dungeon Quest: %d\n", IS_MASTER_QUEST);
            this->prevConfigMode = this->configMode;
            this->configMode = CM_ROTATE_TO_NAME_ENTRY;
            this->logoAlpha = 0;
            return;
        }
    }

    if (CHECK_BTN_ALL(input->press.button, BTN_B)) {
        this->configMode = CM_QUEST_TO_MAIN;
        sLastFileChooseButtonIndex = -1;
        return;
    }
}

void FileChoose_UpdateRandomizerMenu(GameState* thisx) {
    if (FleetGame_FileSelect()) {
        return;
    }
    FileChoose_UpdateStickDirectionPromptAnim(thisx);
    FileChooseContext* this = (FileChooseContext*)thisx;
    Input* input = &this->state.input[0];

    FileChoose_UpdateRandomizer();

    if (generating) {
        return;
    }

    FileChoose_UpdateListMenuAnim(&this->randomizerUIAlpha, &this->randomizerArrowOffset);

    if (FileChoose_MoveListCursor(this, &this->randomizerIndex, NULL, RSM_OPEN_RANDOMIZER_SETTINGS + 1, 0)) {
        GameInteractor_ExecuteOnUpdateFileRandomizerOptionSelection(this->randomizerIndex);
    }

    if (CHECK_BTN_ALL(input->press.button, BTN_B)) {
        this->configMode = CM_SETTINGS_MENU_TO_QUEST;
        return;
    }

    if (CHECK_BTN_ALL(input->press.button, BTN_A)) {
        if (this->randomizerIndex == RSM_START_RANDOMIZER) {
            if (FleetGame_HasGeneratedSeed(this->buttonIndex)) {
                Audio_PlaySfxGeneral(NA_SE_SY_FSEL_DECIDE_L, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                     &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
                FileChoose_StartNameEntryFromMenu(this);
                return;
            }
            if (Randomizer_IsSeedGenerated() || Randomizer_IsSpoilerLoaded()) {
                SohFileSelect_ShowPresetModal();
                Audio_PlaySfxGeneral(NA_SE_SY_FSEL_DECIDE_L, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                     &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);

                FileChoose_StartNameEntryFromMenu(this);
            } else {
                Sfx_PlaySfxCentered(NA_SE_SY_OCARINA_ERROR);
            }
        } else if (this->randomizerIndex == RSM_GENERATE_RANDOMIZER) {
            if (FleetGame_GenerateRandomizer(this->buttonIndex)) {
                return;
            }
            Randomizer_GenerateRandomizer();
        } else if (this->randomizerIndex == RSM_OPEN_RANDOMIZER_SETTINGS) {
            if (FleetGame_ConfigureRandomizer(this->buttonIndex)) {
                return;
            }
            Audio_PlaySfxGeneral(NA_SE_SY_FSEL_DECIDE_L, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                 &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
            Randomizer_ShowRandomizerMenu();
        }
    }
}

void FileChoose_UpdateSettings(GameState* thisx) {
    if (IS_SPEEDRUN) {
        FileChoose_UpdateSpeedrunMenu(thisx);
    } else {
        FileChoose_UpdateRandomizerMenu(thisx);
    }
}

/**
 * Update function for `CM_UNUSED_31`
 */
void FileChoose_UnusedCM31(GameState* thisx) {
}

/**
 * Delay the next config mode from running until `XREG(73)` reaches 254.
 * Because the timer increments by 2, the delay is 127 frames (assuming the value was not changed by reg editor).
 * Unused in the final game, was possibly used for debugging.
 * Update function for `CM_UNUSED_DELAY`
 */
void FileChoose_UnusedCMDelay(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;

    XREG(73) += 2;

    if (XREG(73) == 254) {
        this->configMode = this->nextConfigMode;
        XREG(73) = 0;
    }
}

/**
 * Rotate the window from the main menu to the name entry menu.
 * Update function for `CM_ROTATE_TO_NAME_ENTRY`
 */
void FileChoose_RotateToNameEntry(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;

    this->windowRot += VREG(16);

    if (this->prevConfigMode == CM_SETTINGS_MENU) {
        if (this->windowRot >= 942.0f) {
            this->windowRot = 628.0f;
            this->configMode = CM_START_NAME_ENTRY;
        }
    } else {
        if (this->windowRot >= 628.0f) {
            this->windowRot = 628.0f;
            this->configMode = CM_START_NAME_ENTRY;
        }
    }
}

/**
 * Rotate the window from the main menu to the options menu.
 * Update function for `CM_MAIN_TO_OPTIONS`
 */
void FileChoose_RotateToOptions(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;

    this->windowRot += VREG(16);

    if (this->windowRot >= 314.0f) {
        this->windowRot = 314.0f;
        this->configMode = CM_START_OPTIONS;
    }
}

/**
 * Rotate the window from the options menu to the main menu.
 * Update function for `CM_NAME_ENTRY_TO_MAIN` and `CM_OPTIONS_TO_MAIN`
 */
void FileChoose_RotateToMain(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    if (this->configMode == CM_QUEST_TO_MAIN || this->configMode == CM_OPTIONS_TO_MAIN) {
        this->windowRot -= VREG(16);
    } else if (this->configMode == CM_NAME_ENTRY_TO_MAIN) {
        this->windowRot += VREG(16);
    }

    if (this->windowRot <= 0.0f || this->windowRot >= 942.0f) {
        this->windowRot = 0.0f;
        this->configMode = CM_MAIN_MENU;
    }
}

void FileChoose_RotateToQuest(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;

    if (this->configMode == CM_NAME_ENTRY_TO_QUEST_MENU || this->configMode == CM_BOSS_RUSH_TO_QUEST ||
        this->configMode == CM_SETTINGS_MENU_TO_QUEST) {
        this->windowRot -= VREG(16);

        if (this->windowRot <= 314.0f) {
            if (SohFileSelect_CountVisibleQuests() > 1) {
                this->windowRot = 314.0f;
                this->configMode = CM_START_QUEST_MENU;
            } else {
                this->windowRot = 0.0f;
                this->configMode = CM_MAIN_MENU;
            }
        }
    } else {
        this->windowRot += VREG(16);

        if (this->windowRot >= 314.0f) {
            if (SohFileSelect_CountVisibleQuests() > 1) {
                this->windowRot = 314.0f;
                this->configMode = CM_START_QUEST_MENU;
            } else {
                this->windowRot = 628.0f;

                // Only one quest is visible, so select it as if it was picked on the quest menu
                this->questType[this->buttonIndex] = NextVisibleQuest(MAX_QUEST, 1);
                FileChoose_ChooseQuest(this);

                switch (this->questType[this->buttonIndex]) {
                    case QUEST_RANDOMIZER:
                    case QUEST_SPEEDRUN:
                    case QUEST_SPEEDRUN_MASTER:
                        this->configMode = CM_START_SETTINGS_MENU;
                        break;
                    case QUEST_BOSSRUSH:
                        this->configMode = CM_START_BOSS_RUSH_MENU;
                        break;
                    default:
                        this->configMode = CM_START_NAME_ENTRY;

                        // Needed to come back to main menu
                        this->prevConfigMode = CM_MAIN_MENU;
                        break;
                }
            }
        }
    }
}

void FileChoose_RotateToBossRush(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;

    this->windowRot += VREG(16);

    if (this->windowRot >= 628.0f) {
        this->windowRot = 628.0f;
        this->configMode = CM_START_BOSS_RUSH_MENU;
    }
}

// Rotate to a quest's settings menu, backwards when coming back from name entry
void FileChoose_RotateToSettings(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;

    if (this->configMode == CM_NAME_ENTRY_TO_SETTINGS_MENU) {
        this->windowRot -= VREG(16);

        if (this->windowRot <= 314.0f) {
            this->windowRot = 628.0f;
            this->configMode = CM_START_SETTINGS_MENU;
        }
    } else {
        this->windowRot += VREG(16);

        if (this->windowRot >= 628.0f) {
            this->windowRot = 628.0f;
            this->configMode = CM_START_SETTINGS_MENU;
        }
    }
}

static void (*gConfigModeUpdateFuncs[])(GameState*) = {
    FileChoose_StartFadeIn,        FileChoose_FinishFadeIn,
    FileChoose_UpdateMainMenu,     FileChoose_SetupCopySource,
    FileChoose_SelectCopySource,   FileChoose_SetupCopyDest1,
    FileChoose_SetupCopyDest2,     FileChoose_SelectCopyDest,
    FileChoose_ExitToCopySource1,  FileChoose_ExitToCopySource2,
    FileChoose_SetupCopyConfirm1,  FileChoose_SetupCopyConfirm2,
    FileChoose_CopyConfirm,        FileChoose_ReturnToCopyDest,
    FileChoose_CopyAnim1,          FileChoose_CopyAnim2,
    FileChoose_CopyAnim3,          FileChoose_CopyAnim4,
    FileChoose_CopyAnim5,          FileChoose_ExitCopyToMain,
    FileChoose_SetupEraseSelect,   FileChoose_EraseSelect,
    FileChoose_SetupEraseConfirm1, FileChoose_SetupEraseConfirm2,
    FileChoose_EraseConfirm,       FileChoose_ExitToEraseSelect1,
    FileChoose_ExitToEraseSelect2, FileChoose_EraseAnim1,
    FileChoose_EraseAnim2,         FileChoose_EraseAnim3,
    FileChoose_ExitEraseToMain,    FileChoose_UnusedCM31,
    FileChoose_RotateToNameEntry,  FileChoose_UpdateKeyboardCursor,
    FileChoose_StartNameEntry,     FileChoose_RotateToMain,
    FileChoose_RotateToOptions,    FileChoose_UpdateOptionsMenu,
    FileChoose_StartOptions,       FileChoose_RotateToMain,
    FileChoose_UnusedCMDelay,      FileChoose_RotateToQuest,
    FileChoose_UpdateQuestMenu,    FileChoose_StartQuestMenu,
    FileChoose_RotateToMain,       FileChoose_RotateToQuest,
    FileChoose_RotateToBossRush,   FileChoose_UpdateBossRushMenu,
    FileChoose_StartBossRushMenu,  FileChoose_RotateToQuest,
    FileChoose_RotateToSettings,   FileChoose_UpdateSettings,
    FileChoose_StartSettings,      FileChoose_RotateToQuest,
    FileChoose_RotateToSettings,
};

static void (*gConfigModeUpdateFuncsNES[])(GameState*) = {
    FileChoose_StartFadeIn,        FileChoose_FinishFadeIn,
    FileChoose_UpdateMainMenu,     FileChoose_SetupCopySource,
    FileChoose_SelectCopySource,   FileChoose_SetupCopyDest1,
    FileChoose_SetupCopyDest2,     FileChoose_SelectCopyDest,
    FileChoose_ExitToCopySource1,  FileChoose_ExitToCopySource2,
    FileChoose_SetupCopyConfirm1,  FileChoose_SetupCopyConfirm2,
    FileChoose_CopyConfirm,        FileChoose_ReturnToCopyDest,
    FileChoose_CopyAnim1,          FileChoose_CopyAnim2,
    FileChoose_CopyAnim3,          FileChoose_CopyAnim4,
    FileChoose_CopyAnim5,          FileChoose_ExitCopyToMain,
    FileChoose_SetupEraseSelect,   FileChoose_EraseSelect,
    FileChoose_SetupEraseConfirm1, FileChoose_SetupEraseConfirm2,
    FileChoose_EraseConfirm,       FileChoose_ExitToEraseSelect1,
    FileChoose_ExitToEraseSelect2, FileChoose_EraseAnim1,
    FileChoose_EraseAnim2,         FileChoose_EraseAnim3,
    FileChoose_ExitEraseToMain,    FileChoose_UnusedCM31,
    FileChoose_RotateToNameEntry,  FileChoose_UpdateKeyboardCursorNES,
    FileChoose_StartNameEntryNES,  FileChoose_RotateToMain,
    FileChoose_RotateToOptions,    FileChoose_UpdateOptionsMenuNES,
    FileChoose_StartOptionsNES,    FileChoose_RotateToMain,
    FileChoose_UnusedCMDelay,      FileChoose_RotateToQuest,
    FileChoose_UpdateQuestMenu,    FileChoose_StartQuestMenu,
    FileChoose_RotateToMain,       FileChoose_RotateToQuest,
    FileChoose_RotateToBossRush,   FileChoose_UpdateBossRushMenu,
    FileChoose_StartBossRushMenu,  FileChoose_RotateToQuest,
    FileChoose_RotateToSettings,   FileChoose_UpdateSettings,
    FileChoose_StartSettings,      FileChoose_RotateToQuest,
    FileChoose_RotateToSettings,
};

/**
 * Updates the alpha of the cursor to make it pulsate.
 * On the debug rom, this function also handles switching languages with controller 3.
 */
void FileChoose_PulsateCursor(GameState* thisx) {
    static s16 cursorAlphaTargets[] = { 70, 200 };
    FileChooseContext* this = (FileChooseContext*)thisx;
    s16 alphaStep;

    alphaStep = ABS(this->highlightColor[3] - cursorAlphaTargets[this->highlightPulseDir]) / XREG(35);

    if (this->highlightColor[3] >= cursorAlphaTargets[this->highlightPulseDir]) {
        this->highlightColor[3] -= alphaStep;
    } else {
        this->highlightColor[3] += alphaStep;
    }

    XREG(35)--;

    if (XREG(35) == 0) {
        this->highlightColor[3] = cursorAlphaTargets[this->highlightPulseDir];
        XREG(35) = XREG(36 + this->highlightPulseDir);
        this->highlightPulseDir ^= 1;
    }
}

void FileChoose_ConfigModeUpdate(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;

    // #region SOH [NTSC] Reload Fonts If Language Has Changed
    static s32 previousLanguage = LANGUAGE_ENG;
    if (previousLanguage != gSaveContext.language) {
        if (ResourceMgr_GetGameRegion(0) == GAME_REGION_PAL && gSaveContext.language != LANGUAGE_JPN) {
            Font_LoadOrderedFont(&this->font);
        } else { // GAME_REGION_NTSC
            Font_LoadOrderedFontNTSC(&this->font);
        }
        previousLanguage = gSaveContext.language;
    }
    // #endregion

    if (ResourceMgr_GetGameRegion(0) == GAME_REGION_PAL && gSaveContext.language != LANGUAGE_JPN) {
        gConfigModeUpdateFuncs[this->configMode](&this->state);
    } else { // GAME_REGION_NTSC
        gConfigModeUpdateFuncsNES[this->configMode](&this->state);
    }
}

void FileChoose_SetWindowVtx(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    s16 i;
    s16 j;
    s16 x;
    s16 tmp;
    s16 tmp2;
    s16 tmp3;

    this->windowVtx = Graph_Alloc(this->state.gfxCtx, sizeof(Vtx) * 80);
    tmp = this->windowPosX - 90;

    for (x = 0, i = 0; i < 4; i++) {
        tmp += 0x40;
        tmp2 = (i == 3) ? 0x30 : 0x40;

        for (j = 0, tmp3 = 0x50; j < 5; j++, x += 4, tmp3 -= 0x20) {
            this->windowVtx[x].v.ob[0] = this->windowVtx[x + 2].v.ob[0] = tmp;

            this->windowVtx[x + 1].v.ob[0] = this->windowVtx[x + 3].v.ob[0] = tmp + tmp2;

            this->windowVtx[x].v.ob[1] = this->windowVtx[x + 1].v.ob[1] = tmp3;

            this->windowVtx[x + 2].v.ob[1] = this->windowVtx[x + 3].v.ob[1] = tmp3 - 0x20;

            this->windowVtx[x].v.ob[2] = this->windowVtx[x + 1].v.ob[2] = this->windowVtx[x + 2].v.ob[2] =
                this->windowVtx[x + 3].v.ob[2] = 0;

            this->windowVtx[x].v.flag = this->windowVtx[x + 1].v.flag = this->windowVtx[x + 2].v.flag =
                this->windowVtx[x + 3].v.flag = 0;

            this->windowVtx[x].v.tc[0] = this->windowVtx[x].v.tc[1] = this->windowVtx[x + 1].v.tc[1] =
                this->windowVtx[x + 2].v.tc[0] = 0;

            this->windowVtx[x + 1].v.tc[0] = this->windowVtx[x + 3].v.tc[0] = tmp2 * 0x20;

            this->windowVtx[x + 2].v.tc[1] = this->windowVtx[x + 3].v.tc[1] = 0x400;

            this->windowVtx[x].v.cn[0] = this->windowVtx[x + 2].v.cn[0] = this->windowVtx[x].v.cn[1] =
                this->windowVtx[x + 2].v.cn[1] = this->windowVtx[x].v.cn[2] = this->windowVtx[x + 2].v.cn[2] =
                    this->windowVtx[x + 1].v.cn[0] = this->windowVtx[x + 3].v.cn[0] = this->windowVtx[x + 1].v.cn[1] =
                        this->windowVtx[x + 3].v.cn[1] = this->windowVtx[x + 1].v.cn[2] =
                            this->windowVtx[x + 3].v.cn[2] = this->windowVtx[x].v.cn[3] =
                                this->windowVtx[x + 2].v.cn[3] = this->windowVtx[x + 1].v.cn[3] =
                                    this->windowVtx[x + 3].v.cn[3] = 255;
        }
    }
}

static s16 D_80812818[] = { 0x001A, 0x000A, 0x000A, 0x000A };
static s16 D_80812820[] = { 0x0020, 0x000C, 0x000C, 0x000C };
static s16 D_80812828[] = { 0x0010, 0x000C, 0x000C, 0x000C };
static s16 D_80812830[] = { 0x0040, 0x0054, 0x0068, 0x0274, 0x0278, 0x027C };
static s16 D_8081283C[] = { 0x0040, 0x0054, 0x0068, 0x0278 };
static s16 D_80812844[] = { 0x0274, 0x0278 };
static s16 D_80812848[] = { 0x0274, 0x0278 };

void FileChoose_SetWindowContentVtx(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    s16 phi_t2;
    s16 phi_t0;
    s16 phi_t5;
    s16 phi_a1;
    s16 phi_ra;
    s16 temp_t1;

    this->windowContentVtx = Graph_Alloc(this->state.gfxCtx, 0x288 * sizeof(Vtx));

    for (phi_t2 = 0; phi_t2 < 0x288; phi_t2 += 4) {
        this->windowContentVtx[phi_t2].v.ob[0] = this->windowContentVtx[phi_t2 + 2].v.ob[0] = 0x12C;
        this->windowContentVtx[phi_t2 + 1].v.ob[0] = this->windowContentVtx[phi_t2 + 3].v.ob[0] =
            this->windowContentVtx[phi_t2].v.ob[0] + 0x10;

        this->windowContentVtx[phi_t2].v.ob[1] = this->windowContentVtx[phi_t2 + 1].v.ob[1] = 0;
        this->windowContentVtx[phi_t2 + 2].v.ob[1] = this->windowContentVtx[phi_t2 + 3].v.ob[1] =
            this->windowContentVtx[phi_t2].v.ob[1] - 0x10;

        this->windowContentVtx[phi_t2].v.ob[2] = this->windowContentVtx[phi_t2 + 1].v.ob[2] =
            this->windowContentVtx[phi_t2 + 2].v.ob[2] = this->windowContentVtx[phi_t2 + 3].v.ob[2] = 0;

        this->windowContentVtx[phi_t2].v.flag = this->windowContentVtx[phi_t2 + 1].v.flag =
            this->windowContentVtx[phi_t2 + 2].v.flag = this->windowContentVtx[phi_t2 + 3].v.flag = 0;

        this->windowContentVtx[phi_t2].v.tc[0] = this->windowContentVtx[phi_t2].v.tc[1] =
            this->windowContentVtx[phi_t2 + 1].v.tc[1] = this->windowContentVtx[phi_t2 + 2].v.tc[0] = 0;

        this->windowContentVtx[phi_t2 + 1].v.tc[0] = this->windowContentVtx[phi_t2 + 2].v.tc[1] =
            this->windowContentVtx[phi_t2 + 3].v.tc[0] = this->windowContentVtx[phi_t2 + 3].v.tc[1] = 0x200;

        this->windowContentVtx[phi_t2].v.cn[0] = this->windowContentVtx[phi_t2 + 1].v.cn[0] =
            this->windowContentVtx[phi_t2 + 2].v.cn[0] = this->windowContentVtx[phi_t2 + 3].v.cn[0] =
                this->windowContentVtx[phi_t2].v.cn[1] = this->windowContentVtx[phi_t2 + 1].v.cn[1] =
                    this->windowContentVtx[phi_t2 + 2].v.cn[1] = this->windowContentVtx[phi_t2 + 3].v.cn[1] =
                        this->windowContentVtx[phi_t2].v.cn[2] = this->windowContentVtx[phi_t2 + 1].v.cn[2] =
                            this->windowContentVtx[phi_t2 + 2].v.cn[2] = this->windowContentVtx[phi_t2 + 3].v.cn[2] =
                                this->windowContentVtx[phi_t2].v.cn[3] = this->windowContentVtx[phi_t2 + 1].v.cn[3] =
                                    this->windowContentVtx[phi_t2 + 2].v.cn[3] =
                                        this->windowContentVtx[phi_t2 + 3].v.cn[3] = 0xFF;
    }

    this->windowContentVtx[0].v.ob[0] = this->windowContentVtx[2].v.ob[0] = this->windowPosX;
    this->windowContentVtx[1].v.ob[0] = this->windowContentVtx[3].v.ob[0] = this->windowContentVtx[0].v.ob[0] + 0x80;
    this->windowContentVtx[0].v.ob[1] = this->windowContentVtx[1].v.ob[1] = 0x48;
    this->windowContentVtx[2].v.ob[1] = this->windowContentVtx[3].v.ob[1] = this->windowContentVtx[0].v.ob[1] - 0x10;
    this->windowContentVtx[1].v.tc[0] = this->windowContentVtx[3].v.tc[0] = 0x1000;

    for (phi_a1 = 0, phi_t2 = 4; phi_a1 < 3; phi_a1++) {
        phi_t0 = this->windowPosX - 6;

        for (phi_t5 = 0; phi_t5 < 5; phi_t5++, phi_t2 += 4) {
            this->windowContentVtx[phi_t2].v.ob[0] = this->windowContentVtx[phi_t2 + 2].v.ob[0] = phi_t0;
            this->windowContentVtx[phi_t2 + 1].v.ob[0] = this->windowContentVtx[phi_t2 + 3].v.ob[0] =
                this->windowContentVtx[phi_t2].v.ob[0] + sFileInfoBoxPartWidths[phi_t5];

            this->windowContentVtx[phi_t2].v.ob[1] = this->windowContentVtx[phi_t2 + 1].v.ob[1] =
                this->fileNamesY[phi_a1] + 0x2C;

            this->windowContentVtx[phi_t2 + 2].v.ob[1] = this->windowContentVtx[phi_t2 + 3].v.ob[1] =
                this->windowContentVtx[phi_t2].v.ob[1] - 0x38;

            this->windowContentVtx[phi_t2 + 1].v.tc[0] = this->windowContentVtx[phi_t2 + 3].v.tc[0] =
                sFileInfoBoxPartWidths[phi_t5] << 5;
            this->windowContentVtx[phi_t2 + 2].v.tc[1] = this->windowContentVtx[phi_t2 + 3].v.tc[1] = 0x700;
            phi_t0 += sFileInfoBoxPartWidths[phi_t5];
        }
    }

    phi_t0 = this->windowPosX - 6;
    phi_ra = 0x2C;

    for (phi_t5 = 0; phi_t5 < 3; phi_t5++, phi_t2 += 20, phi_ra -= 0x10) {
        this->windowContentVtx[phi_t2].v.ob[0] = this->windowContentVtx[phi_t2 + 2].v.ob[0] = phi_t0;

        this->windowContentVtx[phi_t2 + 1].v.ob[0] = this->windowContentVtx[phi_t2 + 3].v.ob[0] =
            this->windowContentVtx[phi_t2].v.ob[0] + 0x40;

        this->windowContentVtx[phi_t2].v.ob[1] = this->windowContentVtx[phi_t2 + 1].v.ob[1] =
            this->buttonYOffsets[phi_t5] + phi_ra;
        this->windowContentVtx[phi_t2 + 2].v.ob[1] = this->windowContentVtx[phi_t2 + 3].v.ob[1] =
            this->windowContentVtx[phi_t2].v.ob[1] - 0x10;

        this->windowContentVtx[phi_t2 + 1].v.tc[0] = this->windowContentVtx[phi_t2 + 3].v.tc[0] = 0x800;

        this->windowContentVtx[phi_t2 + 4].v.ob[0] = this->windowContentVtx[phi_t2 + 6].v.ob[0] = phi_t0 + 0x40;

        this->windowContentVtx[phi_t2 + 5].v.ob[0] = this->windowContentVtx[phi_t2 + 7].v.ob[0] =
            this->windowContentVtx[phi_t2 + 4].v.ob[0] + 0x6C;

        this->windowContentVtx[phi_t2 + 4].v.ob[1] = this->windowContentVtx[phi_t2 + 5].v.ob[1] =
            this->buttonYOffsets[phi_t5] + phi_ra;

        this->windowContentVtx[phi_t2 + 6].v.ob[1] = this->windowContentVtx[phi_t2 + 7].v.ob[1] =
            this->windowContentVtx[phi_t2 + 4].v.ob[1] - 0x10;

        this->windowContentVtx[phi_t2 + 5].v.tc[0] = this->windowContentVtx[phi_t2 + 7].v.tc[0] = 0xD80;

        if ((this->configMode == CM_COPY_ANIM_2) && (phi_t5 == this->copyDestFileIndex)) {
            temp_t1 = this->fileNamesY[phi_t5] + 0x2C;
        } else if (((this->configMode == CM_COPY_ANIM_3) || (this->configMode == CM_COPY_ANIM_4)) &&
                   (phi_t5 == this->copyDestFileIndex)) {
            temp_t1 = this->buttonYOffsets[phi_t5] + phi_ra;
        } else {
            temp_t1 = phi_ra + this->buttonYOffsets[phi_t5] + this->fileNamesY[phi_t5];
        }

        this->windowContentVtx[phi_t2 + 8].v.ob[0] = this->windowContentVtx[phi_t2 + 10].v.ob[0] = phi_t0 + 0xA8;

        this->windowContentVtx[phi_t2 + 9].v.ob[0] = this->windowContentVtx[phi_t2 + 11].v.ob[0] =
            this->windowContentVtx[phi_t2 + 8].v.ob[0] + 0x2C;

        this->windowContentVtx[phi_t2 + 8].v.ob[1] = this->windowContentVtx[phi_t2 + 9].v.ob[1] = temp_t1;
        this->windowContentVtx[phi_t2 + 10].v.ob[1] = this->windowContentVtx[phi_t2 + 11].v.ob[1] =
            this->windowContentVtx[phi_t2 + 8].v.ob[1] - 0x10;

        this->windowContentVtx[phi_t2 + 9].v.tc[0] = this->windowContentVtx[phi_t2 + 11].v.tc[0] = 0x580;
        this->windowContentVtx[phi_t2 + 12].v.ob[0] = this->windowContentVtx[phi_t2 + 14].v.ob[0] = phi_t0 + 0x34;
        this->windowContentVtx[phi_t2 + 13].v.ob[0] = this->windowContentVtx[phi_t2 + 15].v.ob[0] =
            this->windowContentVtx[phi_t2 + 12].v.ob[0] + 0x18;

        this->windowContentVtx[phi_t2 + 12].v.ob[1] = this->windowContentVtx[phi_t2 + 13].v.ob[1] =
            this->buttonYOffsets[phi_t5] + phi_ra;

        this->windowContentVtx[phi_t2 + 14].v.ob[1] = this->windowContentVtx[phi_t2 + 15].v.ob[1] =
            this->windowContentVtx[phi_t2 + 12].v.ob[1] - 0x10;

        this->windowContentVtx[phi_t2 + 13].v.tc[0] = this->windowContentVtx[phi_t2 + 15].v.tc[0] = 0x300;
        this->windowContentVtx[phi_t2 + 16].v.ob[0] = this->windowContentVtx[phi_t2 + 18].v.ob[0] = phi_t0 + 0x9C;
        this->windowContentVtx[phi_t2 + 17].v.ob[0] = this->windowContentVtx[phi_t2 + 19].v.ob[0] =
            this->windowContentVtx[phi_t2 + 16].v.ob[0] + 0x18;

        this->windowContentVtx[phi_t2 + 16].v.ob[1] = this->windowContentVtx[phi_t2 + 17].v.ob[1] =
            this->buttonYOffsets[phi_t5] + phi_ra;

        this->windowContentVtx[phi_t2 + 18].v.ob[1] = this->windowContentVtx[phi_t2 + 19].v.ob[1] =
            this->windowContentVtx[phi_t2 + 16].v.ob[1] - 0x10;

        this->windowContentVtx[phi_t2 + 17].v.tc[0] = this->windowContentVtx[phi_t2 + 19].v.tc[0] = 0x300;
    }

    phi_ra = 0x2C;

    for (phi_t5 = 0; phi_t5 < 3; phi_t5++, phi_ra -= WREG(38)) {
        if (Save_GetSaveMetaInfo(phi_t5)->valid) {
            phi_t0 = this->windowPosX - WREG(39);

            if ((this->configMode == 0xF) && (phi_t5 == this->copyDestFileIndex)) {
                temp_t1 = this->fileNamesY[phi_t5] + 0x2C;
            } else if (((this->configMode == CM_COPY_ANIM_3) || (this->configMode == CM_COPY_ANIM_4)) &&
                       (phi_t5 == this->copyDestFileIndex)) {
                temp_t1 = this->buttonYOffsets[phi_t5] + phi_ra;
            } else {
                temp_t1 = phi_ra + this->buttonYOffsets[phi_t5] + this->fileNamesY[phi_t5];
            }

            temp_t1 += 2;

            for (phi_a1 = 0; phi_a1 < 8; phi_a1++, phi_t2 += 4, phi_t0 += WREG(40)) {
                this->windowContentVtx[phi_t2].v.ob[0] = this->windowContentVtx[phi_t2 + 2].v.ob[0] =
                    WREG(41) + phi_t0 + 0x40;
                this->windowContentVtx[phi_t2 + 1].v.ob[0] = this->windowContentVtx[phi_t2 + 3].v.ob[0] =
                    this->windowContentVtx[phi_t2].v.ob[0] + WREG(42);
                this->windowContentVtx[phi_t2].v.ob[1] = this->windowContentVtx[phi_t2 + 1].v.ob[1] = temp_t1 - 3;
                this->windowContentVtx[phi_t2 + 2].v.ob[1] = this->windowContentVtx[phi_t2 + 3].v.ob[1] =
                    this->windowContentVtx[phi_t2].v.ob[1] - WREG(43);
            }

            phi_t0 = this->windowPosX - 14;
            temp_t1 -= 0x16;

            for (phi_a1 = 0; phi_a1 < 4; phi_a1++, phi_t2 += 4) {
                this->windowContentVtx[phi_t2].v.ob[0] = this->windowContentVtx[phi_t2 + 2].v.ob[0] = phi_t0;
                this->windowContentVtx[phi_t2 + 1].v.ob[0] = this->windowContentVtx[phi_t2 + 3].v.ob[0] =
                    this->windowContentVtx[phi_t2].v.ob[0] + D_80812820[phi_a1];
                this->windowContentVtx[phi_t2].v.ob[1] = this->windowContentVtx[phi_t2 + 1].v.ob[1] = temp_t1;
                this->windowContentVtx[phi_t2 + 2].v.ob[1] = this->windowContentVtx[phi_t2 + 3].v.ob[1] =
                    this->windowContentVtx[phi_t2].v.ob[1] - D_80812828[phi_a1];
                phi_t0 += D_80812818[phi_a1];
            }

            this->windowContentVtx[phi_t2 - 15].v.tc[0] = this->windowContentVtx[phi_t2 - 13].v.tc[0] = 0x400;

            phi_t0 = this->windowPosX + 63;
            temp_t1 += 4;

            for (phi_a1 = 0; phi_a1 < 20; phi_a1++, phi_t2 += 4, phi_t0 += 9) {
                this->windowContentVtx[phi_t2].v.ob[0] = this->windowContentVtx[phi_t2 + 2].v.ob[0] = phi_t0;
                this->windowContentVtx[phi_t2 + 1].v.ob[0] = this->windowContentVtx[phi_t2 + 3].v.ob[0] =
                    this->windowContentVtx[phi_t2].v.ob[0] + 0xA;
                this->windowContentVtx[phi_t2].v.ob[1] = this->windowContentVtx[phi_t2 + 1].v.ob[1] = temp_t1;
                this->windowContentVtx[phi_t2 + 2].v.ob[1] = this->windowContentVtx[phi_t2 + 3].v.ob[1] =
                    this->windowContentVtx[phi_t2].v.ob[1] - 0xA;

                if (phi_a1 == 9) {
                    phi_t0 = this->windowPosX + 54;
                    temp_t1 -= 8;
                }
            }

            phi_t0 = this->windowPosX + 4;
            temp_t1 -= 0xA;

            for (phi_a1 = 0; phi_a1 < 10; phi_a1++, phi_t2 += 4, phi_t0 += 0x10) {
                this->windowContentVtx[phi_t2].v.ob[0] = this->windowContentVtx[phi_t2 + 2].v.ob[0] = phi_t0;
                this->windowContentVtx[phi_t2 + 1].v.ob[0] = this->windowContentVtx[phi_t2 + 3].v.ob[0] =
                    this->windowContentVtx[phi_t2].v.ob[0] + 0x10;
                this->windowContentVtx[phi_t2].v.ob[1] = this->windowContentVtx[phi_t2 + 1].v.ob[1] = temp_t1;
                this->windowContentVtx[phi_t2 + 2].v.ob[1] = this->windowContentVtx[phi_t2 + 3].v.ob[1] =
                    this->windowContentVtx[phi_t2].v.ob[1] - 0x10;
            }
        } else {
            phi_t2 += 0xA8;
        }
    }

    phi_t0 = this->windowPosX - 6;
    phi_ra = -0xC;

    for (phi_t5 = 0; phi_t5 < 2; phi_t5++, phi_t2 += 4, phi_ra -= 0x10) {
        this->windowContentVtx[phi_t2].v.ob[0] = this->windowContentVtx[phi_t2 + 2].v.ob[0] = phi_t0;
        this->windowContentVtx[phi_t2 + 1].v.ob[0] = this->windowContentVtx[phi_t2 + 3].v.ob[0] =
            this->windowContentVtx[phi_t2].v.ob[0] + 0x40;
        this->windowContentVtx[phi_t2].v.ob[1] = this->windowContentVtx[phi_t2 + 1].v.ob[1] =
            this->buttonYOffsets[phi_t5 + 3] + phi_ra;
        this->windowContentVtx[phi_t2 + 2].v.ob[1] = this->windowContentVtx[phi_t2 + 3].v.ob[1] =
            this->windowContentVtx[phi_t2].v.ob[1] - 0x10;
        this->windowContentVtx[phi_t2 + 1].v.tc[0] = this->windowContentVtx[phi_t2 + 3].v.tc[0] = 0x800;
    }

    this->windowContentVtx[phi_t2].v.ob[0] = this->windowContentVtx[phi_t2 + 2].v.ob[0] = phi_t0;
    this->windowContentVtx[phi_t2 + 1].v.ob[0] = this->windowContentVtx[phi_t2 + 3].v.ob[0] =
        this->windowContentVtx[phi_t2].v.ob[0] + 0x40;
    this->windowContentVtx[phi_t2].v.ob[1] = this->windowContentVtx[phi_t2 + 1].v.ob[1] =
        this->buttonYOffsets[5] - 0x34;
    this->windowContentVtx[phi_t2 + 2].v.ob[1] = this->windowContentVtx[phi_t2 + 3].v.ob[1] =
        this->windowContentVtx[phi_t2].v.ob[1] - 0x10;
    this->windowContentVtx[phi_t2 + 1].v.tc[0] = this->windowContentVtx[phi_t2 + 3].v.tc[0] = 0x800;

    phi_t2 += 4;

    if (((this->menuMode == FS_MENU_MODE_CONFIG) && (this->configMode >= CM_MAIN_MENU)) ||
        ((this->menuMode == FS_MENU_MODE_SELECT) && (this->selectMode == SM_CONFIRM_FILE))) {
        if (this->menuMode == FS_MENU_MODE_CONFIG) {
            if ((this->configMode == CM_SELECT_COPY_SOURCE) || (this->configMode == CM_SELECT_COPY_DEST) ||
                (this->configMode == CM_ERASE_SELECT)) {
                phi_t5 = D_8081283C[this->buttonIndex];
            } else if ((this->configMode == CM_ERASE_CONFIRM) || (this->configMode == CM_COPY_CONFIRM)) {
                phi_t5 = D_80812844[this->buttonIndex];
            } else {
                phi_t5 = D_80812830[this->buttonIndex];
            }
        } else {
            phi_t5 = D_80812848[this->confirmButtonIndex];
        }

        this->windowContentVtx[phi_t2].v.ob[0] = this->windowContentVtx[phi_t2 + 2].v.ob[0] = this->windowPosX - 0xA;
        this->windowContentVtx[phi_t2 + 1].v.ob[0] = this->windowContentVtx[phi_t2 + 3].v.ob[0] =
            this->windowContentVtx[phi_t2].v.ob[0] + 0x48;
        this->windowContentVtx[phi_t2].v.ob[1] = this->windowContentVtx[phi_t2 + 1].v.ob[1] =
            this->windowContentVtx[phi_t5].v.ob[1] + 4;
        this->windowContentVtx[phi_t2 + 2].v.ob[1] = this->windowContentVtx[phi_t2 + 3].v.ob[1] =
            this->windowContentVtx[phi_t2].v.ob[1] - 0x18;
        this->windowContentVtx[phi_t2 + 1].v.tc[0] = this->windowContentVtx[phi_t2 + 3].v.tc[0] = 0x900;
        this->windowContentVtx[phi_t2 + 2].v.tc[1] = this->windowContentVtx[phi_t2 + 3].v.tc[1] = 0x300;
    }

    this->windowContentVtx[phi_t2 + 4].v.ob[0] = this->windowContentVtx[phi_t2 + 6].v.ob[0] = this->windowPosX + 0x3A;
    this->windowContentVtx[phi_t2 + 5].v.ob[0] = this->windowContentVtx[phi_t2 + 7].v.ob[0] =
        this->windowContentVtx[phi_t2 + 4].v.ob[0] + 0x80;
    this->windowContentVtx[phi_t2 + 4].v.ob[1] = this->windowContentVtx[phi_t2 + 5].v.ob[1] =
        this->windowContentVtx[D_80812830[this->warningButtonIndex]].v.ob[1];
    this->windowContentVtx[phi_t2 + 6].v.ob[1] = this->windowContentVtx[phi_t2 + 7].v.ob[1] =
        this->windowContentVtx[phi_t2 + 4].v.ob[1] - 0x10;
    this->windowContentVtx[phi_t2 + 5].v.tc[0] = this->windowContentVtx[phi_t2 + 7].v.tc[0] = 0x1000;
}

static u16 D_8081284C[] = { 0x007C, 0x0124, 0x01CC };

static void* sQuestItemTextures[] = {
    gFileSelKokiriEmeraldTex,   gFileSelGoronRubyTex,       gFileSelZoraSapphireTex,
    gFileSelForestMedallionTex, gFileSelFireMedallionTex,   gFileSelWaterMedallionTex,
    gFileSelSpiritMedallionTex, gFileSelShadowMedallionTex, gFileSelLightMedallionTex,
};

static s16 sQuestItemRed[] = { 255, 255, 255, 0, 255, 0, 255, 200, 200 };
static s16 sQuestItemGreen[] = { 255, 255, 255, 255, 60, 100, 130, 50, 200 };
static s16 sQuestItemBlue[] = { 255, 255, 255, 0, 0, 255, 0, 255, 0 };
static s16 sQuestItemFlags[] = { 0x0012, 0x0013, 0x0014, 0x0000, 0x0001, 0x0002, 0x0003, 0x0004, 0x0005 };
static s16 sNamePrimColors[2][3] = { { 255, 255, 255 }, { 100, 100, 100 } };
static void* sHeartTextures[] = { gHeartFullTex, gDefenseHeartFullTex };

void FileChoose_DrawFileInfo(GameState* thisx, s16 fileIndex, s16 isActive) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    Font* sp54 = &this->font;
    s32 heartType;
    s16 i;
    s16 vtxOffset;
    s16 j;
    s16 deathCountSplit[3];

    Color_RGB8 heartColor = { HEARTS_PRIM_R, HEARTS_PRIM_G, HEARTS_PRIM_B };
    if (CVarGetInteger(CVAR_COSMETIC("Consumable.Hearts.Changed"), 0)) {
        heartColor = CVarGetColor24(CVAR_COSMETIC("Consumable.Hearts.Value"), heartColor);
    }
    Color_RGB8 heartBorder = { HEARTS_ENV_R, HEARTS_ENV_G, HEARTS_ENV_B };
    if (CVarGetInteger(CVAR_COSMETIC("Consumable.HeartBorder.Changed"), 0)) {
        heartBorder = CVarGetColor24(CVAR_COSMETIC("Consumable.HeartBorder.Value"), heartBorder);
    }
    Color_RGB8 ddColor = { HEARTS_DD_ENV_R, HEARTS_DD_ENV_G, HEARTS_DD_ENV_B };
    if (CVarGetInteger(CVAR_COSMETIC("Consumable.DDHearts.Changed"), 0)) {
        ddColor = CVarGetColor24(CVAR_COSMETIC("Consumable.DDHearts.Value"), ddColor);
    }
    Color_RGB8 ddBorder = { HEARTS_DD_PRIM_R, HEARTS_DD_PRIM_G, HEARTS_DD_PRIM_B };
    if (CVarGetInteger(CVAR_COSMETIC("Consumable.DDHeartBorder.Changed"), 0)) {
        ddBorder = CVarGetColor24(CVAR_COSMETIC("Consumable.DDHeartBorder.Value"), ddBorder);
    }

    OPEN_DISPS(this->state.gfxCtx);

    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineLERP(POLY_OPA_DISP++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, TEXEL0, 0,
                      PRIMITIVE, 0);

    // draw file name
    if (this->nameAlpha[fileIndex] != 0) {
        gSPVertex(POLY_OPA_DISP++, &this->windowContentVtx[D_8081284C[fileIndex]], 32, 0);
        gDPSetPrimColor(POLY_OPA_DISP++, 0x00, 0x00, sNamePrimColors[isActive][0], sNamePrimColors[isActive][1],
                        sNamePrimColors[isActive][2], this->nameAlpha[fileIndex]);

        // #region SOH [NTSC] - Convert playerName to display appropriately
        u8 filenameLanguage = Save_GetSaveMetaInfo(fileIndex)->filenameLanguage;
        for (i = 0, vtxOffset = 0; vtxOffset < 0x20; i++, vtxOffset += 4) {
            u8 curChar = Save_GetSaveMetaInfo(fileIndex)->playerName[i];
            if (ResourceMgr_GetGameRegion(0) == GAME_REGION_PAL && gSaveContext.language != LANGUAGE_JPN) {
                if (filenameLanguage != NAME_LANGUAGE_PAL) {
                    // Remove JPN Characters from the pool (set them to ' ')
                    if (curChar >= 0x0A && curChar < 0xAB) {
                        curChar = 0xDF;
                    } else if (curChar == 0xE7 || curChar == 0xE8) {
                        curChar = 0xDF;
                    }

                    // Convert NTSC char to PAL
                    if (curChar >= 0xAB && curChar <= 0xDF) {
                        curChar -= 0xA1;
                    } else if (curChar == 0xE4) {
                        curChar -= 0xA5;
                    } else if (curChar == 0xEA) {
                        curChar -= 0xAA;
                    }
                }
            } else { // GAME_REGION_NTSC
                if (filenameLanguage == NAME_LANGUAGE_PAL) {
                    // Convert PAL char to NTSC
                    if (curChar >= 0xA && curChar <= 0x3E) {
                        curChar += 0xA1;
                    } else if (curChar == 0x3F) {
                        curChar += 0xA5;
                    } else if (curChar == 0x40) {
                        curChar += 0xAA;
                    }
                }
            }
            // #endregion
            FileChoose_DrawCharacter(this->state.gfxCtx, sp54->fontBuf + curChar * FONT_CHAR_TEX_SIZE, vtxOffset);
        }
    }

    if ((fileIndex == this->selectedFileIndex) || (fileIndex == this->copyDestFileIndex)) {
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetCombineLERP(POLY_OPA_DISP++, 1, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0, 1, 0, PRIMITIVE, 0, TEXEL0, 0,
                          PRIMITIVE, 0);
        gDPSetPrimColor(POLY_OPA_DISP++, 0x00, 0x00, 255, 255, 255, this->fileInfoAlpha[fileIndex]);
        gSPVertex(POLY_OPA_DISP++, &this->windowContentVtx[D_8081284C[fileIndex]] + 0x24, 12, 0);

        FileChoose_SplitNumber(Save_GetSaveMetaInfo(fileIndex)->deaths, &deathCountSplit[0], &deathCountSplit[1],
                               &deathCountSplit[2]);

        // draw death count
        if (GameInteractor_Should(VB_FILE_SELECT_DRAW_DEATHS, true, this)) {
            for (i = 0, vtxOffset = 0; i < 3; i++, vtxOffset += 4) {
                FileChoose_DrawCharacter(this->state.gfxCtx, sp54->fontBuf + deathCountSplit[i] * FONT_CHAR_TEX_SIZE,
                                         vtxOffset);
            }
        }

        gDPPipeSync(POLY_OPA_DISP++);

        heartType = (Save_GetSaveMetaInfo(fileIndex)->defense == 0) ? 0 : 1;

        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0,
                          PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0);
        if (heartType) {
            gDPSetPrimColor(POLY_OPA_DISP++, 0x00, 0x00, ddColor.r, ddColor.g, ddColor.b,
                            this->fileInfoAlpha[fileIndex]);
            gDPSetEnvColor(POLY_OPA_DISP++, ddBorder.r, ddBorder.g, ddBorder.b, 255);
        } else {
            gDPSetPrimColor(POLY_OPA_DISP++, 0x00, 0x00, heartColor.r, heartColor.g, heartColor.b,
                            this->fileInfoAlpha[fileIndex]);
            gDPSetEnvColor(POLY_OPA_DISP++, heartBorder.r, heartBorder.g, heartBorder.b, 255);
        }

        i = Save_GetSaveMetaInfo(fileIndex)->healthCapacity / FULL_HEART_HEALTH;

        if (GameInteractor_Should(VB_FILE_SELECT_DRAW_HEARTS, true, this)) {
            // draw hearts
            for (vtxOffset = 0, j = 0; j < i; j++, vtxOffset += 4) {
                gSPVertex(POLY_OPA_DISP++, &this->windowContentVtx[D_8081284C[fileIndex] + vtxOffset] + 0x30, 4, 0);

                POLY_OPA_DISP = FileChoose_QuadTextureIA8(POLY_OPA_DISP, sHeartTextures[heartType], 0x10, 0x10, 0);
            }
        }

        gDPPipeSync(POLY_OPA_DISP++);

        // Use file info alpha to match fading
        u8 textAlpha = this->fileInfoAlpha[fileIndex];
        if (textAlpha >= 200) {
            textAlpha = 255;
        }

        if (GameInteractor_Should(VB_FILE_SELECT_DRAW_QUEST_ITEMS, true, this, fileIndex, textAlpha)) {
            // draw quest items
            for (vtxOffset = 0, j = 0; j < 9; j++, vtxOffset += 4) {
                if (Save_GetSaveMetaInfo(fileIndex)->questItems & gBitFlags[sQuestItemFlags[j]]) {
                    gSPVertex(POLY_OPA_DISP++, &this->windowContentVtx[D_8081284C[fileIndex] + vtxOffset] + 0x80, 4, 0);
                    gDPPipeSync(POLY_OPA_DISP++);
                    gDPSetPrimColor(POLY_OPA_DISP++, 0x00, 0x00, sQuestItemRed[j], sQuestItemGreen[j],
                                    sQuestItemBlue[j], this->fileInfoAlpha[fileIndex]);
                    gDPSetEnvColor(POLY_OPA_DISP++, 0, 0, 0, 0);

                    if (j < 3) {
                        gDPLoadTextureBlock(POLY_OPA_DISP++, sQuestItemTextures[j], G_IM_FMT_RGBA, G_IM_SIZ_32b, 16, 16,
                                            0, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOLOD,
                                            G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOLOD);
                        gSP1Quadrangle(POLY_OPA_DISP++, 0, 2, 3, 1, 0);

                    } else {
                        POLY_OPA_DISP = FileChoose_QuadTextureIA8(POLY_OPA_DISP, sQuestItemTextures[j], 0x10, 0x10, 0);
                    }
                }
            }
        }
    }

    CLOSE_DISPS(this->state.gfxCtx);
}

static void* sFileInfoBoxTextures[] = {
    gFileSelFileInfoBox1Tex, gFileSelFileInfoBox2Tex, gFileSelFileInfoBox3Tex,
    gFileSelFileInfoBox4Tex, gFileSelFileInfoBox5Tex,
};

static void* sTitleLabels[4][9] = {
    { gFileSelPleaseSelectAFileENGTex, gFileSelOpenThisFileENGTex, gFileSelCopyWhichFileENGTex,
      gFileSelCopyToWhichFileENGTex, gFileSelAreYouSureENGTex, gFileSelFileCopiedENGTex, gFileSelEraseWhichFileENGTex,
      gFileSelAreYouSure2ENGTex, gFileSelFileErasedENGTex },
    { gFileSelPleaseSelectAFileGERTex, gFileSelOpenThisFileGERTex, gFileSelWhichFile1GERTex,
      gFileSelCopyToWhichFileGERTex, gFileSelAreYouSureGERTex, gFileSelFileCopiedGERTex, gFileSelWhichFile2GERTex,
      gFileSelAreYouSure2GERTex, gFileSelFileErasedGERTex },
    { gFileSelPleaseSelectAFileFRATex, gFileSelOpenThisFileFRATex, gFileSelCopyWhichFileFRATex,
      gFileSelCopyToWhichFileFRATex, gFileSelAreYouSureFRATex, gFileSelFileCopiedFRATex, gFileSelEraseWhichFileFRATex,
      gFileSelAreYouSure2FRATex, gFileSelFileErasedFRATex },
    { gFileSelPleaseSelectAFileJPNTex, gFileSelOpenThisFileJPNTex, gFileSelWhichFile1JPNTex,
      gFileSelCopyToWhichFileJPNTex, gFileSelAreYouSureJPNTex, gFileSelFileCopiedJPNTex, gFileSelEraseWhichFileJPNTex,
      gFileSelAreYouSure2JPNTex, gFileSelFileErasedJPNTex },
};

static void* sWarningLabels[4][5] = {
    { gFileSelNoFileToCopyENGTex, gFileSelNoFileToEraseENGTex, gFileSelNoEmptyFileENGTex, gFileSelFileEmptyENGTex,
      gFileSelFileInUseENGTex },
    { gFileSelNoFileToCopyGERTex, gFileSelNoFileToEraseGERTex, gFileSelNoEmptyFileGERTex, gFileSelFileEmptyGERTex,
      gFileSelFileInUseGERTex },
    { gFileSelNoFileToCopyFRATex, gFileSelNoFileToEraseFRATex, gFileSelNoEmptyFileFRATex, gFileSelFileEmptyFRATex,
      gFileSelFileInUseFRATex },
    { gFileSelNoFileToCopyJPNTex, gFileSelNoFileToEraseJPNTex, gFileSelNoEmptyFileJPNTex, gFileSelFileEmptyJPNTex,
      gFileSelFileInUseJPNTex },
};

static void* sFileButtonTextures[4][3] = {
    { gFileSelFile1ButtonENGTex, gFileSelFile2ButtonENGTex, gFileSelFile3ButtonENGTex },
    { gFileSelFile1ButtonGERTex, gFileSelFile2ButtonGERTex, gFileSelFile3ButtonGERTex },
    { gFileSelFile1ButtonFRATex, gFileSelFile2ButtonFRATex, gFileSelFile3ButtonFRATex },
    { gFileSelFile1ButtonJPNTex, gFileSelFile2ButtonJPNTex, gFileSelFile3ButtonJPNTex },
};

static void* sActionButtonTextures[4][4] = {
    { gFileSelCopyButtonENGTex, gFileSelEraseButtonENGTex, gFileSelYesButtonENGTex, gFileSelQuitButtonENGTex },
    { gFileSelCopyButtonGERTex, gFileSelEraseButtonGERTex, gFileSelYesButtonGERTex, gFileSelQuitButtonGERTex },
    { gFileSelCopyButtonFRATex, gFileSelEraseButtonFRATex, gFileSelYesButtonFRATex, gFileSelQuitButtonFRATex },
    { gFileSelCopyButtonJPNTex, gFileSelEraseButtonJPNTex, gFileSelYesButtonJPNTex, gFileSelQuitButtonJPNTex },
};

static void* sOptionsButtonTextures[] = {
    gFileSelOptionsButtonENGTex,
    gFileSelOptionsButtonGERTex,
    gFileSelOptionsButtonENGTex,
    gFileSelOptionsButtonJPNTex,
};

const char* FileChoose_GetQuestChooseTitleTexName(Language lang) {
    switch (lang) {
        case LANGUAGE_ENG:
        default:
            return gFileSelPleaseChooseAQuestENGTex;
        case LANGUAGE_FRA:
            return gFileSelPleaseChooseAQuestFRATex;
        case LANGUAGE_GER:
            return gFileSelPleaseChooseAQuestGERTex;
        case LANGUAGE_JPN:
            return gFileSelPleaseChooseAQuestJPNTex;
    }
}

const char* FileChoose_GetSohOptionsTitleTexName(Language lang) {
    switch (lang) {
        case LANGUAGE_ENG:
        default:
            return gFileSelBossRushSettingsENGText;
        case LANGUAGE_FRA:
            return gFileSelBossRushSettingsFRAText;
        case LANGUAGE_GER:
            return gFileSelBossRushSettingsGERText;
        case LANGUAGE_JPN:
            return gFileSelBossRushSettingsJPNText;
    }
}

// #region SOH - quest label, drawn as the 64DD disk label with its lettering covered and our own text on top
static void FileChoose_DrawQuestLabelBox(FileChooseContext* this, Vtx* labelVtx) {
    // pieces of the 44x16 disk label as left, right, top, bottom in texels.
    // "DISK" covers columns 11 to 37 and rows 3 to 12, so that area is filled by stretching row 2 down over it.
    // filtering reads half a texel lower, so each texel shows half a row higher than its place on the quad.
    // the stretched piece ends on row 13 rather than 14 so the bottom bevel lines up with the sides again
    static const s16 pieces[][4] = {
        { 0, 10, 0, 16 }, { 40, 44, 0, 16 }, { 10, 40, 0, 2 }, { 10, 40, 2, 13 }, { 10, 40, 13, 16 },
    };
    const int stretchedPiece = 3;
    Vtx* vtx = Graph_Alloc(this->state.gfxCtx, ARRAY_COUNT(pieces) * 4 * sizeof(Vtx));

    OPEN_DISPS(this->state.gfxCtx);

    for (int i = 0; i < ARRAY_COUNT(pieces); i++) {
        Vtx* quad = &vtx[i * 4];
        for (int j = 0; j < 4; j++) {
            int x = pieces[i][(j & 1) ? 1 : 0];
            int y = pieces[i][(j & 2) ? 3 : 2];
            quad[j] = labelVtx[0];
            quad[j].v.ob[0] = labelVtx[0].v.ob[0] + x;
            quad[j].v.ob[1] = labelVtx[0].v.ob[1] - y;
            quad[j].v.tc[0] = x << 5;
            // filtering adds half a texel, so 2 lands on the middle of row 2
            quad[j].v.tc[1] = (i == stretchedPiece) ? 2 << 5 : y << 5;
        }
    }

    gDPLoadTextureBlock(POLY_OPA_DISP++, gFileSelDISKButtonTex, G_IM_FMT_IA, G_IM_SIZ_16b, 44, 16, 0,
                        G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD,
                        G_TX_NOLOD);
    gSPVertex(POLY_OPA_DISP++, vtx, ARRAY_COUNT(pieces) * 4, 0);
    for (int i = 0; i < ARRAY_COUNT(pieces); i++) {
        gSP1Quadrangle(POLY_OPA_DISP++, i * 4, i * 4 + 2, i * 4 + 3, i * 4 + 1, 0);
    }

    CLOSE_DISPS(this->state.gfxCtx);
}

static void FileChoose_DrawQuestLabelText(FileChooseContext* this, Vtx* labelVtx, const char* text, u8 alpha) {
    // the blank part of the label spans columns 8 to 40 and rows 3 to 12
    // glyphs are 16x16 with capitals on rows 1 to 12, so 12 makes capitals 9 tall
    const int glyphSize = 12;
    const float scale = glyphSize / 16.0f;
    // the font puts A-Z at 0x0A when loaded in PAL order, 0xAB when loaded in NTSC order
    int letterA =
        (ResourceMgr_GetGameRegion(0) == GAME_REGION_PAL && gSaveContext.language != LANGUAGE_JPN) ? 0x0A : 0xAB;
    int len = strlen(text);
    // space letters by their font width, pulled half a unit closer so they stay inside the label
    float offsets[8];
    float inkWidth = 0.0f;
    for (int i = 0; i < len; i++) {
        offsets[i] = inkWidth;
        inkWidth += (i + 1 < len) ? Ship_GetCharFontWidth(text[i]) * scale - 0.5f
                                  : (Ship_GetCharFontWidth(text[i]) - 1) * scale;
    }
    // glyph ink starts one texel in from the left of the cell
    float left = labelVtx[0].v.ob[0] + 24 - inkWidth / 2 - scale;
    int top = labelVtx[0].v.ob[1] - 3;
    Vtx* vtx = Graph_Alloc(this->state.gfxCtx, len * 4 * sizeof(Vtx));

    OPEN_DISPS(this->state.gfxCtx);

    for (int i = 0; i < len; i++) {
        Vtx* quad = &vtx[i * 4];
        for (int j = 0; j < 4; j++) {
            quad[j] = labelVtx[0];
            quad[j].v.ob[0] = (int)(left + offsets[i] + 0.5f) + ((j & 1) ? glyphSize : 0);
            quad[j].v.ob[1] = top - ((j & 2) ? glyphSize : 0);
            quad[j].v.tc[0] = (j & 1) ? 16 << 5 : 0;
            quad[j].v.tc[1] = (j & 2) ? 16 << 5 : 0;
        }
    }

    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineLERP(POLY_OPA_DISP++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, TEXEL0, 0,
                      PRIMITIVE, 0);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 0, 0, 0, alpha);
    gSPVertex(POLY_OPA_DISP++, vtx, len * 4, 0);
    for (int i = 0; i < len; i++) {
        FileChoose_DrawCharacter(this->state.gfxCtx,
                                 this->font.fontBuf + (letterA + text[i] - 'A') * FONT_CHAR_TEX_SIZE, i * 4);
    }

    // back to the combiner the file buttons use
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0, PRIMITIVE,
                      ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0);

    CLOSE_DISPS(this->state.gfxCtx);
}
// Crop each title's wordmark to fit the existing disk-label inset.
// UVs are in the logo's original 160x160 coordinates; installed HD replacements retain their detail.
static bool FileChoose_DrawQuestBadge(FileChooseContext* this, Vtx* labelVtx, const char* fileQuest, u8 alpha) {
    const char* logo = ModQuests_GetFileLogo(fileQuest);
    if (logo == NULL) return false;
    const bool dawnDusk = strcmp(logo, "__OTR__textures/dawndusk/file_select/title_wordmark") == 0;
    if (!dawnDusk && strcmp(logo, "__OTR__objects/object_ml_mag/gMlTitleLogoTex") != 0) return false;
    const s16 left = dawnDusk ? 12 : 67;
    const s16 right = dawnDusk ? 148 : 130;
    const s16 top = dawnDusk ? 55 : 105;
    const s16 bottom = dawnDusk ? 104 : 126;
    Vtx* vtx = Graph_Alloc(this->state.gfxCtx, 4 * sizeof(Vtx));
    for (int j = 0; j < 4; j++) {
        vtx[j] = labelVtx[0];
        vtx[j].v.ob[0] += (j & 1) ? 41 : 8;
        vtx[j].v.ob[1] -= (j & 2) ? 13 : 2;
        vtx[j].v.tc[0] = ((j & 1) ? right : left) << 5;
        vtx[j].v.tc[1] = ((j & 2) ? bottom : top) << 5;
    }
    OPEN_DISPS(this->state.gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineLERP(POLY_OPA_DISP++, TEXEL0, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0,
                      TEXEL0, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, alpha);
    gDPSetTileCustom(POLY_OPA_DISP++, G_IM_FMT_RGBA, G_IM_SIZ_32b, 160, 160, 0,
                     G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP,
                     G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
    gDPSetTextureImage(POLY_OPA_DISP++, G_IM_FMT_RGBA, G_IM_SIZ_32b, 160, logo);
    gDPLoadSync(POLY_OPA_DISP++);
    gDPLoadTile(POLY_OPA_DISP++, G_TX_LOADTILE, 0, 0, 159 << 2, 159 << 2);
    gSPVertex(POLY_OPA_DISP++, vtx, 4, 0);
    gSP1Quadrangle(POLY_OPA_DISP++, 0, 2, 3, 1, 0);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0,
                      PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0);
    CLOSE_DISPS(this->state.gfxCtx);
    return true;
}

// #endregion

// Real quest logo from the game assets: shield/sword emblem, series and
// Ocarina of Time text, plus the mode subtitle (Randomizer / Boss Rush /
// Master Quest texture, Speedrun as text, mod quest logo/name).
static void FileChoose_DrawQuestLogo(FileChooseContext* this, s16 dy) {
    OPEN_DISPS(this->state.gfxCtx);
    switch (this->questType[this->buttonIndex]) {
        case QUEST_NORMAL:
            gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, this->logoAlpha);
            FileChoose_DrawTextureI8(this->state.gfxCtx, gTitleTheLegendOfTextTex, 72, 8, 156, 108 + dy, 72, 8, 1024,
                                     1024);
            FileChoose_DrawTextureI8(this->state.gfxCtx, gTitleOcarinaOfTimeTMTextTex, 96, 8, 154, 163 + dy, 96, 8, 1024,
                                     1024);
            FileChoose_DrawImageRGBA32(this->state.gfxCtx, 160, 135 + dy, gTitleZeldaShieldLogoTex, 160, 160);
            break;

        case QUEST_MASTER:
            gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, this->logoAlpha);
            FileChoose_DrawTextureI8(this->state.gfxCtx, gTitleTheLegendOfTextTex, 72, 8, 156, 108 + dy, 72, 8, 1024,
                                     1024);
            FileChoose_DrawTextureI8(this->state.gfxCtx, gTitleOcarinaOfTimeTMTextTex, 96, 8, 154, 163 + dy, 96, 8, 1024,
                                     1024);
            FileChoose_DrawImageRGBA32(this->state.gfxCtx, 160, 135 + dy, gTitleZeldaShieldLogoMQTex, 160, 160);
            if (gSaveContext.language == LANGUAGE_JPN || ResourceMgr_GetGameVersion(0) == OOT_NTSC_JP_MQ) {
                FileChoose_DrawImageRGBA32(this->state.gfxCtx, 243, 184 + dy, gTitleUraLogoTex, 40, 40);
                gDPPipeSync(POLY_OPA_DISP++);
                gDPSetCycleType(POLY_OPA_DISP++, G_CYC_2CYCLE);
                gDPSetRenderMode(POLY_OPA_DISP++, G_RM_PASS, G_RM_XLU_SURF2);
                gDPSetCombineLERP(POLY_OPA_DISP++, TEXEL1, PRIMITIVE, PRIM_LOD_FRAC, TEXEL0, 0, 0, 0, TEXEL0,
                                  PRIMITIVE, ENVIRONMENT, COMBINED, ENVIRONMENT, COMBINED, 0, PRIMITIVE, 0);

                gDPSetPrimColor(POLY_OPA_DISP++, 0, 0x80, 170, 255, 255, 255);
                gDPSetEnvColor(POLY_OPA_DISP++, ZREG(34), 100 + ZREG(35), 255 + ZREG(36), 255);

                gDPLoadTextureBlock(POLY_OPA_DISP++, gTitleTitleJPNTex, G_IM_FMT_I, G_IM_SIZ_8b, 128, 16, 0,
                                    G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOMIRROR | G_TX_WRAP,
                                    G_TX_NOMASK, G_TX_NOLOD);
                gDPLoadMultiBlock(POLY_OPA_DISP++, gTitleFlameEffectTex, 0x100, 1, G_IM_FMT_I, G_IM_SIZ_8b, 32, 32,
                                  0, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, 5, 5, 2, 1);
                gDPSetTileSize(POLY_OPA_DISP++, 1, 0 & 0x7F, 0 & 0x7F, (0 & 0x7F) + ((32 - 1) << 2),
                               (0 & 0x7F) + ((32 - 1) << 2));
                gSPTextureRectangle(POLY_OPA_DISP++, 114 << 2, (179 + dy) << 2, (114 + 128) << 2, (195 + dy) << 2,
                                    G_TX_RENDERTILE, 0, 0, 1 << 10, 1 << 10);
            } else {
                FileChoose_DrawImageRGBA32(this->state.gfxCtx, 182, 180 + dy, gTitleMasterQuestSubtitleTex, 128, 32);
            }
            break;

        case QUEST_RANDOMIZER:
            gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, this->logoAlpha);
            FileChoose_DrawTextureI8(this->state.gfxCtx, gTitleTheLegendOfTextTex, 72, 8, 156, 108 + dy, 72, 8, 1024,
                                     1024);
            FileChoose_DrawTextureI8(this->state.gfxCtx, gTitleOcarinaOfTimeTMTextTex, 96, 8, 154, 163 + dy, 96, 8, 1024,
                                     1024);
            FileChoose_DrawImageRGBA32(
                this->state.gfxCtx, 160, 135 + dy,
                ResourceMgr_GameHasOriginal() ? gTitleZeldaShieldLogoTex : gTitleZeldaShieldLogoMQTex, 160, 160);
            FileChoose_DrawImageRGBA32(this->state.gfxCtx, 182, 180 + dy, gTitleRandomizerSubtitleTex, 128, 32);
            break;

        case QUEST_BOSSRUSH:
            gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, this->logoAlpha);
            FileChoose_DrawTextureI8(this->state.gfxCtx, gTitleTheLegendOfTextTex, 72, 8, 156, 108 + dy, 72, 8, 1024,
                                     1024);
            FileChoose_DrawTextureI8(this->state.gfxCtx, gTitleOcarinaOfTimeTMTextTex, 96, 8, 154, 163 + dy, 96, 8, 1024,
                                     1024);
            FileChoose_DrawImageRGBA32(
                this->state.gfxCtx, 160, 135 + dy,
                ResourceMgr_GameHasOriginal() ? gTitleZeldaShieldLogoTex : gTitleZeldaShieldLogoMQTex, 160, 160);
            FileChoose_DrawImageRGBA32(this->state.gfxCtx, 182, 180 + dy, gTitleBossRushSubtitleTex, 128, 32);
            break;

        case QUEST_SPEEDRUN:
        case QUEST_SPEEDRUN_MASTER:
            gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, this->logoAlpha);
            FileChoose_DrawTextureI8(this->state.gfxCtx, gTitleTheLegendOfTextTex, 72, 8, 156, 108 + dy, 72, 8, 1024,
                                     1024);
            FileChoose_DrawTextureI8(this->state.gfxCtx, gTitleOcarinaOfTimeTMTextTex, 96, 8, 154, 163 + dy, 96, 8, 1024,
                                     1024);
            FileChoose_DrawImageRGBA32(this->state.gfxCtx, 160, 135 + dy,
                                       this->questType[this->buttonIndex] == QUEST_SPEEDRUN_MASTER
                                           ? gTitleZeldaShieldLogoMQTex
                                           : gTitleZeldaShieldLogoTex,
                                       160, 160);
            // No subtitle texture exists for speedrun, so the name is drawn as text instead.
            Interface_DrawTextLine(this->state.gfxCtx,
                                   this->questType[this->buttonIndex] == QUEST_SPEEDRUN_MASTER ? "Speedrun MQ"
                                                                                               : "Speedrun",
                                   130, 176 + dy, 255, 255, 255, this->logoAlpha, 1.0f, true);
            break;

        default:
            FileChoose_DrawModQuestLogo(this, this->questType[this->buttonIndex] - QUEST_MOD, dy);
            break;
    }
    CLOSE_DISPS(this->state.gfxCtx);
}


// The real quest logo scaled into the gold-glass quest card (78..242 x
// 54..170): shield/sword emblem, series/Ocarina text and the mode subtitle
// from the game assets, at 68% of the native logo size centred on x=160.
static void FileChoose_DrawQuestLogoInCard(FileChooseContext* this) {
    s8 quest = this->questType[this->buttonIndex];
    const char* shield = gTitleZeldaShieldLogoTex;
    const char* subtitle = NULL;
    // Brown/gold card interior drawn under the logo so no vanilla blue
    // shows around it; the logo blends into the gold-glass panel.
    OPEN_DISPS(this->state.gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gSPDisplayList(POLY_OPA_DISP++, sScreenFillSetupDL);
    // Contiguous 4px strips: the old 15px step with 14px height left a
    // 1px gap per strip where the vanilla blue showed through as stripes.
    for (s32 strip = 0; strip < 29; strip++) {
        s32 y0 = 54 + strip * 4;
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 40 - strip / 3, 31 - strip / 4, 18 - strip / 6, 255);
        gDPFillRectangle(POLY_OPA_DISP++, 78, y0, 241, y0 + 3);
    }
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, this->logoAlpha);
    CLOSE_DISPS(this->state.gfxCtx);
    if (quest >= QUEST_MOD) {
        const char* logo = ModQuests_GetLogo(quest - QUEST_MOD);
        const char* name = ModQuests_GetName(quest - QUEST_MOD);
        if (logo != NULL) {
            FileChoose_DrawImageRGBA32Scaled(this->state.gfxCtx, 160, 112, logo, 160, 160, 109, 109);
            return;
        }
        FileChoose_DrawTextureI8(this->state.gfxCtx, gTitleTheLegendOfTextTex, 72, 8, 157, 94, 49, 5, 1505, 1638);
        FileChoose_DrawTextureI8(this->state.gfxCtx, gTitleOcarinaOfTimeTMTextTex, 96, 8, 156, 131, 65, 5, 1512,
                                 1638);
        FileChoose_DrawImageRGBA32Scaled(this->state.gfxCtx, 160, 112, shield, 160, 160, 109, 109);
        if (name != NULL) {
            Interface_DrawTextLine(this->state.gfxCtx, (char*)name,
                                   160 - FileChoose_GetTextLineWidth(name) * 34 / 100, 140, 255, 255, 255,
                                   this->logoAlpha, 0.68f, true);
        }
        return;
    }
    switch (quest) {
        case QUEST_MASTER:
            shield = gTitleZeldaShieldLogoMQTex;
            subtitle = gTitleMasterQuestSubtitleTex;
            break;
        case QUEST_RANDOMIZER:
            shield = ResourceMgr_GameHasOriginal() ? gTitleZeldaShieldLogoTex : gTitleZeldaShieldLogoMQTex;
            subtitle = gTitleRandomizerSubtitleTex;
            break;
        case QUEST_BOSSRUSH:
            shield = ResourceMgr_GameHasOriginal() ? gTitleZeldaShieldLogoTex : gTitleZeldaShieldLogoMQTex;
            subtitle = gTitleBossRushSubtitleTex;
            break;
        case QUEST_SPEEDRUN_MASTER:
            shield = gTitleZeldaShieldLogoMQTex;
            break;
        default:
            break;
    }
    FileChoose_DrawTextureI8(this->state.gfxCtx, gTitleTheLegendOfTextTex, 72, 8, 157, 94, 49, 5, 1505, 1638);
    FileChoose_DrawTextureI8(this->state.gfxCtx, gTitleOcarinaOfTimeTMTextTex, 96, 8, 156, 131, 65, 5, 1512, 1638);
    FileChoose_DrawImageRGBA32Scaled(this->state.gfxCtx, 160, 112, shield, 160, 160, 109, 109);
    if (quest == QUEST_MASTER &&
        (gSaveContext.language == LANGUAGE_JPN || ResourceMgr_GetGameVersion(0) == OOT_NTSC_JP_MQ)) {
        FileChoose_DrawImageRGBA32Scaled(this->state.gfxCtx, 216, 146, gTitleUraLogoTex, 40, 40, 27, 27);
    } else if (subtitle != NULL) {
        FileChoose_DrawImageRGBA32Scaled(this->state.gfxCtx, 175, 143, subtitle, 128, 32, 87, 22);
    } else if (quest == QUEST_SPEEDRUN || quest == QUEST_SPEEDRUN_MASTER) {
        Interface_DrawTextLine(this->state.gfxCtx, quest == QUEST_SPEEDRUN_MASTER ? "Speedrun MQ" : "Speedrun", 140,
                               140, 255, 255, 255, this->logoAlpha, 0.68f, true);
    }
}

/**
 * Draw most window contents including buttons, labels, and icons.
 * Does not include anything from the keyboard and settings windows.
 */
void FileChoose_DrawWindowContents(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    s16 fileIndex;
    s16 temp;
    s16 i;
    s16 quadVtxIndex;
    s16 isActive;
    s16 pad;
    char* tex;

    switch (this->configMode) {
        case CM_QUEST_MENU:
        case CM_ROTATE_TO_NAME_ENTRY:
        case CM_START_QUEST_MENU:
        case CM_QUEST_TO_MAIN:
        case CM_NAME_ENTRY_TO_QUEST_MENU:
        case CM_ROTATE_TO_BOSS_RUSH_MENU:
        case CM_ROTATE_TO_SETTINGS_MENU:
            tex = FileChoose_GetQuestChooseTitleTexName(gSaveContext.language);
            break;
        case CM_BOSS_RUSH_MENU:
        case CM_START_BOSS_RUSH_MENU:
        case CM_BOSS_RUSH_TO_QUEST:
        case CM_SETTINGS_MENU:
        case CM_START_SETTINGS_MENU:
        case CM_SETTINGS_MENU_TO_QUEST:
        case CM_NAME_ENTRY_TO_SETTINGS_MENU:
            tex = FileChoose_GetSohOptionsTitleTexName(gSaveContext.language);
            break;
        default:
            tex = sTitleLabels[gSaveContext.language][this->titleLabel];
            break;
    }

    OPEN_DISPS(this->state.gfxCtx);
    DrawSeedHashSprites(this);

    // draw title label
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0, PRIMITIVE,
                      ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, this->titleAlpha[0]);
    gDPSetEnvColor(POLY_OPA_DISP++, 0, 0, 0, 0);
    gSPVertex(POLY_OPA_DISP++, this->windowContentVtx, 4, 0);
    gDPLoadTextureBlock(POLY_OPA_DISP++, tex, G_IM_FMT_IA, G_IM_SIZ_8b, 128, 16, 0, G_TX_NOMIRROR | G_TX_WRAP,
                        G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
    gSP1Quadrangle(POLY_OPA_DISP++, 0, 2, 3, 1, 0);

    // draw next title label
    if ((this->configMode == CM_QUEST_MENU) || (this->configMode == CM_START_QUEST_MENU) ||
        this->configMode == CM_NAME_ENTRY_TO_QUEST_MENU || this->configMode == CM_NAME_ENTRY_TO_SETTINGS_MENU) {
        // #region SOH [Enhancement] - Hide Quest Modes
        // Only draw the control stick prompts and arrows when there's more than one quest to cycle through.
        if (SohFileSelect_CountVisibleQuests() > 1) {
            // #endregion
            // draw control stick prompts.
            Gfx_SetupDL_39Opa(this->state.gfxCtx);
            gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
            gDPLoadTextureBlock(POLY_OPA_DISP++, gArrowCursorTex, G_IM_FMT_IA, G_IM_SIZ_8b, 16, 24, 0,
                                G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, 4, G_TX_NOMASK, G_TX_NOLOD,
                                G_TX_NOLOD);
            FileChoose_DrawTextRec(this->state.gfxCtx, this->stickLeftPrompt.arrowColorR,
                                   this->stickLeftPrompt.arrowColorG, this->stickLeftPrompt.arrowColorB,
                                   this->stickLeftPrompt.arrowColorA, this->stickLeftPrompt.arrowTexX,
                                   this->stickLeftPrompt.arrowTexY, this->stickLeftPrompt.z, 0, 0, -1.0f, 1.0f);
            FileChoose_DrawTextRec(this->state.gfxCtx, this->stickRightPrompt.arrowColorR,
                                   this->stickRightPrompt.arrowColorG, this->stickRightPrompt.arrowColorB,
                                   this->stickRightPrompt.arrowColorA, this->stickRightPrompt.arrowTexX,
                                   this->stickRightPrompt.arrowTexY, this->stickRightPrompt.z, 0, 0, 1.0f, 1.0f);
            gDPLoadTextureBlock(POLY_OPA_DISP++, gControlStickTex, G_IM_FMT_IA, G_IM_SIZ_8b, 16, 16, 0,
                                G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, 4, G_TX_NOMASK, G_TX_NOLOD,
                                G_TX_NOLOD);
            FileChoose_DrawTextRec(this->state.gfxCtx, this->stickLeftPrompt.stickColorR,
                                   this->stickLeftPrompt.stickColorG, this->stickLeftPrompt.stickColorB,
                                   this->stickLeftPrompt.stickColorA, this->stickLeftPrompt.stickTexX,
                                   this->stickLeftPrompt.stickTexY, this->stickLeftPrompt.z, 0, 0, -1.0f, 1.0f);
            FileChoose_DrawTextRec(this->state.gfxCtx, this->stickRightPrompt.stickColorR,
                                   this->stickRightPrompt.stickColorG, this->stickRightPrompt.stickColorB,
                                   this->stickRightPrompt.stickColorA, this->stickRightPrompt.stickTexX,
                                   this->stickRightPrompt.stickTexY, this->stickRightPrompt.z, 0, 0, 1.0f, 1.0f);
        }

        if (!FileChoose_RemakeMode(this)) {
            FileChoose_DrawQuestLogo(this, 0);
        }
    } else if (this->configMode == CM_BOSS_RUSH_MENU) {
        FileChoose_DrawBossRushMenuWindowContents(this);
    } else if (this->configMode == CM_SETTINGS_MENU && IS_SPEEDRUN) {
        FileChoose_DrawSpeedrunMenuWindowContents(this);
    } else if (this->configMode == CM_SETTINGS_MENU) {
        uint8_t language = (gSaveContext.language == LANGUAGE_JPN) ? LANGUAGE_ENG : gSaveContext.language;
        uint8_t textAlpha = this->randomizerUIAlpha;

        for (uint8_t index = 0; index <= RSM_OPEN_RANDOMIZER_SETTINGS; index++) {
            uint8_t textColorR = 255;
            uint8_t textColorG = 255;
            uint8_t textColorB = 255;

            // If current index is the selected one, make the text yellow.
            if (this->randomizerIndex == index) {
                textColorB = 80;
            }

            // If no randomizer is loaded and text is "start randomizer" or when a seed is generating, make all options
            // gray.
            if ((index == RSM_START_RANDOMIZER && !FleetGame_HasGeneratedSeed(this->buttonIndex) &&
                 !Randomizer_IsSeedGenerated() && !Randomizer_IsSpoilerLoaded()) ||
                generating) {
                textColorR = textColorG = textColorB = 100;
            }

            Interface_DrawTextLine(this->state.gfxCtx, SohFileSelect_GetSettingText(index, language), 70,
                                   (80 + (index * 16)), textColorR, textColorG, textColorB, textAlpha, 0.8f, true);
        }

        // Show text to indicate randomizer is being generated.
        if (generating) {
            Interface_DrawTextLine(this->state.gfxCtx, SohFileSelect_GetSettingText(RSM_GENERATING, language), 70,
                                   (80 + 64), 255, 255, 255, textAlpha, 0.8f, true);
        }

        // If no randomizer is generated and "start randomizer" is selected, show text to explain why user can't start
        // the randomizer.
        if (!FleetGame_HasGeneratedSeed(this->buttonIndex) && !Randomizer_IsSeedGenerated() &&
            !Randomizer_IsSpoilerLoaded() && this->randomizerIndex == RSM_START_RANDOMIZER) {
            Interface_DrawTextLine(this->state.gfxCtx,
                                   SohFileSelect_GetSettingText(RSM_NO_RANDOMIZER_GENERATED, language), 70, (80 + 64),
                                   240, 80, 80, textAlpha, 0.8f, true);
        }

        FileChoose_DrawListCursorArrow(this, textAlpha, 62, 85 + 16 * this->randomizerIndex, false);

    } else if (this->configMode != CM_ROTATE_TO_NAME_ENTRY && this->configMode != CM_START_BOSS_RUSH_MENU &&
               this->configMode != CM_ROTATE_TO_BOSS_RUSH_MENU && this->configMode != CM_BOSS_RUSH_TO_QUEST &&
               this->configMode != CM_START_SETTINGS_MENU && this->configMode != CM_ROTATE_TO_SETTINGS_MENU &&
               this->configMode != CM_SETTINGS_MENU_TO_QUEST && this->configMode != CM_NAME_ENTRY_TO_SETTINGS_MENU) {
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, this->titleAlpha[1]);
        gDPLoadTextureBlock(POLY_OPA_DISP++, sTitleLabels[gSaveContext.language][this->nextTitleLabel], G_IM_FMT_IA,
                            G_IM_SIZ_8b, 128, 16, 0, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK,
                            G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
        gSP1Quadrangle(POLY_OPA_DISP++, 0, 2, 3, 1, 0);

        temp = 4;

        gDPPipeSync(POLY_OPA_DISP++);

        // draw file info box (large box when a file is selected)
        for (fileIndex = 0; fileIndex < 3; fileIndex++, temp += 20) {
            gDPPipeSync(POLY_OPA_DISP++);
            gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, this->windowColor[0], this->windowColor[1], this->windowColor[2],
                            this->fileInfoAlpha[fileIndex]);

            if (GameInteractor_Should(VB_FILE_SELECT_DRAW_FILE_INFO_BOX, true, this)) {
                gSPVertex(POLY_OPA_DISP++, &this->windowContentVtx[temp], 20, 0);

                for (quadVtxIndex = 0, i = 0; i < 5; i++, quadVtxIndex += 4) {
                    gDPLoadTextureBlock(POLY_OPA_DISP++, sFileInfoBoxTextures[i], G_IM_FMT_IA, G_IM_SIZ_16b,
                                        sFileInfoBoxPartWidths[i], 56, 0, G_TX_NOMIRROR | G_TX_WRAP,
                                        G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
                    gSP1Quadrangle(POLY_OPA_DISP++, quadVtxIndex, quadVtxIndex + 2, quadVtxIndex + 3, quadVtxIndex + 1,
                                   0);
                }
            }
        }

        for (i = 0; i < 3; i++, temp += 20) {
            // draw file button
            gSPVertex(POLY_OPA_DISP++, &this->windowContentVtx[temp], 20, 0);

            isActive = ((this->n64ddFlag == this->n64ddFlags[i]) || (this->nameBoxAlpha[i] == 0)) ? 0 : 1;

            if (!FileChoose_IsSaveCompatible(Save_GetSaveMetaInfo(i)) && Save_GetSaveMetaInfo(i)->valid) {
                gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, sWindowContentColors[1][0], sWindowContentColors[1][1],
                                sWindowContentColors[1][2], this->fileButtonAlpha[i]);
            } else {
                gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, sWindowContentColors[isActive][0],
                                sWindowContentColors[isActive][1], sWindowContentColors[isActive][2],
                                this->fileButtonAlpha[i]);
            }

            gDPLoadTextureBlock(POLY_OPA_DISP++, sFileButtonTextures[gSaveContext.language][i], G_IM_FMT_IA,
                                G_IM_SIZ_16b, 64, 16, 0, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP,
                                G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
            gSP1Quadrangle(POLY_OPA_DISP++, 0, 2, 3, 1, 0);

            // draw file name box
            if (!FileChoose_IsSaveCompatible(Save_GetSaveMetaInfo(i))) {
                gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, sWindowContentColors[1][0], sWindowContentColors[1][1],
                                sWindowContentColors[1][2], this->nameBoxAlpha[i]);
            } else {
                gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, sWindowContentColors[isActive][0],
                                sWindowContentColors[isActive][1], sWindowContentColors[isActive][2],
                                this->nameBoxAlpha[i]);
            }

            gDPLoadTextureBlock(POLY_OPA_DISP++, gFileSelNameBoxTex, G_IM_FMT_IA, G_IM_SIZ_16b, 108, 16, 0,
                                G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK,
                                G_TX_NOLOD, G_TX_NOLOD);
            gSP1Quadrangle(POLY_OPA_DISP++, 4, 6, 7, 5, 0);

            // draw disk label for 64DD
            if (this->n64ddFlags[i]) {
                gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, sWindowContentColors[isActive][0],
                                sWindowContentColors[isActive][1], sWindowContentColors[isActive][2],
                                this->nameBoxAlpha[i]);
                gDPLoadTextureBlock(POLY_OPA_DISP++, gFileSelDISKButtonTex, G_IM_FMT_IA, G_IM_SIZ_16b, 44, 16, 0,
                                    G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK,
                                    G_TX_NOLOD, G_TX_NOLOD);
                gSP1Quadrangle(POLY_OPA_DISP++, 8, 10, 11, 9, 0);
            }

            // draw quest label (rando, speedrun or MQ)
            const char* questLabelText = NULL;
            u8 questLabelAlpha = 0;
            switch (Save_GetSaveMetaInfo(i)->quest) {
                case QUEST_RANDOMIZER:
                    questLabelText = "RAND";
                    break;
                case QUEST_SPEEDRUN:
                case QUEST_SPEEDRUN_MASTER:
                    questLabelText = "RUN";
                    break;
                case QUEST_MASTER:
                    questLabelText = "MQ";
                    break;
                case QUEST_NORMAL:
                    questLabelText = ModQuests_GetFileLabel(Save_GetSaveMetaInfo(i)->modQuest);
                    break;
            }
            if (!Save_GetSaveMetaInfo(i)->valid) {
                questLabelText = NULL;
            }
            if (questLabelText != NULL) {
                if (!FileChoose_IsSaveCompatible(Save_GetSaveMetaInfo(i))) {
                    questLabelAlpha = this->nameBoxAlpha[i];
                    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, sWindowContentColors[1][0], sWindowContentColors[1][1],
                                    sWindowContentColors[1][2], questLabelAlpha);
                } else {
                    questLabelAlpha = this->nameAlpha[i];
                    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, sWindowContentColors[isActive][0],
                                    sWindowContentColors[isActive][1], sWindowContentColors[isActive][2],
                                    questLabelAlpha);
                }
                FileChoose_DrawQuestLabelBox(this, &this->windowContentVtx[temp + 8]);
                // put back the file button vertices the label replaced
                gSPVertex(POLY_OPA_DISP++, &this->windowContentVtx[temp], 20, 0);
            }

            // draw connectors
            if (!FileChoose_IsSaveCompatible(Save_GetSaveMetaInfo(i)) && Save_GetSaveMetaInfo(i)->valid) {
                gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, sWindowContentColors[1][0], sWindowContentColors[1][1],
                                sWindowContentColors[1][2], this->fileButtonAlpha[i]);
            } else {
                gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, sWindowContentColors[isActive][0],
                                sWindowContentColors[isActive][1], sWindowContentColors[isActive][2],
                                this->connectorAlpha[i]);
            }
            gDPLoadTextureBlock(POLY_OPA_DISP++, gFileSelConnectorTex, G_IM_FMT_IA, G_IM_SIZ_8b, 24, 16, 0,
                                G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK,
                                G_TX_NOLOD, G_TX_NOLOD);
            gSP1Quadrangle(POLY_OPA_DISP++, 12, 14, 15, 13, 0);

            if (this->n64ddFlags[i] || Save_GetSaveMetaInfo(i)->quest != QUEST_NORMAL || questLabelText != NULL) {
                gSP1Quadrangle(POLY_OPA_DISP++, 16, 18, 19, 17, 0);
            }

            // drawn last since it loads its own vertices over the ones above
            if (questLabelText != NULL) {
                if (Save_GetSaveMetaInfo(i)->quest != QUEST_NORMAL ||
                    !FileChoose_DrawQuestBadge(this, &this->windowContentVtx[temp + 8],
                                               Save_GetSaveMetaInfo(i)->modQuest, questLabelAlpha)) {
                    FileChoose_DrawQuestLabelText(this, &this->windowContentVtx[temp + 8], questLabelText, questLabelAlpha);
                }
            }
        }

        // draw file info
        for (fileIndex = 0; fileIndex < 3; fileIndex++) {
            isActive =
                ((this->n64ddFlag == this->n64ddFlags[fileIndex]) || (this->nameBoxAlpha[fileIndex] == 0)) ? 0 : 1;
            FileChoose_DrawFileInfo(&this->state, fileIndex, isActive);
        }

        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0,
                          PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0);
        gDPSetEnvColor(POLY_OPA_DISP++, 0, 0, 0, 0);
        gSPVertex(POLY_OPA_DISP++, &this->windowContentVtx[0x274], 20, 0);

        // draw primary action buttons (copy/erase)
        for (quadVtxIndex = 0, i = 0; i < 2; i++, quadVtxIndex += 4) {
            gDPPipeSync(POLY_OPA_DISP++);
            gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, this->windowColor[0], this->windowColor[1], this->windowColor[2],
                            this->actionButtonAlpha[i]);
            gDPLoadTextureBlock(POLY_OPA_DISP++, sActionButtonTextures[gSaveContext.language][i], G_IM_FMT_IA,
                                G_IM_SIZ_16b, 64, 16, 0, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP,
                                G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
            gSP1Quadrangle(POLY_OPA_DISP++, quadVtxIndex, quadVtxIndex + 2, quadVtxIndex + 3, quadVtxIndex + 1, 0);
        }

        gDPPipeSync(POLY_OPA_DISP++);

        // draw confirm buttons (yes/quit)
        for (quadVtxIndex = 0, i = 0; i < 2; i++, quadVtxIndex += 4) {
            temp = this->confirmButtonTexIndices[i];

            gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, this->windowColor[0], this->windowColor[1], this->windowColor[2],
                            this->confirmButtonAlpha[i]);
            gDPLoadTextureBlock(POLY_OPA_DISP++, sActionButtonTextures[gSaveContext.language][temp], G_IM_FMT_IA,
                                G_IM_SIZ_16b, 64, 16, 0, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP,
                                G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
            gSP1Quadrangle(POLY_OPA_DISP++, quadVtxIndex, quadVtxIndex + 2, quadVtxIndex + 3, quadVtxIndex + 1, 0);
        }

        // draw options button
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, this->windowColor[0], this->windowColor[1], this->windowColor[2],
                        this->optionButtonAlpha);
        gDPLoadTextureBlock(POLY_OPA_DISP++, sOptionsButtonTextures[gSaveContext.language], G_IM_FMT_IA, G_IM_SIZ_16b,
                            64, 16, 0, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK,
                            G_TX_NOLOD, G_TX_NOLOD);
        gSP1Quadrangle(POLY_OPA_DISP++, 8, 10, 11, 9, 0);

        // draw highlight over currently selected button
        if (((this->menuMode == FS_MENU_MODE_CONFIG) &&
             ((this->configMode == CM_MAIN_MENU) || (this->configMode == CM_SELECT_COPY_SOURCE) ||
              (this->configMode == CM_SELECT_COPY_DEST) || (this->configMode == CM_COPY_CONFIRM) ||
              (this->configMode == CM_ERASE_SELECT) || (this->configMode == CM_ERASE_CONFIRM))) ||
            ((this->menuMode == FS_MENU_MODE_SELECT) && (this->selectMode == SM_CONFIRM_FILE))) {
            gDPPipeSync(POLY_OPA_DISP++);
            gDPSetCombineLERP(POLY_OPA_DISP++, 1, 0, PRIMITIVE, 0, TEXEL0, 0, PRIMITIVE, 0, 1, 0, PRIMITIVE, 0, TEXEL0,
                              0, PRIMITIVE, 0);
            gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, this->highlightColor[0], this->highlightColor[1],
                            this->highlightColor[2], this->highlightColor[3]);
            gDPLoadTextureBlock(POLY_OPA_DISP++, gFileSelBigButtonHighlightTex, G_IM_FMT_I, G_IM_SIZ_8b, 72, 24, 0,
                                G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK,
                                G_TX_NOLOD, G_TX_NOLOD);
            gSP1Quadrangle(POLY_OPA_DISP++, 12, 14, 15, 13, 0);
        }

        // draw warning labels
        if (this->warningLabel > FS_WARNING_NONE) {
            gDPPipeSync(POLY_OPA_DISP++);
            gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0,
                              PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0);
            gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 255, 255, 255, this->emptyFileTextAlpha);
            gDPSetEnvColor(POLY_OPA_DISP++, 0, 0, 0, 0);
            gDPLoadTextureBlock(POLY_OPA_DISP++, sWarningLabels[gSaveContext.language][this->warningLabel], G_IM_FMT_IA,
                                G_IM_SIZ_8b, 128, 16, 0, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP,
                                G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
            gSP1Quadrangle(POLY_OPA_DISP++, 16, 18, 19, 17, 0);
        }

        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIDECALA, G_CC_MODULATEIDECALA);

        CLOSE_DISPS(this->state.gfxCtx);
    }
}

void FileChoose_ConfigModeDraw(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    f32 eyeX;
    f32 eyeY;
    f32 eyeZ;

    OPEN_DISPS(this->state.gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);

    eyeX = 1000.0f * Math_CosS(ZREG(11)) - 1000.0f * Math_SinS(ZREG(11));
    eyeY = ZREG(13);
    eyeZ = 1000.0f * Math_SinS(ZREG(11)) + 1000.0f * Math_CosS(ZREG(11));

    FileChoose_SetView(this, eyeX, eyeY, eyeZ);
    SkyboxDraw_Draw(&this->skyboxCtx, this->state.gfxCtx, 1, this->envCtx.skyboxBlend, eyeX, eyeY, eyeZ);
    gDPSetTextureLUT(POLY_OPA_DISP++, G_TT_NONE);
    ZREG(11) += ZREG(10);
    Environment_UpdateSkybox(NULL, SKYBOX_NORMAL_SKY, &this->envCtx, &this->skyboxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    Gfx_SetupDL_42Opa(this->state.gfxCtx);
    FileChoose_SetView(this, 0.0f, 0.0f, 64.0f);
    FileChoose_SetWindowVtx(&this->state);
    FileChoose_SetWindowContentVtx(&this->state);

    FrameInterpolation_RecordOpenChild(this, this->configMode);

    if (this->configMode != CM_NAME_ENTRY && this->configMode != CM_START_NAME_ENTRY &&
        this->configMode != CM_QUEST_MENU && this->configMode != CM_NAME_ENTRY_TO_QUEST_MENU &&
        this->configMode != CM_SETTINGS_MENU && this->configMode != CM_NAME_ENTRY_TO_SETTINGS_MENU &&
        !FileChoose_RemakeMode(this)) {
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, this->windowColor[0], this->windowColor[1], this->windowColor[2],
                        this->windowAlpha);
        gDPSetEnvColor(POLY_OPA_DISP++, 0, 0, 0, 0);

        Matrix_Translate(0.0f, 0.0f, -93.6f, MTXMODE_NEW);
        Matrix_Scale(0.78f, 0.78f, 0.78f, MTXMODE_APPLY);

        if (this->windowRot != 0) {
            if ((this->configMode >= CM_MAIN_TO_OPTIONS && this->configMode <= CM_OPTIONS_TO_MAIN) ||
                this->configMode == CM_ROTATE_TO_QUEST_MENU || this->configMode == CM_QUEST_TO_MAIN) {
                Matrix_RotateX(this->windowRot / 100.0f, MTXMODE_APPLY);
            } else {
                Matrix_RotateX((this->windowRot - 942.0f) / 100.0f, MTXMODE_APPLY);
            }
        }

        gSPMatrix(POLY_OPA_DISP++, MATRIX_NEWMTX(this->state.gfxCtx), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);

        gSPVertex(POLY_OPA_DISP++, &this->windowVtx[0], 32, 0);
        gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow1DL);

        gSPVertex(POLY_OPA_DISP++, &this->windowVtx[32], 32, 0);
        gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow2DL);

        gSPVertex(POLY_OPA_DISP++, &this->windowVtx[64], 16, 0);
        gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow3DL);

        gDPPipeSync(POLY_OPA_DISP++);

        FileChoose_DrawWindowContents(&this->state);
    }

    // draw name entry menu
    if ((this->configMode >= CM_ROTATE_TO_NAME_ENTRY) && (this->configMode <= CM_NAME_ENTRY_TO_MAIN)) {
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, this->windowColor[0], this->windowColor[1], this->windowColor[2],
                        this->windowAlpha);
        gDPSetEnvColor(POLY_OPA_DISP++, 0, 0, 0, 0);

        Matrix_Translate(0.0f, 0.0f, -93.6f, MTXMODE_NEW);
        Matrix_Scale(0.78f, 0.78f, 0.78f, MTXMODE_APPLY);
        // Invert name select when switching from randomizer settings menu to name entry, otherwise
        // it'll show on the backside while rotating to the menu.
        if (this->configMode == CM_ROTATE_TO_NAME_ENTRY && this->prevConfigMode == CM_SETTINGS_MENU) {
            Matrix_RotateX((this->windowRot - 314.0f) / 100.0f, MTXMODE_APPLY);
        } else {
            Matrix_RotateX((this->windowRot - 628.0f) / 100.0f, MTXMODE_APPLY);
        }
        gSPMatrix(POLY_OPA_DISP++, MATRIX_NEWMTX(this->state.gfxCtx), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);

        if (!FileChoose_RemakeMode(this)) {
            gSPVertex(POLY_OPA_DISP++, &this->windowVtx[0], 32, 0);
            gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow1DL);

            gSPVertex(POLY_OPA_DISP++, &this->windowVtx[32], 32, 0);
            gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow2DL);

            gSPVertex(POLY_OPA_DISP++, &this->windowVtx[64], 16, 0);
            gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow3DL);
        }

        gDPPipeSync(POLY_OPA_DISP++);

        // Kept in remake mode: this draw also owns name-entry input
        // (insert/backspace/END/save); the gold-glass panel covers it.
        if (ResourceMgr_GetGameRegion(0) == GAME_REGION_PAL && gSaveContext.language != LANGUAGE_JPN) {
            FileChoose_DrawNameEntry(&this->state);
        } else { // GAME_REGION_NTSC
            FileChoose_DrawNameEntryNES(&this->state);
        }
    }

    // draw options menu (the remake overlay replaces it in remake mode)
    if ((this->configMode >= CM_MAIN_TO_OPTIONS) && (this->configMode <= CM_OPTIONS_TO_MAIN) &&
        !FileChoose_RemakeMode(this)) {
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, this->windowColor[0], this->windowColor[1], this->windowColor[2],
                        this->windowAlpha);
        gDPSetEnvColor(POLY_OPA_DISP++, 0, 0, 0, 0);

        Matrix_Translate(0.0f, 0.0f, -93.6f, MTXMODE_NEW);
        Matrix_Scale(0.78f, 0.78f, 0.78f, MTXMODE_APPLY);
        Matrix_RotateX((this->windowRot - 314.0f) / 100.0f, MTXMODE_APPLY);

        gSPMatrix(POLY_OPA_DISP++, MATRIX_NEWMTX(this->state.gfxCtx), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);

        gSPVertex(POLY_OPA_DISP++, &this->windowVtx[0], 32, 0);
        gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow1DL);

        gSPVertex(POLY_OPA_DISP++, &this->windowVtx[32], 32, 0);
        gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow2DL);

        gSPVertex(POLY_OPA_DISP++, &this->windowVtx[64], 16, 0);
        gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow3DL);

        gDPPipeSync(POLY_OPA_DISP++);

        if (ResourceMgr_GetGameRegion(0) == GAME_REGION_PAL && gSaveContext.language != LANGUAGE_JPN) {
            FileChoose_DrawOptions(&this->state);
        } else { // GAME_REGION_NTSC
            FileChoose_DrawOptionsNES(&this->state);
        }
    }

    // draw quest menu
    if (!FileChoose_RemakeMode(this) &&
        (this->configMode == CM_QUEST_MENU || (this->configMode == CM_ROTATE_TO_QUEST_MENU) ||
         this->configMode == CM_ROTATE_TO_NAME_ENTRY || this->configMode == CM_QUEST_TO_MAIN ||
         this->configMode == CM_NAME_ENTRY_TO_QUEST_MENU || this->configMode == CM_ROTATE_TO_BOSS_RUSH_MENU ||
         this->configMode == CM_ROTATE_TO_SETTINGS_MENU || this->configMode == CM_NAME_ENTRY_TO_SETTINGS_MENU)) {
        // window
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, this->windowColor[0], this->windowColor[1], this->windowColor[2],
                        this->windowAlpha);
        gDPSetEnvColor(POLY_OPA_DISP++, 0, 0, 0, 0);

        Matrix_Translate(0.0f, 0.0f, -93.6f, MTXMODE_NEW);
        Matrix_Scale(0.78f, 0.78f, 0.78f, MTXMODE_APPLY);
        Matrix_RotateX((this->windowRot - 314.0f) / 100.0f, MTXMODE_APPLY);

        gSPMatrix(POLY_OPA_DISP++, MATRIX_NEWMTX(this->state.gfxCtx), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);

        gSPVertex(POLY_OPA_DISP++, &this->windowVtx[0], 32, 0);
        gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow1DL);

        gSPVertex(POLY_OPA_DISP++, &this->windowVtx[32], 32, 0);
        gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow2DL);

        gSPVertex(POLY_OPA_DISP++, &this->windowVtx[64], 16, 0);
        gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow3DL);

        gDPPipeSync(POLY_OPA_DISP++);

        FileChoose_DrawWindowContents(&this->state);
    }

    // Draw Boss Rush / Randomizer / Speedrun Options Menu
    if (this->configMode == CM_BOSS_RUSH_MENU || this->configMode == CM_ROTATE_TO_BOSS_RUSH_MENU ||
        this->configMode == CM_START_BOSS_RUSH_MENU || this->configMode == CM_BOSS_RUSH_TO_QUEST ||
        this->configMode == CM_SETTINGS_MENU || this->configMode == CM_ROTATE_TO_SETTINGS_MENU ||
        this->configMode == CM_START_SETTINGS_MENU || this->configMode == CM_SETTINGS_MENU_TO_QUEST) {
        // window
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, this->windowColor[0], this->windowColor[1], this->windowColor[2],
                        this->windowAlpha);
        gDPSetEnvColor(POLY_OPA_DISP++, 0, 0, 0, 0);

        Matrix_Translate(0.0f, 0.0f, -93.6f, MTXMODE_NEW);
        Matrix_Scale(0.78f, 0.78f, 0.78f, MTXMODE_APPLY);
        Matrix_RotateX((this->windowRot - 628.0f) / 100.0f, MTXMODE_APPLY);

        gSPMatrix(POLY_OPA_DISP++, MATRIX_NEWMTX(this->state.gfxCtx), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);

        gSPVertex(POLY_OPA_DISP++, &this->windowVtx[0], 32, 0);
        gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow1DL);

        gSPVertex(POLY_OPA_DISP++, &this->windowVtx[32], 32, 0);
        gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow2DL);

        gSPVertex(POLY_OPA_DISP++, &this->windowVtx[64], 16, 0);
        gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow3DL);

        gDPPipeSync(POLY_OPA_DISP++);

        FileChoose_DrawWindowContents(&this->state);
    }

    gDPPipeSync(POLY_OPA_DISP++);
    FileChoose_SetView(this, 0.0f, 0.0f, 64.0f);

    DrawSeedHashSprites(this);

    FrameInterpolation_RecordCloseChild();

    CLOSE_DISPS(this->state.gfxCtx);
}

/**
 * Fade out the main menu elements to transition to select mode.
 * Update function for `SM_FADE_MAIN_TO_SELECT`
 */
void FileChoose_FadeMainToSelect(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    s16 i;

    for (i = 0; i < 3; i++) {
        if (i != this->buttonIndex) {
            this->fileButtonAlpha[i] -= 25;
            this->actionButtonAlpha[FS_BTN_ACTION_COPY] = this->actionButtonAlpha[FS_BTN_ACTION_ERASE] =
                this->optionButtonAlpha = this->fileButtonAlpha[i];

            if (Save_GetSaveMetaInfo(i)->valid) {
                this->nameAlpha[i] = this->nameBoxAlpha[i] = this->fileButtonAlpha[i];
                this->connectorAlpha[i] -= 31;
            }
        }
    }

    this->titleAlpha[0] -= 31;
    this->titleAlpha[1] += 31;
    this->actionTimer--;

    if (this->actionTimer == 0) {
        this->actionTimer = 8;
        this->selectMode++;
        this->confirmButtonIndex = FS_BTN_CONFIRM_YES;
        sLastFileChooseButtonIndex = -1;
    }
}

/**
 * Moves the selected file to the top of the window.
 * Update function for `SM_MOVE_FILE_TO_TOP`
 */
void FileChoose_MoveSelectedFileToTop(GameState* thisx) {
    static s16 fileYOffsets[] = { 0, 16, 32 }; // amount to move by to reach the top of the screen
    FileChooseContext* this = (FileChooseContext*)thisx;
    s16 yStep;

    yStep = ABS(this->buttonYOffsets[this->buttonIndex] - fileYOffsets[this->buttonIndex]) / this->actionTimer;
    this->buttonYOffsets[this->buttonIndex] += yStep;
    this->actionTimer--;

    if ((this->actionTimer == 0) || (this->buttonYOffsets[this->buttonIndex] == fileYOffsets[this->buttonIndex])) {
        this->buttonYOffsets[FS_BTN_SELECT_YES] = this->buttonYOffsets[FS_BTN_SELECT_QUIT] = -24;
        this->actionTimer = 8;
        this->selectMode++;
    }
}

/**
 * Fade in the file info for the selected file.
 * Update function for `SM_FADE_IN_FILE_INFO`
 */
void FileChoose_FadeInFileInfo(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;

    this->fileInfoAlpha[this->buttonIndex] += 25;
    this->nameBoxAlpha[this->buttonIndex] -= 50;

    if (this->nameBoxAlpha[this->buttonIndex] <= 0) {
        this->nameBoxAlpha[this->buttonIndex] = 0;
    }

    this->actionTimer--;

    if (this->actionTimer == 0) {
        this->fileInfoAlpha[this->buttonIndex] = 200;
        this->actionTimer = 8;
        this->selectMode++;
    }

    this->confirmButtonAlpha[FS_BTN_CONFIRM_YES] = this->confirmButtonAlpha[FS_BTN_CONFIRM_QUIT] =
        this->fileInfoAlpha[this->buttonIndex];
}

/**
 * Update the cursor and handle the option that the player picks for confirming the selected file.
 * Update function for `SM_CONFIRM_FILE`
 */
void FileChoose_ConfirmFile(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    Input* input = &this->state.input[0];
    bool dpad = CVarGetInteger(CVAR_SETTING("DpadInText"), 0);

    if (CHECK_BTN_ALL(input->press.button, BTN_START) || (CHECK_BTN_ALL(input->press.button, BTN_A))) {
        if (this->confirmButtonIndex == FS_BTN_CONFIRM_YES) {
            Rumble_Request(300.0f, 180, 20, 100);
            Audio_PlaySfxGeneral(NA_SE_SY_FSEL_DECIDE_L, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                 &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
            // Fleet opens its own session for this slot instead of loading the native save.
            if (FleetGame_SelectFile(this->buttonIndex)) {
                return;
            }
            this->selectMode = SM_FADE_OUT;
            func_800F6964(0xF);
        } else {
            Audio_PlaySfxGeneral(NA_SE_SY_FSEL_CLOSE, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                                 &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
            this->selectMode++;
        }
    } else if (CHECK_BTN_ALL(input->press.button, BTN_B)) {
        Audio_PlaySfxGeneral(NA_SE_SY_FSEL_CLOSE, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                             &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
        this->selectMode++;
    } else if ((ABS(this->stickRelY) >= 30) || (dpad && CHECK_BTN_ANY(input->press.button, BTN_DDOWN | BTN_DUP))) {
        Audio_PlaySfxGeneral(NA_SE_SY_FSEL_CURSOR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                             &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
        this->confirmButtonIndex ^= 1;
    }

    if (sLastFileChooseButtonIndex != this->confirmButtonIndex) {
        GameInteractor_ExecuteOnUpdateFileSelectConfirmationSelection(this->confirmButtonIndex);
        sLastFileChooseButtonIndex = this->confirmButtonIndex;
    }
}

/**
 * Fade out the file info for the selected file before returning to the main menu.
 * Update function for `SM_FADE_OUT_FILE_INFO`
 */
void FileChoose_FadeOutFileInfo(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;

    this->fileInfoAlpha[this->buttonIndex] -= 25;
    this->nameBoxAlpha[this->buttonIndex] += 25;
    this->actionTimer--;

    if (this->actionTimer == 0) {
        this->buttonYOffsets[FS_BTN_SELECT_YES] = this->buttonYOffsets[FS_BTN_SELECT_QUIT] = 0;
        this->nameBoxAlpha[this->buttonIndex] = 200;
        this->fileInfoAlpha[this->buttonIndex] = 0;
        this->nextTitleLabel = FS_TITLE_SELECT_FILE;
        this->actionTimer = 8;
        this->selectMode++;
        sLastFileChooseButtonIndex = -1;
    }

    this->confirmButtonAlpha[0] = this->confirmButtonAlpha[1] = this->fileInfoAlpha[this->buttonIndex];
}

/**
 * Move the selected file back to the slot position then go to config mode for the main menu.
 * Update function for `SM_MOVE_FILE_TO_SLOT`
 */
void FileChoose_MoveSelectedFileToSlot(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    s16 yStep;
    s16 i;

    yStep = ABS(this->buttonYOffsets[this->buttonIndex]) / this->actionTimer;
    this->buttonYOffsets[this->buttonIndex] -= yStep;

    if (this->buttonYOffsets[this->buttonIndex] <= 0) {
        this->buttonYOffsets[this->buttonIndex] = 0;
    }

    for (i = 0; i < 3; i++) {
        if (i != this->buttonIndex) {
            this->fileButtonAlpha[i] += 25;

            if (this->fileButtonAlpha[i] >= 200) {
                this->fileButtonAlpha[i] = 200;
            }

            this->actionButtonAlpha[FS_BTN_ACTION_COPY] = this->actionButtonAlpha[FS_BTN_ACTION_ERASE] =
                this->optionButtonAlpha = this->fileButtonAlpha[i];

            if (Save_GetSaveMetaInfo(i)->valid) {
                this->nameBoxAlpha[i] = this->nameAlpha[i] = this->fileButtonAlpha[i];
                this->connectorAlpha[i] += 31;
            }
        }
    }

    this->titleAlpha[0] -= 31;
    this->titleAlpha[1] += 31;
    this->actionTimer--;

    if (this->actionTimer == 0) {
        this->titleAlpha[0] = 255;
        this->titleAlpha[1] = 0;
        this->titleLabel = this->nextTitleLabel;
        this->actionTimer = 8;
        this->menuMode = FS_MENU_MODE_CONFIG;
        this->configMode = CM_MAIN_MENU;
        this->nextConfigMode = CM_MAIN_MENU;
        this->selectMode = SM_FADE_MAIN_TO_SELECT;
    }
}

/**
 * Fill the screen with black to fade out.
 * Update function for `SM_FADE_OUT`
 */
void FileChoose_FadeOut(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;

    sScreenFillAlpha += VREG(10);

    if (sScreenFillAlpha >= 255) {
        sScreenFillAlpha = 255;
        this->selectMode++;
    }
}

/**
 * Load the save for the appropriate file and start the game.
 * Note: On Debug ROM, File 1 will go to Map Select.
 * Update function for `SM_LOAD_GAME`
 */
void FileChoose_PrepareLoadedSave(GameState* state) {
    state->running = false;

    gSaveContext.respawn[0].entranceIndex = ENTR_LOAD_OPENING;
    gSaveContext.respawnFlag = 0;
    gSaveContext.seqId = (u8)NA_BGM_DISABLED;
    gSaveContext.natureAmbienceId = 0xFF;
    gSaveContext.showTitleCard = true;
    if (!CVarGetInteger(CVAR_ENHANCEMENT("DogFollowsEverywhere"), 0)) {
        gSaveContext.dogParams = 0;
    }
    gSaveContext.timerState = TIMER_STATE_OFF;
    gSaveContext.subTimerState = SUBTIMER_STATE_OFF;
    gSaveContext.eventInf[0] = 0;
    gSaveContext.eventInf[1] = 0;
    gSaveContext.eventInf[2] = 0;
    gSaveContext.eventInf[3] = 0;
    gSaveContext.prevHudVisibilityMode = 0x32;
    gSaveContext.nayrusLoveTimer = 0;
    gSaveContext.healthAccumulator = 0;
    gSaveContext.magicState = MAGIC_STATE_IDLE;
    gSaveContext.prevMagicState = MAGIC_STATE_IDLE;
    gSaveContext.forcedSeqId = NA_BGM_GENERAL_SFX;
    gSaveContext.skyboxTime = 0;
    gSaveContext.nextTransitionType = TRANS_NEXT_TYPE_DEFAULT;
    gSaveContext.nextCutsceneIndex = 0xFFEF;
    gSaveContext.cutsceneTrigger = 0;
    gSaveContext.chamberCutsceneNum = 0;
    gSaveContext.nextDayTime = 0xFFFF;
    gSaveContext.retainWeatherMode = 0;

    for (int buttonIndex = 0; buttonIndex < ARRAY_COUNT(gSaveContext.buttonStatus); buttonIndex++) {
        gSaveContext.buttonStatus[buttonIndex] = BTN_ENABLED;
    }

    gSaveContext.forceRisingButtonAlphas = gSaveContext.nextHudVisibilityMode = gSaveContext.hudVisibilityMode =
        gSaveContext.hudVisibilityModeTimer = gSaveContext.magicCapacity = 0;

    gSaveContext.magicFillTarget = gSaveContext.magic;
    gSaveContext.magic = 0;
    gSaveContext.magicLevel = gSaveContext.magic;

    osSyncPrintf(VT_FGCOL(GREEN));
    osSyncPrintf("Z_MAGIC_NOW_NOW=%d  MAGIC_NOW=%d\n", ((void)0, gSaveContext.magicFillTarget), gSaveContext.magic);
    osSyncPrintf(VT_RST);

    gSaveContext.naviTimer = 0;

    GameInteractor_ExecuteOnLoadGame(gSaveContext.fileNum);
    int32_t fleetRecovery = FleetRuntime_RecoveryEntrance();
    if (fleetRecovery >= 0) {
        gSaveContext.entranceIndex = fleetRecovery;
        gSaveContext.cutsceneIndex = 0;
    }
}

void FileChoose_LoadGame(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    u16 swordEquipValue;
    s32 pad;

    Audio_PlaySfxGeneral(NA_SE_SY_FSEL_DECIDE_L, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                         &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
    gSaveContext.fileNum = this->buttonIndex;
    gSaveContext.gameMode = GAMEMODE_NORMAL;
    Randomizer_WaitForGeneration();

    if ((this->buttonIndex == FS_BTN_SELECT_FILE_1 &&
         Ship_QuestDebugEnabled(Save_GetSaveMetaInfo(this->buttonIndex)->quest)) ||
        this->buttonIndex == 0xFF) {
        if (this->buttonIndex == 0xFF) {
            Sram_InitDebugSave();
        } else {
            Sram_OpenSave();
        }
        SET_NEXT_GAMESTATE(&this->state, Select_Init, SelectContext);
    } else {
        if (this->buttonIndex == 0xFE) {
            Sram_InitBossRushSave();
        } else {
            Sram_OpenSave();
        }
        SET_NEXT_GAMESTATE(&this->state, Play_Init, PlayState);
    }

    FileChoose_PrepareLoadedSave(&this->state);
}

static void (*gSelectModeUpdateFuncs[])(GameState*) = {
    FileChoose_FadeMainToSelect, FileChoose_MoveSelectedFileToTop,  FileChoose_FadeInFileInfo, FileChoose_ConfirmFile,
    FileChoose_FadeOutFileInfo,  FileChoose_MoveSelectedFileToSlot, FileChoose_FadeOut,        FileChoose_LoadGame,
};

void FileChoose_SelectModeUpdate(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;

    gSelectModeUpdateFuncs[this->selectMode](&this->state);
}

void FileChoose_SelectModeDraw(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    f32 eyeX;
    f32 eyeY;
    f32 eyeZ;

    OPEN_DISPS(this->state.gfxCtx);

    gDPPipeSync(POLY_OPA_DISP++);

    eyeX = 1000.0f * Math_CosS(ZREG(11)) - 1000.0f * Math_SinS(ZREG(11));
    eyeY = ZREG(13);
    eyeZ = 1000.0f * Math_SinS(ZREG(11)) + 1000.0f * Math_CosS(ZREG(11));

    FileChoose_SetView(this, eyeX, eyeY, eyeZ);
    SkyboxDraw_Draw(&this->skyboxCtx, this->state.gfxCtx, 1, this->envCtx.skyboxBlend, eyeX, eyeY, eyeZ);
    gDPSetTextureLUT(POLY_OPA_DISP++, G_TT_NONE);
    ZREG(11) += ZREG(10);
    Environment_UpdateSkybox(NULL, SKYBOX_NORMAL_SKY, &this->envCtx, &this->skyboxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    Gfx_SetupDL_42Opa(this->state.gfxCtx);
    FileChoose_SetView(this, 0.0f, 0.0f, 64.0f);
    FileChoose_SetWindowVtx(&this->state);
    FileChoose_SetWindowContentVtx(&this->state);

    if (!FileChoose_RemakeMode(this)) {
        gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, this->windowColor[0], this->windowColor[1], this->windowColor[2],
                        this->windowAlpha);
        gDPSetEnvColor(POLY_OPA_DISP++, 0, 0, 0, 0);

        Matrix_Translate(0.0f, 0.0f, -93.6f, MTXMODE_NEW);
        Matrix_Scale(0.78f, 0.78f, 0.78f, MTXMODE_APPLY);
        Matrix_RotateX(this->windowRot / 100.0f, MTXMODE_APPLY);
        gSPMatrix(POLY_OPA_DISP++, MATRIX_NEWMTX(this->state.gfxCtx), G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);

        gSPVertex(POLY_OPA_DISP++, &this->windowVtx[0], 32, 0);
        gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow1DL);

        gSPVertex(POLY_OPA_DISP++, &this->windowVtx[32], 32, 0);
        gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow2DL);

        gSPVertex(POLY_OPA_DISP++, &this->windowVtx[64], 16, 0);
        gSPDisplayList(POLY_OPA_DISP++, gFileSelWindow3DL);

        FileChoose_DrawWindowContents(&this->state);
    }
    gDPPipeSync(POLY_OPA_DISP++);
    FileChoose_SetView(this, 0.0f, 0.0f, 64.0f);

    CLOSE_DISPS(this->state.gfxCtx);
}

static void (*gFileSelectDrawFuncs[])(GameState*) = {
    FileChoose_InitModeDraw,
    FileChoose_ConfigModeDraw,
    FileChoose_SelectModeDraw,
};

static void (*gFileSelectUpdateFuncs[])(GameState*) = {
    FileChoose_InitModeUpdate,
    FileChoose_ConfigModeUpdate,
    FileChoose_SelectModeUpdate,
};

static const char* randoVersionWarningText[] = {
    // English
    "This save was created on a different version of SoH.\nThings may be broken. Play at your own risk.",
    // German
    "Dieser Spielstand wurde auf einer anderen Version\nvon SoH erstellt.\nEs könnten Fehler auftreten.",
    // French
    "Cette sauvegarde a été créée sur une version\ndifférente de SoH.\nCertaines fonctionnalités peuvent être "
    "corrompues.",
    // Japanese NTSC TODO:
    "This save was created on a different version of SoH.\nThings may be broken. Play at your own risk.",
};

void FileChoose_DrawRandoSaveVersionWarning(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;

    OPEN_DISPS(this->state.gfxCtx);

    // Draw rando seed warning when build version doesn't match for Major or Minor number
    for (int fileIndex = 0; fileIndex < 3; fileIndex++) {
        if (Save_GetSaveMetaInfo(fileIndex)->quest == QUEST_RANDOMIZER && this->menuMode == FS_MENU_MODE_SELECT &&
            (gBuildVersionMajor != Save_GetSaveMetaInfo(fileIndex)->buildVersionMajor ||
             gBuildVersionMinor != Save_GetSaveMetaInfo(fileIndex)->buildVersionMinor)) {

            // Use file info alpha to match fading
            u8 textAlpha = this->fileInfoAlpha[fileIndex];
            if (textAlpha >= 200) {
                textAlpha = 225;
            }

            // Compute the height for a "squished" textbox texture
            s16 height = ((gSaveContext.language == LANGUAGE_ENG) || (gSaveContext.language == LANGUAGE_JPN))
                             ? 32
                             : 40; // English is only 2 lines
            // float math to get a S5.10 number that will squish the texture
            f32 texCoordinateHeightF = 512 / ((f32)height / 64);
            s16 texCoordinateHeightScale = texCoordinateHeightF + 0.5f;
            s16 bottomOffset = 4;

            Gfx_SetupDL_39Opa(this->state.gfxCtx);
            gDPSetAlphaDither(POLY_OPA_DISP++, G_AD_DISABLE);
            gSPClearGeometryMode(POLY_OPA_DISP++, G_SHADE);
            gDPSetCombineLERP(POLY_OPA_DISP++, 0, 0, 0, PRIMITIVE, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, TEXEL0,
                              0, PRIMITIVE, 0);
            gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 0, 0, 0, textAlpha);
            gDPLoadTextureBlock_4b(POLY_OPA_DISP++, gDefaultMessageBackgroundTex, G_IM_FMT_I, 128, 64, 0, G_TX_MIRROR,
                                   G_TX_MIRROR, 7, 0, G_TX_NOLOD, G_TX_NOLOD);
            gSPTextureRectangle(POLY_OPA_DISP++, 32 << 2, (SCREEN_HEIGHT - height - bottomOffset) << 2,
                                (SCREEN_WIDTH - 32) << 2, (SCREEN_HEIGHT - bottomOffset) << 2, G_TX_RENDERTILE, 0, 0,
                                1 << 10, texCoordinateHeightScale << 1);

            Interface_DrawTextLine(this->state.gfxCtx, randoVersionWarningText[gSaveContext.language], 36,
                                   SCREEN_HEIGHT - height, 255, 255, 255, textAlpha, 0.8f, 1);
        }
    }

    CLOSE_DISPS(this->state.gfxCtx);
}


// ---- ReDemake load / file select -------------------------------------------
// Glass-and-gold panel over the skybox: file cards (real save meta only),
// Copy/Erase/Options pills, tap to select, double-tap to open, long-press a
// file for its Copy/Erase menu. Draw and touch share one rect function; each
// row's Y is anchored to the live buttonYOffsets the vanilla animations move,
// scaled into the card layout, so a rect can never drift from what is drawn
// (the old fixed bands put Yes/Quit under the Copy/Erase rows). Indonesian
// follows Settings > General > Language, the same source as the Journal.

#define FS_IK_BACK 11 // RemakeControlsOverlay IconKind IK_BACK (physical B, never LB)

const char* FileSelect_SceneNameForEntrance(int entranceIndex);

static bool FileChoose_Indonesian(void) {
    return CVarGetInteger(CVAR_SETTING("Languages"), 0) == LANGUAGE_INDONESIAN_SETTING;
}

static const char* FileChoose_Str(const char* en, const char* id) {
    return FileChoose_Indonesian() ? id : en;
}

// File-select touch follows the ReDemake panel, not only the native-touch
// menu setting: with TabbedPause on but NativeTouchMenus off, the panel was
// drawn while the gameplay overlay stayed up and taps did nothing.
static bool FileChoose_TouchEnabled(void) {
    return TouchMenu_Enabled() || CVarGetInteger(CVAR_ENHANCEMENT("TabbedPauseMenu"), 0) != 0;
}

static bool FileChoose_QuestMode(FileChooseContext* this) {
    return this->menuMode == FS_MENU_MODE_CONFIG &&
           (this->configMode == CM_ROTATE_TO_QUEST_MENU || this->configMode == CM_QUEST_MENU ||
            this->configMode == CM_START_QUEST_MENU || this->configMode == CM_QUEST_TO_MAIN ||
            this->configMode == CM_NAME_ENTRY_TO_QUEST_MENU);
}

static bool FileChoose_NameMode(FileChooseContext* this) {
    return this->menuMode == FS_MENU_MODE_CONFIG &&
           (this->configMode == CM_ROTATE_TO_NAME_ENTRY || this->configMode == CM_NAME_ENTRY ||
            this->configMode == CM_START_NAME_ENTRY || this->configMode == CM_NAME_ENTRY_TO_MAIN ||
            this->configMode == CM_NAME_ENTRY_TO_SETTINGS_MENU);
}

// States that accept taps and the Back/OK chrome. Everything else (fade,
// setup and animation modes) is display-only: chrome hidden, taps dropped.
static bool FileChoose_Interactive(FileChooseContext* this) {
    if (this->menuMode == FS_MENU_MODE_SELECT) {
        return this->selectMode == SM_CONFIRM_FILE;
    }
    if (this->menuMode != FS_MENU_MODE_CONFIG) {
        return false;
    }
    switch (this->configMode) {
        case CM_MAIN_MENU:
        case CM_SELECT_COPY_SOURCE:
        case CM_SELECT_COPY_DEST:
        case CM_COPY_CONFIRM:
        case CM_ERASE_SELECT:
        case CM_ERASE_CONFIRM:
        // Sub-menus keep Back/OK chrome (A/B are their native verbs); taps
        // simply hit nothing there until those screens get their own zones.
        case CM_QUEST_MENU:
        case CM_NAME_ENTRY:
        case CM_OPTIONS_MENU:
        case CM_BOSS_RUSH_MENU:
        case CM_SETTINGS_MENU:
            return true;
        default:
            return false;
    }
}

// Modes the remake panel owns. Name entry, quest, boss-rush and settings
// menus keep their vanilla window; options gets the gold-glass panel.
static bool FileChoose_RemakeMode(FileChooseContext* this) {
    if (!FileChoose_TouchEnabled()) {
        return false;
    }
    if (FileChoose_QuestMode(this) || FileChoose_NameMode(this)) {
        return true;
    }
    if (this->menuMode == FS_MENU_MODE_SELECT) {
        return true;
    }
    if (this->menuMode != FS_MENU_MODE_CONFIG) {
        return false;
    }
    switch (this->configMode) {
        case CM_FADE_IN_START:
        case CM_FADE_IN_END:
        case CM_MAIN_MENU:
        case CM_SETUP_COPY_SOURCE:
        case CM_SELECT_COPY_SOURCE:
        case CM_SETUP_COPY_DEST_1:
        case CM_SETUP_COPY_DEST_2:
        case CM_SELECT_COPY_DEST:
        case CM_EXIT_TO_COPY_SOURCE_1:
        case CM_EXIT_TO_COPY_SOURCE_2:
        case CM_SETUP_COPY_CONFIRM_1:
        case CM_SETUP_COPY_CONFIRM_2:
        case CM_COPY_CONFIRM:
        case CM_RETURN_TO_COPY_DEST:
        case CM_COPY_ANIM_1:
        case CM_COPY_ANIM_2:
        case CM_COPY_ANIM_3:
        case CM_COPY_ANIM_4:
        case CM_COPY_ANIM_5:
        case CM_COPY_RETURN_MAIN:
        case CM_SETUP_ERASE_SELECT:
        case CM_ERASE_SELECT:
        case CM_SETUP_ERASE_CONFIRM_1:
        case CM_SETUP_ERASE_CONFIRM_2:
        case CM_ERASE_CONFIRM:
        case CM_EXIT_TO_ERASE_SELECT_1:
        case CM_EXIT_TO_ERASE_SELECT_2:
        case CM_ERASE_ANIM_1:
        case CM_ERASE_ANIM_2:
        case CM_ERASE_ANIM_3:
        case CM_EXIT_ERASE_TO_MAIN:
        case CM_MAIN_TO_OPTIONS:
        case CM_OPTIONS_MENU:
        case CM_START_OPTIONS:
        case CM_OPTIONS_TO_MAIN:
            return true;
        default:
            return false;
    }
}

enum {
    FS_HIT_NONE = -1,
    FS_HIT_FILE_0,
    FS_HIT_FILE_1,
    FS_HIT_FILE_2,
    FS_HIT_COPY,
    FS_HIT_ERASE,
    FS_HIT_OPTIONS,
    FS_HIT_YES,
    FS_HIT_QUIT,
    FS_HIT_MENU_COPY,
    FS_HIT_MENU_ERASE,
    FS_HIT_COUNT
};

#define FS_SUB_OPTIONS 100
#define FS_PANEL_X0 36
#define FS_PANEL_X1 284
#define FS_PANEL_Y0 6
#define FS_PANEL_Y1 204
#define FS_CARD_X0 48
#define FS_CARD_X1 272
#define FS_CARD_Y0 62
#define FS_CARD_H 32
#define FS_CARD_STEP 36
#define FS_PILL_Y 168
#define FS_PILL_H 22

static s32 sFsMenuFile = -1; // long-press menu target, -1 closed

// Live row motion, scaled into the card layout and clamped so animation
// offsets (picker -48, select +32, copy-dest -64..+32) slide rows without
// pushing them out of the panel.
static s32 FileChoose_RowDy(FileChooseContext* this, s32 button) {
    s32 dy = -(this->buttonYOffsets[button] * 35) / 100;
    if (dy < -12) {
        dy = -12;
    } else if (dy > 18) {
        dy = 18;
    }
    return dy;
}

static bool FileChoose_RemakeRect(FileChooseContext* this, s32 id, s32* x0, s32* y0, s32* x1, s32* y1) {
    switch (id) {
        case FS_HIT_FILE_0:
        case FS_HIT_FILE_1:
        case FS_HIT_FILE_2: {
            s32 i = id - FS_HIT_FILE_0;
            *x0 = FS_CARD_X0;
            *x1 = FS_CARD_X1;
            *y0 = FS_CARD_Y0 + i * FS_CARD_STEP + FileChoose_RowDy(this, i);
            *y1 = *y0 + FS_CARD_H;
            return true;
        }
        case FS_HIT_COPY:
            *x0 = 48;
            *x1 = 116;
            *y0 = FS_PILL_Y + FileChoose_RowDy(this, FS_BTN_MAIN_COPY);
            *y1 = *y0 + FS_PILL_H;
            return true;
        case FS_HIT_ERASE:
            *x0 = 124;
            *x1 = 192;
            *y0 = FS_PILL_Y + FileChoose_RowDy(this, FS_BTN_MAIN_ERASE);
            *y1 = *y0 + FS_PILL_H;
            return true;
        case FS_HIT_OPTIONS:
            *x0 = 200;
            *x1 = 272;
            *y0 = FS_PILL_Y + FileChoose_RowDy(this, FS_BTN_MAIN_OPTIONS);
            *y1 = *y0 + FS_PILL_H;
            return true;
        case FS_HIT_YES:
            // Yes/Quit live on the confirm rows (buttonYOffsets[3]/[4] at -24
            // in confirm states), not on the main Copy/Erase rows.
            *x0 = 48;
            *x1 = 152;
            *y0 = FS_PILL_Y + FileChoose_RowDy(this, FS_BTN_SELECT_YES);
            *y1 = *y0 + FS_PILL_H;
            return true;
        case FS_HIT_QUIT:
            *x0 = 160;
            *x1 = 272;
            *y0 = FS_PILL_Y + FileChoose_RowDy(this, FS_BTN_SELECT_QUIT);
            *y1 = *y0 + FS_PILL_H;
            return true;
        case FS_HIT_MENU_COPY:
        case FS_HIT_MENU_ERASE: {
            s32 cx0, cy0, cx1, cy1;
            if (sFsMenuFile < 0 ||
                !FileChoose_RemakeRect(this, FS_HIT_FILE_0 + sFsMenuFile, &cx0, &cy0, &cx1, &cy1)) {
                return false;
            }
            *y0 = (sFsMenuFile < 2) ? cy1 + 2 : cy0 - FS_PILL_H - 2;
            *y1 = *y0 + FS_PILL_H;
            *x0 = (id == FS_HIT_MENU_COPY) ? 152 : 214;
            *x1 = *x0 + 58;
            return true;
        }
        default:
            return false;
    }
}

static s32 FileChoose_RemakeAlpha(FileChooseContext* this, s32 id) {
    s32 a;
    switch (id) {
        case FS_HIT_FILE_0:
        case FS_HIT_FILE_1:
        case FS_HIT_FILE_2:
            a = this->fileButtonAlpha[id - FS_HIT_FILE_0];
            break;
        case FS_HIT_COPY:
            a = this->actionButtonAlpha[FS_BTN_ACTION_COPY];
            break;
        case FS_HIT_ERASE:
            a = this->actionButtonAlpha[FS_BTN_ACTION_ERASE];
            break;
        case FS_HIT_OPTIONS:
            a = this->optionButtonAlpha;
            break;
        case FS_HIT_YES:
            a = this->confirmButtonAlpha[FS_BTN_CONFIRM_YES];
            break;
        case FS_HIT_QUIT:
            a = this->confirmButtonAlpha[FS_BTN_CONFIRM_QUIT];
            break;
        case FS_HIT_MENU_COPY:
        case FS_HIT_MENU_ERASE:
            return sFsMenuFile >= 0 ? 255 : 0;
        default:
            return 0;
    }
    if (a < 0) {
        a = 0;
    } else if (a > 200) {
        a = 200;
    }
    return a * 255 / 200;
}

// Which hit id the cursor currently rests on, for the gold highlight. Select
// confirm reads confirmButtonIndex; copy/erase confirm reads buttonIndex.
static s32 FileChoose_SelectedHit(FileChooseContext* this) {
    if (this->menuMode == FS_MENU_MODE_SELECT) {
        return this->confirmButtonIndex == FS_BTN_CONFIRM_YES ? FS_HIT_YES : FS_HIT_QUIT;
    }
    switch (this->configMode) {
        case CM_MAIN_MENU:
            return this->buttonIndex <= FS_BTN_MAIN_FILE_3
                       ? FS_HIT_FILE_0 + this->buttonIndex
                       : (this->buttonIndex == FS_BTN_MAIN_COPY
                              ? FS_HIT_COPY
                              : (this->buttonIndex == FS_BTN_MAIN_ERASE ? FS_HIT_ERASE : FS_HIT_OPTIONS));
        case CM_SELECT_COPY_SOURCE:
        case CM_SELECT_COPY_DEST:
        case CM_ERASE_SELECT:
            return this->buttonIndex <= FS_BTN_COPY_FILE_3 ? FS_HIT_FILE_0 + this->buttonIndex : FS_HIT_QUIT;
        case CM_COPY_CONFIRM:
        case CM_ERASE_CONFIRM:
            return this->buttonIndex == FS_BTN_CONFIRM_YES ? FS_HIT_YES : FS_HIT_QUIT;
        default:
            return FS_HIT_NONE;
    }
}

// --- touch -------------------------------------------------------------------

static s32 sFsFrame = 0;
static s32 sFsDownHit = FS_HIT_NONE;
static f32 sFsDownX = 0.0f;
static f32 sFsDownY = 0.0f;
static f32 sFsMaxDev = 0.0f;
static s32 sFsDownFrame = 0;
static bool sFsDownHeld = false;
static bool sFsMenuByHold = false; // the up ending this hold must not tap through
static s32 sFsLastTapFile = -1;
static s32 sFsLastTapFrame = -1000;
static s32 sFsPendingConfirm = 0; // frames until the queued A fires
static s32 sFsPreselect = -1;     // long-press Copy/Erase source file
static s32 sFsPreselectFrames = 0;

#define FS_TAP_SLOP 14.0f
#define FS_DOUBLE_TAP_FRAMES 14
#define FS_LONG_PRESS_FRAMES 10

static void FileChoose_CursorSfx(void) {
    Audio_PlaySfxGeneral(NA_SE_SY_FSEL_CURSOR, &gSfxDefaultPos, 4, &gSfxDefaultFreqAndVolScale,
                         &gSfxDefaultFreqAndVolScale, &gSfxDefaultReverb);
}

// Queue the activation A for the next frame and strip any A/Start already
// pressed this frame: selection and its warning label must recompute for one
// frame first, so tap+A in the same frame can never skip the warning (the
// main menu only refreshes warningLabel on frames without A).
static void FileChoose_ArmPendingConfirm(FileChooseContext* this) {
    Input* input = &this->state.input[0];
    input->press.button &= ~(BTN_A | BTN_START);
    sFsPendingConfirm = 1;
    sFsLastTapFile = -1;
}

static s32 FileChoose_SubHitTest(FileChooseContext* this, f32 x, f32 y);
static bool FileChoose_HandleSubTap(FileChooseContext* this, s32 hit);

static s32 FileChoose_HitTest(FileChooseContext* this, f32 x, f32 y) {
    if (this->menuMode == FS_MENU_MODE_CONFIG &&
        (this->configMode == CM_NAME_ENTRY || this->configMode == CM_QUEST_MENU ||
         this->configMode == CM_OPTIONS_MENU)) {
        return FileChoose_SubHitTest(this, x, y);
    }
    // Menu pills first: they overlap the card below/above their file.
    static const s32 order[] = { FS_HIT_MENU_COPY, FS_HIT_MENU_ERASE, FS_HIT_FILE_0, FS_HIT_FILE_1,
                                 FS_HIT_FILE_2,    FS_HIT_COPY,       FS_HIT_ERASE,  FS_HIT_OPTIONS,
                                 FS_HIT_YES,       FS_HIT_QUIT };
    s32 i;
    for (i = 0; i < (s32)ARRAY_COUNT(order); i++) {
        s32 id = order[i];
        s32 x0, y0, x1, y1;
        bool relevant;
        if (id == FS_HIT_MENU_COPY || id == FS_HIT_MENU_ERASE) {
            relevant = sFsMenuFile >= 0;
        } else if (id >= FS_HIT_FILE_0 && id <= FS_HIT_FILE_2) {
            relevant = true;
        } else if (id == FS_HIT_COPY || id == FS_HIT_ERASE || id == FS_HIT_OPTIONS) {
            relevant = this->menuMode == FS_MENU_MODE_CONFIG && this->configMode == CM_MAIN_MENU;
        } else if (id == FS_HIT_YES) {
            relevant = (this->menuMode == FS_MENU_MODE_SELECT && this->selectMode == SM_CONFIRM_FILE) ||
                       (this->menuMode == FS_MENU_MODE_CONFIG &&
                        (this->configMode == CM_COPY_CONFIRM || this->configMode == CM_ERASE_CONFIRM));
        } else { // quit: pickers and confirms
            relevant = (this->menuMode == FS_MENU_MODE_SELECT && this->selectMode == SM_CONFIRM_FILE) ||
                       (this->menuMode == FS_MENU_MODE_CONFIG &&
                        (this->configMode == CM_SELECT_COPY_SOURCE || this->configMode == CM_SELECT_COPY_DEST ||
                         this->configMode == CM_COPY_CONFIRM || this->configMode == CM_ERASE_SELECT ||
                         this->configMode == CM_ERASE_CONFIRM));
        }
        if (!relevant || FileChoose_RemakeAlpha(this, id) <= 2) {
            continue;
        }
        if (FileChoose_RemakeRect(this, id, &x0, &y0, &x1, &y1) && x >= x0 && x < x1 && y >= y0 && y < y1) {
            return id;
        }
    }
    return FS_HIT_NONE;
}

static void FileChoose_TapFile(FileChooseContext* this, s32 file) {
    if (this->buttonIndex == file && sFsLastTapFile == file &&
        sFsFrame - sFsLastTapFrame <= FS_DOUBLE_TAP_FRAMES) {
        FileChoose_ArmPendingConfirm(this); // double-tap: open / choose
        return;
    }
    if (this->buttonIndex != file) {
        FileChoose_CursorSfx();
    }
    this->buttonIndex = file;
    sFsLastTapFile = file;
    sFsLastTapFrame = sFsFrame;
}

static void FileChoose_HandleTap(FileChooseContext* this, s32 hit) {
    if (hit >= FS_SUB_OPTIONS) {
        FileChoose_HandleSubTap(this, hit);
        return;
    }
    if (sFsMenuFile >= 0) {
        if (hit == FS_HIT_MENU_COPY || hit == FS_HIT_MENU_ERASE) {
            // Enter the vanilla Copy/Erase flow with this file preselected
            // as the source; the warning check still runs via pending A.
            sFsPreselect = sFsMenuFile;
            sFsPreselectFrames = 120;
            this->buttonIndex = hit == FS_HIT_MENU_COPY ? FS_BTN_MAIN_COPY : FS_BTN_MAIN_ERASE;
            sFsMenuFile = -1;
            FileChoose_ArmPendingConfirm(this);
        } else {
            sFsMenuFile = -1; // tap elsewhere dismisses
        }
        return;
    }
    if (hit >= FS_HIT_FILE_0 && hit <= FS_HIT_FILE_2) {
        if (this->menuMode == FS_MENU_MODE_CONFIG) {
            FileChoose_TapFile(this, hit - FS_HIT_FILE_0);
        }
        return;
    }
    switch (hit) {
        case FS_HIT_COPY:
            this->buttonIndex = FS_BTN_MAIN_COPY;
            FileChoose_ArmPendingConfirm(this);
            break;
        case FS_HIT_ERASE:
            this->buttonIndex = FS_BTN_MAIN_ERASE;
            FileChoose_ArmPendingConfirm(this);
            break;
        case FS_HIT_OPTIONS:
            this->buttonIndex = FS_BTN_MAIN_OPTIONS;
            FileChoose_ArmPendingConfirm(this);
            break;
        case FS_HIT_YES:
        case FS_HIT_QUIT: {
            s32 choice = hit == FS_HIT_YES ? FS_BTN_CONFIRM_YES : FS_BTN_CONFIRM_QUIT;
            if (this->menuMode == FS_MENU_MODE_SELECT) {
                // buttonIndex is the file being opened here; never touch it.
                this->confirmButtonIndex = choice;
            } else if (this->configMode == CM_COPY_CONFIRM || this->configMode == CM_ERASE_CONFIRM) {
                this->buttonIndex = choice;
            } else { // picker Quit
                this->buttonIndex = FS_BTN_COPY_QUIT;
            }
            FileChoose_ArmPendingConfirm(this);
            break;
        }
        default:
            break;
    }
}


// --- submenu touch (quest mode / name keyboard / options) -------------------
// Run 66 failed in the Android build step with no accessible log; the
// touched files compile clean for the Android target locally, so this
// comment-only change retries CI to separate a flake from a real error.
// Encoded hits: options 100+row*16+value (8 = row label, 9 = row body),
// keyboard 200+charIndex, 270 cancel / 271 backspace / 272 END,
// quest 300 left / 301 right / 302 logo-confirm. Draw and touch share the
// rect helpers below so a tap target can never drift from what is drawn.
#define FS_SUB_KEYBOARD 200
#define FS_SUB_CANCEL 270
#define FS_SUB_BACKSPACE 271
#define FS_SUB_END 272
#define FS_SUB_QUEST_LEFT 300
#define FS_SUB_QUEST_RIGHT 301
#define FS_SUB_QUEST_CONFIRM 302

#define FS_KBD_X0 49
#define FS_KBD_COL_W 17
#define FS_KBD_Y0 78
#define FS_KBD_ROW_H 19
#define FS_KBD_BTN_Y 178
#define FS_KBD_BTN_H 20
#define FS_QUEST_CARD_X0 78
#define FS_QUEST_CARD_X1 242
#define FS_QUEST_CARD_Y0 54
#define FS_QUEST_CARD_Y1 170
#define FS_OPT_ROW_Y0 46
#define FS_OPT_ROW_STEP 36
#define FS_OPT_ROW_H 32

static s32 FileChoose_TextWidth(const char* text, f32 scale);
static s32 sFsOptSel = -1;    // options row shown selected (3 = brightness)
static s32 sFsOptGetter = -1; // last vanilla selected row seen

static const char* FileChoose_OptionsValueLabel(s32 row, s32 value) {
    static const char* sound[4] = { "Stereo", "Mono", "Headset", "Surround" };
    if (row == 0) {
        return sound[value & 3];
    }
    if (row == 1) {
        return value == 0 ? FileChoose_Str("Switch", "Ganti") : FileChoose_Str("Hold", "Tahan");
    }
    switch (CVarGetInteger(CVAR_SETTING("Languages"), 0)) {
        case LANGUAGE_GER:
            return "Deutsch";
        case LANGUAGE_FRA:
            return "Francais";
        case LANGUAGE_JPN:
            return "Japanese";
        case LANGUAGE_INDONESIAN_SETTING:
            return "Indonesia";
        default:
            return "English";
    }
}

static s32 FileChoose_OptionsValueCount(s32 row) {
    return row == 0 ? 4 : row == 1 ? 2 : row == 2 ? 1 : 0;
}

static bool FileChoose_OptionsChipRect(s32 row, s32 value, s32* x0, s32* y0, s32* x1, s32* y1) {
    s32 x = FS_CARD_X0 + 10;
    s32 i;
    if (value < 0 || value >= FileChoose_OptionsValueCount(row)) {
        return false;
    }
    for (i = 0; i < value; i++) {
        x += FileChoose_TextWidth(FileChoose_OptionsValueLabel(row, i), 0.75f) + 18;
    }
    *x0 = x;
    *x1 = x + FileChoose_TextWidth(FileChoose_OptionsValueLabel(row, value), 0.75f) + 12;
    *y0 = FS_OPT_ROW_Y0 + row * FS_OPT_ROW_STEP + 16;
    *y1 = *y0 + 14;
    return true;
}

static s32 FileChoose_OptionsSelected(FileChooseContext* this) {
    s32 getter = (ResourceMgr_GetGameRegion(0) == GAME_REGION_PAL && gSaveContext.language != LANGUAGE_JPN)
                     ? FileChoose_OptionsSelectedSettingPAL()
                     : FileChoose_OptionsSelectedSettingNES();
    (void)this;
    if (getter != sFsOptGetter) {
        sFsOptGetter = getter;
        if (sFsOptSel != 3) {
            sFsOptSel = getter;
        }
    }
    return sFsOptSel >= 0 ? sFsOptSel : getter;
}

static void FileChoose_OptionsSelectRow(s32 row) {
    sFsOptSel = row;
    if (row <= FS_SETTING_LANGUAGE) {
        FileChoose_OptionsSetSettingPAL(row);
        FileChoose_OptionsSetSettingNES(row);
        sFsOptGetter = row;
    }
}

static s32 FileChoose_SubHitTest(FileChooseContext* this, f32 x, f32 y) {
    s32 row, value;
    if (this->menuMode != FS_MENU_MODE_CONFIG) {
        return FS_HIT_NONE;
    }
    if (this->configMode == CM_NAME_ENTRY) {
        if (y >= FS_KBD_Y0 && y < FS_KBD_Y0 + 5 * FS_KBD_ROW_H && x >= FS_KBD_X0 &&
            x < FS_KBD_X0 + 13 * FS_KBD_COL_W) {
            return FS_SUB_KEYBOARD + ((s32)(y - FS_KBD_Y0) / FS_KBD_ROW_H) * 13 +
                   ((s32)(x - FS_KBD_X0) / FS_KBD_COL_W);
        }
        if (y >= FS_KBD_BTN_Y && y < FS_KBD_BTN_Y + FS_KBD_BTN_H) {
            if (x >= 49 && x < 109) {
                return FS_SUB_CANCEL;
            }
            if (x >= 115 && x < 181) {
                return FS_SUB_BACKSPACE;
            }
            if (x >= 187 && x < 270) {
                return FS_SUB_END;
            }
        }
        return FS_HIT_NONE;
    }
    if (this->configMode == CM_QUEST_MENU) {
        if (y >= 96 && y < 144 && x >= 44 && x < 72) {
            return FS_SUB_QUEST_LEFT;
        }
        if (y >= 96 && y < 144 && x >= 248 && x < 276) {
            return FS_SUB_QUEST_RIGHT;
        }
        if (x >= FS_QUEST_CARD_X0 && x < FS_QUEST_CARD_X1 && y >= FS_QUEST_CARD_Y0 && y < FS_QUEST_CARD_Y1) {
            return FS_SUB_QUEST_CONFIRM;
        }
        return FS_HIT_NONE;
    }
    if (this->configMode == CM_OPTIONS_MENU) {
        for (row = 0; row < 4; row++) {
            s32 ry0 = FS_OPT_ROW_Y0 + row * FS_OPT_ROW_STEP;
            if (x < FS_CARD_X0 || x >= FS_CARD_X1 || y < ry0 || y >= ry0 + FS_OPT_ROW_H) {
                continue;
            }
            for (value = 0; value < FileChoose_OptionsValueCount(row); value++) {
                s32 x0, y0, x1, y1;
                if (FileChoose_OptionsChipRect(row, value, &x0, &y0, &x1, &y1) && x >= x0 && x < x1 && y >= y0 &&
                    y < y1) {
                    return FS_SUB_OPTIONS + row * 16 + value;
                }
            }
            return FS_SUB_OPTIONS + row * 16 + (y < ry0 + 16 ? 8 : 9);
        }
    }
    return FS_HIT_NONE;
}

static void FileChoose_PressA(FileChooseContext* this) {
    Input* input = &this->state.input[0];
    input->press.button |= BTN_A;
    input->cur.button |= BTN_A;
}

// Language lives in Settings > General (Indonesian included); cycling here
// writes that same setting, never only the save language.
static void FileChoose_CycleLanguage(void) {
    static const s32 order[4] = { LANGUAGE_ENG, LANGUAGE_GER, LANGUAGE_FRA, LANGUAGE_INDONESIAN_SETTING };
    s32 current = CVarGetInteger(CVAR_SETTING("Languages"), LANGUAGE_ENG);
    s32 index = 0;
    s32 i;
    for (i = 0; i < 4; i++) {
        if (order[i] == current) {
            index = i;
        }
    }
    current = order[(index + 1) % 4];
    CVarSetInteger(CVAR_SETTING("Languages"), current);
    gSaveContext.language = current == LANGUAGE_INDONESIAN_SETTING ? LANGUAGE_ENG : current;
    GameInteractor_ExecuteOnSetGameLanguage();
}

static bool FileChoose_HandleSubTap(FileChooseContext* this, s32 hit) {
    if (hit >= FS_SUB_KEYBOARD && hit < FS_SUB_KEYBOARD + 65) {
        s32 index = hit - FS_SUB_KEYBOARD;
        this->kbdX = index % 13;
        this->kbdY = index / 13;
        this->charIndex = index;
        this->stickRelX = this->stickRelY = 0;
        FileChoose_PressA(this); // name-entry draw inserts the character
        return true;
    }
    switch (hit) {
        case FS_SUB_BACKSPACE:
        case FS_SUB_END:
            this->kbdY = 5;
            this->kbdX = hit == FS_SUB_END ? FS_KBD_BTN_END : FS_KBD_BTN_BACKSPACE;
            this->stickRelX = this->stickRelY = 0;
            FileChoose_PressA(this);
            return true;
        case FS_SUB_CANCEL:
            // Same exit the vanilla B-on-empty-name path takes.
            this->newFileNameCharCount = 0;
            if (this->prevConfigMode == CM_QUEST_MENU) {
                this->configMode = CM_NAME_ENTRY_TO_QUEST_MENU;
            } else if (this->prevConfigMode == CM_SETTINGS_MENU) {
                this->configMode = CM_NAME_ENTRY_TO_SETTINGS_MENU;
            } else {
                this->configMode = CM_NAME_ENTRY_TO_MAIN;
            }
            this->prevConfigMode = CM_NAME_ENTRY;
            CVarSetInteger(CVAR_GENERAL("OnFileSelectNameEntry"), 0);
            FileChoose_CursorSfx();
            return true;
        case FS_SUB_QUEST_LEFT:
        case FS_SUB_QUEST_RIGHT:
            // Quest update cycles on stickRelX, skipping hidden quests.
            this->stickRelX = hit == FS_SUB_QUEST_RIGHT ? 40 : -40;
            this->stickRelY = 0;
            return true;
        case FS_SUB_QUEST_CONFIRM:
            this->stickRelX = this->stickRelY = 0;
            FileChoose_PressA(this);
            return true;
        default:
            break;
    }
    if (hit >= FS_SUB_OPTIONS && hit < FS_SUB_OPTIONS + 64) {
        s32 row = (hit - FS_SUB_OPTIONS) / 16;
        s32 value = (hit - FS_SUB_OPTIONS) % 16;
        FileChoose_OptionsSelectRow(row);
        FileChoose_CursorSfx();
        if (value == 8) {
            return true; // label tap: select the row only
        }
        if (row == 0) {
            gSaveContext.audioSetting = value == 9 ? (gSaveContext.audioSetting + 1) % 4 : value;
        } else if (row == 1) {
            gSaveContext.zTargetSetting = value == 9 ? (gSaveContext.zTargetSetting ^ 1) : value;
        } else if (row == 2) {
            FileChoose_CycleLanguage();
        }
        // Row 3 is the brightness check: selecting it is the whole action.
        return true;
    }
    return false;
}

static void FileChoose_TouchUpdate(FileChooseContext* this) {
    Input* input = &this->state.input[0];
    sFsFrame++;
    if (!FileChoose_TouchEnabled() || !FileChoose_Interactive(this)) {
        TouchMenu_ClearPointers();
        while (TouchMenu_PollAction() != 0) {
        }
        sFsDownHeld = false;
        sFsDownHit = FS_HIT_NONE;
        sFsMenuFile = -1;
        sFsPendingConfirm = 0;
        sFsLastTapFile = -1;
        return;
    }
    // Long-press preselect lands when the picker becomes interactive (setup
    // modes set buttonIndex to Quit on arrival; override before update).
    if (sFsPreselect >= 0) {
        if (this->configMode == CM_SELECT_COPY_SOURCE || this->configMode == CM_ERASE_SELECT) {
            this->buttonIndex = sFsPreselect;
            sFsPreselect = -1;
        } else if (--sFsPreselectFrames <= 0 ||
                   (this->configMode != CM_MAIN_MENU && this->configMode != CM_SELECT_COPY_SOURCE &&
                    this->configMode != CM_ERASE_SELECT)) {
            sFsPreselect = -1;
        }
    }
    // Fire the queued confirm first, alone: a tap arriving the same frame
    // must not move the selection under the A that is about to act on it.
    if (sFsPendingConfirm > 0) {
        sFsPendingConfirm = 0;
        input->press.button |= BTN_A;
        input->cur.button |= BTN_A;
        TouchMenu_ClearPointers();
        while (TouchMenu_PollAction() != 0) {
        }
        sFsDownHeld = false;
        sFsDownHit = FS_HIT_NONE;
        return;
    }
    // Long-press: the finger may send no further events while held, so the
    // hold is timed here per frame.
    if (sFsDownHeld && sFsMenuFile < 0 && this->menuMode == FS_MENU_MODE_CONFIG &&
        this->configMode == CM_MAIN_MENU && sFsDownHit >= FS_HIT_FILE_0 && sFsDownHit <= FS_HIT_FILE_2 &&
        sFsMaxDev <= FS_TAP_SLOP && sFsFrame - sFsDownFrame >= FS_LONG_PRESS_FRAMES &&
        Save_GetSaveMetaInfo(sFsDownHit - FS_HIT_FILE_0)->valid) {
        sFsMenuFile = sFsDownHit - FS_HIT_FILE_0;
        sFsMenuByHold = true;
        this->buttonIndex = sFsMenuFile;
        sFsLastTapFile = -1;
        FileChoose_CursorSfx();
    }
    // Back/OK chrome pills (and Android Back, queued as BACK).
    {
        int action;
        while ((action = TouchMenu_PollAction()) != 0) {
            if (sFsMenuFile >= 0) {
                sFsMenuFile = -1; // chrome dismisses the menu, nothing else
                continue;
            }
            input->press.button |= (action == TOUCH_MENU_ACTION_OK) ? BTN_A : BTN_B;
            input->cur.button |= (action == TOUCH_MENU_ACTION_OK) ? BTN_A : BTN_B;
        }
    }
    {
        s32 leftEdge = OTRGetRectDimensionFromLeftEdge(0);
        s32 rightEdge = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);
        float nx, ny;
        int phase, pointerId;
        while (TouchMenu_PollPointer(&nx, &ny, &phase, &pointerId)) {
            f32 x = leftEdge + nx * (rightEdge - leftEdge);
            f32 y = ny * SCREEN_HEIGHT;
            if (phase == 0) { // down
                sFsDownHeld = true;
                sFsMenuByHold = false;
                sFsDownX = x;
                sFsDownY = y;
                sFsMaxDev = 0.0f;
                sFsDownFrame = sFsFrame;
                sFsDownHit = FileChoose_HitTest(this, x, y);
            } else if (phase == 1 && sFsDownHeld) { // move
                f32 devX = x - sFsDownX;
                f32 devY = y - sFsDownY;
                if (devX < 0) {
                    devX = -devX;
                }
                if (devY < 0) {
                    devY = -devY;
                }
                if (devX > sFsMaxDev) {
                    sFsMaxDev = devX;
                }
                if (devY > sFsMaxDev) {
                    sFsMaxDev = devY;
                }
            } else if (phase == 2 && sFsDownHeld) { // up
                s32 upHit = FileChoose_HitTest(this, x, y);
                bool byHold = sFsMenuByHold;
                sFsDownHeld = false;
                sFsMenuByHold = false;
                if (!byHold && sFsMaxDev <= FS_TAP_SLOP && upHit != FS_HIT_NONE && upHit == sFsDownHit) {
                    FileChoose_HandleTap(this, upHit);
                } else if (!byHold && sFsMenuFile >= 0 && upHit == FS_HIT_NONE && sFsDownHit == FS_HIT_NONE) {
                    sFsMenuFile = -1;
                }
                sFsDownHit = FS_HIT_NONE;
            } else if (phase == 3) { // cancel
                sFsDownHeld = false;
                sFsMenuByHold = false;
                sFsDownHit = FS_HIT_NONE;
            }
        }
    }
}

// --- draw --------------------------------------------------------------------

static void FileChoose_Fill(FileChooseContext* this, s32 x0, s32 y0, s32 x1, s32 y1, s32 r, s32 g, s32 b, s32 a) {
    (void)this;
    RemakeFs_Rect((f32)x0, (f32)y0, (f32)x1, (f32)y1, 0.0f, r, g, b, a);
}

static void FileChoose_RRect(FileChooseContext* this, s32 x0, s32 y0, s32 x1, s32 y1, f32 radius, s32 r, s32 g,
                             s32 b, s32 a) {
    (void)this;
    RemakeFs_Rect((f32)x0, (f32)y0, (f32)x1, (f32)y1, radius, r, g, b, a);
}

static void FileChoose_RBorder(FileChooseContext* this, s32 x0, s32 y0, s32 x1, s32 y1, f32 radius, s32 r, s32 g,
                               s32 b, s32 a) {
    (void)this;
    RemakeFs_Border((f32)x0, (f32)y0, (f32)x1, (f32)y1, radius, r, g, b, a);
}

static void FileChoose_Border(FileChooseContext* this, s32 x0, s32 y0, s32 x1, s32 y1, s32 r, s32 g, s32 b, s32 a) {
    FileChoose_Fill(this, x0, y0, x1, y0 + 1, r, g, b, a);
    FileChoose_Fill(this, x0, y1 - 1, x1, y1, r, g, b, a);
    FileChoose_Fill(this, x0, y0, x0 + 1, y1, r, g, b, a);
    FileChoose_Fill(this, x1 - 1, y0, x1, y1, r, g, b, a);
}

static void FileChoose_Triforce(FileChooseContext* this, s32 cx, s32 top, s32 size, s32 a) {
    (void)this;
    RemakeFs_Tri(cx, top, cx - size, top + 2 * size, cx + size, top + 2 * size, 236, 200, 116, a);
    RemakeFs_Tri(cx - 2 * size, top + 2 * size, cx - 3 * size, top + 4 * size, cx - size, top + 4 * size, 236, 200,
                 116, a);
    RemakeFs_Tri(cx + 2 * size, top + 2 * size, cx + size, top + 4 * size, cx + 3 * size, top + 4 * size, 236, 200,
                 116, a);
}

static s32 FileChoose_TextWidth(const char* text, f32 scale) {
    f32 w = RemakeFs_TextWidth(text, 11.0f * scale);
    return w > 0.0f ? (s32)w : (s32)(FileChoose_GetTextLineWidth(text) * scale);
}

static void FileChoose_Text(FileChooseContext* this, const char* text, s32 x, s32 y, f32 scale, s32 r, s32 g, s32 b,
                            s32 a) {
    (void)this;
    RemakeFs_Text(text, (f32)x, (f32)y, 11.0f * scale, 0, r, g, b, a);
}

static void FileChoose_TextCentered(FileChooseContext* this, const char* text, s32 cx, s32 y, f32 scale, s32 r,
                                    s32 g, s32 b, s32 a) {
    FileChoose_Text(this, text, cx - FileChoose_TextWidth(text, scale) / 2, y, scale, r, g, b, a);
}

// Player name from the save meta, decoded with the same charsets the debug
// editor uses; Japanese kana have no Latin glyph here and read as '?'.
static void FileChoose_DecodeName(const SaveFileMetaInfo* meta, char* out, s32 outSize) {
    s32 n = 0;
    s32 i;
    for (i = 0; i < 8 && n < outSize - 1; i++) {
        u8 code = meta->playerName[i];
        char c = '?';
        if (meta->filenameLanguage == NAME_LANGUAGE_PAL) {
            if (code < 10) {
                c = '0' + code;
            } else if (code < 36) {
                c = 'A' + code - 10;
            } else if (code < 62) {
                c = 'a' + code - 36;
            } else if (code == 62) {
                c = ' ';
            } else if (code == 63) {
                c = '_';
            } else if (code == 64) {
                c = '.';
            }
        } else {
            if (code < 10) {
                c = '0' + code;
            } else if (code >= 171 && code < 197) {
                c = 'A' + code - 171;
            } else if (code >= 197 && code < 223) {
                c = 'a' + code - 197;
            } else if (code == 223) {
                c = ' ';
            } else if (code == 228) {
                c = '-';
            } else if (code == 234) {
                c = '.';
            }
        }
        out[n++] = c;
    }
    while (n > 0 && out[n - 1] == ' ') {
        n--;
    }
    out[n] = '\0';
}


// One keyboard/name code as a display character (PAL and NES alphanumeric
// charsets; kana pages have no Latin glyph and read as '?').
static char FileChoose_DecodeCode(s32 code, bool pal) {
    if (pal) {
        if (code < 10) return '0' + code;
        if (code < 36) return 'A' + code - 10;
        if (code < 62) return 'a' + code - 36;
        if (code == 62) return ' ';
        if (code == 63) return '_';
        if (code == 64) return '.';
        return '?';
    }
    if (code < 10) return '0' + code;
    if (code >= 171 && code < 197) return 'A' + code - 171;
    if (code >= 197 && code < 223) return 'a' + code - 197;
    if (code == 223) return ' ';
    if (code == 228) return '-';
    if (code == 234) return '.';
    return '?';
}

static bool FileChoose_PalKeyboard(void) {
    return ResourceMgr_GetGameRegion(0) == GAME_REGION_PAL && gSaveContext.language != LANGUAGE_JPN;
}

static const char* FileChoose_TitleText(FileChooseContext* this) {
    if (this->menuMode == FS_MENU_MODE_SELECT) {
        return FileChoose_Str("Open this file?", "Buka berkas ini?");
    }
    switch (this->configMode) {
        case CM_SETUP_COPY_SOURCE:
        case CM_SELECT_COPY_SOURCE:
        case CM_EXIT_TO_COPY_SOURCE_1:
        case CM_EXIT_TO_COPY_SOURCE_2:
            return FileChoose_Str("Copy which file?", "Salin berkas mana?");
        case CM_SETUP_COPY_DEST_1:
        case CM_SETUP_COPY_DEST_2:
        case CM_SELECT_COPY_DEST:
        case CM_RETURN_TO_COPY_DEST:
            return FileChoose_Str("Copy to which file?", "Salin ke berkas mana?");
        case CM_SETUP_COPY_CONFIRM_1:
        case CM_SETUP_COPY_CONFIRM_2:
        case CM_COPY_CONFIRM:
        case CM_SETUP_ERASE_CONFIRM_1:
        case CM_SETUP_ERASE_CONFIRM_2:
        case CM_ERASE_CONFIRM:
            return FileChoose_Str("Are you sure?", "Kamu yakin?");
        case CM_COPY_ANIM_1:
        case CM_COPY_ANIM_2:
        case CM_COPY_ANIM_3:
        case CM_COPY_ANIM_4:
        case CM_COPY_ANIM_5:
            return FileChoose_Str("File copied.", "Berkas disalin.");
        case CM_SETUP_ERASE_SELECT:
        case CM_ERASE_SELECT:
        case CM_EXIT_TO_ERASE_SELECT_1:
        case CM_EXIT_TO_ERASE_SELECT_2:
            return FileChoose_Str("Erase which file?", "Hapus berkas mana?");
        case CM_ERASE_ANIM_1:
        case CM_ERASE_ANIM_2:
        case CM_ERASE_ANIM_3:
            return FileChoose_Str("File erased.", "Berkas dihapus.");
        default:
            break;
    }
    switch (this->titleLabel) {
        case FS_TITLE_OPEN_FILE:
            return FileChoose_Str("Open this file?", "Buka berkas ini?");
        case FS_TITLE_COPY_FROM:
            return FileChoose_Str("Copy which file?", "Salin berkas mana?");
        case FS_TITLE_COPY_TO:
            return FileChoose_Str("Copy to which file?", "Salin ke berkas mana?");
        case FS_TITLE_COPY_CONFIRM:
        case FS_TITLE_ERASE_CONFIRM:
            return FileChoose_Str("Are you sure?", "Kamu yakin?");
        case FS_TITLE_COPY_COMPLETE:
            return FileChoose_Str("File copied.", "Berkas disalin.");
        case FS_TITLE_ERASE_FILE:
            return FileChoose_Str("Erase which file?", "Hapus berkas mana?");
        case FS_TITLE_ERASE_COMPLETE:
            return FileChoose_Str("File erased.", "Berkas dihapus.");
        default:
            return FileChoose_Str("Select a file", "Pilih berkas");
    }
}

static const char* FileChoose_WarningText(FileChooseContext* this) {
    switch (this->warningLabel) {
        case FS_WARNING_NO_FILE_COPY:
            return FileChoose_Str("No file to copy.", "Tidak ada berkas untuk disalin.");
        case FS_WARNING_NO_FILE_ERASE:
            return FileChoose_Str("No file to erase.", "Tidak ada berkas untuk dihapus.");
        case FS_WARNING_NO_EMPTY_FILES:
            return FileChoose_Str("There is no empty file.", "Tidak ada berkas kosong.");
        case FS_WARNING_FILE_EMPTY:
            return FileChoose_Str("This is an empty file.", "Ini berkas kosong.");
        case FS_WARNING_FILE_IN_USE:
            return FileChoose_Str("This file is in use.", "Berkas ini sedang dipakai.");
        default:
            return NULL;
    }
}

// One real heart icon (the vanilla IA8 heart texture, prim/env tinted like
// FileChoose_DrawFileInfo), scaled into the card row. width < size draws
// only the left part of the texture, for the half heart.
static void FileChoose_DrawHeart(FileChooseContext* this, s32 x, s32 y, s32 size, s32 width, bool defense,
                                 bool filled, s32 a) {
    s32 r, g, b;
    (void)this;
    if (a <= 2 || width <= 0) {
        return;
    }
    if (!filled) {
        r = 74; g = 62; b = 70;
    } else if (defense) {
        r = 255; g = 255; b = 255;
    } else {
        r = 235; g = 48; b = 64;
    }
    // Half heart: clip by drawing only the left lobe + left half of the point.
    RemakeFs_Circle(x + size * 0.28f, y + size * 0.34f, size * 0.30f, 1, r, g, b, a);
    if (width >= size) {
        RemakeFs_Circle(x + size * 0.72f, y + size * 0.34f, size * 0.30f, 1, r, g, b, a);
        RemakeFs_Tri(x + size * 0.06f, y + size * 0.42f, x + size * 0.94f, y + size * 0.42f, x + size * 0.5f,
                     y + size, r, g, b, a);
    } else {
        RemakeFs_Tri(x + size * 0.06f, y + size * 0.42f, x + size * 0.5f, y + size * 0.42f, x + size * 0.5f,
                     y + size, r, g, b, a);
    }
}

static void FileChoose_DrawCard(FileChooseContext* this, s32 file, s32 selectedHit) {
    s32 x0, y0, x1, y1;
    s32 a = FileChoose_RemakeAlpha(this, FS_HIT_FILE_0 + file);
    const SaveFileMetaInfo* meta;
    bool selected;
    char line[96];
    if (a <= 2 || !FileChoose_RemakeRect(this, FS_HIT_FILE_0 + file, &x0, &y0, &x1, &y1)) {
        return;
    }
    meta = Save_GetSaveMetaInfo(file);
    selected = selectedHit == FS_HIT_FILE_0 + file;
    if (selected) {
        // Gold-ring selection, pulsing with the vanilla cursor alpha.
        s32 ring = 120 + this->highlightColor[3] * 135 / 200;
        FileChoose_Fill(this, x0 - 2, y0 - 2, x1 + 2, y1 + 2, 236, 200, 116, a * ring / 255);
    }
    FileChoose_RRect(this, x0, y0, x1, y1, 5.0f, selected ? 46 : 22, selected ? 40 : 26, selected ? 30 : 36,
                     a * 232 / 255);
    FileChoose_RBorder(this, x0, y0, x1, y1, 5.0f, 190, 156, 80, a);
    // Portrait medallion: child/adult Link silhouette from the save age,
    // Triforce for an empty slot. Vector shapes in the HD layer.
    {
        s32 cx = x0 + 17;
        s32 cy = y0 + 16;
        bool adult = meta->valid && meta->hasLocationInfo && meta->linkAge != 1;
        RemakeFs_Circle(cx, cy, 13.0f, 1, meta->valid ? 34 : 30, meta->valid ? 74 : 34, meta->valid ? 44 : 44, a);
        RemakeFs_Circle(cx, cy, 13.0f, 0, 236, 200, 116, a);
        if (!meta->valid) {
            FileChoose_Triforce(this, cx, cy - 7, 4, a * 200 / 255);
        } else {
            s32 hat = adult ? 8 : 6;
            RemakeFs_Tri(cx, cy - 12, cx - hat, cy - 2, cx + hat, cy - 2, 58, 140, 70, a); // hat
            RemakeFs_Circle(cx, cy + 1, adult ? 5.0f : 6.0f, 1, 246, 214, 170, a);          // face
            RemakeFs_Tri(cx - 8, cy + 12, cx + 8, cy + 12, cx, cy + 4, 58, 140, 70, a);      // tunic
            RemakeFs_Line(cx + 7, cy - 10, cx + 11, cy + 8, 1.2f, 200, 210, 225, a);         // sword
        }
    }
    FileChoose_Fill(this, x0 + 1, y0 + 1, x1 - 1, y0 + 2, 255, 246, 220, a * 70 / 255); // glass sheen

    snprintf(line, sizeof(line), "%s %d", FileChoose_Str("File", "Berkas"), file + 1);
    FileChoose_Text(this, line, x0 + 36, y0 + 1, 0.95f, 255, 214, 130, a);
    if (!meta->valid) {
        FileChoose_Text(this, FileChoose_Str("Empty - double-tap to create", "Kosong - ketuk 2x untuk buat"),
                        x0 + 86, y0 + 2, 0.85f, 215, 222, 235, a);
        return;
    }
    {
        char name[16];
        const char* quest = NULL;
        FileChoose_DecodeName(meta, name, sizeof(name));
        FileChoose_Text(this, name[0] != '\0' ? name : "Link", x0 + 86, y0 + 1, 1.0f, 255, 248, 230, a);
        switch (meta->quest) {
            case QUEST_RANDOMIZER:
                quest = "RAND";
                break;
            case QUEST_SPEEDRUN:
            case QUEST_SPEEDRUN_MASTER:
                quest = "RUN";
                break;
            case QUEST_MASTER:
                quest = "MQ";
                break;
            case QUEST_NORMAL:
                quest = ModQuests_GetFileLabel(meta->modQuest);
                break;
            default:
                break;
        }
        if (quest != NULL && quest[0] != '\0') {
            FileChoose_Text(this, quest, x1 - 8 - FileChoose_TextWidth(quest, 0.85f), y0 + 3, 0.85f, 255, 214, 130, a);
        }
        if (!FileChoose_IsSaveCompatible(meta)) {
            FileChoose_Text(this, FileChoose_Str("Incompatible", "Tidak kompatibel"), x0 + 36, y0 + 16, 0.85f, 255, 150,
                            140, a);
            return;
        }
    }
    // Hearts: capacity outlines, current health filled (real meta values).
    {
        s32 capacity = meta->healthCapacity / FULL_HEART_HEALTH;
        s32 full = meta->health / FULL_HEART_HEALTH;
        bool half = (meta->health % FULL_HEART_HEALTH) >= FULL_HEART_HEALTH / 2;
        s32 i;
        if (capacity > 20) {
            capacity = 20;
        }
        for (i = 0; i < capacity; i++) {
            s32 hx = x0 + 36 + i * 7;
            s32 hy = y0 + 14;
            bool defense = meta->defense != 0;
            if (i < full) {
                FileChoose_DrawHeart(this, hx, hy, 7, 7, defense, true, a);
            } else if (i == full && half) {
                FileChoose_DrawHeart(this, hx, hy, 7, 7, defense, false, a);
                FileChoose_DrawHeart(this, hx, hy, 7, 3, defense, true, a);
            } else {
                FileChoose_DrawHeart(this, hx, hy, 7, 7, defense, false, a);
            }
        }
        snprintf(line, sizeof(line), "%s %d   %s %d   %s %d", FileChoose_Str("Deaths", "Kematian"), meta->deaths,
                 "Rupees", meta->rupees, FileChoose_Str("Tokens", "Token"), meta->gsTokens);
        FileChoose_Text(this, line, x0 + 36, y0 + 22, 0.8f, 232, 238, 248, a);
    }
    // Location / age / clock only when the save really carries them, on the
    // same bottom line right-aligned so it can never run over the stats.
    if (meta->hasLocationInfo) {
        const char* scene = FileSelect_SceneNameForEntrance(meta->entranceIndex);
        s32 hour = (meta->dayTime * 24) / 0x10000;
        s32 minute = ((meta->dayTime * 24 * 60) / 0x10000) % 60;
        if (scene != NULL && scene[0] != '\0') {
            snprintf(line, sizeof(line), "%.16s | %s | %02d:%02d", scene,
                     meta->linkAge == 1 ? FileChoose_Str("Child", "Anak") : FileChoose_Str("Adult", "Dewasa"), hour,
                     minute);
            if (x1 - 8 - FileChoose_TextWidth(line, 0.8f) > x0 + 168) {
                FileChoose_Text(this, line, x1 - 8 - FileChoose_TextWidth(line, 0.8f), y0 + 22, 0.8f, 195, 220,
                                235, a);
            }
        }
    }
}

static void FileChoose_DrawPill(FileChooseContext* this, s32 id, const char* label, s32 selectedHit) {
    s32 x0, y0, x1, y1;
    s32 a = FileChoose_RemakeAlpha(this, id);
    bool selected = selectedHit == id;
    if (a <= 2 || !FileChoose_RemakeRect(this, id, &x0, &y0, &x1, &y1)) {
        return;
    }
    if (selected) {
        s32 ring = 120 + this->highlightColor[3] * 135 / 200;
        FileChoose_RRect(this, x0 - 2, y0 - 2, x1 + 2, y1 + 2, 8.0f, 236, 200, 116, a * ring / 255);
        FileChoose_RRect(this, x0, y0, x1, y1, 8.0f, 204, 152, 64, a);
        FileChoose_TextCentered(this, label, (x0 + x1) / 2, y0 + 4, 0.95f, 30, 24, 12, a);
    } else {
        FileChoose_RRect(this, x0, y0, x1, y1, 8.0f, 36, 29, 20, a * 232 / 255);
        FileChoose_RBorder(this, x0, y0, x1, y1, 8.0f, 190, 156, 80, a);
        FileChoose_TextCentered(this, label, (x0 + x1) / 2, y0 + 4, 0.95f, 255, 248, 230, a);
    }
}

static bool FileChoose_OptionsMode(FileChooseContext* this) {
    return this->menuMode == FS_MENU_MODE_CONFIG && this->configMode >= CM_MAIN_TO_OPTIONS &&
           this->configMode <= CM_OPTIONS_TO_MAIN;
}

// Gold-glass options panel replacing the vanilla N64 window. Rows mirror the
// vanilla screen (sound, Z-targeting, brightness check, language); labels
// follow Settings > General > Language, and the language value is that same
// setting, Indonesian included, never the save language alone.
static void FileChoose_DrawOptionsPanel(FileChooseContext* this, s32 a) {
    s32 selected = FileChoose_OptionsSelected(this);
    s32 row, value, i;
    for (row = 0; row < 4; row++) {
        s32 y0 = FS_OPT_ROW_Y0 + row * FS_OPT_ROW_STEP;
        s32 y1 = y0 + FS_OPT_ROW_H;
        bool isSelected = row == selected;
        const char* label = row == 0   ? FileChoose_Str("Sound", "Suara")
                            : row == 1 ? FileChoose_Str("Z-Targeting", "Bidik Z")
                            : row == 2 ? FileChoose_Str("Language", "Bahasa")
                                       : FileChoose_Str("Brightness", "Kecerahan");
        if (isSelected) {
            s32 ring = 120 + this->highlightColor[3] * 135 / 200;
            FileChoose_Fill(this, FS_CARD_X0 - 2, y0 - 2, FS_CARD_X1 + 2, y1 + 2, 236, 200, 116, a * ring / 255);
        }
        FileChoose_Fill(this, FS_CARD_X0, y0, FS_CARD_X1, y1, isSelected ? 52 : 24, isSelected ? 44 : 28,
                        isSelected ? 30 : 38, a * 235 / 255);
        FileChoose_Border(this, FS_CARD_X0, y0, FS_CARD_X1, y1, 170, 140, 72, a);
        FileChoose_Fill(this, FS_CARD_X0 + 1, y0 + 1, FS_CARD_X1 - 1, y0 + 2, 255, 246, 220, a * 70 / 255);
        FileChoose_Text(this, label, FS_CARD_X0 + 10, y0 + 2, 0.95f, 255, 214, 130, a);
        if (row == 2) {
            const char* note = FileChoose_Str("(Settings > General)", "(Pengaturan > Umum)");
            FileChoose_Text(this, note, FS_CARD_X1 - 10 - FileChoose_TextWidth(note, 0.7f), y0 + 4, 0.7f, 200, 208,
                            220, a);
        }
        // Tappable value chips; the current value is gold-filled.
        for (value = 0; value < FileChoose_OptionsValueCount(row); value++) {
            s32 x0, cy0, x1, cy1;
            bool current = (row == 0 && gSaveContext.audioSetting == value) ||
                           (row == 1 && gSaveContext.zTargetSetting == value) || row == 2;
            if (!FileChoose_OptionsChipRect(row, value, &x0, &cy0, &x1, &cy1)) {
                continue;
            }
            if (current) {
                FileChoose_Fill(this, x0, cy0, x1, cy1, 204, 152, 64, a);
                FileChoose_TextCentered(this, FileChoose_OptionsValueLabel(row, value), (x0 + x1) / 2, cy0 + 2,
                                        0.75f, 30, 24, 12, a);
            } else {
                FileChoose_Fill(this, x0, cy0, x1, cy1, 30, 24, 16, a * 220 / 255);
                FileChoose_Border(this, x0, cy0, x1, cy1, 140, 116, 60, a);
                FileChoose_TextCentered(this, FileChoose_OptionsValueLabel(row, value), (x0 + x1) / 2, cy0 + 2,
                                        0.75f, 240, 238, 230, a);
            }
        }
        if (row == 3) {
            // Brightness check: dark-to-bright bars, as on the vanilla screen.
            for (i = 0; i < 6; i++) {
                s32 shade = 24 + i * 42;
                FileChoose_Fill(this, FS_CARD_X0 + 10 + i * 34, y0 + 17, FS_CARD_X0 + 40 + i * 34, y0 + 29, shade,
                                shade, shade, a);
            }
        }
    }
    FileChoose_TextCentered(this,
                            FileChoose_Str("Tap a value to set it  |  Back: save",
                                           "Ketuk nilai untuk memilih  |  Kembali: simpan"),
                            160, FS_PANEL_Y1 - 12, 0.7f, 215, 222, 235, a);
}

// Quest/mode select: the #69 gold-glass card and arrows, with the real
// Zelda shield/sword logo + mode subtitle inside the card (drawn from the
// game assets into the game frame, showing through the card's translucent
// interior). Tap the arrows to cycle, tap the card to confirm.
static void FileChoose_DrawQuestPanel(FileChooseContext* this, s32 a) {
    s8 quest = this->questType[this->buttonIndex];
    s32 total = 0, position = 0, q, i;
    for (q = MIN_QUEST; q <= MAX_QUEST; q++) {
        if (!SohFileSelect_IsQuestHidden((s8)q)) {
            if (q < quest) {
                position++;
            }
            total++;
        }
    }
    // Arrows
    FileChoose_Fill(this, 44, 96, 72, 144, 38, 30, 21, a * 235 / 255);
    FileChoose_Border(this, 44, 96, 72, 144, 190, 156, 80, a);
    FileChoose_TextCentered(this, "<", 58, 108, 1.4f, 255, 214, 130, a);
    FileChoose_Fill(this, 248, 96, 276, 144, 38, 30, 21, a * 235 / 255);
    FileChoose_Border(this, 248, 96, 276, 144, 190, 156, 80, a);
    FileChoose_TextCentered(this, ">", 262, 108, 1.4f, 255, 214, 130, a);
    // Card (logo area = confirm): gold glow + border, translucent interior
    // so the real logo drawn underneath stays bright.
    {
        s32 glow = a * (120 + this->highlightColor[3] * 135 / 200) / 255;
        FileChoose_Fill(this, FS_QUEST_CARD_X0 - 2, FS_QUEST_CARD_Y0 - 2, FS_QUEST_CARD_X1 + 2, FS_QUEST_CARD_Y0, 236,
                        200, 116, glow);
        FileChoose_Fill(this, FS_QUEST_CARD_X0 - 2, FS_QUEST_CARD_Y1, FS_QUEST_CARD_X1 + 2, FS_QUEST_CARD_Y1 + 2, 236,
                        200, 116, glow);
        FileChoose_Fill(this, FS_QUEST_CARD_X0 - 2, FS_QUEST_CARD_Y0, FS_QUEST_CARD_X0, FS_QUEST_CARD_Y1, 236, 200,
                        116, glow);
        FileChoose_Fill(this, FS_QUEST_CARD_X1, FS_QUEST_CARD_Y0, FS_QUEST_CARD_X1 + 2, FS_QUEST_CARD_Y1, 236, 200,
                        116, glow);
    }
    FileChoose_Border(this, FS_QUEST_CARD_X0, FS_QUEST_CARD_Y0, FS_QUEST_CARD_X1, FS_QUEST_CARD_Y1, 190, 156, 80, a);
    // No white box around the logo: the transparent emblem sits directly
    // on the brown/gold card, framed only by the card's gold border.
    if (total > 1) {
        for (i = 0; i < total; i++) {
            s32 cx = 160 + (i * 14) - ((total - 1) * 7);
            FileChoose_Fill(this, cx - 3, FS_QUEST_CARD_Y1 + 4, cx + 3, FS_QUEST_CARD_Y1 + 10,
                            i == position ? 255 : 110, i == position ? 214 : 116, i == position ? 130 : 90, a);
        }
    }
    FileChoose_TextCentered(this,
                            FileChoose_Str("Tap arrows: change  |  Tap card: confirm",
                                           "Ketuk panah: ganti  |  Ketuk kartu: konfirmasi"),
                            160, FS_PANEL_Y1 - 12, 0.7f, 215, 222, 235, a);
}

// Name entry: gold-glass keyboard over the vanilla blue window. Every cell,
// backspace, END and cancel are tappable; insertion/save stay on the vanilla
// path (tap sets kbdX/kbdY/charIndex and presses A for that frame).
static void FileChoose_DrawNamePanel(FileChooseContext* this, s32 a) {
    bool pal = FileChoose_PalKeyboard();
    const SaveFileMetaInfo* meta = Save_GetSaveMetaInfo(this->buttonIndex);
    s32 row, col, i;
    // Name plate: 8 slots, cursor slot underlined gold.
    FileChoose_Fill(this, 76, 44, 244, 68, 30, 24, 16, a * 245 / 255);
    FileChoose_Border(this, 76, 44, 244, 68, 190, 156, 80, a);
    for (i = 0; i < 8; i++) {
        char text[2] = { FileChoose_DecodeCode(meta->playerName[i], pal), '\0' };
        s32 cx = 76 + i * 21 + 10;
        bool empty = text[0] == ' ' || text[0] == '?';
        FileChoose_TextCentered(this, empty ? "_" : text, cx, 48, 1.1f, empty ? 130 : 255, empty ? 136 : 248,
                                empty ? 150 : 230, a);
        if (i == this->newFileNameCharCount) {
            FileChoose_Fill(this, cx - 8, 64, cx + 8, 66, 255, 214, 130, a);
        }
    }
    for (row = 0; row < 5; row++) {
        for (col = 0; col < 13; col++) {
            s32 index = row * 13 + col;
            s32 x0 = FS_KBD_X0 + col * FS_KBD_COL_W;
            s32 y0 = FS_KBD_Y0 + row * FS_KBD_ROW_H;
            s32 code = pal ? D_808123F0[index] : gKeyboardCharactersAlphanumeric[index];
            char text[2] = { FileChoose_DecodeCode(code, pal), '\0' };
            bool selected = this->kbdY < 5 && this->charIndex == index;
            if (selected) {
                FileChoose_Fill(this, x0, y0, x0 + FS_KBD_COL_W - 2, y0 + FS_KBD_ROW_H - 2, 204, 152, 64, a);
            } else {
                FileChoose_Fill(this, x0, y0, x0 + FS_KBD_COL_W - 2, y0 + FS_KBD_ROW_H - 2, 38, 30, 21,
                                a * 235 / 255);
                FileChoose_Border(this, x0, y0, x0 + FS_KBD_COL_W - 2, y0 + FS_KBD_ROW_H - 2, 120, 100, 56, a);
            }
            FileChoose_TextCentered(this, text[0] == ' ' ? "_" : text, x0 + (FS_KBD_COL_W - 2) / 2, y0 + 2, 0.95f,
                                    selected ? 30 : 248, selected ? 24 : 244, selected ? 12 : 232, a);
        }
    }
    // Cancel / backspace / END
    {
        static const s32 btnX[3] = { 49, 115, 187 };
        static const s32 btnW[3] = { 60, 66, 83 };
        const char* labels[3];
        labels[0] = FileChoose_Str("Cancel", "Batal");
        labels[1] = FileChoose_Str("Delete", "Hapus");
        labels[2] = FileChoose_Str("END", "SELESAI");
        for (i = 0; i < 3; i++) {
            bool selected = this->kbdY == 5 && ((i == 1 && this->kbdX == FS_KBD_BTN_BACKSPACE) ||
                                                (i == 2 && this->kbdX == FS_KBD_BTN_END));
            if (i == 2 || selected) {
                FileChoose_Fill(this, btnX[i], FS_KBD_BTN_Y, btnX[i] + btnW[i], FS_KBD_BTN_Y + FS_KBD_BTN_H, 204,
                                152, 64, a);
                FileChoose_TextCentered(this, labels[i], btnX[i] + btnW[i] / 2, FS_KBD_BTN_Y + 4, 0.85f, 30, 24, 12,
                                        a);
            } else {
                FileChoose_Fill(this, btnX[i], FS_KBD_BTN_Y, btnX[i] + btnW[i], FS_KBD_BTN_Y + FS_KBD_BTN_H, 24, 28,
                                38, a * 235 / 255);
                FileChoose_Border(this, btnX[i], FS_KBD_BTN_Y, btnX[i] + btnW[i], FS_KBD_BTN_Y + FS_KBD_BTN_H, 170,
                                  140, 72, a);
                FileChoose_TextCentered(this, labels[i], btnX[i] + btnW[i] / 2, FS_KBD_BTN_Y + 4, 0.85f, 248, 244,
                                        232, a);
            }
        }
    }
}

static void FileChoose_DrawRemakeOverlay(FileChooseContext* this) {
    s32 left = OTRGetRectDimensionFromLeftEdge(0);
    s32 right = OTRGetRectDimensionFromRightEdge(SCREEN_WIDTH);
    s32 overall = this->windowAlpha;
    s32 a;
    s32 selectedHit;
    s32 i;
    const char* warning;
    if (overall < 0) {
        overall = 0;
    } else if (overall > 200) {
        overall = 200;
    }
    a = overall * 255 / 200;
    // Submenus own the screen outright: full opacity so no vanilla blue
    // window or keyboard ghost shows through the glass.
    if (FileChoose_QuestMode(this) || FileChoose_NameMode(this) || FileChoose_OptionsMode(this)) {
        a = 255;
    }
    if (a <= 2) {
        return;
    }
    if (FileChoose_QuestMode(this)) {
        // Real quest logo into the game frame first; the gold-glass overlay
        // below leaves the card area open so it shows through inside the
        // card, everything else exactly as the #69 panel.
        OPEN_DISPS(this->state.gfxCtx);
        Gfx_SetupDL_39Opa(this->state.gfxCtx);
        gDPPipeSync(POLY_OPA_DISP++);
        gDPSetCombineMode(POLY_OPA_DISP++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        CLOSE_DISPS(this->state.gfxCtx);
        FileChoose_DrawQuestLogoInCard(this);
    }
    RemakeFs_Begin();
    OPEN_DISPS(this->state.gfxCtx);
    Gfx_SetupDL_39Opa(this->state.gfxCtx);
    gDPPipeSync(POLY_OPA_DISP++);
    gDPSetCycleType(POLY_OPA_DISP++, G_CYC_1CYCLE);
    gDPSetRenderMode(POLY_OPA_DISP++, G_RM_CLD_SURF, G_RM_CLD_SURF2);
    gDPSetCombineMode(POLY_OPA_DISP++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    CLOSE_DISPS(this->state.gfxCtx);

    // Backdrop: the skybox softened under a dark gradient + vignette (no
    // captured framebuffer exists on this screen to blur), gold frame and
    // Triforce emblems like the tabbed pause.
    for (i = 0; i < SCREEN_HEIGHT; i += 8) {
        s32 t = i * 18 / SCREEN_HEIGHT;
        if (FileChoose_QuestMode(this) && i + 8 > FS_QUEST_CARD_Y0 && i < FS_QUEST_CARD_Y1) {
            // Leave the quest card open so the real logo stays bright.
            FileChoose_Fill(this, left, i, FS_QUEST_CARD_X0, i + 8, 14 + t / 3, 11 + t / 3, 8 + t / 2, a * 185 / 255);
            FileChoose_Fill(this, FS_QUEST_CARD_X1, i, right, i + 8, 14 + t / 3, 11 + t / 3, 8 + t / 2, a * 185 / 255);
        } else {
            FileChoose_Fill(this, left, i, right, i + 8, 14 + t / 3, 11 + t / 3, 8 + t / 2, a * 185 / 255);
        }
    }
    for (i = 0; i < 8; i++) {
        s32 va = a * (8 - i) * 8 / 255;
        FileChoose_Fill(this, left, i * 3, right, i * 3 + 3, 0, 0, 0, va);
        FileChoose_Fill(this, left, SCREEN_HEIGHT - 3 - i * 3, right, SCREEN_HEIGHT - i * 3, 0, 0, 0, va);
        FileChoose_Fill(this, left + i * 3, 0, left + i * 3 + 3, SCREEN_HEIGHT, 0, 0, 0, va);
        FileChoose_Fill(this, right - 3 - i * 3, 0, right - i * 3, SCREEN_HEIGHT, 0, 0, 0, va);
    }
    FileChoose_Border(this, left + 2, 2, right - 2, SCREEN_HEIGHT - 2, 150, 124, 64, a);
    FileChoose_Triforce(this, left + 14, 6, 4, a);
    FileChoose_Triforce(this, right - 14, 6, 4, a);

    // Glass panel with gold trim. In quest mode the panel is drawn around
    // the card so the real logo inside it is not covered.
    if (FileChoose_QuestMode(this)) {
        FileChoose_RRect(this, FS_PANEL_X0, FS_PANEL_Y0, FS_PANEL_X1, FS_QUEST_CARD_Y0, 7.0f, 27, 21, 14,
                         a * 242 / 255);
        FileChoose_Fill(this, FS_PANEL_X0, FS_QUEST_CARD_Y0, FS_QUEST_CARD_X0, FS_PANEL_Y1, 27, 21, 14, a * 242 / 255);
        FileChoose_Fill(this, FS_QUEST_CARD_X1, FS_QUEST_CARD_Y0, FS_PANEL_X1, FS_PANEL_Y1, 27, 21, 14, a * 242 / 255);
        FileChoose_Fill(this, FS_QUEST_CARD_X0, FS_QUEST_CARD_Y1, FS_QUEST_CARD_X1, FS_PANEL_Y1, 27, 21, 14,
                         a * 242 / 255);
    } else {
        FileChoose_RRect(this, FS_PANEL_X0, FS_PANEL_Y0, FS_PANEL_X1, FS_PANEL_Y1, 7.0f, 27, 21, 14, a * 242 / 255);
    }
    FileChoose_RBorder(this, FS_PANEL_X0, FS_PANEL_Y0, FS_PANEL_X1, FS_PANEL_Y1, 7.0f, 190, 156, 80, a);
    FileChoose_Border(this, FS_PANEL_X0 + 2, FS_PANEL_Y0 + 2, FS_PANEL_X1 - 2, FS_PANEL_Y1 - 2, 110, 92, 48,
                      a * 160 / 255);
    FileChoose_Fill(this, FS_PANEL_X0 + 3, FS_PANEL_Y0 + 3, FS_PANEL_X1 - 3, FS_PANEL_Y0 + 4, 255, 246, 220,
                    a * 60 / 255);
    if (!FileChoose_OptionsMode(this) && !FileChoose_QuestMode(this) && !FileChoose_NameMode(this)) {
        // Logo header (HD vector text): Triforce, series, title, then the
        // screen title small above the first card.
        FileChoose_Triforce(this, 160, FS_PANEL_Y0 + 4, 4, a);
        FileChoose_TextCentered(this, "THE LEGEND OF ZELDA", 160, FS_PANEL_Y0 + 22, 0.62f, 215, 222, 235, a);
        FileChoose_TextCentered(this, "OCARINA OF TIME", 160, FS_PANEL_Y0 + 30, 1.25f, 255, 214, 130, a);
        FileChoose_TextCentered(this, FileChoose_TitleText(this), 160, FS_PANEL_Y0 + 46, 0.8f, 255, 248, 230, a);
    } else {
        FileChoose_Triforce(this, 160, FS_PANEL_Y0 + 4, 4, a);
        FileChoose_TextCentered(
            this,
            FileChoose_OptionsMode(this) ? FileChoose_Str("Options", "Opsi")
            : FileChoose_QuestMode(this) ? FileChoose_Str("Choose a mode", "Pilih mode")
                                         : FileChoose_Str("Enter a name", "Masukkan nama"),
            160, FS_PANEL_Y0 + 22, 1.0f, 255, 248, 230, a);
    }

    if (FileChoose_OptionsMode(this)) {
        FileChoose_DrawOptionsPanel(this, a);
        return;
    }
    if (FileChoose_QuestMode(this)) {
        FileChoose_DrawQuestPanel(this, a);
        return;
    }
    if (FileChoose_NameMode(this)) {
        FileChoose_DrawNamePanel(this, a);
        return;
    }
    selectedHit = FileChoose_SelectedHit(this);
    for (i = 0; i < 3; i++) {
        FileChoose_DrawCard(this, i, selectedHit);
    }
    // One pill row at a time: Yes/Quit share the Copy/Erase/Options row, so
    // a residual confirm alpha used to leave a cursor-like artifact over the
    // Options pill on the main menu (and vice versa in confirm states).
    if (this->menuMode == FS_MENU_MODE_SELECT ||
        (this->configMode >= CM_SETUP_COPY_CONFIRM_1 && this->configMode <= CM_COPY_RETURN_MAIN) ||
        (this->configMode >= CM_SETUP_ERASE_CONFIRM_1 && this->configMode <= CM_EXIT_ERASE_TO_MAIN)) {
        FileChoose_DrawPill(this, FS_HIT_YES, FileChoose_Str("Yes", "Ya"), selectedHit);
        FileChoose_DrawPill(this, FS_HIT_QUIT, FileChoose_Str("Quit", "Keluar"), selectedHit);
    } else if (this->configMode == CM_SELECT_COPY_SOURCE || this->configMode == CM_SELECT_COPY_DEST ||
               this->configMode == CM_ERASE_SELECT) {
        FileChoose_DrawPill(this, FS_HIT_QUIT, FileChoose_Str("Quit", "Keluar"), selectedHit);
    } else {
        FileChoose_DrawPill(this, FS_HIT_COPY, FileChoose_Str("Copy", "Salin"), selectedHit);
        FileChoose_DrawPill(this, FS_HIT_ERASE, FileChoose_Str("Erase", "Hapus"), selectedHit);
        FileChoose_DrawPill(this, FS_HIT_OPTIONS, FileChoose_Str("Options", "Opsi"), selectedHit);
        // Quit fades in over this row while a picker is being set up.
        if (this->configMode != CM_MAIN_MENU) {
            FileChoose_DrawPill(this, FS_HIT_QUIT, FileChoose_Str("Quit", "Keluar"), selectedHit);
        }
    }

    if (sFsMenuFile >= 0) {
        s32 mx0, my0, mx1, my1;
        if (FileChoose_RemakeRect(this, FS_HIT_MENU_COPY, &mx0, &my0, &mx1, &my1)) {
            FileChoose_Fill(this, mx0 - 4, my0 - 4, mx1 + 66, my1 + 4, 24, 19, 12, 235);
            FileChoose_Border(this, mx0 - 4, my0 - 4, mx1 + 66, my1 + 4, 190, 156, 80, 255);
        }
        FileChoose_DrawPill(this, FS_HIT_MENU_COPY, FileChoose_Str("Copy", "Salin"), FS_HIT_NONE);
        FileChoose_DrawPill(this, FS_HIT_MENU_ERASE, FileChoose_Str("Erase", "Hapus"), FS_HIT_NONE);
    }

    warning = FileChoose_WarningText(this);
    if (warning != NULL && this->emptyFileTextAlpha > 2) {
        FileChoose_TextCentered(this, warning, 160, FS_PANEL_Y1 - 12, 0.8f, 255, 190, 170,
                                this->emptyFileTextAlpha);
    } else if (FileChoose_Interactive(this) && FileChoose_TouchEnabled()) {
        const char* hint = (this->menuMode == FS_MENU_MODE_CONFIG && this->configMode == CM_MAIN_MENU)
                               ? FileChoose_Str("Tap: select  |  Double-tap: open  |  Hold: Copy/Erase",
                                                "Ketuk: pilih  |  Ketuk 2x: buka  |  Tahan: Salin/Hapus")
                               : FileChoose_Str("Tap: select  |  Double-tap: confirm",
                                                "Ketuk: pilih  |  Ketuk 2x: konfirmasi");
        FileChoose_TextCentered(this, hint, 160, FS_PANEL_Y1 - 12, 0.7f, 215, 222, 235, a);
    }
}

void FileChoose_Main(GameState* thisx) {
    static void* controlsTextures[] = {
        gFileSelControlsENGTex,
        gFileSelControlsGERTex,
        gFileSelControlsFRATex,
        gFileSelControlsJPNTex,
    };
    FileChooseContext* this = (FileChooseContext*)thisx;
    Input* input = &this->state.input[0];

    Color_RGB8 helpTextColor = { 100, 255, 255 };

    GameInteractor_ExecuteOnFileChooseMain(thisx);
    // Explicit presence for touch chrome + input router (gameMode is never
    // GAMEMODE_FILE_SELECT on the normal boot path).
    FileSelect_SetActive(1, FileChoose_Interactive(this));

    if (CVarGetInteger(CVAR_COSMETIC("Title.FileChoose.Changed"), 0)) {
        Color_RGB8 backgroundColor =
            CVarGetColor24(CVAR_COSMETIC("Title.FileChoose.Value"), (Color_RGB8){ 100, 150, 255 });
        this->windowColor[0] = backgroundColor.r;
        this->windowColor[1] = backgroundColor.g;
        this->windowColor[2] = backgroundColor.b;
        this->highlightColor[0] = MIN(backgroundColor.r + 100, 255);
        this->highlightColor[1] = MIN(backgroundColor.g + 100, 255);
        this->highlightColor[2] = MIN(backgroundColor.b + 100, 255);
        helpTextColor.r = MIN(backgroundColor.r + 100, 255);
        helpTextColor.g = MIN(backgroundColor.g + 100, 255);
        helpTextColor.b = MIN(backgroundColor.b + 100, 255);
        sWindowContentColors[0][0] = backgroundColor.r;
        sWindowContentColors[0][1] = backgroundColor.g;
        sWindowContentColors[0][2] = backgroundColor.b;
    } else {
        this->windowColor[0] = 100;
        this->windowColor[1] = 150;
        this->windowColor[2] = 255;
        this->highlightColor[0] = 155;
        this->highlightColor[1] = 255;
        this->highlightColor[2] = 255;
        sWindowContentColors[0][0] = 100;
        sWindowContentColors[0][1] = 150;
        sWindowContentColors[0][2] = 255;
    }

    OPEN_DISPS(this->state.gfxCtx);

    this->n64ddFlag = 0;

    gSPSegment(POLY_OPA_DISP++, 0x00, NULL);
    gSPSegment(POLY_OPA_DISP++, 0x01, this->staticSegment);
    gSPSegment(POLY_OPA_DISP++, 0x02, this->parameterSegment);

    Gfx_SetupFrame(this->state.gfxCtx, 0, 0, 0);

    this->stickRelX = input->rel.stick_x;
    this->stickRelY = input->rel.stick_y;

    if (CVarGetInteger(CVAR_SETTING("DpadHoldChange"), 1) && CVarGetInteger(CVAR_SETTING("DpadInText"), 0)) {
        if (CHECK_BTN_ALL(input->cur.button, BTN_DLEFT)) {
            if (CHECK_BTN_ALL(input->press.button, BTN_DLEFT)) {
                this->inputTimerX = 10;
                this->stickXDir = -1;
            } else if (--(this->inputTimerX) < 0) {
                this->inputTimerX = XREG(6);
                input->press.button |= BTN_DLEFT;
            }
        } else if (CHECK_BTN_ALL(input->rel.button, BTN_DLEFT)) {
            this->stickXDir = 0;
        } else if (CHECK_BTN_ALL(input->cur.button, BTN_DRIGHT)) {
            if (CHECK_BTN_ALL(input->press.button, BTN_DRIGHT)) {
                this->inputTimerX = 10;
                this->stickXDir = 1;
            } else if (--(this->inputTimerX) < 0) {
                this->inputTimerX = XREG(6);
                input->press.button |= BTN_DRIGHT;
            }
        } else if (CHECK_BTN_ALL(input->rel.button, BTN_DRIGHT)) {
            this->stickXDir = 0;
        }

        if (CHECK_BTN_ALL(input->cur.button, BTN_DDOWN)) {
            if (CHECK_BTN_ALL(input->press.button, BTN_DDOWN)) {
                this->inputTimerY = 10;
                this->stickYDir = -1;
            } else if (--(this->inputTimerY) < 0) {
                this->inputTimerY = XREG(6);
                input->press.button |= BTN_DDOWN;
            }
        } else if (CHECK_BTN_ALL(input->rel.button, BTN_DDOWN)) {
            this->stickYDir = 0;
        } else if (CHECK_BTN_ALL(input->cur.button, BTN_DUP)) {
            if (CHECK_BTN_ALL(input->press.button, BTN_DUP)) {
                this->inputTimerY = 10;
                this->stickYDir = -1;
            } else if (--(this->inputTimerY) < 0) {
                this->inputTimerY = XREG(6);
                input->press.button |= BTN_DUP;
            }
        } else if (CHECK_BTN_ALL(input->rel.button, BTN_DUP)) {
            this->stickYDir = 0;
        }
    }

    if (this->stickRelX < -30) {
        if (this->stickXDir == -1) {
            this->inputTimerX--;
            if (this->inputTimerX < 0) {
                this->inputTimerX = 2;
            } else {
                this->stickRelX = 0;
            }
        } else {
            this->inputTimerX = 10;
            this->stickXDir = -1;
        }
    } else if (this->stickRelX > 30) {
        if (this->stickXDir == 1) {
            this->inputTimerX--;
            if (this->inputTimerX < 0) {
                this->inputTimerX = 2;
            } else {
                this->stickRelX = 0;
            }
        } else {
            this->inputTimerX = 10;
            this->stickXDir = 1;
        }
    } else {
        this->stickXDir = 0;
    }

    if (this->stickRelY < -30) {
        if (this->stickYDir == -1) {
            this->inputTimerY--;
            if (this->inputTimerY < 0) {
                this->inputTimerY = 2;
            } else {
                this->stickRelY = 0;
            }
        } else {
            this->inputTimerY = 10;
            this->stickYDir = -1;
        }
    } else if (this->stickRelY > 30) {
        if (this->stickYDir == 1) {
            this->inputTimerY--;
            if (this->inputTimerY < 0) {
                this->inputTimerY = 2;
            } else {
                this->stickRelY = 0;
            }
        } else {
            this->inputTimerY = 10;
            this->stickYDir = 1;
        }
    } else {
        this->stickYDir = 0;
    }

    this->emptyFileTextAlpha = 0;

    FileChoose_TouchUpdate(this);
    FileChoose_PulsateCursor(&this->state);
    gFileSelectUpdateFuncs[this->menuMode](&this->state);
    FrameInterpolation_StartRecord();
    gFileSelectDrawFuncs[this->menuMode](&this->state);
    FrameInterpolation_StopRecord();
    if (FileChoose_RemakeMode(this)) {
        FileChoose_DrawRemakeOverlay(this);
    }

    // Controller icon style: the "A Decision / B Back" image is replaced by icons and text drawn by the overlay
    RemakeHud_BeginFrame();
    // One chrome only: while the touch OK/Back pills are up (native touch
    // menus + interactive file select) the in-game A/B footer stays hidden.
    bool remakeControlsText = FileChoose_TouchEnabled() && FileChoose_Interactive(this);
    if (!remakeControlsText && ((this->configMode <= CM_NAME_ENTRY_TO_MAIN) || (this->configMode >= CM_UNUSED_DELAY)) &&
        RemakeHud_IconsActive()) {
        const int a = this->controlsAlpha;
        remakeControlsText = RemakeHud_Icon(0, 96, 204, 16, a) != 0;
        if (remakeControlsText) {
            RemakeHud_Text(FileChoose_Str("Decision", "Keputusan"), 115, 206, 11, a, helpTextColor.r,
                           helpTextColor.g, helpTextColor.b);
            RemakeHud_Icon(FS_IK_BACK, 171, 204, 16, a);
            RemakeHud_Text(FileChoose_Str("Back", "Kembali"), 190, 206, 11, a, helpTextColor.r, helpTextColor.g,
                           helpTextColor.b);
        }
    }

    if (!remakeControlsText && FileChoose_Indonesian() &&
        ((this->configMode <= CM_NAME_ENTRY_TO_MAIN) || (this->configMode >= CM_UNUSED_DELAY))) {
        FileChoose_Text(this, "A Keputusan    B Kembali", 96, 206, 0.85f, helpTextColor.r, helpTextColor.g,
                        helpTextColor.b, this->controlsAlpha);
        remakeControlsText = true; // skip the English controls texture below
    }
    // do not draw controls text in the options menu
    if (!remakeControlsText && ((this->configMode <= CM_NAME_ENTRY_TO_MAIN) || (this->configMode >= CM_UNUSED_DELAY))) {
        Gfx_SetupDL_39Opa(this->state.gfxCtx);

        gDPSetCombineLERP(POLY_OPA_DISP++, PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0,
                          PRIMITIVE, ENVIRONMENT, TEXEL0, ENVIRONMENT, TEXEL0, 0, PRIMITIVE, 0);
        gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, helpTextColor.r, helpTextColor.g, helpTextColor.b, this->controlsAlpha);
        gDPSetEnvColor(POLY_OPA_DISP++, 0, 0, 0, 0);
        gDPLoadTextureBlock(POLY_OPA_DISP++, controlsTextures[gSaveContext.language], G_IM_FMT_IA, G_IM_SIZ_8b, 144, 16,
                            0, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMASK, G_TX_NOMASK,
                            G_TX_NOLOD, G_TX_NOLOD);
        gSPTextureRectangle(POLY_OPA_DISP++, 0x0168, 0x0330, 0x03A8, 0x0370, G_TX_RENDERTILE, 0, 0, 0x0400, 0x0400);
    }

    // Draw rando save version warning over the controls text, but before the screen fill fade out
    FileChoose_DrawRandoSaveVersionWarning(&this->state);

    gDPPipeSync(POLY_OPA_DISP++);
    gSPDisplayList(POLY_OPA_DISP++, sScreenFillSetupDL);
    gDPSetPrimColor(POLY_OPA_DISP++, 0, 0, 0, 0, 0, sScreenFillAlpha);
    gDPFillRectangle(POLY_OPA_DISP++, 0, 0, gScreenWidth - 1, gScreenHeight - 1);

    CLOSE_DISPS(this->state.gfxCtx);
}

void FileChoose_InitContext(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    EnvironmentContext* envCtx = &this->envCtx;

    ZREG(7) = 32;
    ZREG(8) = 22;
    ZREG(9) = 20;
    ZREG(10) = -10;
    ZREG(11) = 0;
    ZREG(12) = 1000;
    ZREG(13) = -700;
    ZREG(14) = 164;
    ZREG(15) = 104;
    ZREG(16) = 160;
    ZREG(17) = 100;
    ZREG(18) = 162;
    ZREG(19) = 152;
    ZREG(20) = 214;

    XREG(13) = 580;
    XREG(14) = 400;
    XREG(35) = 20;
    XREG(36) = 20;
    XREG(37) = 20;
    XREG(43) = 8;
    XREG(44) = -78;
    XREG(45) = 0;
    XREG(46) = 0;
    XREG(47) = 0;
    XREG(48) = 0;
    XREG(49) = 3;
    XREG(50) = 8;
    XREG(51) = 8;
    XREG(52) = 10;
    XREG(73) = 0;

    VREG(0) = 14;
    VREG(1) = 5;
    VREG(2) = 4;
    VREG(4) = 1;
    VREG(5) = 6;
    VREG(6) = 2;
    VREG(7) = 6;
    VREG(8) = 80;

    sScreenFillAlpha = 255;

    VREG(10) = 10;
    VREG(11) = 30;
    VREG(12) = -100;
    VREG(13) = -85;
    VREG(14) = 4;
    VREG(16) = 25;
    VREG(17) = 1;
    VREG(18) = 1;
    VREG(20) = 92;
    VREG(21) = 171;
    VREG(22) = 11;
    VREG(23) = 10;
    VREG(24) = 26;
    VREG(25) = 2;
    VREG(26) = 1;
    VREG(27) = 0;
    VREG(28) = 0;
    VREG(29) = 160;
    VREG(30) = 64;
    VREG(31) = 154;
    VREG(32) = 152;
    VREG(33) = 106;

    WREG(38) = 16;
    WREG(39) = 9;
    WREG(40) = 10;
    WREG(41) = 14;
    WREG(42) = 11;
    WREG(43) = 12;

    this->menuMode = FS_MENU_MODE_INIT;

    this->buttonIndex = this->selectMode = this->selectedFileIndex = this->copyDestFileIndex =
        this->confirmButtonIndex = 0;

    this->confirmButtonTexIndices[0] = 2;
    this->confirmButtonTexIndices[1] = 3;
    this->titleLabel = FS_TITLE_SELECT_FILE;
    this->nextTitleLabel = FS_TITLE_OPEN_FILE;
    this->highlightPulseDir = 1;
    this->unk_1CAAC = 0xC;
    this->highlightColor[0] = 155;
    this->highlightColor[1] = 255;
    this->highlightColor[2] = 255;
    this->highlightColor[3] = 70;
    this->configMode = CM_FADE_IN_START;
    this->windowRot = 0.0f;
    this->stickXDir = this->inputTimerX = 0;
    this->stickYDir = this->inputTimerY = 0;
    this->kbdX = this->kbdY = this->charIndex = 0;
    this->kbdButton = FS_KBD_BTN_NONE;

    this->windowColor[0] = 100;
    this->windowColor[1] = 150;
    this->windowColor[2] = 255;

    this->windowAlpha = this->titleAlpha[0] = this->titleAlpha[1] = this->fileButtonAlpha[0] =
        this->fileButtonAlpha[1] = this->fileButtonAlpha[2] = this->nameBoxAlpha[0] = this->nameBoxAlpha[1] =
            this->nameBoxAlpha[2] = this->nameAlpha[0] = this->nameAlpha[1] = this->nameAlpha[2] =
                this->connectorAlpha[0] = this->connectorAlpha[1] = this->connectorAlpha[2] = this->fileInfoAlpha[0] =
                    this->fileInfoAlpha[1] = this->fileInfoAlpha[2] = this->actionButtonAlpha[FS_BTN_ACTION_COPY] =
                        this->actionButtonAlpha[FS_BTN_ACTION_ERASE] = this->confirmButtonAlpha[FS_BTN_CONFIRM_YES] =
                            this->confirmButtonAlpha[FS_BTN_CONFIRM_QUIT] = this->optionButtonAlpha =
                                this->nameEntryBoxAlpha = this->controlsAlpha = this->emptyFileTextAlpha = 0;

    this->windowPosX = 6;
    this->actionTimer = 8;
    this->warningLabel = FS_WARNING_NONE;

    this->warningButtonIndex = this->buttonYOffsets[0] = this->buttonYOffsets[1] = this->buttonYOffsets[2] =
        this->buttonYOffsets[3] = this->buttonYOffsets[4] = this->buttonYOffsets[5] = this->fileNamesY[0] =
            this->fileNamesY[1] = this->fileNamesY[2] = 0;

    this->unk_1CAD6[0] = 0;
    this->unk_1CAD6[1] = 3;
    this->unk_1CAD6[2] = 6;
    this->unk_1CAD6[3] = 8;
    this->unk_1CAD6[4] = 10;

    this->stickLeftPrompt.stickColorR = 200;
    this->stickLeftPrompt.stickColorG = 200;
    this->stickLeftPrompt.stickColorB = 200;
    this->stickLeftPrompt.stickColorA = 180;
    this->stickLeftPrompt.stickTexX = 79;
    this->stickLeftPrompt.stickTexY = 139;
    this->stickLeftPrompt.arrowColorR = 155;
    this->stickLeftPrompt.arrowColorG = 155;
    this->stickLeftPrompt.arrowColorB = 255;
    this->stickLeftPrompt.arrowColorA = 200;
    this->stickLeftPrompt.arrowTexX = 63;
    this->stickLeftPrompt.arrowTexY = 135;
    this->stickLeftPrompt.z = 1;
    this->stickLeftPrompt.isEnabled = false;

    this->stickRightPrompt.stickColorR = 200;
    this->stickRightPrompt.stickColorG = 200;
    this->stickRightPrompt.stickColorB = 200;
    this->stickRightPrompt.stickColorA = 180;
    this->stickRightPrompt.stickTexX = 244;
    this->stickRightPrompt.stickTexY = 139;
    this->stickRightPrompt.arrowColorR = 155;
    this->stickRightPrompt.arrowColorG = 155;
    this->stickRightPrompt.arrowColorB = 255;
    this->stickRightPrompt.arrowColorA = 200;
    this->stickRightPrompt.arrowTexX = 260;
    this->stickRightPrompt.arrowTexY = 135;
    this->stickRightPrompt.z = 1;
    this->stickRightPrompt.isEnabled = false;

    this->arrowAnimState = 0;
    this->stickAnimState = 0;
    this->arrowAnimTween = 0;
    this->stickAnimTween = 0;

    this->bossRushIndex = 0;
    this->bossRushOffset = 0;
    this->randomizerIndex = 0;
    this->speedrunIndex = 0;
    this->speedrunOffset = 0;

    Letterbox_SetSizeTarget(0);

    gSaveContext.skyboxTime = 0;
    gSaveContext.dayTime = 0;

    Skybox_Init(&this->state, &this->skyboxCtx, SKYBOX_NORMAL_SKY);

    gTimeSpeed = 10;

    envCtx->unk_19 = 0;
    envCtx->unk_1A = 0;
    envCtx->unk_21 = 0;
    envCtx->unk_22 = 0;
    envCtx->skyboxDmaState = SKYBOX_DMA_INACTIVE;
    envCtx->skybox1Index = 99;
    envCtx->skybox2Index = 99;
    envCtx->unk_1F = 0;
    envCtx->unk_20 = 0;
    envCtx->unk_BD = 0;
    envCtx->unk_17 = 2;
    envCtx->skyboxDisabled = 0;
    envCtx->skyboxBlend = 0;
    envCtx->unk_84 = 0.0f;
    envCtx->unk_88 = 0.0f;

    Environment_UpdateSkybox(NULL, SKYBOX_NORMAL_SKY, &this->envCtx, &this->skyboxCtx);

    for (int buttonIndex = 0; buttonIndex < ARRAY_COUNT(gSaveContext.buttonStatus); buttonIndex++) {
        gSaveContext.buttonStatus[buttonIndex] = BTN_ENABLED;
    }

    this->n64ddFlags[0] = this->n64ddFlags[1] = this->n64ddFlags[2] = 0;
}

void FileChoose_Destroy(GameState* thisx) {
    FileSelect_SetActive(0, 0);
    sFsMenuFile = -1;
    sFsPendingConfirm = 0;
    sFsPreselect = -1;
}

void FileChoose_Init(GameState* thisx) {
    FileChooseContext* this = (FileChooseContext*)thisx;
    size_t size = (u32)_title_staticSegmentRomEnd - (u32)_title_staticSegmentRomStart;
    s32 pad;
    this->logoAlpha = 0;
    this->questType[0] = MIN_QUEST;
    this->questType[1] = MIN_QUEST;
    this->questType[2] = MIN_QUEST;
    fileSelectSpoilerFileLoaded = false;
    CVarSetInteger(CVAR_GENERAL("OnFileSelectNameEntry"), 0);
    ModQuests_LeaveFile();

    SREG(30) = 1;
    osSyncPrintf("SIZE=%x\n", size);

    this->staticSegment = GAMESTATE_ALLOC_MC(&this->state, size);
    assert(this->staticSegment != NULL);
    DmaMgr_SendRequest1(this->staticSegment, (u32)_title_staticSegmentRomStart, size, __FILE__, __LINE__);

    size = (u32)_parameter_staticSegmentRomEnd - (u32)_parameter_staticSegmentRomStart;
    this->parameterSegment = GAMESTATE_ALLOC_MC(&this->state, size);
    assert(this->parameterSegment != NULL);
    DmaMgr_SendRequest1(this->parameterSegment, (u32)_parameter_staticSegmentRomStart, size, __FILE__, __LINE__);

    // Load some registers used by the dialog system
    Regs_InitData(NULL); // Passing in NULL as we dont have a playstate, and it isn't used in the func

    Matrix_Init(&this->state);
    View_Init(&this->view, this->state.gfxCtx);
    this->state.main = FileChoose_Main;
    this->state.destroy = FileChoose_Destroy;
    FileChoose_InitContext(&this->state);
    if (ResourceMgr_GetGameRegion(0) == GAME_REGION_PAL && gSaveContext.language != LANGUAGE_JPN) {
        Font_LoadOrderedFont(&this->font);
    } else { // GAME_REGION_NTSC
        Font_LoadOrderedFontNTSC(&this->font);
    }
    Audio_QueueSeqCmd(0xF << 28 | SEQ_PLAYER_BGM_MAIN << 24 | 0xA);
    Audio_PlaySequenceWithSeqPlayerIO(SEQ_PLAYER_BGM_MAIN, NA_BGM_FILE_SELECT, 0, 7, 1);
}
