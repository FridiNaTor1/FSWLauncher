#include "dev_switch.h"
#include "platform/xr_menu.h"
#include "platform/xr_rifle.h"
#include "game/point.h"
#include "game/rifle.h"
#include "platform/xr_preferences.h"
#include "main/cycle.h"
#include "platform/instruction_counter.h"
#ifdef FSW_ASSET_TOOL
#include "modding/asset_tool.h"
#endif
#include "render/workers.h"
// fsw: the Full Spectrum Warrior runtime. The launcher starts it as `fsw --data <install> --settings <fsw.ini>`
// (launcher/README.md). It opens the platform (window, Vulkan display, pads, audio, the 50 Hz VBlank clock) and runs
// the original's boot chain (fsw/main/boot.h) until the first step that is not ported yet, then keeps the platform
// running with what the game put on the display (the loading picture) until the window is closed or --frames ends.
#include "intro/reel.h"
#include "runtime/map_pack.h"
#include "runtime/start_film.h"
#include "ui/bind_menu.h"
#include "ui/map_pictures.h"
#include "ui/display_menu.h"
#include "ui/settings_file.h"
#include "ui/discord_menu.h"
#include "platform/open_url.h"
#include "render/frame_layout.h"
#include "game/dev_pupil.h"
#include "game/dev_squad.h"
#include "network/sign_in.h"
#include "network/warriorspy.h"
#include "network/way.h"
#include "ui/online_menu.h"
#include "game/objects.h"
#include <SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#if defined(__GLIBC__)
#include <malloc.h>
#endif

#include "imgui.h"
#include "stb_image_write.h"
#include "audio/wav.h"
#include "audio/output.h"
#include "ui/audio_menu.h"
#include "bolt/mmifile.h"
#include "interface/crc.h"
#include "main/boot.h"
#include "main/controller_reconnect.h"
#include "ui/profile.h"
#include "ui/shell.h"
#include "main/dllreg.h"
#include "main/location.h"
#include "main/settings.h"
#include "main/sharp_fonts.h"
#include "main/menu_text.h"
#include "main/mission_handler.h"
#include "game/dev_protection.h"
#include "managers/cheat_code_manager.h"
#include "game/hud_cmd.h"
#include "game/hud_gps.h"
#include "game/kbm_bindings.h"
#include "game/kbm_input.h"
#include "game/late_camera.h"
#include "game/pc_options.h"
#include "ui/ui_menu.h"
#include "ui/ui_video.h"
#include "zero/input.h"
#include "mmi/audio.h"
#include "mmi/controller.h"
#include "platform/tick_rate.h"
#include "mmi/system.h"
#include "platform/audio.h"
#include "platform/voice_io.h"
#include "platform/wifi_multicast.h"
#include "platform/display_rate.h"
#include "network/lan.h"
#include "network/voice.h"
#include "platform/debug_overlay.h"
#include "platform/frame_pacer.h"
#include "platform/headset_costs.h"
#include "platform/fs_util.h"
#include "platform/input_frame.h"
#include "platform/log.h"
#include "platform/pad.h"
#include "render/pose_blend.h"
#include "platform/touch_input.h"
#include "platform/prompt_atlas.h"
#include "platform/settings_ini.h"
#include "platform/stand_still.h"
#ifndef __vita__
#include "prepared/level.h"
#endif
#include "platform/vk_display.h"
#include "platform/vk_gpu.h"
#include "platform/vk_gs.h"
#include "import/ps2/gs_memory.h"
#include "render/display_list.h"
#include "platform/window.h"
#include "render/stereo.h"
#include "runtime/jump_search.h"
#include "runtime/vr_commands.h"
#include "runtime/vr_look.h"
#include "runtime/vr_pupil.h"
#include "game/vr_prop.h"
#include "game/vr_grip.h"
#include "network/presence.h"
#include "network/session.h"
#include "sound/sound_engine.h"
#include "ui/shader_page.h"
#include "ui/touch_ui.h"
#include "ui/ui_kbm.h"
#include "version.h"
#include "zero/input.h"

namespace fs = std::filesystem;

namespace {

struct Args {
    fs::path data, settings, record, replay, screenshot, logFile, saves;
    bool vr = false;
    bool headless = false, hidden = false, overlay = false, quiet = false;
    long frames = -1;          // stop after this many VBlanks (-1: run until closed)
    long screenshotFrame = -1; // -1: at the end
    std::vector<long> screenshotFrames;  // a comma list: one picture per VBlank, <name>_<VBlank>.png
    int width = 0, height = 0; // --size
    int simHz = 0;             // --sim-hz: 50 or 60 (0: the settings' [game] sim_hz; a replay: the rate it was recorded at)
    std::string windowMode;    // overrides the settings
    fs::path audioWav;         // --audio-wav: the mixer's output, rendered per VBlank
    struct Cue {
        std::string name;      // a cue name ("Menu::...") or BANK:0xCRC
        long frame = 0;        // the VBlank to play it at (once the sound engine is set up)
        bool music = false;    // --music: as ShellHandler::StartMusic plays the shell music
        bool done = false;
    };
    std::vector<Cue> cues;
};

struct GameIni {
    std::string language = "system";
    int width = 0, height = 0;
    fsw::window::Mode mode = fsw::window::Mode::Borderless;
    bool vsync = true;
    int fpsLimit = ui::DisplaySettings::defaultCap;
    bool explicitHeight = false;
    std::string prompts = "auto";
    int simHz = 60;  // [game] sim_hz: the VBlank rate, 60 (NTSC, SLUS-211.45) or 50 (PAL, SLES-531.14)
    // [display] catch_up: when a frame runs late (a slow GPU frame, a phone clocking down), the next VBlanks run back
    // to back without presenting until the simulation is on schedule again (at least one picture per 1/10 s), so the
    // game keeps its speed instead of slowing down; the simulation itself is unchanged. The Vita's rule
    // (vita_main.cpp paced). Default on Android, off on the desktop (there a late frame slows the game, as before).
    bool catchUp = fsw::Handheld();
    // [display] fx_separable, half_bloom (vkgs::VideoOptions): the lighter PC bloom / visibility blur. On by default on
    // Android (owner 2026-12-17; the Vita's defaults), off on the desktop; an explicit setting wins on both.
    bool separableFx = fsw::Handheld(), halfBloom = fsw::Handheld();
};

Args gArgs;
GameIni gIni;
bool gQuit = false;
bool gStopped = false;  // --frames reached
long gFrames = 0;
fsw::FramePacer gPacer;
// FSW_DEV_UNPACED=1 (development, throughput measurements): no frame clock wait, so the simulation advances one VBlank
// per presented frame as fast as the device draws (the game runs faster than real time; with [display] vsync = 0 the
// swapchain does not limit it either).
// catch_up: the VBlank that runs next presents no picture (it started more than half a VBlank behind the schedule);
// the VBlanks in a row that presented none
bool gSkipNext = false;
int gSkipped = 0, gSkippedLog = 0;
std::atomic<bool> gMissionSkip{false};  // FSW_DEV_SKIP is running (the audio thread reads it: silence)
const bool gUnpaced = [] {
    const char* v = fsw::DevSwitch("FSW_DEV_UNPACED");
    return v && *v && *v != '0';
}();
// FSW_DEV_FPS=N (development): a --headless run draws only N pictures a second of the game, for whole missions.
const int gHeadlessFps = [] {
    const char* v = fsw::DevSwitch("FSW_DEV_FPS");
    return v ? std::max(0, std::atoi(v)) : 0;
}();
fsw::PresentationClock presentation;
fsw::input::Recorder gRecorder;
fsw::input::Replay gReplay;
bool gReplaying = false;
std::string gSeam;
std::deque<std::string> gBootLines;
std::mutex gBootMutex;
std::chrono::steady_clock::time_point gLastFrame = std::chrono::steady_clock::now();
fsw::input::InputFrame gLastInput;

void usage(std::FILE* out) {
    std::fprintf(out,
                 "fsw %s: Full Spectrum Warrior\n"
                 "usage: fsw --data <install dir> [--settings <fsw.ini>] [options]\n"
                 "  --vr                    request an OpenXR headset (flat fallback)\n"
                 "  --vr-hands | --vr-controllers   prefer tracked joints or disable them with --vr\n"
                 "  --vr-classic-hud                    show classic HUD on a spatial panel\n"
                 "  --vr-chase --vr-seated --vr-smooth   optional comfort settings with --vr\n"
                 "  --headless              no window, no swapchain, no audio device (Vulkan off-screen if available)\n"
                 "  --frames N              stop after N VBlanks (50 or 60 per second: --sim-hz)\n"
                 "  --sim-hz 50|60          the VBlank rate (default: the settings' [game] sim_hz, 60; a replay: its own)\n"
                 "  --record FILE           record the input of every VBlank (frame-indexed pad + keyboard/mouse)\n"
                 "  --replay FILE           play recorded input (or a text route) instead of the devices\n"
                 "  --saves DIR             the profile saves folder (default: <user data>/FSWLauncher/saves)\n"
                 "  --screenshot PNG        write the picture at the end (or at --screenshot-frame N)\n"
                 "  --screenshot-frame N    the VBlank of --screenshot (N,M,...: one picture per VBlank, NAME_N.png)\n"
                 "  --size WxH              window / headless target size (overrides the settings)\n"
                 "  --window-mode MODE      windowed | borderless | fullscreen (overrides the settings)\n"
                 "  --hidden                create the window hidden\n"
                 "  --debug-overlay         show the developer overlay from the start (F9 toggles it)\n"
                 "  --log FILE              log file (default: <data folder>/FSWLauncher/logs/fsw.log)\n"
                 "  --quiet                 no log copy on stderr\n"
                 "  --audio-wav FILE        write the sound output (48 kHz stereo) to a WAV, 48000 / rate frames per VBlank\n"
                 "  --play-cue CUE[@N]      play a sound cue at VBlank N (name like Menu::x, or Bank:0xCRC)\n"
                 "  --music CUE[@N]         play a music cue as the shell starts its music (e.g. music::shell_music)\n"
                 "Keys, unless bound to a command: F9 debug menu, F12 screenshot, Alt+Enter fullscreen / window.\n",
                 FSW_VERSION_STRING);
}

bool parseArgs(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&](const char* what) -> const char* {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "fsw: %s needs %s\n", a.c_str(), what);
                return nullptr;
            }
            return argv[++i];
        };
        const char* v = nullptr;
        if (a == "--data") { if (!(v = next("a folder"))) return false; gArgs.data = fsw::pathFromUtf8(v); }
        else if (a == "--settings") { if (!(v = next("a file"))) return false; gArgs.settings = fsw::pathFromUtf8(v); }
        else if (a == "--record") { if (!(v = next("a file"))) return false; gArgs.record = fsw::pathFromUtf8(v); }
        else if (a == "--saves") { if (!(v = next("a folder"))) return false; gArgs.saves = fsw::pathFromUtf8(v); }
        else if (a == "--replay") { if (!(v = next("a file"))) return false; gArgs.replay = fsw::pathFromUtf8(v); }
        else if (a == "--screenshot") { if (!(v = next("a file"))) return false; gArgs.screenshot = fsw::pathFromUtf8(v); }
        else if (a == "--log") { if (!(v = next("a file"))) return false; gArgs.logFile = fsw::pathFromUtf8(v); }
        else if (a == "--sim-hz") {
            if (!(v = next("50 or 60"))) return false;
            gArgs.simHz = std::atoi(v);
            if (gArgs.simHz != 50 && gArgs.simHz != 60) {
                std::fprintf(stderr, "fsw: --sim-hz takes 50 or 60\n");
                return false;
            }
        }
        else if (a == "--frames") { if (!(v = next("a number"))) return false; gArgs.frames = std::atol(v); }
        else if (a == "--screenshot-frame") {
            if (!(v = next("a number"))) return false;
            gArgs.screenshotFrame = std::atol(v);
            if (std::strchr(v, ',')) {
                for (const char* p = v; *p;) {
                    char* end = nullptr;
                    gArgs.screenshotFrames.push_back(std::strtol(p, &end, 10));
                    if (end == p) break;
                    p = *end == ',' ? end + 1 : end;
                }
                gArgs.screenshotFrame = -2;  // (the list; nothing at the end)
            }
        }
        else if (a == "--size") {
            if (!(v = next("WxH"))) return false;
            if (std::sscanf(v, "%dx%d", &gArgs.width, &gArgs.height) != 2 || gArgs.width < 16 || gArgs.height < 16) {
                std::fprintf(stderr, "fsw: bad --size %s\n", v);
                return false;
            }
        }
        else if (a == "--window-mode") { if (!(v = next("a mode"))) return false; gArgs.windowMode = v; }
        else if (a == "--audio-wav") { if (!(v = next("a file"))) return false; gArgs.audioWav = fsw::pathFromUtf8(v); }
        else if (a == "--play-cue" || a == "--music") {
            if (!(v = next("a cue"))) return false;
            Args::Cue c;
            c.name = v;
            c.music = a == "--music";
            const size_t at = c.name.rfind('@');
            if (at != std::string::npos) {
                c.frame = std::atol(c.name.c_str() + at + 1);
                c.name.resize(at);
            }
            gArgs.cues.push_back(c);
        }
        else if (a == "--vr") gArgs.vr = true;
        else if (a == "--vr-hands") fsw::xr::options.hands = true;
        else if (a == "--vr-controllers") fsw::xr::options.controllers = true;
        else if (a == "--vr-seated") fsw::xr::options.seated = true;
        else if (a == "--vr-smooth") fsw::xr::options.smooth = true;
        else if (a == "--vr-classic-hud") fsw::xr::options.classic = true;
        else if (a == "--vr-chase") fsw::xr::options.chase = true;
        else if (a == "--headless") gArgs.headless = true;
        else if (a == "--hidden") gArgs.hidden = true;
        else if (a == "--debug-overlay") gArgs.overlay = true;
        else if (a == "--quiet") gArgs.quiet = true;
        else if (a == "--help" || a == "-h") { usage(stdout); std::exit(0); }
        else {
            std::fprintf(stderr, "fsw: unknown option %s\n", a.c_str());
            return false;
        }
    }
    return !gArgs.data.empty();
}

// False: the file is there, but can't be read now
bool loadIni(const fs::path& file) {
    if (file.empty()) return true;
    std::string text;
    if (const auto read = fsw::readWholeFile(file, text); read != fsw::FileRead::Whole) {
        const bool missing = read == fsw::FileRead::Missing;
        fsw::log::print("settings: %s %s: defaults", fsw::pathToUtf8(file).c_str(), missing ? "not found" : "can't be read");
        return missing;
    }
    const fsw::ini::Document doc = fsw::ini::parse(text);
    auto str = [&](const char* sec, const char* key, std::string& out) {
        if (const std::string* v = doc.find(sec, key)) out = *v;
    };
    auto num = [&](const char* sec, const char* key, int& out) {
        if (const std::string* v = doc.find(sec, key)) out = std::atoi(v->c_str());
    };
    str("game", "language", gIni.language);
#ifndef __vita__
    if (const auto* value = doc.find("game", "prepared")) fsw::prepared::enabled = *value != "0";
#endif
    num("game", "sim_hz", gIni.simHz);
    gIni.simHz = gIni.simHz == 50 ? 50 : 60;
    // Online: the public WarriorSpy server, compiled in (network/warriorspy.h). Only development builds may name a
    // local one (fsw.ini [warriorspy] host / key, FSW_WARRIORSPY_HOST / FSW_WARRIORSPY_KEY over it).
#ifdef FSW_WARRIORSPY_DEV_SERVER
    str("warriorspy", "host", fsw::warriorspy::host);
    str("warriorspy", "key", fsw::warriorspy::serverKey);
    // (FSW_WARRIORSPY_HOST / _KEY over these: main, also without a settings file)
    // Keys of development servers trusted on first use live next to fsw.ini.
    fsw::warriorspy::knownServers = file.parent_path() / "warriorspy-servers.txt";
#endif
    int upnp = 1;
    num("warriorspy", "upnp", upnp);
    fsw::warriorspy::upnpEnabled = upnp != 0;
    int pingRouters = fsw::warriorspy::pingRouters;
    num("warriorspy", "ping_routers", pingRouters);
    fsw::warriorspy::pingRouters = pingRouters != 0;
    int protection = 0;
    constexpr const char* rosterKeys[] = {"alpha_exclude", "bravo_exclude", "charlie_exclude"};
    for (int i = 0; i < 3; ++i) num("developer", rosterKeys[i], fsw::game::squadSettings.excluded[i]);
    int downs = 0;
    num("developer", "infinite_downs", downs);
    int languageMenu = 0;
    num("developer", "language_menu", languageMenu);
    SetLanguageMenu(languageMenu != 0);
    fsw::game::infiniteDowns = downs != 0;
    num("developer", "soldiers_cant_die", protection);
    fsw::game::soldiersCantDie = protection != 0;
    if (fsw::game::soldiersCantDie) fsw::log::print("developer: Soldiers can't die enabled");
    num("display", "width", gIni.width);
    num("display", "height", gIni.height);
    std::string mode;
    str("display", "window_mode", mode);
    gIni.mode = fsw::window::modeFromString(mode, gIni.mode);
    int vsync = gIni.vsync ? 1 : 0;
    num("display", "vsync", vsync);
    gIni.vsync = vsync != 0;
    int catchUp = gIni.catchUp ? 1 : 0;
    num("display", "catch_up", catchUp);
    gIni.catchUp = catchUp != 0;
    int separableFx = gIni.separableFx ? 1 : 0, halfBloom = gIni.halfBloom ? 1 : 0;
    num("display", "fx_separable", separableFx);
    num("display", "half_bloom", halfBloom);
    gIni.separableFx = separableFx != 0;
    gIni.halfBloom = halfBloom != 0;
    num("display", "fps_limit", gIni.fpsLimit);
    gIni.fpsLimit = std::clamp(gIni.fpsLimit, 0, 1000);
    auto& video = ui::DisplayOptions();
    num("display", "smooth_motion", video.smooth);
    video.smooth = video.smooth != 0;
    gIni.explicitHeight = doc.find("display", "internal_height") != nullptr;
    num("display", "internal_height", video.internalHeight);
    video.internalHeight = std::clamp(video.internalHeight, 0, 16384);
    num("display", "aspect_ratio", video.aspect);
    num("display", "dynamic_resolution", video.dynamic);
    num("display", "target_fps", video.target);
    num("display", "minimum_scale", video.minimum);
    num("display", "render_scale", video.renderScale);
    video.renderScale = std::clamp(video.renderScale, 25, 100);
    num("display", "fsr", video.fsr);
    num("display", "brightness", video.brightness);
    video.tone = ui::ToneFromSettings(doc.find("display", "colours"), doc.find("display", "ps2_colours"));
    num("display", "ps2_picture", video.ps2Picture);
    num("display", "sharp_fonts", video.sharpFonts);
    video.sharpFonts = video.sharpFonts != 0;
    num("display", "anti_aliasing", video.aa);
    num("display", "anisotropy", video.anisotropy);
    num("display", "texture_filter", video.filter);
    video.aspect = std::clamp(video.aspect, 0, 5);
    video.filter = std::clamp(video.filter, 0, 2);
    video.target = std::clamp(video.target, 20, 240);
    video.minimum = std::clamp(video.minimum, 50, 100);
    video.brightness = std::clamp(video.brightness, 50, 150);
    video.anisotropy = std::clamp(video.anisotropy, 1, 16);
    // MSAA samples (0 off, 2, 4, 8); the older on / off edge filter's 1 reads as off
    video.aa = video.aa >= 8 ? 8 : video.aa >= 4 ? 4 : video.aa >= 2 ? 2 : 0;
    str("input", "button_prompts", gIni.prompts);
    auto& a = ui::AudioOptions();
    a.load(doc);
    fsw::xr::preferences.load(doc);
    // QoL: the PC options and the keyboard / mouse bindings ([graphics], [controls])
    fsw::game::Options() = fsw::game::ReadOptions(doc);
    fsw::game::kbm::PlayerBindings(0) = fsw::game::kbm::ReadBindings(doc, 0);
    for (int player = 0; player < 2; ++player)
        fsw::game::kbm::PlayerButtonMap(player) = fsw::game::kbm::ReadButtonMap(doc, player);
    {
        const fsw::game::PcOptions& o = fsw::game::Options();
        fsw::log::print("settings: graphics: level_fog %d, draw_distance %s, shadows %s, character_detail %s, bloom %d",
                        o.levelFog ? 1 : 0, fsw::game::DrawDistanceName(o.drawDistance),
                        fsw::game::ShadowDetailName(o.shadows), fsw::game::CharacterDetailName(o.characterDetail),
                        o.bloom ? 1 : 0);
    }
    fsw::log::print("settings: %s: language %s, %dx%d %s, vsync %d, fps_limit %d, prompts %s, audio %d/%d/%d",
                    fsw::pathToUtf8(file).c_str(), gIni.language.c_str(), gIni.width, gIni.height,
                    fsw::window::modeName(gIni.mode), gIni.vsync ? 1 : 0, gIni.fpsLimit, gIni.prompts.c_str(), a.sound,
                    a.music, a.speech);
    return true;
}

// The system's language among the game's (SDL's preferred locales: LANGUAGE / LC_ALL / LC_MESSAGES / LANG on Linux,
// the user's UI languages on Windows and Android); 0 when none of them is one of the game's.
int systemLanguage() {
    int language = 0;
    if (SDL_Locale* locales = SDL_GetPreferredLocales()) {
        for (const SDL_Locale* l = locales; l->language && !language; ++l) language = LanguageFromLocale(l->language);
        SDL_free(locales);
    }
    return language;
}

void bootLog(const char* line) {
    fsw::log::print("boot: %s", line);
    if (constexpr std::string_view mission = "RunLevel: mission "; std::string_view(line).starts_with(mission))
        fsw::vk::noteHeadset("mission " + std::string(line + mission.size(), std::strcspn(line + mission.size(), " ,")));
    std::lock_guard<std::mutex> lock(gBootMutex);
    gBootLines.emplace_back(line);
    if (gBootLines.size() > 200) gBootLines.pop_front();
}

fsw::render::TextureId splash = 0;
uint64_t splashSerial = 0;

// SplashScreen's picture: the PSMCT16 frame-buffer image goes through the renderer core as a host -> local transfer
// into a frame of its own (Display::LoadImage), which the display shows until the next EndFrame. SplashScreen writes
// the display buffer itself, so the frame is shown as it is (no RGBREMAP pass).
void displayImage(const uint16_t* pixels, int width, int height) {
    using namespace fsw::render;
    std::vector<uint32_t> texels(size_t(width) * size_t(height));
    const fsw::gs::Texa texa{0, 0x80, false};  // the display shows RGB; alpha only matters for blending (none here)
    for (size_t i = 0; i < texels.size(); ++i) texels[i] = fsw::gs::expand16(pixels[i], texa) | 0x80000000u;
    const TextureImage* img = Textures().get(splash);
    if (!img || img->width != width || img->height != height) {
        Textures().destroy(splash);
        splash = Textures().createDynamic(width, height);
    }
    Textures().update(splash, texels.data());
    Display& d = GetDisplay();
    d.BeginFrame();
    d.LoadImage(splash, 0, 0, width, height);
    d.EndFrame(FrameOutput::Direct);
    splashSerial = d.shownSerial();
}

// ---- sound -----------------------------------------------------------------------------------------------------
fsw::audio::WavWriter gWav;
std::shared_ptr<CSoundController> gMusic;

void renderAudio(fsw::audio::Mixer& mixer, int16_t* pcm, int frames) {
    mixer.Render(pcm, frames);
    static fsw::audio::Output output;
    const int settings = ui::AudioOptions().output.load();
    output.process(pcm, frames, settings & 3, settings & 8, settings & 4);
}

// The audio device's mixer callback: the native mixer's output (silence before MMI::InitAudio, and while
// --audio-wav renders it frame by frame instead).
void mixAudio(float* out, int frames, void*) {
    fsw::audio::Mixer* d = gArgs.audioWav.empty() && !gMissionSkip ? MMI::AudioMixer() : nullptr;
    if (!d) {
        std::fill(out, out + size_t(frames) * 2, 0.0f);
        return;
    }
    int16_t buf[512 * 2];
    while (frames > 0) {
        const int n = std::min(frames, 512);
        renderAudio(*d, buf, n);
        for (int i = 0; i < n * 2; ++i) out[i] = float(buf[i]) * (1.0f / 32768.0f);
        out += n * 2;
        frames -= n;
    }
}

// A cue name, or BANK:0xCRC for a cue known only by its CRC (named with its bank's prefix, as CalcStrCRC records
// "Menu::..." names, so the engine finds its bank).
uint32_t cueCRC(const std::string& name) {
    const size_t colon = name.find(':');
    if (colon != std::string::npos && name.compare(colon, 3, ":0x") == 0) {
        const uint32_t crc = uint32_t(std::strtoul(name.c_str() + colon + 3, nullptr, 16));
        RecordCRCName(crc, (name.substr(0, colon) + "::").c_str());
        return crc;
    }
    return CalcStrCRC(name.c_str());
}

void playCue(const std::string& name, bool music) {
    const uint32_t crc = cueCRC(name);
    CSoundEngine* e = CSoundEngine::Get();
    if (music) {
        // ShellHandler::StartMusic 0x316ce8: SetVariable(1, 10000 once CCacheManager has loaded), then the cue
        e->SetVariable(1, 10000);
        gMusic = e->PlayControlledMultichannel(crc);
    } else {
        e->Play(crc);
    }
    fsw::log::print("sound: %s %s (0x%08x)%s at VBlank %u", music ? "music" : "cue", name.c_str(), crc,
                    e->CheckCueExistance(crc) ? "" : " - no bank has it", unsigned(MMI::BOLTVBlankCount));
}

// The debug cues of --cue (CSoundEngine::Update runs in ShellHandler::ProcessBegin).
void soundFrame() {
    CSoundEngine* e = CSoundEngine::Get();
    if (!e->IsSetUp()) return;
    for (Args::Cue& c : gArgs.cues)
        if (!c.done && gFrames >= c.frame) {
            c.done = true;
            playCue(c.name, c.music);
        }
}

void soundOverlay() {
    if (!ImGui::CollapsingHeader("Audio")) return;
    CSoundEngine* e = CSoundEngine::Get();
    int voices = 0, sources = 0;
    for (int i = 0; i < 48; ++i) voices += MMI::VoiceAt(i).status != 0;
    for (const auto& b : e->Sources()) sources += b->active;
    ImGui::Text("%s  |  voices %d / 48  |  sound sources %d  |  effects %zu KiB of ADPCM",
                MMI::AudioMixer() ? "native mixer" : "none", voices, sources, MMI::LoadedSampleBytes() >> 10);
    auto& audio = ui::AudioOptions();
    const auto options = SettingsGameOptions();
    int levels[3] = {int(options.sound * 100), int(options.music * 100), int(options.speech * 100)};
    if (ImGui::SliderInt("sound", &levels[0], 0, 100)) AdjustSoundLevel(float(audio.sound = levels[0]) / 100.0f);
    if (ImGui::SliderInt("music", &levels[1], 0, 100)) AdjustMusicLevel(float(audio.music = levels[1]) / 100.0f);
    if (ImGui::SliderInt("speech", &levels[2], 0, 100)) AdjustSpeechLevel(float(audio.speech = levels[2]) / 100.0f);
    if (ImGui::Button("Shell music")) playCue("music::shell_music", true);
    ImGui::SameLine();
    if (ImGui::Button("Stop all")) {
        gMusic.reset();
        e->mmiaStopAllBOLTSources();
    }
    for (const CSoundEngine::BankEntry& b : e->Banks()) {
        if (!ImGui::TreeNode(b.name.c_str(), "%s (%u cues%s)", b.name.c_str(), b.bank.Count(), b.added ? "" : ", not added"))
            continue;
        for (uint32_t i = 0; i < b.bank.Count(); ++i) {
            const uint32_t crc = b.bank.CueCRC(i);
            ImGui::PushID(int(i));
            if (ImGui::SmallButton("play")) {
                char name[64];
                std::snprintf(name, sizeof name, "%s:0x%08x", b.name.c_str(), crc);
                playCue(name, false);
            }
            ImGui::SameLine();
            const char* n = InvertCRC(crc);
            ImGui::Text("0x%08x %s", crc, n ? n : "");
            ImGui::PopID();
        }
        ImGui::TreePop();
    }
}

void overlayContent(void*) {
    if (!fsw::overlay::visible()) return;
    ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(760, 480), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("FSW debug (F9)")) {
        int w, h;
        fsw::vk::targetSize(&w, &h);
        ImGui::Text("fsw %s  |  %s  |  target %dx%d  |  window %s", FSW_VERSION_STRING, fsw::vk::deviceName().c_str(), w, h,
                    gArgs.headless ? "headless" : fsw::window::modeName(fsw::window::mode()));
        const auto perf = fsw::vk::timing();
        ImGui::Text("%.1f FPS | %.2f ms | CPU %.2f (record %.2f) | wait %.2f | GPU %.2f ms",
                    perf.fps, perf.frameMs, perf.cpuMs, perf.recordMs, perf.waitMs, perf.gpuMs);
        ImGui::Text("Render threads %u / %u", fsw::vkgs::lastFrameStats().lanes, fsw::render::threadCount());
        ImGui::Text("BOLTVBlankCount %u  |  frames %ld  |  audio %s  |  %s", unsigned(MMI::BOLTVBlankCount), gFrames,
                    fsw::audio::deviceDriver(), gReplaying ? "replay" : gRecorder.isOpen() ? "recording" : "live input");
        ImGui::Text("Language %d (%s)  |  chapter DLL %s", CSettings::Get()->language,
                    LocationGetLanguageName(CSettings::Get()->language),
                    LoadedChapterDLL() ? LoadedChapterDLL()->dllName : "none");
        ImGui::TextColored(ImVec4(1, 0.8f, 0.3f, 1), "Stopped at seam: %s", gSeam.c_str());
        if (ImGui::CollapsingHeader("Controllers", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::Text("BOLTActiveControllers 0x%x (max %d)", MMI::BOLTActiveControllers, MMI::BOLTMaxControllers);
            for (int c = 0; c < MMI::BOLTMaxControllers; ++c) {
                const MMI::CONTROLLERDATA& d = MMI::gController[c];
                ImGui::Text("pad %d %-24s buttons %05x  L %+.2f %+.2f  R %+.2f %+.2f", c, fsw::pad::controllerName(c),
                            d.buttons, double(d.lx), double(d.ly), double(d.rx), double(d.ry));
            }
        }
        ImGui::Checkbox("Soldiers can't die", &fsw::game::soldiersCantDie);
        ImGui::Checkbox("Infinite downs", &fsw::game::infiniteDowns);
        if (ImGui::CollapsingHeader("Squad roster")) {
            constexpr const char* names[] = {"Alpha", "Bravo", "Charlie"};
            for (int team = 1; team <= 3; ++team) {
                if (!fsw::game::CAIManager::Get()->GetTeamFromUI(team)) continue;
                ImGui::TextUnformatted(names[team - 1]);
                for (int rank = 4; rank >= 1; --rank) {
                    const auto* member = fsw::game::RosterMember(team, rank);
                    if (!member || !member->human) continue;
                    bool in = fsw::game::squadSettings.Included(team, rank);
                    ImGui::PushID(team * 10 + rank);
                    if (ImGui::Checkbox(member->human->name.c_str(), &in))
                        fsw::game::squadSettings.Include(team, rank, in);
                    ImGui::PopID();
                }
            }
        }
        if (ImGui::CollapsingHeader("Cheats")) {
            using Codes = CCheatCodeManager;
            auto* cheats = Codes::Get();
            const auto toggle = [cheats](const char* label, uint32_t mask) {
                bool selected = cheats->Selected(mask);
                if (ImGui::Checkbox(label, &selected)) cheats->SetSelected(mask, selected);
            };
            ImGui::TextWrapped("Start a new mission to apply starting inventory. Reopen menus to refresh unlocks.");
            toggle("CANADIANVISION - Show enemies on GPS", Codes::EnemyGPS);
            toggle("NICKWEST - Big heads", Codes::BigHeads);
            toggle("BULGARIANNINJA - Cloak", Codes::Cloak);
            toggle("NAKEDOP4 - Disable enemy cover", Codes::NoEnemyCover);
            toggle("ROCKETARENA - Extra grenades", Codes::RocketArena);
            ImGui::Checkbox("LASVEGAS - Preview all bonuses without saving", &cheats->previewBonuses);
            toggle("APANPAPANSNALE9 - Unlock chapters and training", Codes::Chapters | Codes::Training);
            toggle("SWEDISHARMY - Unlock authentic mode", Codes::IronMan);
            toggle("MERCENARIES - Infinite ammo", Codes::InfiniteRounds);
            ImGui::Checkbox("HA2P1PY9TUR5TLE - Xbox Army version, no effect here", &cheats->noEffectSelected);
        }
        soundOverlay();
        if (ImGui::CollapsingHeader("Boot log", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::BeginChild("bootlog", ImVec2(0, 0), true);
            std::lock_guard<std::mutex> lock(gBootMutex);
            for (const std::string& l : gBootLines) {
                const bool seam = l.rfind("seam:", 0) == 0;
                if (seam) ImGui::TextColored(ImVec4(0.75f, 0.75f, 0.5f, 1), "%s", l.c_str());
                else ImGui::TextUnformatted(l.c_str());
            }
            ImGui::EndChild();
        }
    }
    ImGui::End();
}

void screenshotNow(const fs::path& file) {
    if (!fsw::vk::screenshot(file)) fsw::log::print("screenshot: %s failed (no display device?)", fsw::pathToUtf8(file).c_str());
}

// The mission ticks: a replayed route's `Mission` anchors (input_frame.h), and (dev only) FSW_DEV_SHOTS=PREFIX:T1,T2,... writes PREFIX_tN.png after the mission's logic tick N (the first mission
// of the run; MissionHandler's tick count from 0 at Enter), to line pictures up with a PCSX2 run's mission ticks
struct DevShots {
    std::string prefix;
    std::vector<int> ticks;
    size_t next = 0;
} gDevShots;
// Dev only (FSW_DEV_TOUCH=1 captures): FSW_DEV_TOUCH_EVENTS=WHEN:PHASE:FINGER:X:Y;... scripts touches, WHEN = mN (the
// mission's logic tick N, as FSW_DEV_SHOTS) or vN (the run's VBlank N, the menus), PHASE d / m / u, X / Y fractions of
// the window. They go through the same queue as the screen's (touch_input.h push).
struct DevTouch {
    bool mission;
    long when;
    fsw::touch::Phase phase;
    int64_t finger;
    float x, y;
};
std::vector<DevTouch> gDevTouches;
int gTouchWinW = 0, gTouchWinH = 0;
void parseDevTouches() {
    const char* spec = fsw::DevSwitch("FSW_DEV_TOUCH_EVENTS");
    for (const char* p = spec; p && *p;) {
        DevTouch t{};
        char kind = 0, phase = 0;
        long long finger = 0;
        int used = 0;
        if (std::sscanf(p, " %c%ld:%c:%lld:%f:%f%n", &kind, &t.when, &phase, &finger, &t.x, &t.y, &used) != 6) break;
        t.mission = kind == 'm';
        t.phase = phase == 'd' ? fsw::touch::Phase::Down : phase == 'u' ? fsw::touch::Phase::Up : fsw::touch::Phase::Move;
        t.finger = finger;
        gDevTouches.push_back(t);
        p += used;
        if (*p == ';') ++p;
    }
}
void devTouches(bool mission, long when) {
    for (const DevTouch& t : gDevTouches)
        if (t.mission == mission && t.when == when)
            fsw::touch::push({t.phase, t.finger, t.x * float(gTouchWinW), t.y * float(gTouchWinH)});
}

// FSW_DEV_SKIP=N (development): the first mission runs up to its tick N as fast as it can: without pictures (but for a
// few a second, so that a headset sees the game is alive), without waiting, its sound rendered on the game's own
// clock. Places far into a mission are reached in a minute.
struct Skip {
    int to = [] {
        const char* v = fsw::DevSwitch("FSW_DEV_SKIP");
        return v ? std::atoi(v) : 0;
    }();
    std::chrono::steady_clock::time_point began{}, picture{};
    bool pictureDue(uint32_t blank) const {
        static const bool even = fsw::DevSwitch("FSW_DEV_XR_RATE") != nullptr;  // (the same ones in every run)
        return even ? blank % 64 == 0 : std::chrono::steady_clock::now() - picture >= std::chrono::milliseconds(300);
    }
    void mission(int tick) {
        if (to <= 0 || (gMissionSkip && tick < to)) return;
        const auto now = std::chrono::steady_clock::now();
        if (!gMissionSkip) began = now;
        else {
            fsw::log::print("skip: at tick %d after %.1f s", tick, std::chrono::duration<double>(now - began).count());
            to = 0;
            gPacer.Resync();
        }
        gMissionSkip = !gMissionSkip;
    }
} gSkip;

// FSW_DEV_HOLD=T:S[,T:S..] (development, headset sessions): at the mission's tick T the game stands still for S seconds
// while its picture is drawn again and again, and what those frames cost goes to the log. FSW_DEV_AB=M[,M..]: the held
// frames take turns, a second each, with the renderer variants M (bits of vk::devSwitches) after the normal one.
// FSW_DEV_HOLD_SHOTS=1: both eyes of each variant as PNG, holdT-M-left.png and -right.png.
// FSW_DEV_HOLD_POSE=0..1: how far between the last two ticks the held picture is (1: the newest).
void hold(int tick) {
    struct Stop { int tick; double seconds; };
    static const auto stops = [] {
        std::vector<Stop> out;
        const char* v = fsw::DevSwitch("FSW_DEV_HOLD");
        for (Stop at; v && std::sscanf(v, "%d:%lf", &at.tick, &at.seconds) == 2;) {
            out.push_back(at);
            v = std::strchr(v, ',');
            if (v) ++v;
        }
        return out;
    }();
    static const auto variants = [] {
        std::vector<uint32_t> out{0};
        const char* v = fsw::DevSwitch("FSW_DEV_AB");
        while (v && *v && out.size() < 11) {
            char* end = nullptr;
            out.push_back(uint32_t(std::strtoul(v, &end, 0)));
            v = *end == ',' ? end + 1 : nullptr;
        }
        return out;
    }();
    static const bool shots = fsw::DevSwitch("FSW_DEV_HOLD_SHOTS") != nullptr;
    const auto stop = std::find_if(stops.begin(), stops.end(), [&](const Stop& s) { return s.tick == tick; });
    if (stop == stops.end() || !fsw::stereo::enabled) return;
    using Clock = std::chrono::steady_clock;
    const auto until = Clock::now() + std::chrono::duration<double>(stop->seconds);
    static const float pose = [] { const char* v = fsw::DevSwitch("FSW_DEV_HOLD_POSE"); return v ? float(std::atof(v)) : 1.f; }();
    fsw::vkgs::setPoseFraction(pose);
    for (size_t turn = 0; Clock::now() < until && !gQuit; ++turn) {
        const size_t variant = turn % variants.size();
        fsw::vk::devSwitches = variants[variant];
        // (the first frames after a change still wait for the other variant's)
        fsw::vk::measureCosts(-1);
        for (int i = 0; i < 12 && !gQuit; ++i) gQuit = !fsw::vk::frame(nullptr);
        if (shots && turn < variants.size()) {
            char name[64];
            std::snprintf(name, sizeof name, "hold%d-%x", tick, variants[variant]);
            fsw::vk::saveEyes(fsw::pathToUtf8(gArgs.logFile.parent_path() / name).c_str());  // (beside the log)
            for (int i = 0; i < 3 && !gQuit; ++i) gQuit = !fsw::vk::frame(nullptr);
        }
        fsw::vk::measureCosts(int(variant) + 1);
        for (const auto next = Clock::now() + std::chrono::seconds(1); Clock::now() < next && !gQuit;)
            gQuit = !fsw::vk::frame(nullptr);
    }
    fsw::vk::devSwitches = fsw::vk::devStart;
    for (size_t i = 0; i < variants.size(); ++i) {
        char label[64];
        std::snprintf(label, sizeof label, "hold %d variant 0x%x", tick, variants[i]);
        fsw::vk::reportCosts(int(i) + 1, label);
    }
    fsw::vk::measureCosts(0);
    gPacer.Resync();
    gSkipNext = false;
}

// FSW_DEV_COMPARE=FROM:TO:STEP:M[:N] (development, headset sessions): every STEPth of the mission's ticks between them the picture
// is drawn twice from where the head is, as it is and with the renderer variant M (as above), and the two are compared. The
// pictures lie at different moments between the last two ticks. One that differs is counted in the log and saved, unless
// the first one drawn again differs as well. In between the game runs as with FSW_DEV_SKIP. N: so many pictures at each of
// these ticks, the head a frame further on in each (FSW_DEV_XR_HEAD=quick; the log's frame F again: quick=F).
// FROM:TO:STEP:sum[:N]: the pictures' checksums go into the log instead, for two programs or two sets of start switches (with
// FSW_DEV_XR_RATE they draw the same pictures). Those of the ticks TICK,TICK,.. in FSW_DEV_COMPARE_KEEP are saved.
uint64_t checksum(const std::vector<uint8_t>& bytes) {
    uint64_t sum = bytes.size();
    for (size_t i = 0; i + 8 <= bytes.size(); i += 8) {
        uint64_t eight;
        std::memcpy(&eight, &bytes[i], 8);
        sum = (sum ^ eight) * 0x9e3779b97f4a7c15u;
        sum ^= sum >> 29;
    }
    return sum;
}
void compare(int tick) {
    static const auto what = [] {
        struct { int from = 0, to = -1, step = 1, heads = 1; unsigned variant = 0; bool sum = false; std::string keep; } w;
        if (const char* v = fsw::DevSwitch("FSW_DEV_COMPARE")) {
            char text[16] = "";
            std::sscanf(v, "%d:%d:%d:%15[^:]:%d", &w.from, &w.to, &w.step, text, &w.heads);
            w.sum = !std::strcmp(text, "sum");
            w.variant = unsigned(std::strtoul(text, nullptr, 0));
        }
        if (const char* v = fsw::DevSwitch("FSW_DEV_COMPARE_KEEP")) w.keep = "," + std::string(v) + ",";
        return w;
    }();
    if (tick < what.from || tick > what.to || !fsw::stereo::enabled) return;
    constexpr int kAlive = 6;  // ticks with their pictures before each comparison
    const int past = (tick - what.from) % what.step;
    if (past) {
        if (gMissionSkip && what.step - past <= kAlive) gMissionSkip = false, gPacer.Resync();
        return;
    }
    static int pictures = 0, eyes = 0, different = 0, restless = 0, saved = 0;
    fsw::vkgs::setPoseFraction(float(tick / what.step % 8) / 7);
    const auto draw = [](unsigned variant, std::vector<uint8_t>& to) {
        fsw::vk::devSwitches = variant;
        to.clear();
        fsw::vk::copyEyes(&to);
        gQuit = gQuit || !fsw::vk::frame(nullptr);
        fsw::vk::copyEyes(nullptr);  // (no picture was drawn)
    };
    const auto save = [](unsigned variant, const std::string& name) {
        fsw::vk::devSwitches = variant;
        fsw::vk::saveEyes(fsw::pathToUtf8(gArgs.logFile.parent_path() / name).c_str());
        gQuit = gQuit || !fsw::vk::frame(nullptr);
    };
    for (int head = 0; head < what.heads && !gQuit; ++head) {
        if (head) {
            fsw::vk::devSwitches = fsw::vk::devStart;
            fsw::vk::measureCosts(0);  // (the head moves on)
            gQuit = !fsw::vk::frame(nullptr);
        }
        fsw::vk::measureCosts(-1);
        const int frame = fsw::vk::headsetFrames();
        const std::string of = what.heads > 1 ? "-" + std::to_string(frame) : "";
        std::vector<uint8_t> is, other, again;
        draw(fsw::vk::devStart, is);
        const auto& world = fsw::stereo::anchor;
        const bool both = world.scene && world.serial == fsw::render::GetDisplay().shownSerial();  // else the theatre screen
        ++pictures, eyes += both;
        if (what.sum) {
            fsw::log::print("picture %d%s: %016llx %d", tick, of.c_str(), static_cast<unsigned long long>(checksum(is)), both);
            if (what.keep.find("," + std::to_string(tick) + ",") != std::string::npos) save(fsw::vk::devStart, "sum" + std::to_string(tick) + of);
        } else draw(what.variant, other);
        if (!what.sum && is != other) {
            draw(fsw::vk::devStart, again);
            if (is != again) ++restless;
            else {
                size_t count = 0, first = 0;
                int most = 0;
                for (size_t i = 0; i + 4 <= std::min(is.size(), other.size()); i += 4) {
                    int by = 0;
                    for (size_t k = i; k < i + 3; ++k) by = std::max(by, std::abs(int(is[k]) - other[k]));
                    if (by && !count++) first = i / 4;
                    most = std::max(most, by);
                }
                ++different;
                fsw::log::print("compare %d: %zu pixels differ, at most by %d, the first is %zu of %zu, frame %d", tick, count, most, first, is.size() / 4,
                                frame);
                for (int i = 0; i < 2 && saved < 40 && !gQuit; ++i, ++saved) {
                    const unsigned variant = i ? what.variant : fsw::vk::devStart;
                    char name[64];
                    std::snprintf(name, sizeof name, "cmp%d-%x%s", tick, i ? variant : 0, of.c_str());
                    save(variant, name);
                }
            }
        }
        if (pictures % 100 == 0 || (tick + what.step > what.to && head + 1 == what.heads))
            fsw::log::print("compare: up to tick %d %d pictures, %d for both eyes, %d different, %d restless", tick, pictures, eyes, different, restless);
    }
    fsw::vk::devSwitches = fsw::vk::devStart;
    fsw::vk::measureCosts(0);
    gPacer.Resync();
    gSkipNext = false;
    gMissionSkip = what.step > 2 * kAlive;
}

void missionTick(int tick) {
    gSkip.mission(tick);
    fsw::profile::missionTick = tick;
    if (tick >= 0) hold(tick), compare(tick);
    if (tick >= 0) devTouches(true, tick);
    // a mission loaded: the replayed route's next `Mission` anchor
    if (tick < 0) {
        const int32_t shift = gReplaying ? gReplay.MissionStarted(MMI::BOLTVBlankCount) : 0;
        fsw::log::print("mission: loaded at VBlank %u (route moved by %d)", unsigned(MMI::BOLTVBlankCount), shift);
        return;
    }
    while (gDevShots.next < gDevShots.ticks.size() && gDevShots.ticks[gDevShots.next] < tick) ++gDevShots.next;
    if (gDevShots.next >= gDevShots.ticks.size() || gDevShots.ticks[gDevShots.next] != tick) return;
    ++gDevShots.next;
    screenshotNow(fsw::pathFromUtf8(gDevShots.prefix + "_t" + std::to_string(tick) + ".png"));
    fsw::log::print("dev shot: tick %d VBlank %u", tick, unsigned(MMI::BOLTVBlankCount));
}
// a script callback ran: the replayed route's next `Wait` anchor
void scriptCallback(const char* name) {
    if (!gReplaying || !gReplay.waitingFor(name)) return;
    const int32_t shift = gReplay.Reached(name, MMI::BOLTVBlankCount);
    fsw::log::print("route: %s at VBlank %u (route moved by %d)", name, unsigned(MMI::BOLTVBlankCount), shift);
}
void parseDevShots() {
    parseDevTouches();
    fsw::cycle::devTick = missionTick;
    fsw::cycle::devScript = scriptCallback;
    const char* spec = fsw::DevSwitch("FSW_DEV_SHOTS");
    const char* colon = spec ? std::strrchr(spec, ':') : nullptr;
    if (!colon) return;
    gDevShots.prefix.assign(spec, colon);
    for (const char* p = colon + 1; *p;) {
        char* end = nullptr;
        const long t = std::strtol(p, &end, 10);
        if (end == p) break;
        gDevShots.ticks.push_back(int(t));
        p = *end == ',' ? end + 1 : end;
    }
    std::sort(gDevShots.ticks.begin(), gDevShots.ticks.end());
}

// High refresh presentation (frame_pacer.h): the frames between two simulation ticks.
std::chrono::steady_clock::time_point gTickStart = std::chrono::steady_clock::now();
struct PresentCount {
    std::chrono::steady_clock::time_point since = std::chrono::steady_clock::now();
    long presents = 0, ticks = 0;
} gPresentCount;
// Developer runs (FSW_DEV_SUBFRAMES=N, headless): N presents per tick at the blends 1/N, 2/N .. 1, and with
// --screenshot-frame one picture of each (NAME_<VBlank>_s<k>.png), so the frames between ticks can be compared.
int devSubframes() {
    static const int n = [] {
        const char* v = fsw::DevSwitch("FSW_DEV_SUBFRAMES");
        return v ? std::clamp(std::atoi(v), 0, 16) : 0;
    }();
    return n;
}
// FSW_DEV_JUMPS=FROM:TO[:LENGTH:EVERY] (development, headless): for each VBlank between them (LENGTH of every EVERY, the others
// have no picture) the picture at the very start of its way is compared with the last one of the VBlank before
// (jump_search.h). Every place that differs goes to jumps.csv beside the log (VBlank, mission tick, the box, how many pixels,
// by how much, for how many ticks by now), and now and then as a picture: before, start, end.
struct JumpSearch {
    long from = 0, to = -1, length = 1, every = 1;
    JumpSearch() {
        const char* v = fsw::DevSwitch("FSW_DEV_JUMPS");
        if (const int n = v ? std::sscanf(v, "%ld:%ld:%ld:%ld", &from, &to, &length, &every) : 0; n != 2 && n != 4) to = -1;
        every = std::max(every, 1l);
    }
    bool on() const { return to >= from; }
    bool due(long frame) const {
        const long past = frame + 1 - from;  // (the picture before the first one is needed, too)
        return past >= 0 && frame <= to && (every == 1 || past % every <= length);
    }
    // false: the display failed
    bool pictures(ImDrawData* overlay, bool fresh, double& pendingMs) {
        const auto draw = [&](float fraction, std::vector<uint8_t>& picture) {
            fsw::vkgs::setPoseFraction(fraction);
            const bool ok = fsw::vk::frame(overlay, pendingMs);
            pendingMs = 0;
            return ok && fsw::vk::copyPicture(picture, &m_width, &m_height);
        };
        const long before = std::exchange(m_drawn, gFrames);
        std::vector<fsw::jumps::Spot> spots;
        if (fresh && before == gFrames - 1 && !m_last.empty()) {
            if (!draw(0, m_start)) return false;
            spots = fsw::jumps::Differences(m_last, m_start, m_width, m_height);
            fsw::jumps::Follow(spots, m_spots);
        }
        if (!draw(1, m_end)) return false;
        const fs::path beside = gArgs.logFile.parent_path();
        if (!spots.empty() && !m_table.is_open()) m_table.open(beside / "jumps.csv");
        for (const auto& s : spots)
            m_table << gFrames << ',' << fsw::profile::missionTick << ',' << s.x0 << ',' << s.y0 << ',' << s.x1 << ',' << s.y1 << ','
                    << s.pixels << ',' << s.most << ',' << s.run << '\n';
        for (const auto& s : spots) {
            const bool stays = s.run >= 4;
            long& saved = stays ? m_saved : m_savedOnce;
            if ((!stays && s.pixels < 1000) || gFrames - saved < 40) continue;
            saved = gFrames;
            int w = 0, h = 0;
            const auto picture = fsw::jumps::Beside({&m_last, &m_start, &m_end}, m_width, m_height, s, &w, &h);
            char name[96];
            std::snprintf(name, sizeof name, "%s%06ld-%d-%d.png", stays ? "jump" : "once", gFrames, fsw::profile::missionTick, s.pixels);
            stbi_write_png(fsw::pathToUtf8(beside / name).c_str(), w, h, 4, picture.data(), w * 4);
        }
        m_spots.swap(spots);
        m_last.swap(m_end);
        return true;
    }

private:
    int m_width = 0, m_height = 0;
    long m_saved = -1000, m_savedOnce = -1000, m_drawn = -1;
    std::vector<uint8_t> m_last, m_start, m_end;
    std::vector<fsw::jumps::Spot> m_spots;
    std::ofstream m_table;
};
JumpSearch& jumpSearch() {
    static JumpSearch search;
    return search;
}
uint32_t gInputVBlank = 0;  // the VBlank whose input was read last
// The display's refresh rate (Hz, 0 unknown), looked up again every few seconds (the window may move to another
// display; Android reports the rate it switched to after a request)
int displayRefresh() {
    static int refresh = 0;
    static auto checked = std::chrono::steady_clock::time_point{};
    const auto now = std::chrono::steady_clock::now();
    if (now - checked < std::chrono::seconds(2)) return refresh;
    checked = now;
    SDL_Window* window = fsw::window::handle();
    SDL_DisplayMode mode{};
    refresh = window && SDL_GetWindowDisplayMode(window, &mode) == 0 ? mode.refresh_rate : 0;
    if (window && refresh <= 0 && SDL_GetCurrentDisplayMode(std::max(0, SDL_GetWindowDisplayIndex(window)), &mode) == 0)
        refresh = mode.refresh_rate;
#ifdef __ANDROID__
    if (const int current = fsw::platform::currentRefresh(); current > 0) refresh = current;
#endif
    return refresh;
}
// The machine's own VBlank rate (settings / --sim-hz / a replay's); a co-op session may run a lower one.
int gOwnRate = 0;
bool betweenTicks(int simRate) {
    if (fsw::stereo::enabled && !gArgs.headless) return true;
    if (gArgs.headless) return devSubframes() > 1 || jumpSearch().on();
#ifdef __ANDROID__
    // A phone runs its panel at 60 Hz until asked: ask for the cap's rate (unlocked: the fastest) while smooth motion
    // can use it, else leave the choice to the system again.
    static int asked = -1;
    const int wish = ui::DisplayOptions().smooth && (gIni.fpsLimit <= 0 || gIni.fpsLimit > simRate) ? gIni.fpsLimit : -1;
    if (wish != asked) {
        asked = wish;
        fsw::platform::requestRefresh(wish);
    }
#endif
    // (a co-op session below this machine's own rate: its frames still come at the machine's own frame rate)
    return fsw::PresentsBetweenTicks(ui::DisplayOptions().smooth != 0, gIni.fpsLimit, gIni.vsync, displayRefresh(),
                                     simRate, gOwnRate);
}
void countPresents(int rate, int refresh) {
    ++gPresentCount.ticks;
    const auto now = std::chrono::steady_clock::now();
    const double elapsed = std::chrono::duration<double>(now - gPresentCount.since).count();
    if (elapsed >= 5) {
        fsw::log::print("presentation: %.2f frames/s, %.2f ticks/s (between ticks, display rate %d, refresh %d)",
                        gPresentCount.presents / elapsed, gPresentCount.ticks / elapsed, rate, refresh);
        gPresentCount = {now, 0, 0};
    }
}
// A headset sets the pace itself: the ticks that are due by the frame's time run before it is drawn. After a
// frame that took longer than a tick several run in a row, so the game keeps its speed (at most a tenth of a second goes
// by without a picture). Until then the frames follow each other without waiting for a tick. The tick for the next frame
// runs right after this one, while the runtime would only wait, so its time is not missing between the wait and the
// picture. False: no session runs.
bool presentToHeadset(ImDrawData* overlay, bool fresh, bool once, int simRate, double& pendingMs) {
    static int undrawn = 0;
    const double tick = 1.0 / simRate;
    // FSW_DEV_XR_RATE=N (development): N pictures for each second of the game, however long they take: the same ones in
    // every run, to be measured or compared
    static const int rate = fsw::DevSwitch("FSW_DEV_XR_RATE") ? std::atoi(fsw::DevSwitch("FSW_DEV_XR_RATE")) : 0;
    if (rate > 0) {
        static double at = 0;  // the next picture, in ticks since the last one
        if (once) at = 1 - 1e-6;
        for (; at < 1; at += double(simRate) / rate) {
            if (!fsw::vk::nextHeadsetFrame()) return false;
            fsw::vkgs::setPoseFraction(fresh ? float(at) : 1.0f);
            if (!fsw::vk::frame(overlay, pendingMs)) return gQuit = true;
            pendingMs = 0;
            ++gPresentCount.presents;
        }
        --at;
        return true;
    }
    const double due = std::chrono::duration<double>(gPacer.Upcoming(simRate).time_since_epoch()).count();
    for (bool drawn = false;; drawn = true) {
        const double time = fsw::vk::nextHeadsetFrame();
        if (!time) return drawn;
        if (time >= due && (drawn || undrawn < std::max(1, simRate / 10)) && !(once && !drawn)) {
            undrawn = drawn ? 0 : undrawn + 1;
            return true;
        }
        fsw::vkgs::setPoseFraction(fresh ? float(std::clamp((time - due) / tick + 1, 0.0, 1.0)) : 1.0f);
        if (!fsw::vk::frame(overlay, pendingMs)) { gQuit = true; return true; }
        pendingMs = 0;
        undrawn = 0;
        ++gPresentCount.presents;
        if (once || time + fsw::vk::headsetRefresh() >= due) return true;
    }
}
// (true: a headset set the pace)
bool presentBetweenTicks(ImDrawData* overlay, bool fresh, bool skip, int simRate, double& pendingMs) {
    using Clock = std::chrono::steady_clock;
    if (gArgs.headless && jumpSearch().on()) {
        if (!skip && !jumpSearch().pictures(overlay, fresh, pendingMs)) gQuit = true;
        return false;
    }
    if (gArgs.headless) {
        const int n = devSubframes();
        const bool shots = !gArgs.screenshot.empty() &&
                           std::find(gArgs.screenshotFrames.begin(), gArgs.screenshotFrames.end(), gFrames) !=
                               gArgs.screenshotFrames.end();
        for (int k = 1; k <= n; ++k) {
            fsw::vkgs::setPoseFraction(fresh ? float(k) / float(n) : 1.0f);
            if (!fsw::vk::frame(overlay, pendingMs)) { gQuit = true; return false; }
            pendingMs = 0;
            if (shots && k < n) {
                fs::path file = gArgs.screenshot;
                file.replace_filename(fsw::pathFromUtf8(fsw::pathToUtf8(file.stem()) + "_" + std::to_string(gFrames) +
                                                        "_s" + std::to_string(k) + fsw::pathToUtf8(file.extension())));
                screenshotNow(file);
            }
        }
        return false;
    }
    auto seconds = [](Clock::time_point t) { return std::chrono::duration<double>(t.time_since_epoch()).count(); };
    const int refresh = displayRefresh();
    const int rate = fsw::stereo::enabled ? 0 : fsw::PresentRate(gIni.fpsLimit, gIni.vsync, refresh);
    static fsw::PresentationSlots slots;
    if (rate > 0) slots.begin(rate, simRate);
    if (skip) {
        ++gPresentCount.ticks;
        return false;
    }
    if (fsw::stereo::enabled && presentToHeadset(overlay, fresh, gMissionSkip, simRate, pendingMs)) {
        countPresents(rate, refresh);
        return true;
    }
    const auto due = gPacer.Upcoming(simRate);
    const auto tick = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / simRate));
    static fsw::TickWindow window;
    window.begin(seconds(gTickStart), seconds(due), 1.0 / simRate);
    for (;;) {
        const auto start = Clock::now();
        double alpha;
        Clock::time_point deadline{};
        if (rate > 0) {
            // Anchor to the simulation schedule. A slow update or a blocking FIFO acquire
            // uses up some of this frame's budget, without changing its sample time.
            alpha = slots.take(std::chrono::duration<double>(start - (due - tick)).count() * simRate);
            if (!alpha) break;
            deadline = due - std::chrono::duration_cast<Clock::duration>(tick * (1 - alpha));
        } else {
            if (!window.more(seconds(start))) break;
            alpha = window.fraction(seconds(start));
        }
        fsw::vkgs::setPoseFraction(fresh ? float(alpha) : 1.0f);
        if (!fsw::vk::frame(overlay, pendingMs, deadline)) { gQuit = true; break; }
        pendingMs = 0;
        if (!rate) window.presented(std::chrono::duration<double>(Clock::now() - start).count());
        ++gPresentCount.presents;
    }
    countPresents(rate, refresh);
    return false;
}

// The player's own game signs in to WarriorSpy by itself (network/sign_in.h); a recorded or measured run never does.
void beginSignIn() {
    bool own = !gReplaying && !gArgs.headless && gArgs.record.empty() && gArgs.frames <= 0 && !fsw::cycle::shell;
#ifdef FSW_WARRIORSPY_DEV_SERVER
    if (fsw::DevSwitch("FSW_DEV_SIGNIN")) own = true;  // (pictures and tests against a private server)
#endif
    if (!own || gArgs.settings.empty()) return;
    fsw::warriorspy::SignIn::get().begin(gArgs.settings.parent_path() / fsw::warriorspy::accountsFile);
}

// One VBlank: the platform's side of MMI::WaitVSync.
bool platformFrame() {
    if (gQuit || gStopped) return false;
    fsw::standstill::at("the network");
    ui::TickOnline();
    fsw::standstill::at("window events");
    const bool hasWindow = fsw::window::handle() != nullptr;
    if (hasWindow) {
        SDL_Event e;
        int ww = 1, wh = 1, dw = 1, dh = 1;
        SDL_GetWindowSize(fsw::window::handle(), &ww, &wh);
        fsw::window::drawableSize(&dw, &dh);
        const float scale = ww > 0 ? float(dw) / float(ww) : 1.0f;
        const uint32_t field = gReplaying ? 0 : ui::kbm::TypingField();
        const auto screen = ui::kbm::ScreenField();
        fsw::pad::setTyping(field, field && !fsw::stereo::enabled ? &screen : nullptr);
        ui::kbm::SetScreenKeyboard(fsw::keyboard::shown());
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) gQuit = true;
            // (Android: an app in the background is killed without a shutdown, so keep the pipelines made so far)
            if (e.type == SDL_APP_WILLENTERBACKGROUND || e.type == SDL_APP_TERMINATING) fsw::vkgs::flushPipelineCache();
            if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                const int alt = e.key.keysym.mod & KMOD_LALT ? SDL_SCANCODE_LALT : e.key.keysym.mod & KMOD_RALT ? SDL_SCANCODE_RALT : 0;
                using fsw::game::kbm::PortKey;
                switch (fsw::game::kbm::PortKeyFor(e.key.keysym.scancode, alt, ui::RebindWaiting() != 0)) {
                case PortKey::DebugMenu: fsw::overlay::setVisible(!fsw::overlay::visible()); break;
                case PortKey::Screenshot: {
                    char name[64];
                    std::snprintf(name, sizeof name, "fsw_%06ld.png", gFrames);
                    screenshotNow(fsw::userDataDir("FSWLauncher") / "screenshots" / name);
                    break;
                }
                case PortKey::Fullscreen: fsw::window::toggleFullscreen(); break;
                case PortKey::None: break;
                }
            }
            if (fsw::window::handleEvent(e)) {
                fsw::window::drawableSize(&dw, &dh);
                fsw::vk::resize(dw, dh);
            }
            fsw::overlay::handleEvent(e, scale);
            if (fsw::touch::handleEvent(e, ww, wh)) continue;  // QoL (Android): the touch controls (touch_ui.h)
            fsw::pad::handleEvent(e);
        }
    }
    fsw::standstill::at("input");
    // input of this VBlank -> the pad layer's read buffers
    const uint32_t vblank = gInputVBlank = MMI::BOLTVBlankCount;
    // QoL: in a mission with the HUD taking input (no pause menu) the keyboard / mouse bindings
    // (game/kbm_input.h) make pad 1 instead of the platform's fixed keyboard pad. A question in the mission (a save point)
    // pauses nothing, but it is a menu.
    const fsw::game::CHUDCmd* hud = fsw::game::CHUDCmd::Get();
    const bool missionHud = g_IsInShell == 0 && hud->state && (hud->flags & 1) && !MissionHandler::IsPaused() && !MenuManager()->IsActive();
    fsw::game::kbm::SetMissionHud(missionHud);
    using fsw::pad::Assignment;
    fsw::pad::assign(!fsw::coop::Split() ? Assignment::Active :
                     fsw::coop::controllers == fsw::coop::Controllers::Keyboard ? Assignment::Keyboard :
                     fsw::coop::controllers == fsw::coop::Controllers::Swapped ? Assignment::Swapped : Assignment::TwoPads);
    for (int player = 0; player < fsw::input::kPorts; ++player)
        fsw::pad::setButtonMap(fsw::game::kbm::PlayerButtonMap(player), player);
    fsw::input::InputFrame in;
    if (gReplaying) in = gReplay.at(vblank);
    else if (hasWindow) in = fsw::pad::poll(fsw::window::hasFocus() && !missionHud);
    if (auto text = fsw::pad::typed(); !fsw::overlay::visible()) ui::kbm::SetTyped(std::move(text));
    in.pad[0].connected = true;  // the keyboard is always pad 1 on a PC
    if (fsw::cycle::shell && !fsw::cycle::scriptedMenus && !(fsw::cycle::scriptedOrders && missionHud) &&
        gFrames % 8 == 2)
        in.pad[0].buttons = fsw::input::kCross;
    if (fsw::cycle::shell && fsw::coop::Split()) in.pad[1].connected = true;
    int ww = 0, wh = 0, tw = 0, th = 0;
    fsw::vk::targetSize(&tw, &th);
    fsw::sharpfonts::SetOutputHeight(th);  // the sharp fonts' scale (a resize rebuilds their atlases)
    if (hasWindow) SDL_GetWindowSize(fsw::window::handle(), &ww, &wh);
    else ww = tw, wh = th;  // headless (a replayed route): the pointer in target pixels
    // QoL (Android): the touch controls make pad 1's buttons / sticks (recorded with the frame) and the menus' mouse
    // while touch is the device in use; a replay brings its own input
    if (fsw::game::DevPupil::Pad() && fsw::game::hands::Work(fsw::game::DevPupil::Wish(), in, ww, wh, fsw::touch::push)) {
        SDL_Event key{};
        key.key.keysym.scancode = SDL_SCANCODE_F13;
        for (const auto type : {SDL_KEYDOWN, SDL_KEYUP}) key.type = type, fsw::pad::handleEvent(key);
    }
    gTouchWinW = ww, gTouchWinH = wh;
    devTouches(false, long(vblank));
    {
        auto touches = fsw::touch::take();
        using namespace fsw;
        xr::resting=g_IsInShell || MenuManager()->IsActive();
        const bool theatre=stereo::enabled && !gReplaying && xr::resting;
        // In a headset a hand or a controller is the finger on the menus' screen.
        static bool pointing=false, byHand=false;
        if (stereo::enabled && !gReplaying) {
            // The words are for what the player used last.
            const auto& s=xr::sample();
            const auto held=[&](int i) { return s.hand[i].valid && !s.hand[i].tracked; };
            const auto bare=[&](int i) { return s.hand[i].valid && s.hand[i].tracked; };
            const bool controller=held(0) || held(1);
            const bool sticks=std::any_of(std::begin(s.sticks),std::end(s.sticks),[](float v) { return std::abs(v)>.5f; });
            if (s.buttons || sticks) byHand=false;
            else if ((bare(0) && (!controller || s.hand[0].press)) || (bare(1) && (!controller || s.hand[1].press))) byHand=true;
            else if (controller && !bare(0) && !bare(1)) byHand=false;
            else if (!controller && (xr::options.hands || std::getenv("FSW_VR_HANDS"))) byHand=true;
        }
        if (theatre) {
            const auto& s=xr::sample();
            const bool sticks=std::any_of(std::begin(s.sticks),std::end(s.sticks),[](float v) { return std::abs(v)>.5f; });
            xr::handMenu=byHand;
            pointing|=s.hand[0].valid || s.hand[1].valid;
            const auto layout=render::ComputeFrameLayout(tw,th);
            const auto place=[&](scene::Vec3 at) {
                return scene::Vec3{(layout.rectX+at.x*layout.rectW)*ww/std::max(tw,1),(layout.rectY+at.y*layout.rectH)*wh/std::max(th,1),0};
            };
            auto& ray=xr::menuRay;
            const bool down=ray.down;
            ray.update(s,sticks || (s.buttons & ~(input::kCross|input::kL1)),[&](scene::Vec3 at, bool hand, bool on) {
                const auto p=place(at);
                return ui::kbm::TakesFinger(p.x,p.y,ww,wh,tw,th,hand,on);
            });
            touches.clear();
            if (ray.visible || down) {
                const auto p=place(ray.hit);
                in.kbm.hasMousePosition=ray.visible;
                in.kbm.mouseX=int(p.x);
                in.kbm.mouseY=int(p.y);
                if (ray.down || down)
                    touches.push_back({!down ? touch::Phase::Down : ray.down ? touch::Phase::Move : touch::Phase::Up,0,p.x,p.y});
            }
        } else {
            xr::handMenu=pointing=false;
            xr::menuRay={};
        }
        if (stereo::enabled && !gReplaying) xr::report(theatre);
        ui::touch::Frame(stereo::enabled ? pointing : !gReplaying && touch::enabled() && pad::touchActive(), touches, in,
                         ww, wh, tw, th, 1.0f / float(MMI::VBlankRate()));
        if (stereo::enabled) menutext::SetTouch(false);  // (fingers there, but not that screen's words)
        menutext::SetHeadset(!stereo::enabled ? menutext::Headset::None : byHand ? menutext::Headset::Hands : menutext::Headset::Controllers);
    }
    if (static const char* pupil = fsw::DevSwitch("FSW_DEV_XR_PUPIL"); pupil && fsw::stereo::enabled && !gReplaying && !gMissionSkip) {
        static fsw::xr::Pupil player(pupil);
        player.tick(missionHud ? hud : nullptr);
    }
    // (development: a pad's own pupil has his pad to himself)
    if (fsw::stereo::enabled && !gReplaying && !fsw::game::DevPupil::Pad()) {
        const int mode = !missionHud ? 0 : hud->state == &fsw::game::CHUDGPSState::s_Instance ? 3 :
                         fsw::game::CTargetCursor::Get()->active ? 2 : 1;
        in.rifle = fsw::xr::rifleControl.update(fsw::xr::sample(),
            missionHud && mode!=3 && fsw::stereo::anchor.scene && !fsw::stereo::chase &&
            fsw::xr::displaySample.focused && (!fsw::coop::Active() || fsw::coop::PartnerRifle()),
            mode>0 && !fsw::xr::binoculars.held && fsw::xr::magnification<=1 && fsw::game::rifle::carried(),mode>0 && fsw::game::rifle::enabled(),fsw::game::rifle::rounds());
        if (fsw::xr::rifleControl.raised) in.rifle = fsw::game::rifle::aimed(in.rifle,fsw::xr::rifleControl.direction);
        else fsw::game::rifle::shown.weapon = nullptr;
        fsw::xr::rifleControl.refused |= !fsw::game::rifle::clear(in.rifle);
        fsw::xr::apply(in.pad[0], mode, 1.f / MMI::VBlankRate());
        if (auto& drag=fsw::xr::receiver.drag; mode==3) {
            fsw::game::CHUDGPSManager::Get()->ForTeam(hud->GetCurrTeam()).Drag(drag);
            drag={};
        }
        // Nobody sees or steers: the pause menu opens, as with a press of Start. With a partner the game goes on.
        if (missionHud && !fsw::coop::Active() && fsw::xr::left() && vblank % 32 < 4) in.pad[0].buttons |= fsw::input::kStart;
        if (fsw::coop::Active()) {
            const auto& s = fsw::xr::sample();
            fsw::coop::Presence pose;
            // The first mission tick can still have a theatre sample without a world reference.
            if (s.focused && fsw::xr::displaySample.focused && missionHud && fsw::stereo::anchor.scene) {
                pose.team = hud->GetCurrTeam();
                if (fsw::coop::PartnerArms() && hud->viewed) pose.role=hud->GetUIRole(hud->viewed);
                for (int i=0;i<3;++i) {
                    if (i && !s.hand[i-1].valid) continue;
                    const auto& m = i ? s.hand[i-1].grip : s.head;
                    const auto& dir = i ? s.hand[i-1].aim : s.head;
                    if (pose.role) {
                        auto grip=Mul(m,s.reference);
                        auto& part=pose.part[i];
                        part.offset=grip.Translation()-fsw::stereo::anchor.origin;
                        part.forward=grip.Row(2)*-1;
                        part.up=grip.Row(1);
                        if (i) {
                            auto& hand=s.hand[i-1];
                            if (hand.tracked) {
                                part.forward=Normalize(TransformVector(hand.joints[12]-hand.joints[1],s.reference));
                                auto edge=TransformVector(hand.joints[7]-hand.joints[22],s.reference);
                                part.up=Normalize(edge-part.forward*Dot(edge,part.forward));
                                if (fsw::coop::PartnerFingers()) {
                                    bool valid=true;
                                    for (int k=0;k<15;++k) {
                                        int j=2+5*(k/3)+k%3;
                                        auto delta=hand.joints[j+1]-hand.joints[j];
                                        if (Dot(delta,delta)<1e-8f) { valid=false; break; }
                                        pose.direction[i-1][k]=Normalize(TransformVector(delta,s.reference));
                                    }
                                    if (valid) pose.fingers|=1u<<i;
                                }
                            } else part.offset=part.offset-part.forward*.065f;
                        }
                    } else pose.part[i] = {m.Translation()-s.head.Translation(),dir.Row(2)*-1};
                    pose.mask |= 1u<<i;
                }
                // Keep head lean relative to the calibrated LOCAL origin, never send absolute room coordinates.
                const auto lean = TransformPoint(s.head.Translation(),s.reference)-fsw::stereo::anchor.origin;
                if (!pose.role) for (auto& m:pose.part) m.offset = m.offset + fsw::scene::Vec3{
                    Dot(lean,s.reference.Row(0)),lean.y,Dot(lean,s.reference.Row(2))};
            }
            fsw::coop::LocalPose(pose);
        }
        if (missionHud) in.point = fsw::xr::commands(in.pad[0], *hud, 1.f / MMI::VBlankRate());
        else {
            fsw::xr::rest();
            // (what he has learnt about his own rifle is kept when nobody plays)
            if (std::exchange(fsw::xr::lesson::ownRifle.news,false) && !gArgs.settings.empty())
                UIOptionsSaved(ui::SaveSettings(gArgs.settings,fsw::window::modeName(gIni.mode)));
        }
        if (missionHud) fsw::xr::look(in.pad[0], *hud, 1.f / MMI::VBlankRate());
        else fsw::xr::lookStick.rest();
    }
    fsw::game::rifle::sample(in.rifle);
    fsw::game::point::sample(in.point);
    {
        auto recorded = in;
        if (fsw::pad::typing())
            for (int shift : {SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT, SDL_SCANCODE_CAPSLOCK}) recorded.kbm.setKey(shift, false);
        gRecorder.add(vblank, recorded);  // (never what is typed into a field: poll() leaves those keys out)
    }
    if (missionHud) {
        auto view = fsw::render::Viewport{0, 0, ww, wh};
        if (fsw::coop::Split()) view = fsw::render::SplitViewport(ww, wh, fsw::coop::layout, false);
        fsw::game::kbm::MapToPad(fsw::game::kbm::Player(0), fsw::game::kbm::PlayerBindings(0), in.kbm,
                                 view.width, view.height, in.pad[0]);
    }
    ui::touch::AfterMapping();
    // Like DirectInput, keep relative motion for both camera and HUD pointer. Menus use the OS cursor.
    if (hasWindow && !gReplaying) {
        const bool focus = fsw::window::hasFocus();
        const bool hudMouse = missionHud && focus && fsw::game::kbm::KeyboardPointer();
        fsw::pad::setCapturedMouse(fsw::window::handle(), hudMouse, ww / 2, wh / 2);
        static bool grabbed = false;
        if (grabbed != hudMouse) {
            grabbed = hudMouse;
            SDL_SetWindowGrab(fsw::window::handle(), hudMouse ? SDL_TRUE : SDL_FALSE);
        }
    }
    // Options > Controls' pages (ui/bind_menu.h) own the whole input tick while a cell waits for its key or button, its
    // last one included. From the frame's input, so routes drive them too.
    static uint16_t capturedPadButtons = 0;
    const uint16_t buttons = in.pad[0].buttons;
    const bool rebinding = ui::RebindFrame(in, uint16_t(fsw::pad::physicalButtons(0) | fsw::pad::physicalButtons(1) |
                                                        (gReplaying ? buttons : 0)), ww, wh, tw, th);

    auto family = std::optional<fsw::input::ControllerFamily>{};
    if (hasWindow && !gReplaying) family = fsw::pad::lastInputFamily();
    else if (ui::touch::Active()) family = fsw::input::ControllerFamily::PlayStation;  // (headless touch captures)
    ui::kbm::SetDualSense(family == fsw::input::ControllerFamily::PlayStation && fsw::pad::activeDualSense());
    ui::kbm::SetFrame(in, ww, wh, tw, th, family, rebinding);
    capturedPadButtons &= buttons;
    if (rebinding) {
        capturedPadButtons |= buttons;
        for (auto& state : in.pad) {
            const bool connected = state.connected;
            state = {};
            state.connected = connected;
        }
    } else if (capturedPadButtons) {
        in.pad[0].buttons &= ~capturedPadButtons;
    }
    gLastInput = in;
    for (int port = 0; port < fsw::input::kPorts; ++port) {
        MMI::PS2PAD& pad = MMI::sPs2pads[port * 4];
        pad.ready = in.pad[port].connected;
        pad.curId = 7;
        pad.type = 4;
        fsw::input::BuildPs2PadData(in.pad[port], pad.data);
    }
    { fsw::profile::Scope timer(fsw::profile::Audio); soundFrame(); }
    fsw::standstill::at("the game's own work in the vertical blank");
    MMI::VSyncInterrupt();
    MMI::DoBackgroundChores();
    if (gWav.IsOpen() || !fsw::audio::isOpen() || gMissionSkip) {
        // Frame-synchronous sound (--audio-wav, no audio device, a mission's skipped part) follows the integer clock,
        // including 33 / 34 ms steps in a 30 Hz recording. Render after the
        // VBlank's sound commands. Without a device the mixer still has to run on the game's clock: its status checks
        // are what tell the voice layer that sounds and streams have ended.
        const size_t frames = size_t(MMI::VBlankStepMs()) * (fsw::audio::Mixer::kOutputRate / 1000);
        int16_t pcm[fsw::maxTickMs * (fsw::audio::Mixer::kOutputRate / 1000) * 2] = {};
        if (fsw::audio::Mixer* d = MMI::AudioMixer()) { fsw::profile::Scope timer(fsw::profile::Audio); renderAudio(*d, pcm, int(frames)); }
        if (gWav.IsOpen()) gWav.Write(pcm, frames * 2);
    }
    ++gFrames;

    const auto now = std::chrono::steady_clock::now();
    const float dt = std::chrono::duration<float>(now - gLastFrame).count();
    gLastFrame = now;
    fsw::vk::targetSize(&tw, &th);
    ImDrawData* overlay = fsw::overlay::build(dt, tw, th, overlayContent, nullptr);
    // Keep input, simulation and sound at the VBlank rate when presentation is capped.
    static uint64_t lastSerial = 0;
    const int simRate = MMI::VBlankRate();
    const bool between = betweenTicks(simRate);
    auto plan = between ? fsw::Presentation{} : presentation.tick(gArgs.headless ? gHeadlessFps : gIni.fpsLimit, simRate);
    // (catch_up: a VBlank that started behind the schedule presents no picture, between ticks either)
    const bool skip = gSkipNext || (gMissionSkip && !gSkip.pictureDue(MMI::BOLTVBlankCount)) || (jumpSearch().on() && !jumpSearch().due(gFrames));
    if (gMissionSkip) {
        plan.count = !skip;
        if (!skip) gSkip.picture = std::chrono::steady_clock::now();
    } else if (gSkipNext) {
        plan.count = 0;
        ++gSkipped;
        ++gSkippedLog;
    } else if (plan.count || between) {
        gSkipped = 0;
    }
    const uint64_t serial = fsw::render::GetDisplay().shownSerial();
    if (splash && serial != splashSerial) {
        fsw::render::Textures().destroy(splash);
        splash = 0;
    }
    // Accumulate work across skipped presents. Exclude both pacing waits
    // and the fence / WSI interval timed separately by the display.
    using Clock = std::chrono::steady_clock;
    static auto workStart = Clock::now();
    static double pendingMs = 0;
    pendingMs += std::chrono::duration<double, std::milli>(Clock::now() - workStart).count();
    fsw::sharpfonts::Flush();  // the sharp fonts' cache uploads, replaced atlases freed
    // (a new picture this tick: its presents blend from the one before; else the newest stays)
    const bool fresh = serial == lastSerial + 1;
    bool headset = false;
    if (between) {
        headset = presentBetweenTicks(overlay, fresh, skip, simRate, pendingMs);
    } else {
        for (int i = 0; i < plan.count; ++i) {
            fsw::vkgs::setPoseFraction(i == 0 && fresh ? plan.fraction : 1);
            if (!fsw::vk::frame(overlay, pendingMs)) { gQuit = true; break; }
            pendingMs = 0;
            if (i + 1 < plan.count) gPacer.Wait(plan.rate);
        }
    }
    lastSerial = serial;
    if (!gArgs.screenshot.empty() && gArgs.screenshotFrame >= 0 && gFrames == gArgs.screenshotFrame) screenshotNow(gArgs.screenshot);
    if (!gArgs.screenshot.empty() && std::find(gArgs.screenshotFrames.begin(), gArgs.screenshotFrames.end(), gFrames) !=
                                         gArgs.screenshotFrames.end()) {
        fs::path file = gArgs.screenshot;
        file.replace_filename(fsw::pathFromUtf8(fsw::pathToUtf8(file.stem()) + "_" + std::to_string(gFrames) +
                                                fsw::pathToUtf8(file.extension())));
        screenshotNow(file);
    }
    if (gArgs.frames >= 0 && gFrames >= gArgs.frames) gStopped = true;
    if (!gArgs.headless && !gUnpaced && !gMissionSkip) {
        using namespace std::chrono_literals;
        // The last present may coincide with the tick deadline. Absorb the time
        // spent inside the present call without moving every subsequent deadline.
        const auto halfTick = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(0.5 / simRate));
        fsw::standstill::at(nullptr);  // (the next tick's time)
        if (headset) gPacer.Step(simRate, false, 0, std::chrono::duration_cast<Clock::duration>(250ms));
        else gPacer.Wait(between ? simRate : plan.rate, false, 0,
                         gIni.catchUp || fsw::stereo::enabled ? std::chrono::duration_cast<Clock::duration>(250ms)
                                      : between ? halfTick : Clock::duration::zero());
        // (a headset's frames are left out by their own times, presentToHeadset)
        gSkipNext = gIni.catchUp && !fsw::stereo::enabled && gPacer.Lateness() > halfTick &&
                    gSkipped < std::max(1, simRate / 10);
        static long logFrom = gFrames;
        if (gFrames - logFrom >= 600) {
            if (gSkippedLog) fsw::log::print("pacing: %d of the last %ld VBlanks presented no picture (behind schedule)",
                                             gSkippedLog, gFrames - logFrom);
            gSkippedLog = 0;
            logFrom = gFrames;
        }
    }
    fsw::standstill::at("the game");
    workStart = Clock::now();
    gTickStart = workStart;
    return !gQuit && !gStopped;
}
}  // namespace

// The shaders are compiled before the game begins, never while it runs (vkgs::pipelinesReady). From the cache file that takes
// some milliseconds. On the first start, or after an update or with another driver, it takes seconds, and a page says so.
// Runs without a display do without (FSW_DEV_PIPELINES=1: they too). FSW_DEV_SHADER_PAGE=FILE: a picture of the page.
void prepareShaders(int language) {
    using namespace std::chrono_literals;
    if (gArgs.headless) {
        const char* v = fsw::DevSwitch("FSW_DEV_PIPELINES");
        while (v && !std::strcmp(v, "1") && !fsw::vkgs::pipelinesReady(1s)) {
        }
        return;
    }
    if (fsw::vkgs::pipelinesReady(250ms)) return;
    int width = 0, height = 0;
    fsw::vk::targetSize(&width, &height);
    ui::ShaderPage page(language, height);
    fsw::vkgs::setPoseFraction(1);
    for (bool shown = false; !gQuit && !fsw::vkgs::pipelinesReady(shown ? 0ms : 10ms);) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) gQuit = true;
            if (fsw::window::handleEvent(e)) {
                int w = 0, h = 0;
                fsw::window::drawableSize(&w, &h);
                fsw::vk::resize(w, h);
            }
            fsw::pad::handleEvent(e);  // (a controller that is there from the start)
        }
        const float done = fsw::vkgs::pipelinesDone();
        page.Draw(done);
        double work = 0;
        if (fsw::stereo::enabled) {
            shown = presentToHeadset(nullptr, false, true, MMI::VBlankRate(), work);
        } else {
            if (!fsw::vk::frame(nullptr, work)) gQuit = true;
            gPacer.Wait(60);
            shown = true;
        }
        static const char* file = fsw::DevSwitch("FSW_DEV_SHADER_PAGE");
        if (file && shown && done > 0.4f) screenshotNow(std::exchange(file, nullptr));
    }
}

int main(int argc, char** argv) {
#if defined(__GLIBC__)
    // Level import buffers go back to the system when they are freed. By default glibc raises this limit to the
    // largest block freed so far (up to 32 MiB) and keeps such blocks in the arena of whichever thread had them.
    mallopt(M_MMAP_THRESHOLD, 4 << 20);
#endif
#ifdef FSW_ASSET_TOOL
    if (const int r = fsw::modding::RunAssetTool(argc, argv); r >= 0) return r;  // --extract-assets / --rebuild-assets
#endif
    if (!parseArgs(argc, argv)) {
        usage(stderr);
        return 2;
    }
    fsw::log::setQuiet(gArgs.quiet);
    const fs::path logFile = gArgs.logFile.empty() ? fsw::userDataDir("FSWLauncher") / "logs" / "fsw.log" : gArgs.logFile;
    if (!fsw::log::open(logFile)) std::fprintf(stderr, "fsw: cannot write the log %s\n", fsw::pathToUtf8(logFile).c_str());
    if (std::getenv("FSW_PROFILE") || fsw::DevSwitch("FSW_DEV_STANDSTILL")) fsw::log::inBackground();
    fsw::log::print("fsw %s, data %s, log %s", FSW_VERSION_STRING, fsw::pathToUtf8(gArgs.data).c_str(), fsw::pathToUtf8(logFile).c_str());
    if (const char* v = std::getenv("FSW_PROFILE"); v && !std::strcmp(v, "instructions"))
        fsw::log::print("profile: %s", fsw::profile::countInstructions() ? "in millions of instructions" :
                                                                          "no instruction counter, in milliseconds");
    std::error_code ec;
    if (!fs::is_directory(gArgs.data, ec)) {
        fsw::log::print("fsw: the data folder %s does not exist", fsw::pathToUtf8(gArgs.data).c_str());
        return 3;
    }
    if (!fs::exists(gArgs.data / "fsw_install.ini", ec))
        fsw::log::print("fsw: %s has no install marker (fsw_install.ini): the launcher's install was not finished",
                        fsw::pathToUtf8(gArgs.data).c_str());
    const bool settingsRead = loadIni(gArgs.settings);
    // QoL: the mouse look of the picture being made (game/late_camera.h). A replayed route keeps to its own frames;
    // with FSW_DEV_SUBFRAMES its next motion comes in evenly between them, as a mouse's would.
    fsw::render::blend::late.place = [](float t) {
        std::array<int, 2> motion{};
        if (gReplaying && devSubframes() > 1) {
            const auto now = gReplay.at(gInputVBlank).kbm, next = gReplay.at(gInputVBlank + 1).kbm;
            motion = {int(float(next.mouseX - now.mouseX) * t), int(float(next.mouseY - now.mouseY) * t)};
        } else if (!gReplaying && !gArgs.headless && fsw::window::handle()) {
            motion = fsw::pad::freshMotion();
        }
        fsw::game::late::Prepare(t, motion[0], motion[1]);
    };
#ifdef FSW_WARRIORSPY_DEV_SERVER
    if (const char* v = std::getenv("FSW_WARRIORSPY_HOST")) fsw::warriorspy::host = v;
    if (const char* v = std::getenv("FSW_WARRIORSPY_KEY")) fsw::warriorspy::serverKey = v;
    if (fsw::warriorspy::host.empty()) fsw::warriorspy::host = fsw::warriorspy::defaultHost;
    if (fsw::warriorspy::host != fsw::warriorspy::defaultHost)
        fsw::log::print("WarriorSpy: development server %s", fsw::warriorspy::host.c_str());
#endif
    ui::kbm::SetPromptStyle(gIni.prompts);
    // The Online menu's Open Link (ui/discord_menu.h): the desktop's default handler / Android's ACTION_VIEW
    ui::discord::SetLinkOpener(fsw::platform::openUrl);
    if (!gArgs.replay.empty()) {
        if (!gReplay.open(gArgs.replay)) {
            fsw::log::print("fsw: cannot read the replay %s", fsw::pathToUtf8(gArgs.replay).c_str());
            return 2;
        }
        gReplaying = true;
        fsw::log::print("replay: %s, %zu records up to VBlank %u at %d Hz", fsw::pathToUtf8(gArgs.replay).c_str(),
                        gReplay.records(), gReplay.lastFrame(), gReplay.vblankRate());
    }
    // The VBlank rate: a replay's own (its frame numbers count those VBlanks), else --sim-hz, else the settings.
    {
        int rate = gArgs.simHz ? gArgs.simHz : gIni.simHz;
        if (gReplaying) {
            if (gArgs.simHz && gArgs.simHz != gReplay.vblankRate())
                fsw::log::print("fsw: --sim-hz %d ignored: the replay was recorded at %d Hz", gArgs.simHz, gReplay.vblankRate());
            rate = gReplay.vblankRate();
        }
        MMI::SetVBlankRate(rate);
        gOwnRate = rate;
        fsw::log::print("simulation: %d Hz VBlank (%s timing)", MMI::VBlankRate(), MMI::VBlankRate() == 30 ? "Vita" : MMI::VBlankRate() == 60 ? "NTSC" : "PAL");
    }
    if (!gArgs.record.empty()) {
        if (!gRecorder.open(gArgs.record, MMI::VBlankRate(), gArgs.vr || gReplaying)) {
            fsw::log::print("fsw: cannot write the recording %s", fsw::pathToUtf8(gArgs.record).c_str());
            return 2;
        }
        fsw::log::print("record: %s", fsw::pathToUtf8(gArgs.record).c_str());
    }

    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
#ifdef __ANDROID__
    // The touch controls take the fingers themselves (platform/touch_input.h, ui/touch_ui.h): no mouse made from
    // them; the back button / gesture reaches the game (as Escape) instead of closing the activity.
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
#endif
    if (SDL_Init(0) != 0) {
        fsw::log::print("fsw: SDL_Init failed: %s", SDL_GetError());
        return 4;
    }
#ifdef __ANDROID__
    gIni.mode = fsw::window::Mode::Borderless;
    gIni.width = gIni.height = 0;
#endif
    int targetW = gArgs.width ? gArgs.width : 1280, targetH = gArgs.height ? gArgs.height : 720;
    if (!gArgs.headless) {
        fsw::window::Options wo;
        wo.mode = gArgs.windowMode.empty() ? gIni.mode : fsw::window::modeFromString(gArgs.windowMode, gIni.mode);
        wo.width = gArgs.width ? gArgs.width : gIni.width;
        wo.height = gArgs.height ? gArgs.height : gIni.height;
        wo.hidden = gArgs.hidden;
        if (!fsw::window::open(wo)) return 4;
        fsw::pad::init();
        MMI::SetMotorOutput(fsw::pad::setMotors);
        ControllerReconnectManager::SetLostQuery(fsw::pad::controllerLost);
        fsw::audio::open(mixAudio, nullptr);
    }
    // FSW_DEV_PADLOST=N: controller 1 counts as unplugged from VBlank N (the reconnect panel and pause in a test run)
    if (const char* lost = fsw::DevSwitch("FSW_DEV_PADLOST"); lost && *lost) {
        static uint32_t from;
        from = uint32_t(std::strtoul(lost, nullptr, 10));
        ControllerReconnectManager::SetLostQuery([](int port) { return port == 0 && MMI::BOLTVBlankCount >= from; });
    }
    // Co-op voice chat's microphone, loudspeaker and push-to-talk key.
    // (Push to talk is a keyboard key: every pad button, R3 included, has a game action; pads and touch use open mic.)
    fsw::coop::voiceDevice = {fsw::audio::voice::openCapture, fsw::audio::voice::closeCapture,
                              fsw::audio::voice::readCapture, fsw::audio::voice::play,
                              [] {
                                  const char* key = ui::AudioOptions().voiceKey.c_str();
                                  return !fsw::pad::typing() && fsw::game::kbm::FreeKey(SDL_GetScancodeFromName(key)) &&
                                         fsw::audio::voice::keyHeld(key);
                              },
                              fsw::audio::voice::requestAccess};
#ifdef __ANDROID__
    // LAN co-op discovery receives broadcasts only under a Wi-Fi MulticastLock.
    fsw::lan::holdBroadcasts = fsw::platform::holdWifiMulticast;
    // Voice turned on in an earlier run: ask for the microphone now (no prompt once granted), not during a session.
    if (ui::AudioOptions().voice && fsw::coop::Voice::available()) fsw::audio::voice::requestAccess();
#endif
    fsw::vk::Options vo;
    vo.window = fsw::window::handle();
    vo.width = targetW;
    vo.height = targetH;
    vo.vsync = gIni.vsync;
    vo.vr = gArgs.vr;
    if (!fsw::vk::init(vo)) {
        fsw::log::print("fsw: no Vulkan display");
        return 4;
    }
    fsw::vkgs::setPipelineCache(fsw::userDataDir("FSWLauncher") / "cache" / "vk_pipelines.bin");
    fsw::vkgs::init();
    // (recorded routes count the VBlanks of the logo films)
    if (!gReplaying && gArgs.record.empty()) {
        gStartFilm = PlayStartFilm;
        fsw::vkgpu::setPipelineCache(fsw::userDataDir("FSWLauncher") / "cache" / "vk_film.bin");
        if (fsw::game::Options().startFilm == fsw::StartFilm::New) fsw::intro::PrepareReel();
    }
    if (fsw::stereo::enabled)
        fsw::vk::logHeadset(logFile.parent_path() / "headset.csv",
                            std::string("fsw ") + FSW_VERSION_STRING + ", " + fsw::vk::deviceName() + ", " + std::to_string(fsw::xr::preferences.refresh) +
                                " Hz asked for, smaller eyes " + (fsw::xr::preferences.dynamicEyes ? "allowed" : "not allowed"));
    {
        int tw = 0, th = 0;
        fsw::vk::targetSize(&tw, &th);
        fsw::sharpfonts::SetOutputHeight(th);  // the sharp fonts' scale (the first level load)
    }
    auto& video = ui::DisplayOptions();
    video.width = gIni.width;
    video.height = gIni.height;
    video.mode = int(gIni.mode);
    video.vsync = gIni.vsync;
    video.fps = gIni.fpsLimit;
    video.screen.native = {targetW, targetH};
    if (auto* window = fsw::window::handle()) {
        const int display = SDL_GetWindowDisplayIndex(window);
        SDL_DisplayMode mode{};
        if (SDL_GetDesktopDisplayMode(display, &mode) == 0 && mode.w > 0 && mode.h > 0)
            video.screen.native = {mode.w, mode.h};
        for (int i = 0; i < SDL_GetNumDisplayModes(display); ++i)
            if (SDL_GetDisplayMode(display, i, &mode) == 0) video.screen.modes.emplace_back(mode.w, mode.h);
    }
    if (!gIni.explicitHeight) video.internalHeight = video.defaultHeight(video.screen.native.second);
    video.internalHeight = video.screen.nearest(video.aspect, video.internalHeight, false).second;
    fsw::log::print("display: screen %dx%d, internal height %d (%s; 0 = the output's own)", video.screen.native.first,
                    video.screen.native.second, video.internalHeight, gIni.explicitHeight ? "fsw.ini" : "default");
    auto updateRenderer = [&video] {
        fsw::render::SetOutputAspect(fsw::display::ratios[video.aspect]);
        fsw::sharpfonts::SetSharp(video.sharpFonts != 0);
        fsw::vkgs::configure({video.brightness, video.tone, video.aa, video.anisotropy,
                              video.filter, video.fsr != 0, video.dynamic != 0, video.target, video.minimum,
                              2 - int(fsw::game::Options().textureDetail), video.ps2Picture != 0, video.internalHeight,
                              video.renderScale, gIni.separableFx, gIni.halfBloom});
    };
    updateRenderer();
    video.apply = [&video, updateRenderer] {
        updateRenderer();
        if (gIni.width != video.width || gIni.height != video.height || int(gIni.mode) != video.mode) {
            gIni.width = video.width;
            gIni.height = video.height;
            gIni.mode = fsw::window::Mode(video.mode);
            fsw::window::configure(gIni.mode, video.width, video.height);
        }
        gIni.fpsLimit = video.fps;
        fsw::vk::setVsync(gIni.vsync = video.vsync);
        if (gArgs.settings.empty()) return;
        const bool ok = ui::SaveSettings(gArgs.settings, fsw::window::modeName(fsw::window::Mode(video.mode)));
        fsw::log::print("options: %s %s", ok ? "saved" : "cannot write", gArgs.settings.string().c_str());
        UIOptionsSaved(ok);
    };
    if (!settingsRead) ui::SettingsUnread(fsw::window::modeName(gIni.mode));
    fsw::overlay::init();
    fsw::overlay::setVisible(gArgs.overlay);
    ui::kbm::SetAtlasLoader(fsw::prompts::atlas);
    fsw::maps::SetPack(fsw::MapPack());

    if (!gArgs.audioWav.empty()) {
        if (!gWav.Open(gArgs.audioWav, 2, fsw::audio::kSampleRate)) {
            fsw::log::print("fsw: cannot write %s", fsw::pathToUtf8(gArgs.audioWav).c_str());
            return 2;
        }
        fsw::log::print("audio: rendering to %s", fsw::pathToUtf8(gArgs.audioWav).c_str());
    }
    MMI::SetBOLTPath(gArgs.data);
    MMI::SetBootLogSink(bootLog);
    MMI::SetDisplayImageSink(displayImage);
    MMI::presentationDue = [] {
        auto preview = presentation;
        if (gMissionSkip) return gSkip.pictureDue(MMI::BOLTVBlankCount + 1);
        if (jumpSearch().on()) return jumpSearch().due(gFrames + 1);
        if (gArgs.headless && !gHeadlessFps) return true;
        const int cap = gArgs.headless ? gHeadlessFps : gIni.fpsLimit;
        return fsw::stereo::enabled || (!gSkipNext && preview.tick(cap, MMI::VBlankRate()).count != 0);
    };
    fsw::standstill::start();
    MMI::SetVSyncHook(platformFrame);

    // The language (no language menu): fsw.ini's language when the install has it, else the system's, else English
    // (ShellInit, PickLanguage).
    {
        const int preset = gIni.language == "system" ? 0 : LanguageFromCode(gIni.language);
        SetPresetLanguage(preset);
        SetSystemLanguage(systemLanguage());
        fsw::log::print("language: setting %s (%d), system %d", gIni.language.c_str(), preset, systemLanguage());
    }

#ifndef __vita__
    if (fsw::stereo::enabled) fsw::game::prop::begin(), fsw::game::grip::begin();
#endif
    if (const int wanted = LanguageFromCode(gIni.language); !gQuit) prepareShaders(wanted ? wanted : systemLanguage());

    if (!gArgs.saves.empty()) CProfileManager::SetSaveRoot(gArgs.saves);
    fsw::log::print("saves: %s", fsw::pathToUtf8(CProfileManager::SaveRoot()).c_str());
#ifdef FSW_LEVEL_CYCLER
    // (headless, or a hidden window: an online pair with the real presentation pacing)
    if (fsw::DevSwitch("FSW_DEV_CYCLE") && ((!gArgs.headless && !gArgs.hidden) || gArgs.saves.empty() || !fsw::cycle::Start()))
        return 2;
#endif
    parseDevShots();
    PreConstructorInit();
    SetGameOptions(SettingsGameOptions());
    beginSignIn();
    const BootResult boot = FswMain(nullptr);
    gSeam = boot.seam;
    if (boot.quit) fsw::log::print("boot: the platform stopped in the level (VBlank %u)", unsigned(MMI::BOLTVBlankCount));
    else fsw::log::print("boot: stopped at seam: %s (VBlank %u)", boot.seam.c_str(), unsigned(MMI::BOLTVBlankCount));
    // The original is inside the next step now (loading the front end) with the loading picture on screen; the port
    // keeps the frame clock, input and display running until the window closes or --frames ends.
    if (!boot.quit && !fsw::cycle::shell)
        while (platformFrame()) {
        }
    fsw::warriorspy::SignIn::get().end();
    if (!gArgs.screenshot.empty() && gArgs.screenshotFrame == -1) screenshotNow(gArgs.screenshot);
    fsw::log::print("fsw: exit after %ld frames%s", gFrames, gStopped ? " (--frames)" : "");
    gRecorder.close();
    if (gWav.IsOpen()) {
        fsw::log::print("audio: %llu frames written", (unsigned long long)(gWav.Samples() / 2));
        gWav.Close();
    }
    fsw::overlay::shutdown();
    fsw::vkgs::shutdown();
    fsw::vk::shutdown();
    fsw::audio::close();
    MMI::SetMotorOutput(nullptr);
    fsw::pad::shutdown();
    fsw::window::close();
    SDL_Quit();
    fsw::log::close();
#ifdef FSW_LEVEL_CYCLER
    if (fsw::cycle::shell && !fsw::cycle::Complete()) return 1;
#endif
    return 0;
}
