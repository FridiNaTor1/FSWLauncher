// GameActivity.openLink (Java): an ACTION_VIEW intent for the link; false when no app takes it. SDL attaches the
// calling thread to the VM.
#include <SDL.h>
#include <jni.h>
#include "platform/open_url.h"

namespace fsw::platform {
bool openUrl(const char* url) {
    if (!url || !*url) return false;
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!env || !activity) return false;
    bool opened = false;
    if (jclass type = env->GetObjectClass(activity)) {
        if (jmethodID method = env->GetMethodID(type, "openLink", "(Ljava/lang/String;)Z")) {
            if (jstring link = env->NewStringUTF(url)) {
                opened = env->CallBooleanMethod(activity, method, link) == JNI_TRUE;
                env->DeleteLocalRef(link);
            }
        }
        env->DeleteLocalRef(type);
    }
    // A missing method (NoSuchMethodError) or an exception from the activity: not opened.
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        opened = false;
    }
    env->DeleteLocalRef(activity);
    return opened;
}
}
