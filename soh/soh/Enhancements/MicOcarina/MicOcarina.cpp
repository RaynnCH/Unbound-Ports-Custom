// Ocarina por microfone: captura áudio (SDL2), detecta o pitch (YIN) e
// converte em uma das 5 notas do ocarina de Ocarina of Time.
#include "MicOcarina.h"

#if __has_include(<SDL2/SDL.h>)
#include <SDL2/SDL.h>
#else
#include <SDL.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <vector>

#ifdef __ANDROID__
#include <jni.h>
#endif

namespace {
constexpr int kSampleRate = 44100;
constexpr int kWindow = 2048;  // amostras por análise
constexpr int kMaxTau = 1024;  // ~43 Hz
constexpr int kMinTau = 20;    // ~2200 Hz (cobre flauta doce aguda)
constexpr float kYinThresh = 0.15f;
constexpr int kHopMs = 12;
constexpr int kNeedSilence = 4;     // ~48 ms de silêncio para soltar a nota (re-articulação da mesma nota)
constexpr Uint32 kIdleTimeoutMs = 3000;

// --- Estabilizador de notas (votação) ---
// Cada análise (~12 ms) vota em uma nota. Olhamos as últimas kHist votações:
//  - kAttackSkip: quadros ignorados no começo de cada nota (o ataque é instável).
//  - kAcquire: votos (de kHist) para aceitar uma nota vinda do silêncio.
//  - kSwitch: votos (de kHist) para trocar de uma nota segurada para outra.
//    Quanto MAIOR, mais tolerante a desvios (mas a troca de nota demora um pouco mais).
//    Desvios de até (kHist - kSwitch) quadros são ignorados.
constexpr int kHist = 8;
constexpr int kAttackSkip = 1;
constexpr int kAcquire = 5;
constexpr int kSwitch = 6;

SDL_AudioDeviceID gDev = 0;
std::thread gThread;
std::atomic<bool> gRun{ false };
std::atomic<int> gNote{ -1 };
std::atomic<Uint32> gLastPoll{ 0 };
bool gAtExitRegistered = false;

std::mutex gMutex;
std::vector<float> gRing(kWindow * 4, 0.0f);
size_t gWrite = 0;

// Ajustes (atualizados pela thread do jogo em MicOcarina_Poll)
std::atomic<float> gRmsThreshold{ 0.0126f };
std::atomic<float> gTuningCents{ 0.0f };
std::atomic<int> gOctaveShift{ 0 };
std::atomic<bool> gTolerant{ false };
std::atomic<int> gNoiseGate{ 35 };
std::atomic<int> gStability{ 1 };
std::atomic<int> gCandidate{ -1 };
std::atomic<int> gRawCandidate{ -1 };
std::atomic<int> gRejectReason{ 1 }; // 0 accepted, 1 quiet, 2 gate, 3 confidence, 4 off pitch, 5 no pitch
std::atomic<float> gConfidence{ 0.0f };
std::atomic<float> gCentsOffset{ 0.0f };
std::atomic<float> gNoiseFloor{ 0.0f };
std::atomic<float> gDebugHz{ 0.0f };
std::atomic<float> gDebugMidi{ 0.0f };
std::atomic<float> gLevel{ 0.0f }; // 0 = silêncio; 0.25..1 = som acima do limiar (indicador visual)
std::atomic<int> gState{ 0 };      // 0 off, 1 waiting, 2 denied, 3 open failed, 4 listening, 5 hearing
std::atomic<int> gRegisterOffset{ 0 }; // auto-octave transposition in semitones (0, +-12, +-24)
std::atomic<Uint32> gLastCapture{ 0 };

void SDLCALL CaptureCb(void*, Uint8* stream, int len) {
    gLastCapture.store(SDL_GetTicks());
    const float* in = reinterpret_cast<const float*>(stream);
    int n = len / static_cast<int>(sizeof(float));
    std::lock_guard<std::mutex> lk(gMutex);
    for (int i = 0; i < n; i++) {
        gRing[gWrite] = in[i];
        gWrite = (gWrite + 1) % gRing.size();
    }
}

// YIN simplificado. Retorna Hz, ou 0 se não houver nota clara. Confidence
// is 1 - CMNDF at the chosen period: near 1 for a clean periodic tone,
// lower for breath, speech, room noise and speaker bleed.
float DetectPitch(const std::vector<float>& x, float sr, float* outConfidence) {
    if (outConfidence != nullptr) {
        *outConfidence = 0.0f;
    }
    const int W = kWindow - kMaxTau;
    std::vector<float> d(kMaxTau, 0.0f);
    for (int tau = 1; tau < kMaxTau; tau++) {
        float sum = 0.0f;
        for (int i = 0; i < W; i++) {
            float diff = x[i] - x[i + tau];
            sum += diff * diff;
        }
        d[tau] = sum;
    }
    std::vector<float> cm(kMaxTau, 1.0f);
    float running = 0.0f;
    for (int tau = 1; tau < kMaxTau; tau++) {
        running += d[tau];
        cm[tau] = running > 0.0f ? d[tau] * tau / running : 1.0f;
    }
    int best = -1;
    for (int tau = kMinTau; tau < kMaxTau - 1; tau++) {
        if (cm[tau] < kYinThresh) {
            while (tau + 1 < kMaxTau - 1 && cm[tau + 1] < cm[tau]) {
                tau++;
            }
            best = tau;
            break;
        }
    }
    if (best < 1) {
        // Fallback: sem mergulho abaixo do limiar, usa o melhor mínimo se razoável
        float minVal = 1.0f;
        for (int tau = kMinTau; tau < kMaxTau - 1; tau++) {
            if (cm[tau] < minVal) {
                minVal = cm[tau];
                best = tau;
            }
        }
        if (best < 1 || minVal > 0.32f) {
            return 0.0f;
        }
    }
    float s0 = cm[best - 1], s1 = cm[best], s2 = cm[best + 1];
    float denom = s0 + s2 - 2.0f * s1;
    float shift = denom != 0.0f ? 0.5f * (s0 - s2) / denom : 0.0f;
    if (outConfidence != nullptr) {
        *outConfidence = std::min(1.0f, std::max(0.0f, 1.0f - cm[best]));
    }
    return sr / (static_cast<float>(best) + shift);
}

// Frequência -> índice da nota (0=D4, 1=F4, 2=A4, 3=B4, 4=D5), ou -1.
// 'held' é a nota atualmente sustentada (histerese: tolera mais desvio enquanto segura).
int FreqToNote(float hz, int held, float* outCents = nullptr, int* outRaw = nullptr) {
    if (outCents != nullptr) {
        *outCents = 0.0f;
    }
    if (outRaw != nullptr) {
        *outRaw = -1;
    }
    if (hz <= 0.0f) {
        return -1;
    }
    const float midiRaw = 69.0f + 12.0f * std::log2(hz / 440.0f) - gTuningCents.load() / 100.0f +
                          12.0f * static_cast<float>(gOctaveShift.load());
    // Auto-octave with a session register lock. Strict D4-D5 register
    // matching rejected normal humming (most voices hum B3 D4 A3, below
    // D4), so the mic heard sound but no note ever appeared. Pitch-class
    // folding alone read as swapped (B3->B4 high, D4 low, A3->A4). The
    // first near-target pitch locks one transposition for the phrase, so
    // B3 locks +12 and the following D4/A3 read D5/A4 consistently. The
    // lock expires after 2.5 s without a near-target pitch.
    static const float kTargetMidi[5] = { 62.0f, 65.0f, 69.0f, 71.0f, 74.0f };
    static int sLockOffset = 0;
    static bool sLockActive = false;
    static Uint32 sLockSeen = 0;
    const Uint32 nowTicks = SDL_GetTicks();
    if (sLockActive && nowTicks - sLockSeen > 2500) {
        sLockActive = false;
        sLockOffset = 0;
    }
    auto nearest = [&](float midi, int& idx, float& dist) {
        idx = -1;
        dist = 1e9f;
        for (int i = 0; i < 5; i++) {
            const float d = std::fabs(midi - kTargetMidi[i]);
            if (d < dist) {
                dist = d;
                idx = i;
            }
        }
    };
    int bestIdx = -1;
    float bestDist = 1e9f;
    int bestOffset = 0;
    if (midiRaw < 45.0f || midiRaw > 84.0f) {
        gRegisterOffset.store(0);
        return -1; // rumble / whistle far outside any hum register
    }
    if (sLockActive) {
        nearest(midiRaw + static_cast<float>(sLockOffset), bestIdx, bestDist);
        bestOffset = sLockOffset;
        if (bestDist > 1.5f) {
            // Phrase clearly moved register: re-lock below.
            sLockActive = false;
            bestDist = 1e9f;
        }
    }
    if (!sLockActive) {
        for (int offset = -24; offset <= 24; offset += 12) {
            int idx;
            float dist;
            nearest(midiRaw + static_cast<float>(offset), idx, dist);
            // Prefer the exact register on ties (D4 stays D4 unless a
            // previous low note already locked +12 for this phrase).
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
        sLockSeen = nowTicks;
    }
    gRegisterOffset.store(bestDist <= 1.5f ? bestOffset : 0);
    const float midi = midiRaw + static_cast<float>(bestOffset);
    if (outCents != nullptr) {
        *outCents = (midi - kTargetMidi[bestIdx]) * 100.0f;
    }
    if (outRaw != nullptr) {
        // Always report the nearest note for feedback: "debug mic shows
        // sound but no note" must read as e.g. F4 off pitch, not silence.
        *outRaw = bestIdx;
    }
    if (held >= 0 && held <= 4 && std::fabs(midi - kTargetMidi[held]) <= 0.9f) {
        return held;
    }
    if (bestDist > 0.85f && !(gTolerant.load() && bestDist <= 1.5f)) {
        return -1;
    }
    return bestIdx;
}

void Worker() {
    std::vector<float> window(kWindow);
    std::array<int, kHist> hist;
    hist.fill(-1);
    size_t hpos = 0;
    int silenceCount = 0;
    int attackSkip = kAttackSkip;
    int stable = -1;
    float ambientRms = 0.0f;

    auto push = [&](int v) {
        hist[hpos] = v;
        hpos = (hpos + 1) % kHist;
    };

    while (gRun) {
        std::this_thread::sleep_for(std::chrono::milliseconds(kHopMs));

        if (SDL_GetTicks() - gLastPoll.load() > kIdleTimeoutMs) {
            break; // ocarina não está em uso: fecha o microfone
        }
        {
            std::lock_guard<std::mutex> lk(gMutex);
            size_t start = (gWrite + gRing.size() - kWindow) % gRing.size();
            for (int i = 0; i < kWindow; i++) {
                window[i] = gRing[(start + i) % gRing.size()];
            }
        }
        const bool stale = SDL_GetTicks() - gLastCapture.load() > 250;
        // Remove DC / handling rumble before RMS and YIN; cheap and it
        // stops a constant offset reading as a loud periodic signal.
        float mean = 0.0f;
        for (float v : window) mean += v;
        mean /= static_cast<float>(kWindow);
        float rms = 0.0f;
        for (float& v : window) {
            v -= mean;
            rms += v * v;
        }
        rms = std::sqrt(rms / kWindow);
        if (stale) {
            rms = 0.0f;
        }
        // Adaptive room-noise floor. It only learns from quiet frames, so
        // a held hum cannot train the gate to reject itself. The user
        // sensitivity remains the floor; the gate can only raise it.
        const float userThr = gRmsThreshold.load();
        // Learn only from frames below the user's own threshold: learning up
        // to 1.8x let quiet humming/game music raise the gate over itself.
        if (!stale && rms < userThr && stable < 0) {
            ambientRms = ambientRms <= 0.0f ? rms : ambientRms * 0.97f + rms * 0.03f;
        }
        gNoiseFloor.store(ambientRms);
        const float gateMul = 1.0f + static_cast<float>(gNoiseGate.load()) / 100.0f * 3.0f;
        // Cap the adaptive gate at 1.6x the user threshold so room noise can
        // never bury a hum the sensitivity setting was chosen to hear.
        const float thr = std::min(std::max(userThr, ambientRms * gateMul), userThr * 1.6f);
        // Level stays visible below the gate (small scale) instead of a flat
        // 0% that looks like a dead microphone.
        gLevel.store(rms > thr    ? std::min(1.0f, std::max(0.18f, rms / (thr * 4.0f)))
                     : rms > 0.0005f ? std::min(0.17f, rms / thr * 0.17f)
                                     : 0.0f);
        gState.store(rms > thr ? 5 : 4);

        int now = -1;
        int raw = -1;
        float hz = 0.0f;
        float confidence = 0.0f;
        float cents = 0.0f;
        int reject = 1; // too quiet
        // Detect somewhat below the gate too, so the UI can show the raw
        // pitch/cents/confidence and say why it was not accepted.
        if (!stale && rms > userThr * 0.5f) {
            hz = DetectPitch(window, static_cast<float>(kSampleRate), &confidence);
            now = FreqToNote(hz, stable, &cents, &raw);
            // Confidence gate follows stability. Balanced 0.55: 0.62
            // rejected normal humming with vibrato/room echo, so the
            // debug level moved but no note ever entered.
            const int mode = gStability.load();
            const float confThr = mode == 0 ? 0.50f : mode == 2 ? 0.68f : 0.55f;
            if (rms <= thr) {
                reject = rms <= userThr ? 1 : 2; // too quiet / noise gate
                now = -1;
            } else if (hz <= 0.0f) {
                reject = 5; // no clear pitch
                now = -1;
            } else if (now < 0) {
                reject = 4; // off pitch (>85 cents, tolerant mode off)
            } else if (confidence < confThr) {
                // Breath/speech/speaker bleed: shown raw, never voted in.
                reject = 3; // low confidence
                now = -1;
            } else {
                reject = 0; // accepted candidate
            }
        }
        gCandidate.store(now);
        gRawCandidate.store(raw);
        gRejectReason.store(reject);
        gConfidence.store(confidence);
        gCentsOffset.store(raw >= 0 ? cents : 0.0f);
        gDebugHz.store(hz);
        gDebugMidi.store(hz > 0.0f ? 69.0f + 12.0f * std::log2(hz / 440.0f) - gTuningCents.load() / 100.0f +
                                         12.0f * static_cast<float>(gOctaveShift.load())
                                   : 0.0f);

        if (now < 0) {
            push(-1);
            if (++silenceCount >= kNeedSilence) {
                stable = -1;
                hist.fill(-1);
                attackSkip = kAttackSkip;
            }
        } else {
            silenceCount = 0;
            if (stable < 0 && attackSkip > 0) {
                attackSkip--; // ignora o ataque instável do começo da nota
            } else {
                push(now);
                int counts[5] = { 0, 0, 0, 0, 0 };
                for (int h : hist) {
                    if (h >= 0) {
                        counts[h]++;
                    }
                }
                int best = 0;
                for (int i = 1; i < 5; i++) {
                    if (counts[i] > counts[best]) {
                        best = i;
                    }
                }
                const int last = hist[(hpos + kHist - 1) % kHist];
                const int mode = gStability.load();
                const int acquire = mode == 0 ? 3 : mode == 2 ? 6 : 4;
                const int switchVotes = mode == 0 ? 4 : mode == 2 ? 7 : 5;
                if (stable < 0) {
                    if (counts[best] >= acquire && last == best) {
                        stable = best;
                    }
                } else if (best != stable && counts[best] >= switchVotes && counts[best] > counts[stable] &&
                           last == best) {
                    stable = best;
                }
            }
        }
        gNote.store(stable);
    }

    gNote.store(-1);
    gCandidate.store(-1);
    gRawCandidate.store(-1);
    gRejectReason.store(1);
    gConfidence.store(0.0f);
    gCentsOffset.store(0.0f);
    gLevel.store(0.0f);
    if (gState.load() >= 4) {
        gState.store(0);
    }
    if (gDev) {
        SDL_CloseAudioDevice(gDev);
        gDev = 0;
    }
    gRun = false;
}

#ifdef __ANDROID__
// Asks MainActivity whether RECORD_AUDIO is granted (and shows the system prompt if it is not).
// Checked at most once per second so a denied permission does not spam the activity.
bool AndroidMicPermissionReady() {
    static Uint32 sLastCheck = 0;
    static bool sGranted = false;
    static bool sRequested = false; // ask at most once per session
    const Uint32 now = SDL_GetTicks();
    if (sGranted) {
        return true;
    }
    if (sLastCheck != 0 && now - sLastCheck < 1000) {
        return false;
    }
    sLastCheck = now;
    JNIEnv* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    jobject activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (env == nullptr || activity == nullptr) {
        return true; // cannot ask, let SDL try
    }
    jclass cls = env->GetObjectClass(activity);
    jmethodID has = env->GetMethodID(cls, "hasMicPermission", "()Z");
    if (has != nullptr) {
        sGranted = env->CallBooleanMethod(activity, has) == JNI_TRUE;
        if (!sGranted) {
            jmethodID denied = env->GetMethodID(cls, "micPermissionDenied", "()Z");
            const bool wasDenied = denied != nullptr && env->CallBooleanMethod(activity, denied) == JNI_TRUE;
            gState.store(wasDenied ? 2 : 1);
            if (!sRequested && !wasDenied) {
                sRequested = true;
                jmethodID req = env->GetMethodID(cls, "requestMicPermission", "()V");
                if (req != nullptr) {
                    env->CallVoidMethod(activity, req);
                }
            }
        }
    } else {
        sGranted = true;
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
    }
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
    return sGranted;
}
#endif

void StartInternal() {
#ifdef __ANDROID__
    if (!AndroidMicPermissionReady()) {
        return;
    }
#endif
    if (gThread.joinable()) {
        gThread.join(); // thread anterior já terminou (timeout)
    }
    if (!SDL_WasInit(SDL_INIT_AUDIO)) {
        SDL_InitSubSystem(SDL_INIT_AUDIO);
    }
    SDL_AudioSpec want{}, have{};
    want.freq = kSampleRate;
    want.format = AUDIO_F32SYS;
    want.channels = 1;
    want.samples = 512;
    want.callback = CaptureCb;
    // Sem SDL_AUDIO_ALLOW_*_CHANGE: o SDL converte para o formato pedido.
    gDev = SDL_OpenAudioDevice(nullptr, 1 /*captura*/, &want, &have, 0);
    if (!gDev) {
        gState.store(3); // device failed: pill/settings say so, game keeps buttons
        return;
    }
    {
        // Never replay a stale note from playback/menu: start from silence.
        std::lock_guard<std::mutex> lk(gMutex);
        std::fill(gRing.begin(), gRing.end(), 0.0f);
        gWrite = 0;
    }
    gNote.store(-1);
    gLastCapture.store(SDL_GetTicks());
    gState.store(4);
    SDL_PauseAudioDevice(gDev, 0);
    gRun = true;
    gThread = std::thread(Worker);
    if (!gAtExitRegistered) {
        std::atexit(MicOcarina_Stop);
        gAtExitRegistered = true;
    }
}
} // namespace

extern "C" void MicOcarina_Poll(int octaveShift, int sensitivity, int tuningCents) {
    sensitivity = std::min(100, std::max(0, sensitivity));
    // 0 -> 0.1 (pouco sensível) ... 100 -> 0.001 (muito sensível)
    gRmsThreshold.store(0.1f * std::pow(0.01f, static_cast<float>(sensitivity) / 100.0f));
    gTuningCents.store(static_cast<float>(std::min(50, std::max(-50, tuningCents))));
    gOctaveShift.store(std::min(3, std::max(-3, octaveShift)));
    gLastPoll.store(SDL_GetTicks());
    if (!gRun) {
        // Throttle retries: a denied permission or a failed SDL open must
        // not spin StartInternal (and SDL_OpenAudioDevice) every frame.
        static Uint32 sLastStart = 0;
        const Uint32 now = SDL_GetTicks();
        if (now - sLastStart >= 1000) {
            sLastStart = now;
            StartInternal();
        }
    }
}

extern "C" void MicOcarina_SetTolerant(int enabled) {
    gTolerant.store(enabled != 0);
}
extern "C" void MicOcarina_SetOptions(int noiseGate, int stability) {
    gNoiseGate.store(std::min(100, std::max(0, noiseGate)));
    gStability.store(std::min(2, std::max(0, stability)));
}
extern "C" int MicOcarina_GetCandidateNote(void) { return gCandidate.load(); }
extern "C" int MicOcarina_GetRawCandidateNote(void) { return gRawCandidate.load(); }
extern "C" int MicOcarina_GetRejectReason(void) { return gRejectReason.load(); }
extern "C" float MicOcarina_GetConfidence(void) { return gConfidence.load(); }
extern "C" float MicOcarina_GetCentsOffset(void) { return gCentsOffset.load(); }
extern "C" float MicOcarina_GetNoiseFloor(void) { return gNoiseFloor.load(); }

extern "C" int MicOcarina_GetNote(void) {
    return gNote.load();
}

extern "C" float MicOcarina_GetDebugHz(void) {
    return gDebugHz.load();
}

extern "C" float MicOcarina_GetDebugMidi(void) {
    return gDebugMidi.load();
}

extern "C" float MicOcarina_GetLevel(void) {
    return gLevel.load();
}
extern "C" int MicOcarina_GetRegisterOffset(void) { return gRegisterOffset.load() / 12; }
extern "C" int MicOcarina_GetState(void) {
    return gState.load();
}

extern "C" void MicOcarina_Stop(void) {
    gLastPoll.store(0);
    gRun = false;
    if (gThread.joinable()) {
        gThread.join();
    }
    if (gDev) {
        SDL_CloseAudioDevice(gDev);
        gDev = 0;
    }
    gNote.store(-1);
    gCandidate.store(-1);
    gRawCandidate.store(-1);
    gRejectReason.store(1);
    gConfidence.store(0.0f);
    gCentsOffset.store(0.0f);
    gDebugHz.store(0.0f);
    gDebugMidi.store(0.0f);
    gLevel.store(0.0f);
    gState.store(0);
}
