#include "fswth/runtime/display.h"

#include <SDL.h>

#include <algorithm>
#include <chrono>
#include <cstdio>

#include "fswth/runtime/debug_menu.h"
#include "fswth/runtime/drawn_beside.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/late_camera.h"
#include "platform/display_modes.h"
#include "platform/display_rate.h"
#include "platform/fatal.h"
#include "platform/frame_pacer.h"
#include "platform/vk_display.h"
#include "platform/vk_gpu.h"
#include "platform/window.h"
#include "render/gpu.h"
#include "th_icon.h"

namespace fswth::display {

static Options g_Options;
static std::filesystem::path g_NextPicture;
static bool g_Device;
static int g_Width = 640, g_Height = 480;                // what the game draws for
static int g_WindowWidth, g_WindowHeight;                // what the device has been told
static bool g_bInStep, g_bFresh;                         // a step runs; it has a new picture
static bool g_bSkip;                                     // too late: this step's picture is left out
static int g_Skipped;                                    // so many one after the other
static bool g_bLeftOut;                                  // nothing is drawn for this step
bool g_bAtOnce;
static Count g_Count;
static Picture g_Picture;
static FilmPicture g_pFilm;

constexpr int STEPS = 30;  // a second: every second one of the console's 60 refreshes

static fsw::FramePacer &Pacer() {
    static fsw::FramePacer pacer;
    return pacer;
}

bool Init(const Options &options) {
    g_Options = options;
    if (options.width > 0 && options.height > 0) {
        g_Width = options.width;
        g_Height = options.height;
    }
    fsw::vk::Options vk;
    if (!options.hidden) {
        fsw::window::Options window;
        window.width = options.width;
        window.height = options.height;
        window.mode = options.mode;
        window.monitor = options.monitor;
        window.title = "Full Spectrum Warrior: Ten Hammers";
        window.icon = th_icon;
        if (!fsw::window::open(window))
            return false;
        vk.window = fsw::window::handle();
        fsw::window::drawableSize(&g_Width, &g_Height);
    } else if (options.screenshot.empty()) {
        return true;
    }
    vk.width = g_Width;
    vk.height = g_Height;
    vk.vsync = options.vsync;
    vk.shape = options.shape;
    g_Device = fsw::vk::init(vk) && !fsw::vk::isNull() && fsw::vkgpu::init();
    if (!g_Device && !options.hidden)
        fsw::fatal::quit("No graphics driver with Vulkan was found. Install the newest driver of the graphics card.");
    if (!g_Device)
        std::fprintf(stderr, "no Vulkan device: nothing is drawn\n");
    g_WindowWidth = g_Width;
    g_WindowHeight = g_Height;
    if (g_Device)
        fsw::vk::targetSize(&g_Width, &g_Height);
    SetRate(options.fps, options.vsync, options.smooth);
    return true;
}

void Shutdown() {
    if (g_Device) {
        fsw::vkgpu::shutdown();
        fsw::vk::shutdown();
        g_Device = false;
    }
    if (!g_Options.hidden)
        fsw::window::close();
}

void EnterBackground() {
    if (g_Device)
        fsw::vkgpu::savePipelineCache();
}

void TakePicture(const std::filesystem::path &file) {
    g_NextPicture = file;
}

static void WritePicture(const std::filesystem::path &file) {
    if (!fsw::vk::screenshot(file))
        std::fprintf(stderr, "can't write %s\n", file.string().c_str());
}

static bool IsWanted(uint32_t frame) {
    return std::ranges::find(g_Options.screenshotFrames, frame) != g_Options.screenshotFrames.end();
}

// The shown frame's picture, `fraction` of the way to it from the one before, on the display at `at`
static void Draw(float fraction, std::chrono::steady_clock::time_point at = {}) {
    if (!g_Options.hidden) {
        int width = 0, height = 0;
        fsw::window::drawableSize(&width, &height);
        if (width > 0 && height > 0 && (width != g_WindowWidth || height != g_WindowHeight)) {
            fsw::vk::resize(width, height);
            g_WindowWidth = width;
            g_WindowHeight = height;
        }
    }
    fsw::gpu::Device &device = fsw::gpu::Get();
    int width = 0, height = 0;
    fsw::vk::targetSize(&width, &height);
    float moved[12];
    device.SetFraction(g_pFilm ? 1.0f : fraction);
    device.SetLate(!g_pFilm && late_camera::GetMotion(fraction, moved) ? moved : nullptr);
    fsw::gpu::Hand hand;
    device.SetHand(!g_pFilm && late_camera::GetHand(fraction, hand) ? &hand : nullptr);
    if (g_pFilm)
        device.Between([&] { g_pFilm(fraction, width, height); });
    fsw::vk::frame(debug_menu::Build(width, height), 0, at);
    g_Count.pictures++;
}

void SetFilm(FilmPicture film) {
    g_pFilm = film;
}

static void WritePictures() {
    const uint32_t frame = frame::Count();
    if (IsWanted(frame)) {
        std::filesystem::path file = g_Options.screenshot;
        file += "-" + std::to_string(frame) + ".png";
        WritePicture(file);
    }
    if (!g_NextPicture.empty()) {
        WritePicture(g_NextPicture);
        g_NextPicture.clear();
    }
}

bool Present() {
    if (!g_Device)
        return false;
    if (g_bInStep && !g_bFresh && !g_bAtOnce) {
        g_bFresh = true;
    } else {
        Draw(1.0f);
        WritePictures();
    }
    int width = 0, height = 0;
    fsw::vk::targetSize(&width, &height);
    if (width <= 0 || height <= 0 || (width == g_Width && height == g_Height))
        return false;
    g_Width = width;
    g_Height = height;
    return true;
}

static int Refresh() {
    static int refresh = 0;
    static std::chrono::steady_clock::time_point checked;
    const auto now = std::chrono::steady_clock::now();
    if (now - checked < std::chrono::seconds(2))
        return refresh;
    checked = now;
    SDL_Window *window = g_Options.hidden ? nullptr : fsw::window::handle();
    SDL_DisplayMode mode{};
    if (window && SDL_GetCurrentDisplayMode(std::max(0, SDL_GetWindowDisplayIndex(window)), &mode) == 0)
        refresh = mode.refresh_rate;
#ifdef __ANDROID__
    if (const int current = fsw::platform::currentRefresh())
        refresh = current;
#endif
    return refresh;
}

void SetWindow(fsw::window::Mode mode, int width, int height) {
    if (!g_Options.hidden && fsw::window::handle())
        fsw::window::configure(mode, width, height);  // the new size comes with the window's events
}

void SetShape(double shape) {
    if (g_Device)
        fsw::vk::setShape(shape);
}

void ToPicture(float &x, float &y) {
    const fsw::vk::Part part = fsw::vk::picturePart();
    x = (x - part.x) / part.width;
    y = (y - part.y) / part.height;
}

void ToWindow(float &x, float &y) {
    const fsw::vk::Part part = fsw::vk::picturePart();
    x = part.x + x * part.width;
    y = part.y + y * part.height;
}

void SetHiddenSize(int width, int height) {
    if (g_Options.hidden && g_Device)
        fsw::vk::resize(width, height);
}

std::vector<std::pair<int, int>> GetSizes(int aspect) {
    fsw::display::Screen screen;
    SDL_Window *window = g_Options.hidden ? nullptr : fsw::window::handle();
    const int index = window ? std::max(0, SDL_GetWindowDisplayIndex(window)) : 0;
    SDL_DisplayMode mode{};
    if (window && SDL_GetDesktopDisplayMode(index, &mode) == 0)
        screen.native = {mode.w, mode.h};
    for (int i = 0; window && i < SDL_GetNumDisplayModes(index); i++)
        if (SDL_GetDisplayMode(index, i, &mode) == 0)
            screen.modes.emplace_back(mode.w, mode.h);
    std::vector<std::pair<int, int>> sizes = screen.choices(aspect, true);
    std::erase_if(sizes, [&](const auto &size) { return size.first > screen.native.first || size.second > screen.native.second; });
    return sizes;
}

void SetRate(int fps, bool vsync, bool smooth) {
    if (g_Device && vsync != g_Options.vsync)
        fsw::vk::setVsync(vsync);
    g_Options.fps = fps;
    g_Options.vsync = vsync;
    g_Options.smooth = smooth;
#ifdef __ANDROID__  // the display goes at 60 Hz until it is asked
    fsw::platform::requestRefresh(smooth && (!fps || fps > STEPS) ? fps : -1);
#endif
}

static int FixedScale() {
    return g_Picture.fsr ? 67 : g_Picture.scale;
}

void SetPicture(const Picture &picture) {
    g_Picture = picture;
    fsw::vkgpu::configure({picture.samples, picture.anisotropy, picture.targetFps, picture.minimumScale, FixedScale()});
}

int GetMaxSamples() {
    return g_Device ? fsw::vkgpu::maxSamples() : 8;
}

bool HasSamples() {
    return g_Picture.samples > 1;
}

int SceneScale() {
    return g_Picture.targetFps && g_Device ? fsw::vkgpu::renderScale() : FixedScale();
}

bool SceneIsSharp() {
    return g_Picture.fsr;
}

void BeginStep() {
    const int rate = fsw::PresentRate(g_Options.fps, g_Options.vsync, Refresh());
    const bool between = frame::FixedStep() ? g_Options.subframes > 1 : (g_Options.smooth || g_pFilm) && (!rate || rate > STEPS);
    if (between != fsw::gpu::Get().Following()) {
        drawn_beside::Settle();
        fsw::gpu::Get().SetFollowing(between);
    }
    g_bInStep = true;
    g_bFresh = false;
    // (Not for late steps: a picture on the way from one step to the next needs both)
    g_bLeftOut = !g_Options.pictures.Has(frame::Count()) && !IsWanted(frame::Count()) && g_NextPicture.empty();
}

bool HasPicture() {
    return !g_bLeftOut;
}

// Only for tests: here a step waits for its picture
bool IsLate() {
    return frame::FixedStep() && !IsWanted(frame::Count()) && g_NextPicture.empty();
}

// Pictures at their own times until the next step is due
static void DrawUntilDue() {
    using Clock = std::chrono::steady_clock;
    using Seconds = std::chrono::duration<double>;
    const bool between = fsw::gpu::Get().Following();
    const int rate = between ? fsw::PresentRate(g_Options.fps, g_Options.vsync, Refresh()) : STEPS;
    static fsw::PresentationSlots slots;
    static fsw::TickWindow window;
    if (rate > STEPS)
        slots.begin(rate, STEPS);
    if (!g_bFresh || g_bSkip)
        return;
    if (!between) {
        Draw(1.0f);
        return;
    }
    const auto due = Pacer().Upcoming(STEPS);
    const auto step = std::chrono::duration_cast<Clock::duration>(Seconds(1.0 / STEPS));
    const auto seconds = [](Clock::time_point t) { return Seconds(t.time_since_epoch()).count(); };
    window.begin(seconds(due - step), seconds(due), 1.0 / STEPS);
    for (;;) {
        const auto now = Clock::now();
        if (rate) {
            const double fraction = slots.take(Seconds(now - (due - step)).count() * STEPS);
            if (!fraction)
                return;
            Draw(static_cast<float>(fraction), due - std::chrono::duration_cast<Clock::duration>(step * (1 - fraction)));
        } else {
            if (!window.more(seconds(now)))
                return;
            Draw(static_cast<float>(window.fraction(seconds(now))));
            window.presented(Seconds(Clock::now() - now).count());
        }
    }
}

void EndStep() {
    using namespace std::chrono_literals;
    g_bInStep = false;
    g_Count.steps++;
    const uint64_t before = g_Count.pictures;
    const uint32_t frame = frame::Count();
    if (frame::FixedStep()) {
        if (!g_bFresh)
            return;
        for (int i = 1; i <= g_Options.subframes; i++) {
            Draw(static_cast<float>(i) / static_cast<float>(g_Options.subframes));
            if (i < g_Options.subframes && IsWanted(frame)) {
                std::filesystem::path file = g_Options.screenshot;
                file += "-" + std::to_string(frame - 1) + "." + std::to_string(i) + ".png";
                WritePicture(file);
            }
        }
        WritePictures();
        return;
    }
    if (g_Device)
        DrawUntilDue();
    if (g_bFresh && (IsWanted(frame) || !g_NextPicture.empty())) {
        Draw(1.0f);
        WritePictures();
    }
    g_Count.empty += g_Count.pictures == before;
    // What was missed by less than this is made good by steps that follow at once. The pictures are what takes the
    // time then: they are left out as long as the steps are late, but for two a second.
    constexpr auto CATCH_UP = 500ms;
    if (const auto late = std::chrono::steady_clock::now() - Pacer().Upcoming(STEPS); late >= CATCH_UP)
        g_Count.lost += std::chrono::duration<double>(late).count();
    Pacer().Wait(STEPS, false, 0, CATCH_UP);
    g_bSkip = Pacer().Lateness() > 1000ms / (2 * STEPS) && g_Skipped < STEPS / 2;
    g_Skipped = g_bSkip ? g_Skipped + 1 : 0;
}

const Count &GetCount() {
    return g_Count;
}

void TargetSize(int &width, int &height) {
    width = g_Width;
    height = g_Height;
}

}  // namespace fswth::display
