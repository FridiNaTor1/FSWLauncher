// GameActivity.lanMulticast (Java) from the menus' network thread: SDL attaches the thread to the VM.
#include <SDL.h>
#include <jni.h>
#include "platform/wifi_multicast.h"

namespace fsw::platform {
void holdWifiMulticast(bool on) {
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!env || !activity) return;
    if (jclass type = env->GetObjectClass(activity)) {
        if (jmethodID method = env->GetMethodID(type, "lanMulticast", "(Z)V"))
            env->CallVoidMethod(activity, method, jboolean(on ? JNI_TRUE : JNI_FALSE));
        env->DeleteLocalRef(type);
    }
    // A missing method (NoSuchMethodError) or a Wi-Fi service error: LAN play goes on without the lock.
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(activity);
}
}
