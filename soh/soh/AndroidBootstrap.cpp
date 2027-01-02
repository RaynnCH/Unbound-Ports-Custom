#ifdef __ANDROID__
#include "AndroidSetupTiming.h"
#include <SDL2/SDL.h>
#include <jni.h>
#include <ship/Context.h>

#include "MobileRelease.h"

// The release catalog is untrusted. Only pass validated ASCII fields to the installer.
extern "C" JNIEXPORT jobjectArray JNICALL Java_com_dishii_soh_AppUpdate_selectRelease(
    JNIEnv* env, jclass, jbyteArray data) {
#ifdef ANDROID_APP_VERSION_NAME
    constexpr std::string_view installed = ANDROID_APP_VERSION_NAME;
    if (!data || installed.substr(0, 7) != "unbound") return nullptr;
    try {
        const auto size = env->GetArrayLength(data);
        if (size <= 0 || static_cast<size_t>(size) > MobileRelease::MaxMetadata) return nullptr;
        std::string json(size, 0);
        env->GetByteArrayRegion(data, 0, size, reinterpret_cast<jbyte*>(json.data()));
        if (env->ExceptionCheck()) return nullptr;
        auto update = MobileRelease::Find(json, installed.substr(7), MobileRelease::Platform::Android);
        if (!update) return nullptr;
        jclass strings = env->FindClass("java/lang/String");
        if (!strings) return nullptr;
        auto fields = env->NewObjectArray(4, strings, nullptr);
        if (!fields) return nullptr;
        int index = 0;
        for (const auto& value : { update->tag, update->download, update->sha256, std::to_string(update->bytes) }) {
            auto field = env->NewStringUTF(value.c_str());
            if (!field) return nullptr;
            env->SetObjectArrayElement(fields, index++, field);
            if (env->ExceptionCheck()) return nullptr;
        }
        return fields;
    } catch (const std::exception&) {
        // A bad feed should never prevent startup.
    }
#endif
    return nullptr;
}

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
