// The part of GLFW 3.4's interface that the launcher window (launcher/ui) and Dear ImGui's GLFW backend use, over SDL:
// GLFW has no Android port. One full screen window, sizes and positions in its pixels. Fingers come as the left mouse
// button, the Back button as Escape, controllers through SDL's mappings.
#include "glfw_sdl.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>

#include <GLFW/glfw3.h>
#include <SDL.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "platform/screen_keyboard.h"

struct GLFWwindow {
    SDL_Window* native = nullptr;
    SDL_GLContext context = nullptr;
    bool close = false;
    double x = -FLT_MAX, y = -FLT_MAX;
    std::array<uint8_t, GLFW_KEY_LAST + 1> keys{};
    GLFWwindowfocusfun focus = nullptr;
    GLFWcursorposfun cursor = nullptr;
    GLFWcursorenterfun enter = nullptr;
    GLFWmousebuttonfun button = nullptr;
    GLFWscrollfun scroll = nullptr;
    GLFWkeyfun key = nullptr;
    GLFWcharfun character = nullptr;
};
struct GLFWmonitor {};
struct GLFWcursor { SDL_Cursor* native = nullptr; };

namespace {
using Clock = std::chrono::steady_clock;
GLFWwindow gWindow;
GLFWmonitor gMonitor;
GLFWerrorfun gError = nullptr;
std::string gErrorText, gClipboard;
int gErrorCode = 0;
bool gContextLost = false, gTouch = true, gForeground = true;
int gTaps = 0;  // presses since the start (updateKeyboard)
Clock::time_point gStart = Clock::now(), gLastEvent = gStart;

struct Pad {
    SDL_GameController* controller = nullptr;
    char guid[33] = {};
};
std::array<Pad, GLFW_JOYSTICK_LAST + 1> gPads;

bool fail(int code, const char* text) {
    gErrorCode = code;
    gErrorText = text;
    if (gError) gError(code, text);
    return false;
}

void refreshPads() {
    for (Pad& pad : gPads)
        if (pad.controller && !SDL_GameControllerGetAttached(pad.controller)) {
            SDL_GameControllerClose(pad.controller);
            pad = {};
        }
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (!SDL_IsGameController(i) || SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i))) continue;
        for (Pad& pad : gPads) {
            if (pad.controller) continue;
            pad.controller = SDL_GameControllerOpen(i);
            if (pad.controller)
                SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(SDL_GameControllerGetJoystick(pad.controller)), pad.guid, sizeof pad.guid);
            break;
        }
    }
}

int glfwKey(SDL_Keycode key) {
    if (key >= SDLK_a && key <= SDLK_z) return GLFW_KEY_A + key - SDLK_a;
    if (key >= SDLK_F1 && key <= SDLK_F12) return GLFW_KEY_F1 + key - SDLK_F1;
    switch (key) {
    case SDLK_ESCAPE:
    case SDLK_AC_BACK: return GLFW_KEY_ESCAPE;
    case SDLK_RETURN: return GLFW_KEY_ENTER;
    case SDLK_TAB: return GLFW_KEY_TAB;
    case SDLK_BACKSPACE: return GLFW_KEY_BACKSPACE;
    case SDLK_DELETE: return GLFW_KEY_DELETE;
    case SDLK_INSERT: return GLFW_KEY_INSERT;
    case SDLK_HOME: return GLFW_KEY_HOME;
    case SDLK_END: return GLFW_KEY_END;
    case SDLK_PAGEUP: return GLFW_KEY_PAGE_UP;
    case SDLK_PAGEDOWN: return GLFW_KEY_PAGE_DOWN;
    case SDLK_LEFT: return GLFW_KEY_LEFT;
    case SDLK_RIGHT: return GLFW_KEY_RIGHT;
    case SDLK_UP: return GLFW_KEY_UP;
    case SDLK_DOWN: return GLFW_KEY_DOWN;
    case SDLK_LSHIFT: return GLFW_KEY_LEFT_SHIFT;
    case SDLK_RSHIFT: return GLFW_KEY_RIGHT_SHIFT;
    case SDLK_LCTRL: return GLFW_KEY_LEFT_CONTROL;
    case SDLK_RCTRL: return GLFW_KEY_RIGHT_CONTROL;
    case SDLK_LALT: return GLFW_KEY_LEFT_ALT;
    case SDLK_RALT: return GLFW_KEY_RIGHT_ALT;
    case SDLK_KP_ENTER: return GLFW_KEY_KP_ENTER;
    default: return key >= SDLK_SPACE && key < SDLK_DELETE ? int(key) : GLFW_KEY_UNKNOWN;
    }
}

int modifiers() {
    const int m = SDL_GetModState();
    return (m & KMOD_SHIFT ? GLFW_MOD_SHIFT : 0) | (m & KMOD_CTRL ? GLFW_MOD_CONTROL : 0) | (m & KMOD_ALT ? GLFW_MOD_ALT : 0);
}

void moveCursor(double x, double y) {
    gWindow.x = x, gWindow.y = y;
    if (gWindow.cursor) gWindow.cursor(&gWindow, x, y);
}

void source(Uint32 which) {
    gTouch = which == SDL_TOUCH_MOUSEID;
    if (ImGui::GetCurrentContext())
        ImGui::GetIO().AddMouseSourceEvent(gTouch ? ImGuiMouseSource_TouchScreen : ImGuiMouseSource_Mouse);
}

void handle(const SDL_Event& e) {
    GLFWwindow& w = gWindow;
    gLastEvent = Clock::now();
    switch (e.type) {
    case SDL_QUIT: w.close = true; break;
    case SDL_RENDER_DEVICE_RESET: gContextLost = true; break;
    case SDL_CONTROLLERDEVICEADDED:
    case SDL_CONTROLLERDEVICEREMOVED: refreshPads(); break;
    case SDL_APP_WILLENTERBACKGROUND:
    case SDL_APP_DIDENTERFOREGROUND:
        gForeground = e.type == SDL_APP_DIDENTERFOREGROUND;
        w.keys = {};
        if (w.focus) w.focus(&w, gForeground);
        break;
    case SDL_KEYDOWN:
    case SDL_KEYUP: {
        const int key = glfwKey(e.key.keysym.sym);
        if (key == GLFW_KEY_UNKNOWN) break;
        w.keys[size_t(key)] = e.type == SDL_KEYDOWN;
        if (w.key) w.key(&w, key, e.key.keysym.scancode, e.type == SDL_KEYUP ? GLFW_RELEASE : e.key.repeat ? GLFW_REPEAT : GLFW_PRESS, modifiers());
        break;
    }
    case SDL_TEXTINPUT:
        for (const char* p = e.text.text; *p;) {
            unsigned code = 0;
            p += ImTextCharFromUtf8(&code, p, nullptr);
            if (w.character) w.character(&w, code);
        }
        break;
    case SDL_MOUSEMOTION:
        if (!e.motion.xrel && !e.motion.yrel) break;  // (the window got the focus: nobody moved a mouse)
        source(e.motion.which);
        moveCursor(e.motion.x, e.motion.y);
        break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP: {
        const bool down = e.type == SDL_MOUSEBUTTONDOWN;
        source(e.button.which);
        if (down) moveCursor(e.button.x, e.button.y), ++gTaps;
        const int button = e.button.button == SDL_BUTTON_RIGHT ? GLFW_MOUSE_BUTTON_RIGHT
                         : e.button.button == SDL_BUTTON_MIDDLE ? GLFW_MOUSE_BUTTON_MIDDLE : GLFW_MOUSE_BUTTON_LEFT;
        if (w.button) w.button(&w, button, down ? GLFW_PRESS : GLFW_RELEASE, modifiers());
        if (!down && gTouch) moveCursor(-FLT_MAX, -FLT_MAX);  // a lifted finger points at nothing
        break;
    }
    case SDL_MOUSEWHEEL:
        source(e.wheel.which);
        if (w.scroll) w.scroll(&w, e.wheel.preciseX, e.wheel.preciseY);
        break;
    default: break;
    }
}

// The system's keyboard over the active ImGui text field.
void updateKeyboard() {
    static ImGuiID field = 0;
    static int taps = 0;
    ImGuiContext* g = ImGui::GetCurrentContext();
    if (!g || !fsw::keyboard::supported()) return;
    const ImGuiPlatformImeData& ime = g->PlatformImeData;
    if (!ime.WantVisible || !g->ActiveId) {
        if (field) fsw::keyboard::hide();
        field = 0;
        return;
    }
    if (field == g->ActiveId && (fsw::keyboard::shown() || taps == gTaps)) return;  // (put away: until the next tap)
    field = g->ActiveId;
    taps = gTaps;
    fsw::keyboard::Field f;
    if (g->InputTextState.Flags & ImGuiInputTextFlags_Password) f.kind = fsw::keyboard::Kind::Password;
    f.x = int(ime.InputPos.x), f.y = int(ime.InputPos.y);
    f.w = 1, f.h = int(ime.InputLineHeight);
    fsw::keyboard::show(f);
}
}  // namespace

namespace fsw::shim {
bool takeContextLost() { return std::exchange(gContextLost, false); }
bool touchLast() { return gTouch; }
}  // namespace fsw::shim

extern "C" {
void glfwInitHint(int, int) {}
int glfwInit() {
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");  // (as in engine/platform/pad.cpp)
    if (SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) return fail(GLFW_PLATFORM_ERROR, SDL_GetError());
    refreshPads();
    return GLFW_TRUE;
}
void glfwTerminate() {
    for (Pad& pad : gPads)
        if (pad.controller) SDL_GameControllerClose(pad.controller);
    gPads = {};
    SDL_Quit();
}
int glfwGetPlatform() { return GLFW_PLATFORM_NULL; }
int glfwPlatformSupported(int) { return GLFW_FALSE; }
int glfwGetError(const char** text) {
    if (text) *text = gErrorCode ? gErrorText.c_str() : nullptr;
    return std::exchange(gErrorCode, GLFW_NO_ERROR);
}
GLFWerrorfun glfwSetErrorCallback(GLFWerrorfun f) { return std::exchange(gError, f); }
double glfwGetTime() { return std::chrono::duration<double>(Clock::now() - gStart).count(); }

void glfwWindowHint(int, int) {}
void glfwWindowHintString(int, const char*) {}
GLFWwindow* glfwCreateWindow(int, int, const char* title, GLFWmonitor*, GLFWwindow*) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    // The turn to landscape at the start replaces the activity's surface: until the new one is there SDL has none.
    for (int attempt = 0; !gWindow.native && attempt < 100; ++attempt) {
        if (attempt) SDL_PumpEvents(), SDL_Delay(30);
        gWindow.native = SDL_CreateWindow(title, 0, 0, 1280, 720, SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_RESIZABLE);
    }
    if (gWindow.native) gWindow.context = SDL_GL_CreateContext(gWindow.native);
    if (gWindow.context) return &gWindow;
    fail(GLFW_VERSION_UNAVAILABLE, SDL_GetError());
    return nullptr;
}
void glfwDestroyWindow(GLFWwindow* w) {
    if (w->context) SDL_GL_DeleteContext(w->context);
    if (w->native) SDL_DestroyWindow(w->native);
    *w = {};
}
void glfwMakeContextCurrent(GLFWwindow* w) { SDL_GL_MakeCurrent(gWindow.native, w ? w->context : nullptr); }
GLFWglproc glfwGetProcAddress(const char* name) { return reinterpret_cast<GLFWglproc>(SDL_GL_GetProcAddress(name)); }
void glfwSwapInterval(int interval) { SDL_GL_SetSwapInterval(interval); }
void glfwSwapBuffers(GLFWwindow* w) {
    updateKeyboard();
    SDL_GL_SwapWindow(w->native);
}

// (while the activity is in the background SDL stops here until it is back)
void glfwPollEvents() {
    SDL_Event e;
    while (SDL_PollEvent(&e)) handle(e);
}
void glfwWaitEventsTimeout(double seconds) {
    // Taps and flicks end without further events: the pages draw what follows from them (a popup, a fading scroll)
    // before the window rests.
    const ImGuiContext* g = ImGui::GetCurrentContext();
    const bool moving = Clock::now() - gLastEvent < std::chrono::milliseconds(400) || (g && !g->InputEventsQueue.empty());
    SDL_Event e;
    if (!moving && SDL_WaitEventTimeout(&e, int(seconds * 1000))) handle(e);
    glfwPollEvents();
}
int glfwWindowShouldClose(GLFWwindow* w) { return w->close; }
void glfwSetWindowShouldClose(GLFWwindow* w, int value) { w->close = value != 0; }

void glfwGetWindowSize(GLFWwindow* w, int* width, int* height) { SDL_GetWindowSize(w->native, width, height); }
void glfwGetFramebufferSize(GLFWwindow* w, int* width, int* height) { SDL_GL_GetDrawableSize(w->native, width, height); }
void glfwSetWindowSizeLimits(GLFWwindow*, int, int, int, int) {}
void glfwSetWindowIcon(GLFWwindow*, int, const GLFWimage*) {}
int glfwGetWindowAttrib(GLFWwindow*, int attribute) {
    return attribute == GLFW_FOCUSED ? gForeground : attribute == GLFW_VISIBLE ? GLFW_TRUE : GLFW_FALSE;
}
// The game's activity covers the window, and leaving the game shows it again.
void glfwShowWindow(GLFWwindow*) {}
void glfwHideWindow(GLFWwindow*) {}
void glfwRestoreWindow(GLFWwindow*) {}
void glfwFocusWindow(GLFWwindow*) {}
GLFWmonitor* glfwGetWindowMonitor(GLFWwindow*) { return nullptr; }
void glfwSetWindowMonitor(GLFWwindow*, GLFWmonitor*, int, int, int, int, int) {}
GLFWmonitor* glfwGetPrimaryMonitor() { return &gMonitor; }
void glfwGetMonitorPos(GLFWmonitor*, int* x, int* y) { *x = *y = 0; }
const GLFWvidmode* glfwGetVideoMode(GLFWmonitor*) {
    static GLFWvidmode mode;
    SDL_DisplayMode m{};
    SDL_GetCurrentDisplayMode(0, &m);
    return &(mode = {m.w, m.h, 8, 8, 8, m.refresh_rate});
}
const GLFWvidmode* glfwGetVideoModes(GLFWmonitor* monitor, int* count) {
    *count = 1;
    return glfwGetVideoMode(monitor);
}
GLFWmonitorfun glfwSetMonitorCallback(GLFWmonitorfun) { return nullptr; }

int glfwGetKey(GLFWwindow* w, int key) { return key >= 0 && key <= GLFW_KEY_LAST ? w->keys[size_t(key)] : GLFW_RELEASE; }
const char* glfwGetKeyName(int key, int) {
    static char name[2];
    if (key <= GLFW_KEY_SPACE || key > GLFW_KEY_GRAVE_ACCENT) return nullptr;
    name[0] = char(key);
    return name;
}
int glfwGetInputMode(GLFWwindow*, int mode) { return mode == GLFW_CURSOR ? GLFW_CURSOR_NORMAL : GLFW_FALSE; }
void glfwSetInputMode(GLFWwindow*, int, int) {}
void glfwGetCursorPos(GLFWwindow* w, double* x, double* y) { *x = w->x, *y = w->y; }
void glfwSetCursorPos(GLFWwindow*, double, double) {}
GLFWcursor* glfwCreateStandardCursor(int shape) {
    return new GLFWcursor{SDL_CreateSystemCursor(shape == GLFW_IBEAM_CURSOR ? SDL_SYSTEM_CURSOR_IBEAM
                                                 : shape == GLFW_HAND_CURSOR ? SDL_SYSTEM_CURSOR_HAND : SDL_SYSTEM_CURSOR_ARROW)};
}
void glfwDestroyCursor(GLFWcursor* cursor) {
    if (!cursor) return;
    SDL_FreeCursor(cursor->native);
    delete cursor;
}
void glfwSetCursor(GLFWwindow*, GLFWcursor* cursor) { SDL_SetCursor(cursor ? cursor->native : SDL_GetDefaultCursor()); }
void glfwSetClipboardString(GLFWwindow*, const char* text) { SDL_SetClipboardText(text); }
const char* glfwGetClipboardString(GLFWwindow*) {
    char* text = SDL_GetClipboardText();
    gClipboard = text ? text : "";
    SDL_free(text);
    return gClipboard.c_str();
}
GLFWwindowfocusfun glfwSetWindowFocusCallback(GLFWwindow* w, GLFWwindowfocusfun f) { return std::exchange(w->focus, f); }
GLFWcursorposfun glfwSetCursorPosCallback(GLFWwindow* w, GLFWcursorposfun f) { return std::exchange(w->cursor, f); }
GLFWcursorenterfun glfwSetCursorEnterCallback(GLFWwindow* w, GLFWcursorenterfun f) { return std::exchange(w->enter, f); }
GLFWmousebuttonfun glfwSetMouseButtonCallback(GLFWwindow* w, GLFWmousebuttonfun f) { return std::exchange(w->button, f); }
GLFWscrollfun glfwSetScrollCallback(GLFWwindow* w, GLFWscrollfun f) { return std::exchange(w->scroll, f); }
GLFWkeyfun glfwSetKeyCallback(GLFWwindow* w, GLFWkeyfun f) { return std::exchange(w->key, f); }
GLFWcharfun glfwSetCharCallback(GLFWwindow* w, GLFWcharfun f) { return std::exchange(w->character, f); }

int glfwUpdateGamepadMappings(const char* text) {
    return SDL_GameControllerAddMappingsFromRW(SDL_RWFromConstMem(text, int(std::strlen(text))), 1) >= 0;
}
const char* glfwGetGamepadName(int jid) { return gPads[size_t(jid)].controller ? SDL_GameControllerName(gPads[size_t(jid)].controller) : nullptr; }
const char* glfwGetJoystickName(int jid) { return glfwGetGamepadName(jid); }
const char* glfwGetJoystickGUID(int jid) { return gPads[size_t(jid)].controller ? gPads[size_t(jid)].guid : nullptr; }
int glfwGetGamepadState(int jid, GLFWgamepadstate* state) {
    SDL_GameController* c = gPads[size_t(jid)].controller;
    if (!c) return GLFW_FALSE;
    static constexpr SDL_GameControllerButton buttons[] = {
        SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y,
        SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SDL_CONTROLLER_BUTTON_BACK,
        SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_GUIDE, SDL_CONTROLLER_BUTTON_LEFTSTICK,
        SDL_CONTROLLER_BUTTON_RIGHTSTICK, SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
        SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_LEFT};
    static_assert(std::size(buttons) == GLFW_GAMEPAD_BUTTON_LAST + 1);
    for (size_t i = 0; i < std::size(buttons); ++i) state->buttons[i] = SDL_GameControllerGetButton(c, buttons[i]);
    for (int i = 0; i <= GLFW_GAMEPAD_AXIS_LAST; ++i) {
        const float v = float(SDL_GameControllerGetAxis(c, SDL_GameControllerAxis(i))) / 32767.0f;
        state->axes[i] = std::clamp(i < GLFW_GAMEPAD_AXIS_LEFT_TRIGGER ? v : v * 2 - 1, -1.0f, 1.0f);
    }
    return GLFW_TRUE;
}
// (ImGui's own pad input is off: input.h feeds the pad used last)
const float* glfwGetJoystickAxes(int, int* count) { return *count = 0, nullptr; }
const unsigned char* glfwGetJoystickButtons(int, int* count) { return *count = 0, nullptr; }
}
