// Touch input for the pause Map sidebar and the Journal. The overlay callbacks
// run on the UI thread and only leave a request; the game thread acts on it.
#include "soh/ModApi/ModApi.h"
#include "functions.h"
#include "macros.h"
#include "variables.h"
#include <stdatomic.h>
#include <stdbool.h>

bool RM_SidebarTap(PlayState* play, float x, float y);
bool RedemakeJournal_IsOpen(void);
void RedemakeJournal_SetOpen(bool open);
int RedemakeJournal_HitTest(float x, float y);
void RedemakeJournal_Tap(int code);
void RM_ImGuiProbeDraw(float width, float height);

static atomic_int sMapPage;  // pause is open on the Map page
static atomic_int sJournal;  // Journal is open
static atomic_int sPending;  // packed tap, 0 = none
static atomic_int sBack;
static atomic_int sAspect1000 = 1777;

static void Draw(float width, float height) {
    if (height > 0.0f) {
        atomic_store(&sAspect1000, (int)(width * 1000.0f / height));
    }
    if (atomic_load(&sMapPage) || atomic_load(&sJournal)) {
        RM_ImGuiProbeDraw(width, height);
    }
}

static bool OnPointer(float x, float y, int32_t phase, int32_t pointerId) {
    (void)pointerId;
    float aspect = atomic_load(&sAspect1000) / 1000.0f;
    int gx = (int)((x - 0.5f) * aspect * 240.0f + 160.0f);
    int gy = (int)(y * 240.0f);
    bool journal = atomic_load(&sJournal);

    if (phase != SOH_POINTER_DOWN || (!journal && !(atomic_load(&sMapPage) && gx >= 8 && gx < 96 && gy >= 40))) {
        return false;
    }
    atomic_store(&sPending, ((gx + 1024) << 12) | (gy + 1));
    return true;
}

static bool OnBack(void) {
    if (!atomic_load(&sJournal)) {
        return false;
    }
    atomic_store(&sBack, 1);
    return true;
}

// Game thread, once per pause update frame.
void RM_PauseTouchPoll(PlayState* play) {
    int tap = atomic_exchange(&sPending, 0);

    if (atomic_exchange(&sBack, 0)) {
        RedemakeJournal_SetOpen(false);
    }
    if (tap != 0) {
        float x = (float)((tap >> 12) - 1024);
        float y = (float)((tap & 0xFFF) - 1);

        if (RedemakeJournal_IsOpen()) {
            int code = RedemakeJournal_HitTest(x, y);
            if (code == 3) {
                RedemakeJournal_SetOpen(false);
            } else {
                RedemakeJournal_Tap(code);
            }
        } else {
            RM_SidebarTap(play, x, y);
        }
    }
}

// Every frame: tell the UI thread what is on screen.
void RM_PauseTouchPublish(PlayState* play) {
    bool open = play != NULL && play->pauseCtx.state == 6;

    atomic_store(&sMapPage, open && play->pauseCtx.pageIndex == PAUSE_MAP);
    atomic_store(&sJournal, open && RedemakeJournal_IsOpen());
}

void RM_PauseTouchInit(const SOHModApi* api) {
    if (SOH_MOD_API_HAS(api, RegisterOverlay)) {
        SOHModOverlay overlay = { sizeof(SOHModOverlay) };
        overlay.key = "redemake.pause-touch";
        overlay.priority = 15;
        overlay.draw = Draw;
        overlay.onPointer = OnPointer;
        overlay.onBack = OnBack;
        api->RegisterOverlay(&overlay);
    }
}
