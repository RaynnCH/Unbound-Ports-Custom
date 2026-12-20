#ifdef __ANDROID__
#include "AndroidSetupTiming.h"
#include <SDL2/SDL.h>
#include <jni.h>
#include <ship/Context.h>

void AndroidSetExtractionActive(bool active) {
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    if (!env) return;
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!activity) return;
    auto cls = env->GetObjectClass(activity);
    auto method = env->GetMethodID(cls, "setExtractionActive", "(Z)V");
    if (method) env->CallVoidMethod(activity, method, active ? JNI_TRUE : JNI_FALSE);
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
    }
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
}

void AndroidRecordSetupDuration(const char* stage, std::chrono::steady_clock::time_point start) {
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    if (!env) return;
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!activity) return;
    auto cls = env->GetObjectClass(activity);
    auto method = env->GetMethodID(cls, "recordSetupDuration", "(Ljava/lang/String;J)V");
    auto name = env->NewStringUTF(stage);
    if (method && name) env->CallVoidMethod(activity, method, name, static_cast<jlong>(ms.count()));
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        env->ExceptionClear();
    }
    env->DeleteLocalRef(name);
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
}

// Java owns storage selection and permission prompts. Do not start the game
// against a fallback directory if setup has failed.
extern "C" int Android_WaitForSetup(void) {
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!env || !activity) {
        return 0;
    }
    jclass cls = env->GetObjectClass(activity);
    jmethodID wait = env->GetStaticMethodID(cls, "waitForSetupFromNative", "()Z");
    jmethodID getPath = env->GetStaticMethodID(cls, "getDataRootPathFromNative", "()Ljava/lang/String;");
    bool ready = false;
    if (wait && getPath && !env->ExceptionCheck()) {
        const bool setupReady = env->CallStaticBooleanMethod(cls, wait);
        if (!env->ExceptionCheck() && setupReady) {
            auto path = static_cast<jstring>(env->CallStaticObjectMethod(cls, getPath));
            if (path && !env->ExceptionCheck()) {
                const char* utf = env->GetStringUTFChars(path, nullptr);
                if (utf) {
                    ready = utf[0] != '\0';
                    if (ready) {
                        Ship::Context::SetAndroidDataRootPath(utf);
                    }
                    env->ReleaseStringUTFChars(path, utf);
                }
                env->DeleteLocalRef(path);
            }
        }
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        ready = false;
    }
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
    return ready;
}
#endif
