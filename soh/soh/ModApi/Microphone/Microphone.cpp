#include "Microphone.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

#include <libultraship/libultraship.h>
#include <spdlog/spdlog.h>
#include <SDL2/SDL.h>
#ifdef __ANDROID__
#include <jni.h>
#endif

#include "soh/ModApi/ModPermissions/ModPermissions.h"
#include "soh/cvar_prefixes.h"

namespace {

// No custom recording indicator: the platform (Android) shows its own
// microphone indicator while capture is open. This invisible window exists
// only as a per-frame tick for the idle watchdog below; it draws nothing.
class MicrophoneWatchdogWindow final : public Ship::GuiWindow {
  public:
    using GuiWindow::GuiWindow;

    void Draw() override {
        DrawElement();
    }
    void InitElement() override {
    }
    void DrawElement() override;
    void UpdateElement() override {
    }
};

std::atomic<SDL_AudioDeviceID> sDevice{ 0 };
const ModIdentity* sOwner = nullptr;
std::string sOwnerName;
std::shared_ptr<MicrophoneWatchdogWindow> sWatchdog;

// Capture is poll-based: the owner must keep calling ReadMicrophone (or
// OpenMicrophone again) while it wants audio. If it stops -- ocarina put
// away, calibration page left, game paused in a menu, mod state desynced --
// the host closes the device itself instead of leaving the microphone (and
// the platform's recording indicator) on indefinitely. The owner can simply
// open again when it next needs capture.
constexpr int64_t kIdleCloseMs = 2000;
std::atomic<int64_t> sLastActivityMs{ 0 };

int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

void TouchActivity() {
    sLastActivityMs.store(NowMs(), std::memory_order_release);
}

// Closes the open device, if any. Callers that must respect ownership check
// sOwner first; the idle watchdog deliberately does not.
void CloseDevice(const char* reason) {
    const SDL_AudioDeviceID device = sDevice.exchange(0, std::memory_order_acq_rel);
    if (device == 0) {
        return;
    }
    SDL_CloseAudioDevice(device);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    SPDLOG_INFO("[Microphone] '{}' stopped recording ({})", sOwnerName, reason);
    sOwner = nullptr;
    sOwnerName.clear();
}

void MicrophoneWatchdogWindow::DrawElement() {
    // Draws nothing on purpose (see above); only enforces the idle close.
    if (sDevice.load(std::memory_order_acquire) == 0) {
        return;
    }
    if (NowMs() - sLastActivityMs.load(std::memory_order_acquire) > kIdleCloseMs) {
        CloseDevice("no microphone reads; capture no longer active");
    }
}


#ifdef __ANDROID__
// SDL capture needs the RECORD_AUDIO runtime permission, which only the
// activity can ask for. Returns OPEN when granted, PENDING while the system
// prompt is (or will be) up, DENIED after a refusal this session.
SOHMicrophoneStatus AndroidMicPermissionGate() {
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (env == nullptr || activity == nullptr) {
        return SOH_MICROPHONE_OPEN; // cannot ask; let SDL try
    }
    SOHMicrophoneStatus result = SOH_MICROPHONE_OPEN;
    jclass cls = env->GetObjectClass(activity);
    jmethodID has = cls != nullptr ? env->GetMethodID(cls, "hasMicPermission", "()Z") : nullptr;
    if (has != nullptr && env->CallBooleanMethod(activity, has) != JNI_TRUE) {
        jmethodID denied = env->GetMethodID(cls, "micPermissionDenied", "()Z");
        if (denied != nullptr && env->CallBooleanMethod(activity, denied) == JNI_TRUE) {
            result = SOH_MICROPHONE_DENIED;
        } else {
            jmethodID request = env->GetMethodID(cls, "requestMicPermission", "()V");
            if (request != nullptr) {
                env->CallVoidMethod(activity, request);
            }
            result = SOH_MICROPHONE_PENDING;
        }
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
    }
    if (cls != nullptr) {
        env->DeleteLocalRef(cls);
    }
    env->DeleteLocalRef(activity);
    return result;
}
#endif

SOHMicrophoneStatus OpenFor(const ModIdentity* mod, uint32_t sampleRate) {
    if (mod == nullptr) {
        SPDLOG_ERROR("[Microphone] Only a mod can open the microphone");
        return SOH_MICROPHONE_UNAVAILABLE;
    }
    if (sDevice.load() != 0) {
        if (sOwner != mod) {
            return SOH_MICROPHONE_UNAVAILABLE;
        }
        TouchActivity(); // re-opening counts as still wanting capture
        return SOH_MICROPHONE_OPEN;
    }
    if (!ModPermissions_HasDeclared(*mod, ModPermission::Microphone)) {
        return SOH_MICROPHONE_DENIED;
    }
    const PermissionAnswer answer = ModPermissions_AskOnce(
        *mod, ModPermission::Microphone,
        "wants to use your microphone.\n\nWhile it listens, your system shows its microphone indicator.");
    if (answer != PermissionAnswer::Granted) {
        return answer == PermissionAnswer::Pending ? SOH_MICROPHONE_PENDING : SOH_MICROPHONE_DENIED;
    }

#ifdef __ANDROID__
    if (const SOHMicrophoneStatus gate = AndroidMicPermissionGate(); gate != SOH_MICROPHONE_OPEN) {
        return gate;
    }
#endif
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        SPDLOG_ERROR("[Microphone] SDL audio is unavailable: {}", SDL_GetError());
        return SOH_MICROPHONE_UNAVAILABLE;
    }
    SDL_AudioSpec wanted = {};
    wanted.freq = static_cast<int>(sampleRate);
    wanted.format = AUDIO_F32SYS;
    wanted.channels = 1;
    wanted.samples = 512;
    SDL_AudioSpec obtained = {};
    const SDL_AudioDeviceID device = SDL_OpenAudioDevice(nullptr, 1, &wanted, &obtained, 0);
    if (device == 0) {
        SPDLOG_ERROR("[Microphone] Could not open the default capture device: {}", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return SOH_MICROPHONE_UNAVAILABLE;
    }
    sOwner = mod;
    sOwnerName = mod->name;
    TouchActivity();
    sDevice.store(device, std::memory_order_release);
    SDL_PauseAudioDevice(device, 0);
    SPDLOG_INFO("[Microphone] '{}' started recording", mod->name);
    return SOH_MICROPHONE_OPEN;
}

void CloseFor(const ModIdentity* mod) {
    if (sDevice.load() == 0 || mod != sOwner) {
        return;
    }
    CloseDevice("closed by owner");
}

} // namespace

void Microphone_Init() {
    auto gui = Ship::Context::GetRawInstance()->GetWindow()->GetGui();
    sWatchdog = std::make_shared<MicrophoneWatchdogWindow>(CVAR_WINDOW("MicrophoneWatchdog"), "Microphone");
    gui->AddGuiWindow(sWatchdog);
    // Invisible, but shown so its per-frame tick always runs the idle
    // watchdog, whatever the visibility CVar says.
    sWatchdog->Show();
}

extern "C" SOHMicrophoneStatus Microphone_Open(uint32_t sampleRate) {
    return OpenFor(ModPermissions_FindCaller(MOD_CALLER_ADDRESS()), sampleRate);
}

extern "C" uint32_t Microphone_Read(float* samples, uint32_t capacity) {
    const SDL_AudioDeviceID device = sDevice.load(std::memory_order_acquire);
    if (device == 0 || samples == nullptr || ModPermissions_FindCaller(MOD_CALLER_ADDRESS()) != sOwner) {
        return 0;
    }
    TouchActivity(); // polling counts as active capture, even with no samples yet
    return SDL_DequeueAudio(device, samples, capacity * sizeof(float)) / sizeof(float);
}

extern "C" void Microphone_Close(void) {
    CloseFor(ModPermissions_FindCaller(MOD_CALLER_ADDRESS()));
}
