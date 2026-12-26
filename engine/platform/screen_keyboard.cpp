#include "platform/screen_keyboard.h"

#include <SDL.h>

#ifdef __ANDROID__
#include <jni.h>
#endif

namespace fsw::keyboard {
namespace {
bool sShown = false;

// WindowActivity.textField (Java): what the field holds, for the keyboard's layout, suggestions and Done key.
void tellKind([[maybe_unused]] Kind kind) {
#ifdef __ANDROID__
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!env || !activity) return;
    if (jclass type = env->GetObjectClass(activity)) {
        if (jmethodID method = env->GetMethodID(type, "textField", "(I)V")) env->CallVoidMethod(activity, method, jint(kind));
        env->DeleteLocalRef(type);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(activity);
#endif
}
}  // namespace

bool supported() { return SDL_HasScreenKeyboardSupport(); }

void show(const Field& field) {
    tellKind(field.kind);
    const SDL_Rect rect{field.x, field.y, field.w, field.h};
    SDL_SetTextInputRect(&rect);
    SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "1");
    SDL_StartTextInput();
    sShown = true;
}

// (Android: Back or the keyboard's own key ends SDL's text input)
bool shown() { return sShown = sShown && SDL_IsTextInputActive(); }

void hide() {
    if (sShown) SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "1");  // (SDL closes it only with the hint)
    SDL_StopTextInput();
    sShown = false;
}

void textOnly() {
    if (shown()) hide();
    SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
    SDL_StartTextInput();
}

}  // namespace fsw::keyboard
