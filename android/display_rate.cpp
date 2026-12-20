// GameActivity.requestRefresh / displayRefresh (Java) and the surface's frame rate (Android 11+, looked up at run
// time: the APK's native floor is API 28).
#include <SDL.h>
#include <SDL_syswm.h>
#include <android/native_window.h>
#include <dlfcn.h>
#include <jni.h>
#include <cmath>
#include "platform/display_rate.h"
#include "platform/window.h"

namespace fsw::platform {
namespace {
float callFloat(const char* name, const char* signature, float argument, bool hasArgument) {
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!env || !activity) return 0;
    float result = 0;
    if (jclass type = env->GetObjectClass(activity)) {
        if (jmethodID method = env->GetMethodID(type, name, signature))
            result = hasArgument ? env->CallFloatMethod(activity, method, jfloat(argument))
                                 : env->CallFloatMethod(activity, method);
        env->DeleteLocalRef(type);
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        result = 0;
    }
    env->DeleteLocalRef(activity);
    return result;
}
}  // namespace

void requestRefresh(int hz) {
    const float chosen = callFloat("requestRefresh", "(F)F", float(hz), true);
    // ANativeWindow_setFrameRate(window, rate, ANATIVEWINDOW_FRAME_RATE_COMPATIBILITY_DEFAULT = 0): 0 = no preference
    using SetFrameRate = int32_t (*)(ANativeWindow*, float, int8_t);
    static const auto setFrameRate = reinterpret_cast<SetFrameRate>(dlsym(RTLD_DEFAULT, "ANativeWindow_setFrameRate"));
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (setFrameRate && window::handle() && SDL_GetWindowWMInfo(window::handle(), &info) && info.info.android.window)
        setFrameRate(info.info.android.window, hz < 0 ? 0.0f : hz > 0 ? float(hz) : chosen, 0);
}

int currentRefresh() { return int(std::lround(callFloat("displayRefresh", "()F", 0, false))); }
}  // namespace fsw::platform
