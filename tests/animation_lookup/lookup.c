#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

typedef int16_t s16;
typedef int32_t s32;
typedef int8_t s8;
typedef uint8_t u8;
typedef uint16_t u16;
typedef float f32;
typedef struct { s16 x, y, z; } Vec3s;
typedef struct { u16 x, y, z; } JointIndex;
typedef struct { s16 frameCount; } AnimationHeaderCommon;
typedef struct { AnimationHeaderCommon common; void* segment; } LinkAnimationHeader;
typedef struct { AnimationHeaderCommon common; s16* frameData; JointIndex* jointIndices; u16 staticIndexMax; } AnimationHeader;
typedef struct { int animationCtx; } PlayState;
typedef int AnimationEntry;
typedef struct {
    void* animation;
    Vec3s* jointTable;
    Vec3s* morphTable;
    int limbCount, mode, taper;
    f32 curFrame, startFrame, endFrame, morphWeight, morphRate, animLength, playSpeed;
    struct { int link, normal; } update;
} SkelAnime;

static char path[] = "__OTR__objects/gameplay_keep/gPlayerAnim_link_child_tunnel_start";
static void* resource;
static int hooks;
static int ShouldLoad(bool allowed, void* name) {
    assert(name != NULL);
    hooks++;
    return allowed;
}

#define SEGMENTED_TO_VIRTUAL(x) (x)
#define ResourceMgr_OTRSigCheck(p) ((void*)(p) == (void*)path)
#define ResourceMgr_LoadAnimByName(p) resource
#define AnimationContext_AddEntry(ctx, type) (++*(ctx), (ctx))
#define GameInteractor_Should(event, allowed, entry, name, ...) ShouldLoad(allowed, name)
#define LOG_ADDRESS(...) ((void)0)
#define LinkAnimation_SetUpdateFunction(...) ((void)0)
#define SkelAnime_SetUpdate(...) ((void)0)
#define SkelAnime_CopyFrameTable(...) ((void)0)
enum { LinkAnimation_Morph, SkelAnime_Morph, SkelAnime_MorphTaper, ANIMTAPER_NONE,
       ANIMMODE_LOOP_INTERP, ANIMMODE_LOOP_PARTIAL };

#include "animation.inc"

int main(void) {
    PlayState play = { 0 };
    s16 data[] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    LinkAnimationHeader valid = { { 2 }, data };
    LinkAnimationHeader empty = { { 0 }, data };
    LinkAnimationHeader missingSegment = { { 2 }, NULL };
    struct { Vec3s joint; s16 flags; } pose = { { 9, 9, 9 }, 9 };
    SkelAnime state = { .animation = &valid, .jointTable = &pose.joint, .limbCount = 1, .curFrame = 7 };
    SkelAnime previous;
    memcpy(&previous, &state, sizeof(state));

    assert(Animation_GetLength(path) == 0 && Animation_GetLastFrame(path) == 0);
    assert(Animation_GetLength(NULL) == 0 && Animation_GetLastFrame(NULL) == 0);
    assert(Animation_GetLength(&empty) == 0 && Animation_GetLastFrame(&empty) == 0);
    Animation_Change(&state, (AnimationHeader*)path, 1, 0, 0, 0, 0);
    SkelAnime_GetFrameData((AnimationHeader*)path, 0, 1, &pose.joint);
    assert(memcmp(&state, &previous, sizeof(state)) == 0);
    LinkAnimationHeader* cases[] = { NULL, NULL, &empty, &missingSegment };
    for (int i = 0; i < 4; i++) {
        resource = cases[i];
        LinkAnimationHeader* target = i == 0 ? NULL : (LinkAnimationHeader*)path;
        LinkAnimation_Change(&play, &state, target, 1, 0, 0, 0, 3);
        AnimationContext_SetLoadFrame(&play, target, 0, 1, &pose.joint);
        assert(memcmp(&state, &previous, sizeof(state)) == 0);
        assert(!play.animationCtx && !hooks && pose.joint.x == 9 && pose.flags == 9);
    }

    JointIndex indices = { 0, 1, 2 };
    AnimationHeader normal = { { 2 }, data, &indices, 3 };
    resource = &normal;
    normal.frameData = NULL;
    Animation_Change(&state, (AnimationHeader*)path, 1, 0, 1, 0, 0);
    assert(memcmp(&state, &previous, sizeof(state)) == 0);
    normal.frameData = data;
    normal.jointIndices = NULL;
    SkelAnime_GetFrameData(&normal, 0, 1, &pose.joint);
    assert(pose.joint.x == 9);
    normal.jointIndices = &indices;
    Animation_Change(&state, (AnimationHeader*)path, 1, 0, 1, 0, 0);
    assert(state.animation == path && state.animLength == 2 && pose.joint.y == 2);

    resource = &valid;
    assert(Animation_GetLength(path) == 2 && Animation_GetLastFrame(path) == 1);
    assert(Animation_GetLength(&valid) == 2);
    LinkAnimation_Change(&play, &state, (LinkAnimationHeader*)path, 1, 1, 1, 0, 0);
    assert(state.animation == path && state.animLength == 2 && state.curFrame == 1);
    assert(play.animationCtx == 1 && hooks == 1 && pose.joint.x == 5 && pose.flags == 8);
    resource = NULL;
    AnimationContext_SetLoadFrame(&play, state.animation, 0, 1, &pose.joint);
    assert(play.animationCtx == 1 && hooks == 1 && pose.joint.x == 5);
    AnimationContext_SetLoadFrame(&play, &valid, -1, 1, &pose.joint);
    assert(play.animationCtx == 2 && pose.joint.x == 1 && pose.flags == 4);
}
