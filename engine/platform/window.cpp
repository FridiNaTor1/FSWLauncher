#include "platform/window.h"

#include <SDL_vulkan.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

#include "platform/error_box.h"
#include "platform/log.h"
#include "platform/video_driver.h"

#if !defined(__ANDROID__)
#include "embedded_app_icon.h"
// (static: prompt_atlas.cpp and the launcher have their own stb_image implementation)
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"
#endif

namespace fsw::window {
namespace {
SDL_Window* sWindow = nullptr;
Options sOptions;
Mode sMode = Mode::Windowed;
Mode sFullscreenMode = Mode::Borderless;  // what Alt+Enter returns to
int sWindowedW = 1280, sWindowedH = 720;

int monitorIndex() {
    const int n = SDL_GetNumVideoDisplays();
    return (sOptions.monitor >= 0 && sOptions.monitor < n) ? sOptions.monitor : 0;
}

void applyMode(Mode m) {
    const int monitor = monitorIndex();
    if (m == Mode::Fullscreen) {
        SDL_DisplayMode want{}, got{};
        SDL_GetDesktopDisplayMode(monitor, &want);
        if (sOptions.width > 0 && sOptions.height > 0) {
            want.w = sOptions.width;
            want.h = sOptions.height;
        }
        if (SDL_GetClosestDisplayMode(monitor, &want, &got)) SDL_SetWindowDisplayMode(sWindow, &got);
        SDL_SetWindowFullscreen(sWindow, SDL_WINDOW_FULLSCREEN);
    } else if (m == Mode::Borderless) {
        SDL_SetWindowFullscreen(sWindow, SDL_WINDOW_FULLSCREEN_DESKTOP);
    } else {
        SDL_SetWindowFullscreen(sWindow, 0);
        SDL_SetWindowSize(sWindow, sWindowedW, sWindowedH);
        SDL_SetWindowPosition(sWindow, int(SDL_WINDOWPOS_CENTERED_DISPLAY(monitor)), int(SDL_WINDOWPOS_CENTERED_DISPLAY(monitor)));
    }
    sMode = m;
    int w, h;
    drawableSize(&w, &h);
    log::print("window: %s %dx%d on monitor %d", modeName(m), w, h, monitor);
}
}  // namespace

Mode modeFromString(const std::string& text, Mode fallback) {
    std::string t;
    for (char c : text) t += char(std::tolower(static_cast<unsigned char>(c)));
    if (t == "windowed") return Mode::Windowed;
    if (t == "borderless") return Mode::Borderless;
    if (t == "fullscreen") return Mode::Fullscreen;
    return fallback;
}

const char* modeName(Mode mode) {
    switch (mode) {
    case Mode::Windowed: return "windowed";
    case Mode::Borderless: return "borderless";
    case Mode::Fullscreen: return "fullscreen";
    }
    return "?";
}

bool open(const Options& options) {
    sOptions = options;
    const auto driver = envValue(std::getenv("FSW_VIDEO_DRIVER"));
    if (!driver.empty() && driver != "auto")
        SDL_SetHintWithPriority(SDL_HINT_VIDEODRIVER, driver.data(), SDL_HINT_OVERRIDE);
#if defined(__linux__) && !defined(__ANDROID__)
    auto sdlDriver = envValue(SDL_GetHint(SDL_HINT_VIDEODRIVER));
    if (driver.empty() && preferX11(envValue(std::getenv("DISPLAY")), sdlDriver)) {
        SDL_SetHint(SDL_HINT_VIDEODRIVER, "x11");
        if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0)
            log::print("window: X11 unavailable (%s), trying SDL's default", SDL_GetError());
        SDL_ResetHint(SDL_HINT_VIDEODRIVER);
    }
#endif
    if (!(SDL_WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) && SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        log::print("window: no video (%s)", SDL_GetError());
        return false;
    }
    const int monitor = monitorIndex();
    SDL_DisplayMode desktop{};
    SDL_GetDesktopDisplayMode(monitor, &desktop);
    if (options.mode == Mode::Windowed) {
        sWindowedW = options.width > 0 ? options.width : 1280;
        sWindowedH = options.height > 0 ? options.height : 720;
    } else {
        sWindowedW = std::max(640, desktop.w * 2 / 3);
        sWindowedH = std::max(360, desktop.h * 2 / 3);
        sFullscreenMode = options.mode;
    }
    Uint32 flags = SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (options.hidden) flags |= SDL_WINDOW_HIDDEN;
    sWindow = SDL_CreateWindow(options.title.c_str(), int(SDL_WINDOWPOS_CENTERED_DISPLAY(monitor)),
                               int(SDL_WINDOWPOS_CENTERED_DISPLAY(monitor)), sWindowedW, sWindowedH, flags);
    if (!sWindow) {
        log::print("window: cannot create (%s)", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return false;
    }
#if !defined(__ANDROID__)
    // the app icon (tools/brand); Wayland desktops take it from the .desktop file instead
    int iw = 0, ih = 0, channels = 0;
    const std::span<const unsigned char> png = options.icon.empty() ? std::span<const unsigned char>(fsw_app_icon) : options.icon;
    if (unsigned char* rgba = stbi_load_from_memory(png.data(), int(png.size()), &iw, &ih, &channels, 4)) {
        if (SDL_Surface* icon = SDL_CreateRGBSurfaceWithFormatFrom(rgba, iw, ih, 32, iw * 4, SDL_PIXELFORMAT_RGBA32)) {
            SDL_SetWindowIcon(sWindow, icon);
            SDL_FreeSurface(icon);
        }
        stbi_image_free(rgba);
    }
#endif
    log::print("window: video driver %s, %d monitor(s), desktop %dx%d@%d", SDL_GetCurrentVideoDriver(),
               SDL_GetNumVideoDisplays(), desktop.w, desktop.h, desktop.refresh_rate);
    if (options.mode != Mode::Windowed) applyMode(options.mode);
    else sMode = Mode::Windowed;
    return true;
}

void close() {
    if (sWindow) SDL_DestroyWindow(sWindow);
    sWindow = nullptr;
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

SDL_Window* handle() { return sWindow; }
Mode mode() { return sMode; }

void setMode(Mode m) {
    if (!sWindow) return;
    if (m != Mode::Windowed) sFullscreenMode = m;
    applyMode(m);
}

void configure(Mode mode, int width, int height) {
    sOptions.width = width;
    sOptions.height = height;
    sWindowedW = width > 0 ? width : 1280;
    sWindowedH = height > 0 ? height : 720;
    setMode(mode);
}

void toggleFullscreen() { setMode(sMode == Mode::Windowed ? sFullscreenMode : Mode::Windowed); }

void drawableSize(int* width, int* height) {
    *width = *height = 0;
    if (sWindow) SDL_Vulkan_GetDrawableSize(sWindow, width, height);
}

bool handleEvent(const SDL_Event& e) {
    if (e.type != SDL_WINDOWEVENT) return false;
    if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || e.window.event == SDL_WINDOWEVENT_RESIZED) {
        if (sMode == Mode::Windowed) SDL_GetWindowSize(sWindow, &sWindowedW, &sWindowedH);
        return true;
    }
    return false;
}

bool hasFocus() { return sWindow && (SDL_GetWindowFlags(sWindow) & SDL_WINDOW_INPUT_FOCUS) != 0; }

bool hasScreen() {
    const char* driver = SDL_GetCurrentVideoDriver();
    if (!driver) driver = SDL_getenv("SDL_VIDEODRIVER");
    return !driver || (std::strcmp(driver, "offscreen") && std::strcmp(driver, "dummy"));
}

void errorBox(const char* title, const char* message) {
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, message, nullptr);
}
}  // namespace fsw::window
