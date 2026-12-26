// GameActivity.powerState (Java) for platform/power_state.h
#include <SDL.h>
#include <jni.h>

#include "platform/power_state.h"

namespace fsw::platform {
std::string powerState() {
    std::string out;
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (env && activity)
        if (jclass type = env->GetObjectClass(activity)) {
            if (jmethodID method = env->GetMethodID(type, "powerState", "()Ljava/lang/String;"))
                if (auto text = static_cast<jstring>(env->CallObjectMethod(activity, method))) {
                    if (const char* letters = env->GetStringUTFChars(text, nullptr)) {
                        out = letters;
                        env->ReleaseStringUTFChars(text, letters);
                    }
                    env->DeleteLocalRef(text);
                }
            env->DeleteLocalRef(type);
        }
    if (env && env->ExceptionCheck()) env->ExceptionClear();
    if (env && activity) env->DeleteLocalRef(activity);
    return out.empty() ? ",," : out;
}
}  // namespace fsw::platform
