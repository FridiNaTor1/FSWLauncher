#include "platform/permission.h"

#ifdef __ANDROID__
#include <SDL.h>
#include <jni.h>
#include <thread>

namespace fsw::platform {
bool allowed(const char* permission) {
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!env || !activity) return false;
    jint answer = -1;  // PackageManager.PERMISSION_DENIED
    if (jclass type = env->GetObjectClass(activity)) {
        if (jmethodID method = env->GetMethodID(type, "checkSelfPermission", "(Ljava/lang/String;)I")) {
            const jstring name = env->NewStringUTF(permission);
            answer = env->CallIntMethod(activity, method, name);
            env->DeleteLocalRef(name);
        }
        env->DeleteLocalRef(type);
    }
    if (env->ExceptionCheck()) env->ExceptionClear(), answer = -1;
    env->DeleteLocalRef(activity);
    return answer == 0;
}
void ask(const char* permission, std::function<void(bool)> answer) {
    std::thread([permission, answer = std::move(answer)] { answer(SDL_AndroidRequestPermission(permission)); }).detach();
}
}  // namespace fsw::platform
#else
namespace fsw::platform {
bool allowed(const char*) { return true; }
void ask(const char*, std::function<void(bool)> answer) { answer(true); }
}  // namespace fsw::platform
#endif
