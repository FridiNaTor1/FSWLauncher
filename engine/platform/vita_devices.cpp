// window.h, pad.h, touch_input.h, audio.h and voice_io.h for the PS Vita: one screen, the console's own buttons, the sound port.
#include <algorithm>
#include <mutex>
#include <string>
#include <vector>

#include "platform/audio.h"
#include "platform/pad.h"
#include "platform/touch_input.h"
#include "platform/vita_devices.h"
#include "platform/vita_platform.h"
#include "platform/vita_voice.h"
#include "platform/voice_io.h"
#include "platform/window.h"

namespace fsw::window {
Mode modeFromString(const std::string& text, Mode fallback) {
    return text == "windowed" ? Mode::Windowed : text == "borderless" ? Mode::Borderless
           : text == "fullscreen" || text == "exclusive" ? Mode::Fullscreen : fallback;
}
const char* modeName(Mode mode) { return mode == Mode::Windowed ? "windowed" : mode == Mode::Borderless ? "borderless" : "fullscreen"; }
bool open(const Options&) { return true; }
void close() {}
SDL_Window* handle() { return nullptr; }
void setMode(Mode) {}
void configure(Mode, int, int) {}
Mode mode() { return Mode::Fullscreen; }
void toggleFullscreen() {}
void drawableSize(int* width, int* height) { *width = 960, *height = 544; }
bool handleEvent(const SDL_Event&) { return false; }
bool hasFocus() { return true; }
}  // namespace fsw::window

namespace fsw::pad {
namespace {
input::ButtonMap buttonMap;
input::PadState last;  // before the map
}  // namespace

bool init() { return true; }
void shutdown() {}
void handleEvent(const SDL_Event&) {}
input::InputFrame poll(bool) {
    vita::resumeIfNeeded();
    input::InputFrame frame = vita::poll();
    if (vita::padHook) vita::padHook(frame);
    // the console's buttons have no pressure: the bits alone count, and a map moves nothing else
    std::fill(std::begin(frame.pad[0].pressure), std::end(frame.pad[0].pressure), uint8_t(0));
    last = frame.pad[0];
    frame.pad[0].buttons = buttonMap.apply(last.buttons);
    return frame;
}
void setTyping(uint32_t, const keyboard::Field*) {}
bool typing() { return false; }
std::u32string typed() { return {}; }
void assign(Assignment) {}
int connectedControllers() { return 1; }
bool controllerLost(int) { return false; }
input::ControllerFamily lastInputFamily() { return input::ControllerFamily::Vita; }
bool activeDualSense() { return false; }
void noteTouch() {}
bool touchActive() { return false; }
const char* controllerName(int) { return "PS Vita"; }
void setCapturedMouse(SDL_Window*, bool, int, int) {}
std::array<int, 2> freshMotion() { return {}; }
bool freshPointer(int&, int&) { return false; }
void setButtonMap(const input::ButtonMap& map, int port) {
    if (!port) buttonMap = map;
}
void nextPresses() {}
uint16_t physicalButtons(int port) { return port ? 0 : last.buttons; }
std::vector<SDL_JoystickID> controllers() { return {0}; }
SDL_JoystickID controllerOf(int port) { return port ? -1 : 0; }
input::PadState readController(SDL_JoystickID id, const input::ButtonMap& map) {
    if (id) return {};
    input::PadState pad = last;
    pad.buttons = map.apply(pad.buttons);
    return pad;
}
input::ControllerFamily controllerFamily(SDL_JoystickID) { return input::ControllerFamily::Vita; }
void rumbleController(SDL_JoystickID, uint16_t, uint16_t) {}
void setMotors(int, bool, int) {}
}  // namespace fsw::pad

// The controls over the picture are a phone's
namespace fsw::touch {
bool enabled() { return false; }
bool handleEvent(const SDL_Event&, int, int) { return false; }
void push(const Event&) {}
std::vector<Event> take() { return {}; }
}  // namespace fsw::touch

namespace fsw::audio {
namespace {
std::mutex lock;
MixerCallback mixer;
void* mixerUser;
}  // namespace

bool open(MixerCallback callback, void* user) {
    const std::lock_guard guard(lock);
    mixer = callback, mixerUser = user;
    return vita::playing();
}
void close() {
    const std::lock_guard guard(lock);
    mixer = nullptr;
}
bool isOpen() { return vita::playing(); }
const char* deviceDriver() { return "vita"; }

namespace voice {
bool requestAccess() { return true; }
bool openCapture() { return vita::voice::openCapture(); }
void closeCapture() { vita::voice::closeCapture(); }
size_t readCapture(float* out, size_t max) { return vita::voice::readCapture(out, max); }
void play(const float* mono, size_t n) { vita::voice::play(mono, n); }
void playFrom(int, const float* mono, size_t n) { vita::voice::play(mono, n); }
void mix(float*, int) {}  // (in vita::MixOpened)
bool keyHeld(const char*) { return false; }
}  // namespace voice
}  // namespace fsw::audio

namespace fsw::vita {
void MixOpened(int16_t* out, int frames) {
    static std::vector<float> samples;
    samples.assign(size_t(2 * frames), 0);
    {
        const std::lock_guard guard(audio::lock);
        if (audio::mixer) audio::mixer(samples.data(), frames, audio::mixerUser);
    }
    for (float sample : samples) *out++ = int16_t(std::clamp(sample * 32768.0f, -32768.0f, 32767.0f));
    voice::mix(out - 2 * frames, frames);
}
}  // namespace fsw::vita
