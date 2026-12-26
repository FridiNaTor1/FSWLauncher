#pragma once
// The PS Vita has no SDL. Shared code has its key and mouse button numbers in tables (settings files and recorded input
// hold them too) and its types in the signatures of window.h and pad.h: here are just those. No key ever goes down, no
// event comes, and there is no window.
#include <cstdint>

enum SDL_bool { SDL_FALSE, SDL_TRUE };
enum { SDL_DISABLE, SDL_ENABLE };
struct SDL_Window;
using SDL_JoystickID = int32_t;
using SDL_Keycode = int32_t;
enum { SDLK_UNKNOWN };

enum SDL_Scancode {
    SDL_SCANCODE_UNKNOWN,
    SDL_SCANCODE_A = 4, SDL_SCANCODE_B, SDL_SCANCODE_C, SDL_SCANCODE_D, SDL_SCANCODE_E, SDL_SCANCODE_F, SDL_SCANCODE_G,
    SDL_SCANCODE_H, SDL_SCANCODE_I, SDL_SCANCODE_J, SDL_SCANCODE_K, SDL_SCANCODE_L, SDL_SCANCODE_M, SDL_SCANCODE_N,
    SDL_SCANCODE_O, SDL_SCANCODE_P, SDL_SCANCODE_Q, SDL_SCANCODE_R, SDL_SCANCODE_S, SDL_SCANCODE_T, SDL_SCANCODE_U,
    SDL_SCANCODE_V, SDL_SCANCODE_W, SDL_SCANCODE_X, SDL_SCANCODE_Y, SDL_SCANCODE_Z,
    SDL_SCANCODE_1, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_4, SDL_SCANCODE_5, SDL_SCANCODE_6, SDL_SCANCODE_7,
    SDL_SCANCODE_8, SDL_SCANCODE_9, SDL_SCANCODE_0,
    SDL_SCANCODE_RETURN, SDL_SCANCODE_ESCAPE, SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_TAB, SDL_SCANCODE_SPACE,
    SDL_SCANCODE_SLASH = 56, SDL_SCANCODE_CAPSLOCK, SDL_SCANCODE_F1,
    SDL_SCANCODE_PRINTSCREEN = 70, SDL_SCANCODE_SCROLLLOCK, SDL_SCANCODE_PAUSE, SDL_SCANCODE_INSERT, SDL_SCANCODE_HOME,
    SDL_SCANCODE_PAGEUP, SDL_SCANCODE_DELETE, SDL_SCANCODE_END, SDL_SCANCODE_PAGEDOWN,
    SDL_SCANCODE_RIGHT, SDL_SCANCODE_LEFT, SDL_SCANCODE_DOWN, SDL_SCANCODE_UP,
    SDL_SCANCODE_KP_DIVIDE = 84, SDL_SCANCODE_KP_ENTER = 88, SDL_SCANCODE_KP_1, SDL_SCANCODE_KP_0 = 98,
    SDL_SCANCODE_KP_PERIOD,
    SDL_SCANCODE_LCTRL = 224, SDL_SCANCODE_LSHIFT, SDL_SCANCODE_LALT, SDL_SCANCODE_LGUI,
    SDL_SCANCODE_RCTRL, SDL_SCANCODE_RSHIFT, SDL_SCANCODE_RALT, SDL_SCANCODE_RGUI,
    SDL_NUM_SCANCODES = 512,
};
enum { SDL_BUTTON_LEFT = 1, SDL_BUTTON_MIDDLE, SDL_BUTTON_RIGHT };
enum { KMOD_SHIFT = 0x3, KMOD_CAPS = 0x2000 };

enum { SDL_QUIT = 0x100, SDL_APP_TERMINATING = 0x101, SDL_APP_WILLENTERBACKGROUND = 0x103, SDL_KEYDOWN = 0x300, SDL_MOUSEBUTTONDOWN = 0x401 };
constexpr uint32_t SDL_TOUCH_MOUSEID = 0xffffffff;
struct SDL_Keysym { SDL_Scancode scancode; SDL_Keycode sym; };
struct SDL_KeyboardEvent { uint32_t type; uint8_t repeat; SDL_Keysym keysym; };
struct SDL_MouseButtonEvent { uint32_t type, which; uint8_t button; };
union SDL_Event {
    uint32_t type;
    SDL_KeyboardEvent key;
    SDL_MouseButtonEvent button;
};

constexpr uint32_t SDL_INIT_VIDEO = 0x20;
struct SDL_DisplayMode { int w, h; };

inline uint32_t SDL_WasInit(uint32_t) { return 0; }
inline int SDL_GetDesktopDisplayMode(int, SDL_DisplayMode*) { return -1; }
inline int SDL_PollEvent(SDL_Event*) { return 0; }
inline void SDL_GetWindowSize(SDL_Window*, int* width, int* height) { *width = 960, *height = 544; }
inline void SDL_SetWindowGrab(SDL_Window*, SDL_bool) {}
inline int SDL_ShowCursor(int) { return SDL_DISABLE; }
inline int SDL_GetModState() { return 0; }
inline SDL_Keycode SDL_GetKeyFromScancode(SDL_Scancode) { return 0; }
