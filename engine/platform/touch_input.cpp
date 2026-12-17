#include "platform/touch_input.h"

#include <SDL.h>

#include <cstdlib>
#include <cstring>
#include <mutex>

#include "platform/pad.h"

namespace fsw::touch {
namespace {
std::mutex gLock;
std::vector<Event> gQueue;
#ifndef __ANDROID__
bool gRightHeld = false;  // (FSW_DEV_TOUCH: the mouse buttons as fingers)
bool gLeftHeld = false;
#endif

void queue(const Event& e) {
    std::lock_guard guard(gLock);
    if (gQueue.size() < 256) gQueue.push_back(e);
}
}  // namespace

bool enabled() {
#ifdef __ANDROID__
    return true;
#else
    static const bool dev = [] {
        const char* v = std::getenv("FSW_DEV_TOUCH");
        return v && *v && std::strcmp(v, "0") != 0;
    }();
    return dev;
#endif
}

bool handleEvent(const SDL_Event& e, int winW, int winH) {
    if (!enabled()) return false;
    switch (e.type) {
    case SDL_FINGERDOWN:
    case SDL_FINGERMOTION:
    case SDL_FINGERUP: {
        Event t;
        t.phase = e.type == SDL_FINGERDOWN ? Phase::Down : e.type == SDL_FINGERUP ? Phase::Up : Phase::Move;
        t.finger = int64_t(e.tfinger.fingerId);
        t.x = e.tfinger.x * float(winW);
        t.y = e.tfinger.y * float(winH);
        queue(t);
        pad::noteTouch();
        return true;
    }
    default: break;
    }
#ifndef __ANDROID__
    // FSW_DEV_TOUCH: the mouse is the finger (left button finger 0, right button finger 1)
    switch (e.type) {
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP: {
        const bool left = e.button.button == SDL_BUTTON_LEFT, right = e.button.button == SDL_BUTTON_RIGHT;
        if (!left && !right) return true;
        const bool down = e.type == SDL_MOUSEBUTTONDOWN;
        (left ? gLeftHeld : gRightHeld) = down;
        queue({down ? Phase::Down : Phase::Up, left ? 0 : 1, float(e.button.x), float(e.button.y)});
        pad::noteTouch();
        return true;
    }
    case SDL_MOUSEMOTION:
        if (gLeftHeld) queue({Phase::Move, 0, float(e.motion.x), float(e.motion.y)});
        if (gRightHeld) queue({Phase::Move, 1, float(e.motion.x), float(e.motion.y)});
        return true;
    case SDL_MOUSEWHEEL:
        return true;
    default: break;
    }
#endif
    return false;
}

void push(const Event& e) {
    queue(e);
    pad::noteTouch();
}

std::vector<Event> take() {
    std::lock_guard guard(gLock);
    std::vector<Event> out;
    out.swap(gQueue);
    return out;
}

}  // namespace fsw::touch
