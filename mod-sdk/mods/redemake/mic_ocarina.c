/*
 * mic_ocarina.c -- Microphone Ocarina for redemake.o2r
 *
 * Behaviour source of truth: build/gameplay-overhaul-933
 * Enhancements/MicOcarina/{MicOcarina,MicOcarinaOverlay}.cpp plus the
 * code_800EC960.c injection/lenient-match hunks, SohMenuEnhancements mic
 * widgets/calibration and TouchHud contextual Back (wt-mic d80d328).
 *
 * What lives where after the host/mod split:
 *   - Capture + Android permission: host
 *     OpenMicrophone/ReadMicrophone/CloseMicrophone (manifest declares
 *     "microphone"). No custom recording indicator anywhere: Android shows
 *     its own while capture is open. This module never touches SDL or JNI.
 *   - Pitch detection (YIN), auto-octave register lock, noise gate,
 *     stability vote, tolerant matching: ported 1:1 below. The 933 worker
 *     thread becomes analysis steps of 512 samples (~11.6 ms, the 933 hop)
 *     driven from the ocarina-input hook / game frame / calibration draw,
 *     so vote timing matches without a thread of our own.
 *   - Note injection, practice, mute-echo, lenient song match: generic
 *     host hooks OnOcarinaResolveInput / OnOcarinaResolveSongMatch
 *     (ModApi/OcarinaInput/OcarinaInput.h). The edit-distance algorithm
 *     itself is ported below; the host validates and applies the result.
 *   - Pill/streaks/status + B Back chrome + tap-pill practice toggle:
 *     generic host overlay (RegisterOverlay). Back queues BTN_B through
 *     QueueButtonPress, so Android Back puts the ocarina away instead of
 *     opening the SoH menu, with touch controls on or off.
 *
 * Settings keep the 933 CVar names (gSettings.CustomOcarina.Mic*) so a
 * player's tuning carries over; the master ReDemake toggle also gates
 * everything. Widgets are always visible (mod widgets have no PreFunc
 * visibility), unlike the 933 menu which hid them while mic was off.
 *
 * Known deltas vs 933 (host debt, not design choices):
 *   - The staff/parchment candidate glow lives in RemakeControlsOverlay
 *     (HUD module); here the pill shows candidate/cents/confidence and the
 *     streaks, but no staff disc glow.
 *   - Tap-pill toggles Practice (933 had no pill tap); it is the
 *     "mic settings while playing, without exiting ocarina" affordance.
 *   - Pointer events only arrive while the Android touch view is enabled
 *     and the touch misses every touch-control; Back works regardless.
 *   - On a host without the new hooks/overlay rows this module registers
 *     its widgets, logs that MicOcarina is inactive, and does nothing
 *     else, so the mod still loads.
 */
#include "soh/ModApi/ModApi.h"
#include "redemake_menu.h"
#include "soh/ModApi/ModMenu/ModUI.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "functions.h"
#include "macros.h"
#include "variables.h"

int32_t CVarGetInteger(const char* name, int32_t defaultValue);
void CVarSetInteger(const char* name, int32_t value);

#define CVAR_MASTER "gMods.ReDemake.Enabled"
/* 933 names: CVAR_SETTING("CustomOcarina.*") in the source. */
#define CVAR_MIC "gSettings.CustomOcarina.Microphone"
#define CVAR_MIC_SENSITIVITY "gSettings.CustomOcarina.MicSensitivity"
#define CVAR_MIC_NOISE_GATE "gSettings.CustomOcarina.MicNoiseGate"
#define CVAR_MIC_STABILITY "gSettings.CustomOcarina.MicStability"
#define CVAR_MIC_PRACTICE "gSettings.CustomOcarina.MicPractice"
#define CVAR_MIC_LENIENCY "gSettings.CustomOcarina.MicLeniency"
#define CVAR_MIC_OCTAVE "gSettings.CustomOcarina.MicOctave"
#define CVAR_MIC_TUNING "gSettings.CustomOcarina.MicTuning"
#define CVAR_MIC_TOLERANT "gSettings.CustomOcarina.MicTolerant"
#define CVAR_MIC_MUTE "gSettings.CustomOcarina.MicMute"
#define CVAR_MIC_VISUAL "gSettings.CustomOcarina.MicVisual"
#define CVAR_MIC_HIDE_STATUS "gSettings.CustomOcarina.MicHideStatus"

static const SOHModApi* sApi;
static bool sHostReady; /* ocarina hooks + overlay rows present */

static bool MicEnabled(void) {
    return CVarGetInteger(CVAR_MASTER, 1) != 0 && CVarGetInteger(CVAR_MIC, 0) != 0;
}
static bool MasterEnabled(void) {
    return CVarGetInteger(CVAR_MASTER, 1) != 0;
}

/* ------------------------------------------------------------------ */
/* Pitch detection: 1:1 port of MicOcarina.cpp constants and logic     */
/* ------------------------------------------------------------------ */
#define MIC_SAMPLE_RATE 44100
#define MIC_WINDOW 2048
#define MIC_MAX_TAU 1024
#define MIC_MIN_TAU 20
#define MIC_YIN_THRESH 0.15f
#define MIC_HOP_SAMPLES 512 /* ~11.6 ms, the 933 worker hop */
#define MIC_NEED_SILENCE 4
#define MIC_HIST 8
#define MIC_ATTACK_SKIP 1
#define MIC_RING_SIZE 32768

/* Product state, same numbering as MicOcarina_GetState in 933. */
enum {
    MIC_STATE_OFF = 0,
    MIC_STATE_WAITING = 1,
    MIC_STATE_DENIED = 2,
    MIC_STATE_FAILED = 3,
    MIC_STATE_LISTENING = 4,
    MIC_STATE_HEARING = 5,
};

static float sRing[MIC_RING_SIZE];
static uint64_t sWriteAbs;      /* total samples captured since open */
static uint64_t sNextWindowEnd; /* absolute index of next analysis window end */
static bool sMicOpen;
static int32_t sMicState = MIC_STATE_OFF;
static uint64_t sFrame = 1000; /* OnGameFrameUpdate counter (past the open-retry throttle) */
static uint64_t sLastOpenFailFrame; /* last failed open; throttles permission-prompt retries */
static int32_t sPollsWithoutData;

static int32_t sNote = -1;
static int32_t sCandidate = -1;
static int32_t sRawCandidate = -1;
static int32_t sRejectReason = 1; /* 0 accepted 1 quiet 2 gate 3 confidence 4 off pitch 5 no pitch */
static float sConfidence;
static float sCentsOffset;
static float sNoiseFloor;
static float sDebugHz;
static float sDebugMidi;
static float sLevel;
static int32_t sRegisterOffset; /* semitones: 0, +-12, +-24 */

/* Vote state (933 Worker locals). */
static int32_t sHist[MIC_HIST];
static int32_t sHistPos;
static int32_t sSilenceCount;
static int32_t sAttackSkip = MIC_ATTACK_SKIP;
static int32_t sStable = -1;
static float sAmbientRms;

/* Auto-octave register lock (933 FreqToNote statics). */
static int32_t sLockOffset;
static bool sLockActive;
static uint64_t sLockSeenMs;

static volatile int32_t sOcarinaActive; /* written on game thread, read by Back (UI thread) */

static float RmsThreshold(void) {
    int32_t sensitivity = CVarGetInteger(CVAR_MIC_SENSITIVITY, 45);
    if (sensitivity < 0) {
        sensitivity = 0;
    }
    if (sensitivity > 100) {
        sensitivity = 100;
    }
    return 0.1f * powf(0.01f, (float)sensitivity / 100.0f);
}

static float DetectPitch(const float* x, float* outConfidence) {
    static float d[MIC_MAX_TAU];
    static float cm[MIC_MAX_TAU];
    const int32_t w = MIC_WINDOW - MIC_MAX_TAU;
    int32_t tau;
    int32_t best = -1;
    float running = 0.0f;

    *outConfidence = 0.0f;
    for (tau = 1; tau < MIC_MAX_TAU; tau++) {
        float sum = 0.0f;
        int32_t i;
        for (i = 0; i < w; i++) {
            float diff = x[i] - x[i + tau];
            sum += diff * diff;
        }
        d[tau] = sum;
    }
    cm[0] = 1.0f;
    for (tau = 1; tau < MIC_MAX_TAU; tau++) {
        running += d[tau];
        cm[tau] = running > 0.0f ? d[tau] * (float)tau / running : 1.0f;
    }
    for (tau = MIC_MIN_TAU; tau < MIC_MAX_TAU - 1; tau++) {
        if (cm[tau] < MIC_YIN_THRESH) {
            while (tau + 1 < MIC_MAX_TAU - 1 && cm[tau + 1] < cm[tau]) {
                tau++;
            }
            best = tau;
            break;
        }
    }
    if (best < 1) {
        float minVal = 1.0f;
        for (tau = MIC_MIN_TAU; tau < MIC_MAX_TAU - 1; tau++) {
            if (cm[tau] < minVal) {
                minVal = cm[tau];
                best = tau;
            }
        }
        if (best < 1 || minVal > 0.32f) {
            return 0.0f;
        }
    }
    {
        float s0 = cm[best - 1], s1 = cm[best], s2 = cm[best + 1];
        float denom = s0 + s2 - 2.0f * s1;
        float shift = denom != 0.0f ? 0.5f * (s0 - s2) / denom : 0.0f;
        float conf = 1.0f - cm[best];
        *outConfidence = conf < 0.0f ? 0.0f : conf > 1.0f ? 1.0f : conf;
        return (float)MIC_SAMPLE_RATE / ((float)best + shift);
    }
}

static void NearestTarget(float midi, int32_t* idx, float* dist) {
    static const float kTargetMidi[5] = { 62.0f, 65.0f, 69.0f, 71.0f, 74.0f };
    int32_t i;
    *idx = -1;
    *dist = 1e9f;
    for (i = 0; i < 5; i++) {
        float dd = fabsf(midi - kTargetMidi[i]);
        if (dd < *dist) {
            *dist = dd;
            *idx = i;
        }
    }
}

/* Frequency -> note 0..4 or -1, with the 933 auto-octave phrase lock. */
static int32_t FreqToNote(float hz, int32_t held, float* outCents, int32_t* outRaw) {
    static const float kTargetMidi[5] = { 62.0f, 65.0f, 69.0f, 71.0f, 74.0f };
    float tuning = (float)CVarGetInteger(CVAR_MIC_TUNING, 0);
    float octave = (float)CVarGetInteger(CVAR_MIC_OCTAVE, 0);
    float midiRaw;
    float midi;
    int32_t bestIdx = -1;
    float bestDist = 1e9f;
    int32_t bestOffset = 0;
    uint64_t nowMs = sWriteAbs * 1000 / MIC_SAMPLE_RATE;

    *outCents = 0.0f;
    *outRaw = -1;
    if (hz <= 0.0f) {
        return -1;
    }
    if (tuning < -50.0f) {
        tuning = -50.0f;
    }
    if (tuning > 50.0f) {
        tuning = 50.0f;
    }
    if (octave < -3.0f) {
        octave = -3.0f;
    }
    if (octave > 3.0f) {
        octave = 3.0f;
    }
    midiRaw = 69.0f + 12.0f * log2f(hz / 440.0f) - tuning / 100.0f + 12.0f * octave;
    if (midiRaw < 45.0f || midiRaw > 84.0f) {
        sRegisterOffset = 0;
        return -1;
    }
    if (sLockActive && nowMs - sLockSeenMs > 2500) {
        sLockActive = false;
        sLockOffset = 0;
    }
    if (sLockActive) {
        NearestTarget(midiRaw + (float)sLockOffset, &bestIdx, &bestDist);
        bestOffset = sLockOffset;
        if (bestDist > 1.5f) {
            sLockActive = false;
            bestDist = 1e9f;
        }
    }
    if (!sLockActive) {
        int32_t offset;
        for (offset = -24; offset <= 24; offset += 12) {
            int32_t idx;
            float dist;
            NearestTarget(midiRaw + (float)offset, &idx, &dist);
            if (dist < bestDist - 0.001f || (dist <= bestDist + 0.001f && offset == 0)) {
                bestDist = dist;
                bestIdx = idx;
                bestOffset = offset;
            }
        }
        if (bestDist <= 1.5f) {
            sLockActive = true;
            sLockOffset = bestOffset;
        }
    }
    if (bestDist <= 1.5f) {
        sLockSeenMs = nowMs;
    }
    sRegisterOffset = bestDist <= 1.5f ? bestOffset : 0;
    midi = midiRaw + (float)bestOffset;
    *outCents = (midi - kTargetMidi[bestIdx]) * 100.0f;
    *outRaw = bestIdx;
    if (held >= 0 && held <= 4 && fabsf(midi - kTargetMidi[held]) <= 0.9f) {
        return held;
    }
    if (bestDist > 0.85f && !(CVarGetInteger(CVAR_MIC_TOLERANT, 0) != 0 && bestDist <= 1.5f)) {
        return -1;
    }
    return bestIdx;
}

static void VotePush(int32_t v) {
    sHist[sHistPos] = v;
    sHistPos = (sHistPos + 1) % MIC_HIST;
}

/* One 933 Worker iteration over the window ending at windowEnd (absolute
 * sample index), or a silence step when stale is true. */
static void AnalysisStep(uint64_t windowEnd, bool stale) {
    static float window[MIC_WINDOW];
    float mean = 0.0f;
    float rms = 0.0f;
    float userThr = RmsThreshold();
    float gateMul;
    float thr;
    int32_t noiseGate = CVarGetInteger(CVAR_MIC_NOISE_GATE, 35);
    int32_t now = -1;
    int32_t raw = -1;
    float hz = 0.0f;
    float confidence = 0.0f;
    float cents = 0.0f;
    int32_t reject = 1;
    int32_t i;

    if (noiseGate < 0) {
        noiseGate = 0;
    }
    if (noiseGate > 100) {
        noiseGate = 100;
    }
    for (i = 0; i < MIC_WINDOW; i++) {
        window[i] = stale ? 0.0f : sRing[(windowEnd - MIC_WINDOW + (uint64_t)i) % MIC_RING_SIZE];
        mean += window[i];
    }
    mean /= (float)MIC_WINDOW;
    for (i = 0; i < MIC_WINDOW; i++) {
        window[i] -= mean;
        rms += window[i] * window[i];
    }
    rms = sqrtf(rms / MIC_WINDOW);
    if (stale) {
        rms = 0.0f;
    }
    if (!stale && rms < userThr && sStable < 0) {
        sAmbientRms = sAmbientRms <= 0.0f ? rms : sAmbientRms * 0.97f + rms * 0.03f;
    }
    sNoiseFloor = sAmbientRms;
    gateMul = 1.0f + (float)noiseGate / 100.0f * 3.0f;
    thr = fminf(fmaxf(userThr, sAmbientRms * gateMul), userThr * 1.6f);
    sLevel = rms > thr ? fminf(1.0f, fmaxf(0.18f, rms / (thr * 4.0f)))
             : rms > 0.0005f ? fminf(0.17f, rms / thr * 0.17f)
                              : 0.0f;
    if (sMicOpen) {
        sMicState = rms > thr ? MIC_STATE_HEARING : MIC_STATE_LISTENING;
    }

    if (!stale && rms > userThr * 0.5f) {
        int32_t mode = CVarGetInteger(CVAR_MIC_STABILITY, 1);
        float confThr = mode == 0 ? 0.50f : mode == 2 ? 0.68f : 0.55f;
        hz = DetectPitch(window, &confidence);
        now = FreqToNote(hz, sStable, &cents, &raw);
        if (rms <= thr) {
            reject = rms <= userThr ? 1 : 2;
            now = -1;
        } else if (hz <= 0.0f) {
            reject = 5;
            now = -1;
        } else if (now < 0) {
            reject = 4;
        } else if (confidence < confThr) {
            reject = 3;
            now = -1;
        } else {
            reject = 0;
        }
    }
    sCandidate = now;
    sRawCandidate = raw;
    sRejectReason = reject;
    sConfidence = confidence;
    sCentsOffset = raw >= 0 ? cents : 0.0f;
    sDebugHz = hz;
    sDebugMidi = hz > 0.0f ? 69.0f + 12.0f * log2f(hz / 440.0f) -
                                 (float)CVarGetInteger(CVAR_MIC_TUNING, 0) / 100.0f +
                                 12.0f * (float)CVarGetInteger(CVAR_MIC_OCTAVE, 0)
                           : 0.0f;

    if (now < 0) {
        VotePush(-1);
        if (++sSilenceCount >= MIC_NEED_SILENCE) {
            sStable = -1;
            for (i = 0; i < MIC_HIST; i++) {
                sHist[i] = -1;
            }
            sAttackSkip = MIC_ATTACK_SKIP;
        }
    } else {
        sSilenceCount = 0;
        if (sStable < 0 && sAttackSkip > 0) {
            sAttackSkip--;
        } else {
            int32_t counts[5] = { 0, 0, 0, 0, 0 };
            int32_t best = 0;
            int32_t last;
            int32_t mode = CVarGetInteger(CVAR_MIC_STABILITY, 1);
            int32_t acquire = mode == 0 ? 3 : mode == 2 ? 6 : 4;
            int32_t switchVotes = mode == 0 ? 4 : mode == 2 ? 7 : 5;
            VotePush(now);
            for (i = 0; i < MIC_HIST; i++) {
                if (sHist[i] >= 0) {
                    counts[sHist[i]]++;
                }
            }
            for (i = 1; i < 5; i++) {
                if (counts[i] > counts[best]) {
                    best = i;
                }
            }
            last = sHist[(sHistPos + MIC_HIST - 1) % MIC_HIST];
            if (sStable < 0) {
                if (counts[best] >= acquire && last == best) {
                    sStable = best;
                }
            } else if (best != sStable && counts[best] >= switchVotes && counts[best] > counts[sStable] &&
                       last == best) {
                sStable = best;
            }
        }
    }
    sNote = sStable;
}

static void MicResetAnalysis(void) {
    int32_t i;
    memset(sRing, 0, sizeof(sRing));
    sWriteAbs = 0;
    sNextWindowEnd = MIC_WINDOW;
    sNote = -1;
    sCandidate = -1;
    sRawCandidate = -1;
    sRejectReason = 1;
    sConfidence = 0.0f;
    sCentsOffset = 0.0f;
    sLevel = 0.0f;
    sStable = -1;
    sSilenceCount = 0;
    sAttackSkip = MIC_ATTACK_SKIP;
    sAmbientRms = 0.0f;
    sLockActive = false;
    sLockOffset = 0;
    sPollsWithoutData = 0;
    for (i = 0; i < MIC_HIST; i++) {
        sHist[i] = -1;
    }
    sHistPos = 0;
}

static void MicClose(void) {
    /* Always tell the host, even if we think capture is already closed: if
     * the two sides ever desync, this is what stops the device instead of
     * leaking it open. The host no-ops when nothing is open or another mod
     * owns the microphone. */
    if (sApi != NULL && SOH_MOD_API_HAS(sApi, CloseMicrophone)) {
        sApi->CloseMicrophone();
    }
    sMicOpen = false;
    if (sMicState >= MIC_STATE_LISTENING) {
        sMicState = MIC_STATE_OFF;
    }
    sNote = -1;
    sCandidate = -1;
    sRawCandidate = -1;
    sLevel = 0.0f;
    sStable = -1;
}

/* Drain capture and run analysis steps. wanted=true only while the ocarina
 * is out or calibration is on screen; capture closes on the first unwanted
 * poll so it never outlives actual use (the 933 ~3 s idle grace kept the
 * microphone -- and Android's indicator -- on through ordinary gameplay).
 * Reopening after a successful close is immediate, so an ocarina flag
 * flicker across a song transition costs at most a frame; only failed
 * opens are throttled to
 * about 1/s so a denied permission never spams prompts. */
static void MicPoll(bool wanted) {
    if (!MicEnabled() || sApi == NULL || !SOH_MOD_API_HAS(sApi, OpenMicrophone)) {
        MicClose();
        if (!MicEnabled()) {
            sMicState = MIC_STATE_OFF;
        }
        return;
    }
    if (!wanted) {
        if (sMicOpen) {
            MicClose();
        }
        return;
    }
    if (!sMicOpen) {
        SOHMicrophoneStatus status;
        if (sFrame - sLastOpenFailFrame < 60) {
            return;
        }
        status = sApi->OpenMicrophone(MIC_SAMPLE_RATE);
        if (status == SOH_MICROPHONE_OPEN) {
            sMicOpen = true;
            sMicState = MIC_STATE_LISTENING;
            MicResetAnalysis();
        } else {
            sLastOpenFailFrame = sFrame;
            sMicState = status == SOH_MICROPHONE_PENDING ? MIC_STATE_WAITING
                        : status == SOH_MICROPHONE_DENIED ? MIC_STATE_DENIED
                                                          : MIC_STATE_FAILED;
            return;
        }
    }
    {
        static float chunk[4096];
        uint32_t got;
        uint32_t total = 0;
        while (total < 16384 && (got = sApi->ReadMicrophone(chunk, 4096)) > 0) {
            uint32_t i;
            for (i = 0; i < got; i++) {
                sRing[sWriteAbs % MIC_RING_SIZE] = chunk[i];
                sWriteAbs++;
            }
            total += got;
            if (got < 4096) {
                break;
            }
        }
        if (total == 0) {
            sPollsWithoutData++;
        } else {
            sPollsWithoutData = 0;
        }
    }
    if (sWriteAbs > sNextWindowEnd + MIC_RING_SIZE / 2) {
        /* Fell far behind (menu, stall): skip to live audio. */
        sNextWindowEnd = sWriteAbs;
    }
    {
        int32_t steps = 0;
        while (sNextWindowEnd + MIC_HOP_SAMPLES <= sWriteAbs && steps < 32) {
            sNextWindowEnd += MIC_HOP_SAMPLES;
            AnalysisStep(sNextWindowEnd, false);
            steps++;
        }
        if (steps == 0 && sPollsWithoutData > 15) {
            AnalysisStep(sWriteAbs, true); /* stale capture reads as silence */
        }
    }
}

/* ------------------------------------------------------------------ */
/* Host hooks: note injection + lenient song match                     */
/* ------------------------------------------------------------------ */
static void OnOcarinaResolveInput_Mic(PlayState* play, int8_t controllerNote, int8_t* note, bool* practice,
                                      bool* muteEcho, bool* lenient) {
    (void)play;
    (void)controllerNote;
    if (!MicEnabled()) {
        return;
    }
    MicPoll(true);
    if (sNote >= 0 && sNote <= 4 && *note < 0) {
        *note = (int8_t)sNote;
        *practice = CVarGetInteger(CVAR_MIC_PRACTICE, 0) != 0;
        *muteEcho = CVarGetInteger(CVAR_MIC_MUTE, 1) != 0;
        *lenient = CVarGetInteger(CVAR_MIC_LENIENCY, 1) > 0;
    }
}

static int32_t NoteEditDistance(const uint8_t* a, int32_t na, const uint8_t* b, int32_t nb) {
    int32_t prev[9];
    int32_t cur[9];
    int32_t i, j;
    if (na > 8 || nb > 8) {
        return 99;
    }
    for (j = 0; j <= nb; j++) {
        prev[j] = j;
    }
    for (i = 1; i <= na; i++) {
        cur[0] = i;
        for (j = 1; j <= nb; j++) {
            int32_t best = prev[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1);
            if (prev[j] + 1 < best) {
                best = prev[j] + 1;
            }
            if (cur[j - 1] + 1 < best) {
                best = cur[j - 1] + 1;
            }
            cur[j] = best;
        }
        for (j = 0; j <= nb; j++) {
            prev[j] = cur[j];
        }
    }
    return prev[nb];
}

/* 933 AudioOcarina_TryLenientSongMatch, as a proposal to the host: only
 * songs with 5+ notes, last note must match, best match must be unique. */
static void OnOcarinaResolveSongMatch_Mic(PlayState* play, const uint8_t* notes, uint8_t count,
                                          uint16_t availableSongFlags, uint8_t firstSong, uint8_t lastSong,
                                          int8_t* songIndex) {
    static const uint8_t kPitchOfButton[5] = { OCARINA_PITCH_D4, OCARINA_PITCH_F4, OCARINA_PITCH_A4,
                                               OCARINA_PITCH_B4, OCARINA_PITCH_D5 };
    int32_t leniency = CVarGetInteger(CVAR_MIC_LENIENCY, 1);
    int32_t bestSong = -1;
    int32_t bestDist = 99;
    bool tie = false;
    int32_t i, j, len;

    (void)play;
    if (!MicEnabled() || leniency <= 0 || notes == NULL || count < 1 || *songIndex >= 0) {
        return;
    }
    if (leniency > 2) {
        leniency = 2;
    }
    for (i = firstSong; i < lastSong; i++) {
        uint8_t song[8];
        int32_t n = gOcarinaSongButtons[i].numButtons;
        int32_t allowed;
        int32_t songBest = 99;
        bool valid = true;
        if (i == OCARINA_SONG_SCARECROW_SPAWN || (availableSongFlags & (uint16_t)(1 << i)) == 0 || n < 5 || n > 8) {
            continue;
        }
        for (j = 0; j < n; j++) {
            if (gOcarinaSongButtons[i].buttonsIndex[j] >= 5) {
                valid = false;
                break;
            }
            song[j] = kPitchOfButton[gOcarinaSongButtons[i].buttonsIndex[j]];
        }
        if (!valid || notes[count - 1] != song[n - 1]) {
            continue;
        }
        allowed = n / 3;
        if (allowed > leniency) {
            allowed = leniency;
        }
        for (len = n - allowed; len <= n + allowed && len <= count; len++) {
            int32_t dist;
            if (len < 1) {
                continue;
            }
            dist = NoteEditDistance(&notes[count - len], len, song, n);
            if (dist < songBest) {
                songBest = dist;
            }
        }
        if (songBest > allowed) {
            continue;
        }
        if (songBest < bestDist) {
            bestDist = songBest;
            bestSong = i;
            tie = false;
        } else if (songBest == bestDist) {
            tie = true;
        }
    }
    if (bestSong >= 0 && !tie) {
        *songIndex = (int8_t)bestSong;
    }
}

static bool OcarinaIsActive(void) {
    Player* player;
    if (gPlayState == NULL) {
        return false;
    }
    player = GET_PLAYER(gPlayState);
    return player != NULL && (player->stateFlags2 & PLAYER_STATE2_OCARINA_PLAYING) != 0;
}

static void OnGameFrameUpdate_Mic(void) {
    sFrame++;
    sOcarinaActive = OcarinaIsActive() ? 1 : 0;
    if (MicEnabled()) {
        MicPoll(sOcarinaActive != 0);
    } else if (sMicOpen) {
        MicClose();
    }
}

/* ------------------------------------------------------------------ */
/* Overlay: pill + streaks + B Back chrome (MicOcarinaOverlay port)    */
/* Colours are ImU32-packed 0xAABBGGRR for ModUI_Draw*.                */
/* ------------------------------------------------------------------ */
#define RGBA(r, g, b, a)                                                                                               \
    ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(g) << 8 | (uint32_t)(r))

typedef struct {
    float x, y, len, speed, bright;
    uint32_t rgb;
} Streak;
static Streak sStreaks[96];
static int32_t sStreakCount;
static float sSpawnAcc;
static volatile float sPillX0, sPillY0, sPillX1, sPillY1; /* normalised, for tap */
static volatile float sBackX0, sBackY0, sBackX1, sBackY1;

static float Rand01(void) {
    return (float)rand() / (float)RAND_MAX;
}

static void DrawStreaks(float width, float height) {
    float dt = 1.0f / 60.0f; /* overlay draw is per rendered frame */
    float level = sLevel;
    int32_t i;
    if (level > 0.0f) {
        sSpawnAcc += dt * (12.0f + 38.0f * level);
        while (sSpawnAcc >= 1.0f) {
            Streak* s;
            float lane;
            sSpawnAcc -= 1.0f;
            if (sStreakCount >= 96) {
                break;
            }
            s = &sStreaks[sStreakCount++];
            lane = sNote >= 0 ? 0.52f - 0.06f * (float)sNote : 0.22f + 0.30f * Rand01();
            s->y = lane + (Rand01() - 0.5f) * 0.03f;
            s->len = 0.05f + 0.09f * Rand01();
            s->x = -0.02f + 0.2f * Rand01();
            s->speed = 0.55f + 0.6f * Rand01();
            s->bright = 0.5f + 0.5f * level;
            s->rgb = sNote == 0 ? RGBA(90, 170, 255, 0)
                     : sNote >= 1 && sNote <= 4 ? RGBA(255, 220, 90, 0)
                                                : RGBA(210, 210, 210, 0);
        }
    } else {
        sSpawnAcc = 0.0f;
    }
    for (i = sStreakCount - 1; i >= 0; i--) {
        Streak* s = &sStreaks[i];
        float fade;
        int32_t alpha;
        float thick;
        s->x += s->speed * dt;
        if (s->x - s->len > 1.0f) {
            sStreaks[i] = sStreaks[--sStreakCount];
            continue;
        }
        fade = fminf(1.0f, fmaxf(0.0f, 1.0f - s->x)) * s->bright;
        alpha = (int32_t)(fade * 220.0f);
        thick = fmaxf(2.0f, height * 0.004f);
        /* ModUI has no multi-colour rect; a translucent streak reads the same. */
        ModUI_DrawRectFilled((s->x - s->len) * width, s->y * height - thick * 0.5f, s->x * width,
                             s->y * height + thick * 0.5f, (s->rgb & 0x00FFFFFFu) | ((uint32_t)alpha << 24), 0.0f);
    }
}

static void DrawMicIcon(float cx, float cy, float r, bool on) {
    uint32_t bg = on ? RGBA(240, 120, 30, 255) : RGBA(100, 100, 100, 255);
    uint32_t fg = RGBA(255, 255, 255, 255);
    float t = fmaxf(1.5f, r * 0.12f);
    ModUI_DrawCircleFilled(cx, cy, r, bg);
    ModUI_DrawRectFilled(cx - r * 0.2f, cy - r * 0.52f, cx + r * 0.2f, cy + r * 0.12f, fg, r * 0.2f);
    ModUI_DrawCircle(cx, cy + r * 0.02f, r * 0.38f, fg, t);
    ModUI_DrawLine(cx, cy + r * 0.40f, cx, cy + r * 0.62f, fg, t);
    ModUI_DrawLine(cx - r * 0.24f, cy + r * 0.62f, cx + r * 0.24f, cy + r * 0.62f, fg, t);
    if (!on) {
        ModUI_DrawLine(cx - r * 0.62f, cy - r * 0.62f, cx + r * 0.62f, cy + r * 0.62f, RGBA(230, 60, 60, 255),
                       t * 1.6f);
    }
}

static void OverlayDraw_Mic(float width, float height) {
    static const char* const kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    static const char* const kButtons[5] = { "A", "C-Down", "C-Right", "C-Left", "C-Up" };
    bool micOn = MicEnabled();
    float fs = fmaxf(13.0f, height * 0.028f);
    char live[96];
    const char* text;
    float textW;
    float r, padX, pillH, pillW, x0, y0;

    sPillX0 = sPillY0 = sPillX1 = sPillY1 = -1.0f;
    sBackX0 = sBackY0 = sBackX1 = sBackY1 = -1.0f;
    if (!MasterEnabled() || !sOcarinaActive) {
        sStreakCount = 0;
        sSpawnAcc = 0.0f;
        return;
    }
    if (micOn && CVarGetInteger(CVAR_MIC_VISUAL, 0) != 0) {
        DrawStreaks(width, height);
    } else {
        sStreakCount = 0;
        sSpawnAcc = 0.0f;
    }

    /* B Back chrome, bottom-right: tap or Android Back puts the ocarina away. */
    {
        float br = fs * 0.85f;
        float bw = br * 2.0f + fs * 0.5f + fs * 2.6f;
        float bx = width - bw - fs * 0.8f;
        float by = height - br * 2.0f - fs * 1.2f;
        ModUI_DrawRectFilled(bx, by, bx + bw, by + br * 2.0f, RGBA(10, 10, 14, 170), br);
        ModUI_DrawCircleFilled(bx + br, by + br, br * 0.82f, RGBA(200, 60, 60, 255));
        ModUI_DrawText(bx + br - fs * 0.32f, by + br - fs * 0.5f, RGBA(255, 255, 255, 255), "B");
        ModUI_DrawText(bx + br * 2.0f + fs * 0.3f, by + br - fs * 0.5f, RGBA(255, 255, 255, 255), "Back");
        sBackX0 = bx / width;
        sBackY0 = by / height;
        sBackX1 = (bx + bw) / width;
        sBackY1 = (by + br * 2.0f) / height;
    }

    if (!micOn || CVarGetInteger(CVAR_MIC_HIDE_STATUS, 0) != 0) {
        return;
    }
    if (sLevel > 0.0f && sDebugMidi > 0.0f) {
        int32_t n = (int32_t)lroundf(sDebugMidi);
        int32_t cents = (int32_t)lroundf((sDebugMidi - (float)n) * 100.0f);
        snprintf(live, sizeof(live), "%s%d %+dc -> %s %d%%%s", kNoteNames[((n % 12) + 12) % 12], n / 12 - 1, cents,
                 (sNote >= 0 && sNote <= 4) ? kButtons[sNote] : "-", (int32_t)(sConfidence * 100.0f),
                 CVarGetInteger(CVAR_MIC_PRACTICE, 0) != 0 ? " (practice)" : "");
        text = live;
    } else {
        text = sMicState == MIC_STATE_DENIED ? "Microphone permission denied"
               : sMicState == MIC_STATE_FAILED ? "Microphone failed to open"
               : sMicState == MIC_STATE_WAITING ? "Waiting for microphone permission"
               : CVarGetInteger(CVAR_MIC_PRACTICE, 0) != 0 ? "Practice - tap pill to play for real"
                                                           : "Microphone on - listening";
    }
    /* ModUI has no text measure; estimate from the font size. */
    textW = (float)strlen(text) * fs * 0.55f;
    r = fs;
    padX = fs * 0.8f;
    pillH = r * 2.0f + fs * 0.5f;
    pillW = padX + r * 2.0f + fs * 0.7f + textW + padX;
    if (pillW > width * 0.92f) {
        pillW = width * 0.92f;
    }
    x0 = (width - pillW) * 0.5f;
    y0 = height * 0.04f;
    ModUI_DrawRectFilled(x0, y0, x0 + pillW, y0 + pillH, RGBA(10, 10, 14, 190), pillH * 0.5f);
    ModUI_DrawRect(x0, y0, x0 + pillW, y0 + pillH, RGBA(255, 255, 255, 50), pillH * 0.5f, 1.0f);
    {
        float pulse = 1.0f;
        if (sLevel > 0.0f) {
            pulse += 0.08f * sinf((float)sFrame * 0.2f);
        }
        DrawMicIcon(x0 + padX * 0.6f + r, y0 + pillH * 0.5f, r * 0.85f * pulse, true);
    }
    ModUI_DrawText(x0 + padX * 0.6f + r * 2.0f + fs * 0.6f, y0 + (pillH - fs) * 0.5f, RGBA(255, 255, 255, 255), text);
    /* Level bar under the text. */
    ModUI_DrawRectFilled(x0 + padX, y0 + pillH - fs * 0.32f, x0 + padX + (pillW - padX * 2.0f) * sLevel,
                         y0 + pillH - fs * 0.18f, RGBA(240, 170, 60, 220), 0.0f);
    sPillX0 = x0 / width;
    sPillY0 = y0 / height;
    sPillX1 = (x0 + pillW) / width;
    sPillY1 = (y0 + pillH) / height;
}

static bool Inside(float x, float y, float x0, float y0, float x1, float y1) {
    return x0 >= 0.0f && x >= x0 && x <= x1 && y >= y0 && y <= y1;
}

/* OK: tap the pill toggles Practice without leaving the ocarina. */
static bool Confirm_Mic(void) {
    if (!MicEnabled() || !sOcarinaActive) {
        return false;
    }
    CVarSetInteger(CVAR_MIC_PRACTICE, CVarGetInteger(CVAR_MIC_PRACTICE, 0) != 0 ? 0 : 1);
    return true;
}

static bool OverlayPointer_Mic(float x, float y, int32_t phase, int32_t pointerId) {
    (void)pointerId;
    if (phase != SOH_POINTER_DOWN || !sOcarinaActive) {
        return false;
    }
    if (Inside(x, y, sBackX0, sBackY0, sBackX1, sBackY1)) {
        if (sApi != NULL && SOH_MOD_API_HAS(sApi, QueueButtonPress)) {
            sApi->QueueButtonPress(BTN_B);
        }
        return true;
    }
    if (Inside(x, y, sPillX0, sPillY0, sPillX1, sPillY1)) {
        return Confirm_Mic();
    }
    return false;
}

/* Contextual Back: while the ocarina is out, Back puts it away (one B)
 * and never opens the SoH menu over it. Runs on the platform UI thread:
 * only the volatile flag and the host's atomic queue are touched. Low
 * priority so song-menu/journal overlays registered later win first. */
static bool OverlayBack_Mic(void) {
    if (!MasterEnabled() || !sOcarinaActive) {
        return false;
    }
    if (sApi != NULL && SOH_MOD_API_HAS(sApi, QueueButtonPress)) {
        sApi->QueueButtonPress(BTN_B);
    }
    return true;
}

/* ------------------------------------------------------------------ */
/* Menu widgets + calibration (933 SohMenuEnhancements port)           */
/* ------------------------------------------------------------------ */
static void AddCheckbox(const char* label, const char* cvar, int32_t def, const char* tooltip) {
    SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
    w.section = RM_SECTION;
    w.sidebar = sRmSidebar;
    w.column = sRmColumn;
    w.type = SOH_MOD_MENU_CHECKBOX;
    w.label = label;
    w.cvar = cvar;
    w.tooltip = tooltip;
    w.defaultInt = def;
    sApi->RegisterMenuWidget(&w);
}


static void AddGroup(const char* label) {
    SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
    w.section = RM_SECTION;
    w.sidebar = sRmSidebar;
    w.column = sRmColumn;
    w.type = SOH_MOD_MENU_SEPARATOR_TEXT;
    w.label = label;
    sApi->RegisterMenuWidget(&w);
}

static void AddSlider(const char* label, const char* cvar, int32_t def, int32_t min, int32_t max,
                      const char* tooltip) {
    SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
    w.section = RM_SECTION;
    w.sidebar = sRmSidebar;
    w.column = sRmColumn;
    w.type = SOH_MOD_MENU_INT_SLIDER;
    w.label = label;
    w.cvar = cvar;
    w.tooltip = tooltip;
    w.defaultInt = def;
    w.minInt = min;
    w.maxInt = max;
    sApi->RegisterMenuWidget(&w);
}

static void AddCustom(const char* label, SOHModMenuCallback draw) {
    SOHModMenuWidget w = { sizeof(SOHModMenuWidget) };
    w.section = RM_SECTION;
    w.sidebar = sRmSidebar;
    w.column = sRmColumn;
    w.type = SOH_MOD_MENU_CUSTOM;
    w.label = label;
    w.onChange = draw;
    sApi->RegisterMenuWidget(&w);
}

static void DrawCalibration(void) {
    static const char* const kPitches[5] = { "D4", "F4", "A4", "B4", "D5" };
    static const char* const kReject[6] = { "accepted",   "too quiet", "noise gate",
                                            "low confidence", "off pitch", "no clear pitch" };
    char buf[160];
    const char* stateText;

    if (!MicEnabled()) {
        ModUI_TextDisabled("Turn on Microphone Ocarina Playback to calibrate.");
        return;
    }
    MicPoll(true);
    stateText = sMicState == MIC_STATE_DENIED ? "Permission denied - allow the microphone in Android Settings"
                : sMicState == MIC_STATE_FAILED ? "Microphone failed to open"
                : sMicState == MIC_STATE_WAITING ? "Waiting for microphone permission"
                : sMicState == MIC_STATE_HEARING ? "Hearing sound"
                                                 : "Listening (quiet)";
    snprintf(buf, sizeof(buf), "Microphone: %s", stateText);
    ModUI_Text(buf);
    snprintf(buf, sizeof(buf), "level %d%%", (int32_t)(sLevel * 100.0f));
    ModUI_ProgressBar(sLevel, -1.0f, 0.0f, buf);
    if (sDebugHz > 0.0f && sRawCandidate >= 0 && sRawCandidate <= 4) {
        snprintf(buf, sizeof(buf), "Heard: %.1f Hz -> %s  %+d cents  confidence %d%%  auto-octave %+d", sDebugHz,
                 kPitches[sRawCandidate], (int32_t)sCentsOffset, (int32_t)(sConfidence * 100.0f),
                 sRegisterOffset / 12);
        ModUI_Text(buf);
        ModUI_TextDisabled(sNote >= 0 ? "Stable note accepted."
                                      : (sRejectReason >= 0 && sRejectReason <= 5 ? kReject[sRejectReason]
                                                                                  : "candidate only"));
    } else {
        snprintf(buf, sizeof(buf), "Hum B4 D5 A4 to test (Zelda's Lullaby). Status: %s.",
                 (sRejectReason >= 0 && sRejectReason <= 5) ? kReject[sRejectReason] : "listening");
        ModUI_TextDisabled(buf);
        ModUI_TextDisabled("Auto-octave is on: humming low (B3 D4 A3) reads B4 D5 A4.");
    }
    if (CVarGetInteger(CVAR_MIC_PRACTICE, 0) != 0) {
        ModUI_TextDisabled("Practice mode is on: notes are shown, never entered.");
    }
}

static void DrawMicPresets(void) {
    if (ModUI_Button("Apply Mic Ocarina Recommended", 0.0f, 0.0f)) {
        /* Recommended tuning only: never enables the microphone or
         * requests permission on the player's behalf. */
        CVarSetInteger(CVAR_MIC_SENSITIVITY, 45);
        CVarSetInteger(CVAR_MIC_NOISE_GATE, 35);
        CVarSetInteger(CVAR_MIC_STABILITY, 1);
        CVarSetInteger(CVAR_MIC_PRACTICE, 0);
        CVarSetInteger(CVAR_MIC_LENIENCY, 1);
        CVarSetInteger(CVAR_MIC_TOLERANT, 0);
        CVarSetInteger(CVAR_MIC_MUTE, 1);
        CVarSetInteger(CVAR_MIC_VISUAL, 0);
    }
    ModUI_SameLine(0.0f, -1.0f);
    if (ModUI_Button("Restore Mic Ocarina Defaults", 0.0f, 0.0f)) {
        CVarSetInteger(CVAR_MIC, 0);
        CVarSetInteger(CVAR_MIC_SENSITIVITY, 45);
        CVarSetInteger(CVAR_MIC_NOISE_GATE, 35);
        CVarSetInteger(CVAR_MIC_STABILITY, 1);
        CVarSetInteger(CVAR_MIC_PRACTICE, 0);
        CVarSetInteger(CVAR_MIC_LENIENCY, 1);
        CVarSetInteger(CVAR_MIC_OCTAVE, 0);
        CVarSetInteger(CVAR_MIC_TUNING, 0);
        CVarSetInteger(CVAR_MIC_TOLERANT, 0);
        CVarSetInteger(CVAR_MIC_MUTE, 1);
        CVarSetInteger(CVAR_MIC_VISUAL, 0);
        CVarSetInteger(CVAR_MIC_HIDE_STATUS, 0);
        MicClose();
    }
    ModUI_TextWrapped("Recommended: sensitivity 45, noise gate 35, Balanced stability, leniency 1, tolerant "
                      "matching off, in-game ocarina muted while you play. Does not turn the microphone on.");
}

void ReDemakeMicOcarina_Init(const SOHModApi* api) {
    static const char* const kStabilityValues[] = { "Relaxed (fast)", "Balanced", "Strict (fewest false notes)" };
    SOHModMenuWidget stability = { sizeof(SOHModMenuWidget) };

    sApi = api;
    if (sApi == NULL || !SOH_MOD_API_HAS(sApi, RegisterMenuWidget) || !SOH_MOD_API_HAS(sApi, RegisterHookByName)) {
        return;
    }
    sHostReady = SOH_MOD_API_HAS(sApi, HasHook) && sApi->HasHook("OnOcarinaResolveInput") &&
                 sApi->HasHook("OnOcarinaResolveSongMatch") && SOH_MOD_API_HAS(sApi, RegisterOverlay) &&
                 SOH_MOD_API_HAS(sApi, QueueButtonPress) && SOH_MOD_API_HAS(sApi, OpenMicrophone);

    ReDemakeMenu_Place(RM_OCARINA, 0);
    AddGroup("Microphone Ocarina");
    AddCheckbox("Microphone Ocarina Playback", CVAR_MIC, 0,
                "Off by default. Android microphone permission is only requested after you turn this on and "
                "open the ocarina or calibration. Audio is analysed on-device for pitch and never recorded or "
                "sent anywhere. The mic closes as soon as the ocarina or calibration closes. Notes: D4=A, "
                "F4=C-Down, A4=C-Right, B4=C-Left, D5=C-Up. Buttons always keep working as a fallback. Android "
                "Back puts "
                "the ocarina away; tap the mic pill to toggle Practice.");
    AddSlider("Mic Sensitivity", CVAR_MIC_SENSITIVITY, 45, 0, 100,
              "Higher picks up quieter humming. Raise it only until the calibration level reacts; too high "
              "also picks up the room and the speaker.");
    AddSlider("Mic Noise Gate", CVAR_MIC_NOISE_GATE, 35, 0, 100,
              "Rejects steady room noise above the learned quiet-room floor. Higher is safer in a noisy room "
              "or with speaker sound, but very quiet humming may be gated out.");
    stability.section = RM_SECTION;
    stability.sidebar = sRmSidebar;
    stability.column = sRmColumn;
    stability.type = SOH_MOD_MENU_COMBOBOX;
    stability.label = "Mic Note Stability";
    stability.cvar = CVAR_MIC_STABILITY;
    stability.tooltip = "How long a pitch must stay stable before it becomes a note. Balanced is recommended; "
                        "Strict trades a little latency for far fewer false triggers from speech and room noise.";
    stability.defaultInt = 1;
    stability.values = kStabilityValues;
    stability.valueCount = 3;
    sApi->RegisterMenuWidget(&stability);
    ReDemakeMenu_Place(RM_OCARINA, 1);
    AddGroup("Playing & Calibration");
    AddCheckbox("Mic Practice Mode", CVAR_MIC_PRACTICE, 0,
                "Free practice: the pill shows the detected note, confidence and cents, but no note is "
                "entered and no song can trigger. Turn it off to play for real. Tap the mic pill while "
                "playing to toggle this without leaving the ocarina.");
    AddSlider("Mic Song Leniency", CVAR_MIC_LENIENCY, 1, 0, 2,
              "Forgives this many wrong, missing or extra mic notes when recognising a song (the last note "
              "must still match). 0 is exact; 1 is recommended.");
    AddSlider("Mic Octave Shift", CVAR_MIC_OCTAVE, 0, -3, 3, "Shifts the register up or down.");
    AddSlider("Mic Tuning (cents)", CVAR_MIC_TUNING, 0, -50, 50,
              "Tunes the detection to your instrument, in hundredths of a semitone.");
    AddCheckbox("Tolerant Note Matching", CVAR_MIC_TOLERANT, 0,
                "Maps notes outside D/F/A/B to the nearest valid ocarina note. Helps with voice.");
    AddCheckbox("Mute In-Game Ocarina While Playing", CVAR_MIC_MUTE, 1,
                "Keeps the game's ocarina silent for notes you play with the microphone, so the speaker "
                "cannot feed back into the mic and hold the note. On by default.");
    AddCheckbox("Show Microphone Light Streaks", CVAR_MIC_VISUAL, 0,
                "Shows light streaks while the microphone hears a sound. Android shows its own microphone "
                "indicator while capture is open; there is no custom one.");
    AddCheckbox("Hide Microphone Status Icon", CVAR_MIC_HIDE_STATUS, 0,
                "Hides the small microphone pill shown while the ocarina is out.");
    AddCustom("Mic Calibration", DrawCalibration);
    AddCustom("Mic Ocarina Presets", DrawMicPresets);

    SOH_REGISTER_HOOK(sApi, OnGameFrameUpdate, OnGameFrameUpdate_Mic);
    if (!sHostReady) {
        if (SOH_MOD_API_HAS(sApi, Log)) {
            sApi->Log("[ReDemake] MicOcarina inactive: host lacks OnOcarinaResolveInput/"
                      "OnOcarinaResolveSongMatch/RegisterOverlay");
        }
        return;
    }
    sApi->RegisterHookByName("OnOcarinaResolveInput", (void*)OnOcarinaResolveInput_Mic);
    sApi->RegisterHookByName("OnOcarinaResolveSongMatch", (void*)OnOcarinaResolveSongMatch_Mic);
    {
        SOHModOverlay overlay = { sizeof(SOHModOverlay) };
        overlay.key = "redemake.mic-ocarina";
        overlay.priority = 10; /* song-menu/journal overlays register higher and win Back first */
        overlay.flags = 0;
        overlay.draw = OverlayDraw_Mic;
        overlay.onPointer = OverlayPointer_Mic;
        overlay.onBack = OverlayBack_Mic;
        overlay.onConfirm = Confirm_Mic;
        sApi->RegisterOverlay(&overlay);
    }
    if (SOH_MOD_API_HAS(sApi, Log)) {
        sApi->Log("[ReDemake] MicOcarina registered (off by default; toggle under Enhancements > ReDemake)");
    }
}
