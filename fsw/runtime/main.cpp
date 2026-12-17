#include "main/cycle.h"
#include "platform/frame_profile.h"
#ifdef FSW_ASSET_TOOL
#include "modding/asset_tool.h"
#endif
#include "render/workers.h"
// fsw: the Full Spectrum Warrior runtime. The launcher starts it as `fsw --data <install> --settings <fsw.ini>`
// (launcher/README.md). It opens the platform (window, Vulkan display, pads, audio, the 50 Hz VBlank clock) and runs
// the original's boot chain (fsw/main/boot.h) until the first step that is not ported yet, then keeps the platform
// running with what the game put on the display (the loading picture) until the window is closed or --frames ends.
#include "ui/display_menu.h"
#include "ui/discord_menu.h"
#include "platform/open_url.h"
#include "render/frame_layout.h"
#include "game/dev_squad.h"
#include "network/warriorspy.h"
#include "game/objects.h"
#include <SDL.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "imgui.h"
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
#include "main/mission_handler.h"
#include "game/dev_protection.h"
#include "managers/cheat_code_manager.h"
#include "game/hud_cmd.h"
#include "game/kbm_bindings.h"
#include "game/kbm_input.h"
#include "game/pc_options.h"
#include "options_page.h"
#include "ui/ui_menu.h"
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
#include "platform/fs_util.h"
#include "platform/input_frame.h"
#include "platform/log.h"
#include "platform/pad.h"
#include "platform/touch_input.h"
#include "platform/prompt_atlas.h"
#include "platform/settings_ini.h"
#include "platform/vk_display.h"
#include "platform/vk_gs.h"
#include "import/ps2/gs_memory.h"
#include "render/display_list.h"
#include "platform/window.h"
#include "sound/sound_engine.h"
#include "ui/touch_ui.h"
#include "ui/ui_kbm.h"
#include "version.h"
#include "zero/input.h"

namespace fs = std::filesystem;

namespace {

struct Args {
    fs::path data, settings, record, replay, screenshot, logFile, saves;
    bool headless = false, hidden = false, overlay = false, quiet = false;
    int optionsPage = -1;      // --options-page: the PC options page open from the start (0 graphics, 1 keys)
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
#ifdef __ANDROID__
    bool catchUp = true;
#else
    bool catchUp = false;
#endif
    // [display] fx_separable, half_bloom (vkgs::VideoOptions): the lighter PC bloom / visibility blur. On by default on
    // Android (owner 2026-12-17; the Vita's defaults), off on the desktop; an explicit setting wins on both.
#ifdef __ANDROID__
    bool separableFx = true, halfBloom = true;
#else
    bool separableFx = false, halfBloom = false;
#endif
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
const bool gUnpaced = [] {
    const char* v = std::getenv("FSW_DEV_UNPACED");
    return v && *v && *v != '0';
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
                 "  --options-page TAB      open the PC options page from the start (0 graphics, 1 keyboard & mouse, 2 controller)\n"
                 "  --debug-overlay         show the developer overlay from the start (F1 toggles it)\n"
                 "  --log FILE              log file (default: <data folder>/FSWLauncher/logs/fsw.log)\n"
                 "  --quiet                 no log copy on stderr\n"
                 "  --audio-wav FILE        write the sound output (48 kHz stereo) to a WAV, 48000 / rate frames per VBlank\n"
                 "  --play-cue CUE[@N]      play a sound cue at VBlank N (name like Menu::x, or Bank:0xCRC)\n"
                 "  --music CUE[@N]         play a music cue as the shell starts its music (e.g. music::shell_music)\n"
                 "Keys: F1 overlay, F2 PC options, F12 screenshot, Alt+Enter fullscreen / window.\n",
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
        else if (a == "--options-page") { if (!(v = next("a tab"))) return false; gArgs.optionsPage = std::atoi(v); }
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

void loadIni(const fs::path& file) {
    if (file.empty()) return;
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        fsw::log::print("settings: %s not found: defaults", fsw::pathToUtf8(file).c_str());
        return;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    const fsw::ini::Document doc = fsw::ini::parse(ss.str());
    auto str = [&](const char* sec, const char* key, std::string& out) {
        if (const std::string* v = doc.find(sec, key)) out = *v;
    };
    auto num = [&](const char* sec, const char* key, int& out) {
        if (const std::string* v = doc.find(sec, key)) out = std::atoi(v->c_str());
    };
    str("game", "language", gIni.language);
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
    auto audio = [&](const char* key, int& field, int max) {
        if (doc.find("audio", key)) {
            num("audio", key, field);
            field = std::clamp(field, 0, max);
        }
    };
    audio("sound", a.sound, 100);
    audio("music", a.music, 100);
    audio("speech", a.speech, 100);
    audio("sound_type", a.soundType, 2);
    audio("subtitles", a.subtitles, 1);
    audio("quality", a.quality, 3);
    int mute = 0;
    audio("mute", mute, 1);
    a.mute = mute != 0;
    audio("voice", a.voice, 2);
    str("audio", "voice_key", a.voiceKey);
    a.publish(a.soundType);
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
    fsw::audio::Mixer* d = gArgs.audioWav.empty() ? MMI::AudioMixer() : nullptr;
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
    {
        int w, h;
        fsw::vk::targetSize(&w, &h);
        fsw::options_page::Draw(w, h);
    }
    if (!fsw::overlay::visible()) return;
    ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(760, 480), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("FSW debug (F1)")) {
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
    const char* spec = std::getenv("FSW_DEV_TOUCH_EVENTS");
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

void missionTick(int tick) {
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
    const char* spec = std::getenv("FSW_DEV_SHOTS");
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

// High refresh presentation (frame_pacer.h TickWindow): the frames between two simulation ticks.
fsw::FramePacer gPresentPacer;
std::chrono::steady_clock::time_point gTickStart = std::chrono::steady_clock::now();
struct PresentCount {
    std::chrono::steady_clock::time_point since = std::chrono::steady_clock::now();
    long presents = 0, ticks = 0;
} gPresentCount;
// Developer runs (FSW_DEV_SUBFRAMES=N, headless): N presents per tick at the blends 1/N, 2/N .. 1, and with
// --screenshot-frame one picture of each (NAME_<VBlank>_s<k>.png), so the frames between ticks can be compared.
int devSubframes() {
    static const int n = [] {
        const char* v = std::getenv("FSW_DEV_SUBFRAMES");
        return v ? std::clamp(std::atoi(v), 0, 16) : 0;
    }();
    return n;
}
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
    if (gArgs.headless) return devSubframes() > 1;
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
void presentBetweenTicks(ImDrawData* overlay, bool fresh, int simRate, double& pendingMs) {
    using Clock = std::chrono::steady_clock;
    if (gArgs.headless) {
        const int n = devSubframes();
        const bool shots = !gArgs.screenshot.empty() &&
                           std::find(gArgs.screenshotFrames.begin(), gArgs.screenshotFrames.end(), gFrames) !=
                               gArgs.screenshotFrames.end();
        for (int k = 1; k <= n; ++k) {
            fsw::vkgs::setPoseFraction(fresh ? float(k) / float(n) : 1.0f);
            if (!fsw::vk::frame(overlay, pendingMs)) { gQuit = true; return; }
            pendingMs = 0;
            if (shots && k < n) {
                fs::path file = gArgs.screenshot;
                file.replace_filename(fsw::pathFromUtf8(fsw::pathToUtf8(file.stem()) + "_" + std::to_string(gFrames) +
                                                        "_s" + std::to_string(k) + fsw::pathToUtf8(file.extension())));
                screenshotNow(file);
            }
        }
        return;
    }
    auto seconds = [](Clock::time_point t) { return std::chrono::duration<double>(t.time_since_epoch()).count(); };
    const int refresh = displayRefresh();
    const int rate = fsw::PresentRate(gIni.fpsLimit, gIni.vsync, refresh);
    // VSync at the display's own rate: the swap gates the presents (the timer runs 1 % fast, frame_pacer.h)
    const bool swapPaces = gIni.vsync && rate == (refresh > 0 ? refresh : 60);
    static fsw::TickWindow window;
    // Presents on a fixed grid of the rate (a slot that did not fit before the tick is presented as the tick's
    // first, the grid goes on: the rate on average); VSync at the display's rate instead lets the swap gate them.
    static Clock::time_point grid{};
    const auto step = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / std::max(rate, 1)));
    window.begin(seconds(gTickStart), seconds(gPacer.Upcoming(simRate)), 1.0 / simRate);
    for (;;) {
        const auto now = Clock::now();
        if (rate > 0 && !swapPaces && grid + step < now) grid = now;  // (more than a slot behind: a new grid)
        const auto slot = rate <= 0 ? now : swapPaces ? std::max(now, gPresentPacer.Upcoming(rate, true))
                                                       : std::max(now, grid);
        if (!window.more(seconds(slot))) break;
        if (rate > 0 && swapPaces && (window.presents() > 0 || seconds(slot) < window.due()))
            gPresentPacer.Wait(rate, true);
        else if (rate > 0) gPresentPacer.WaitUntil(slot);
        if (rate > 0) grid = std::max(grid, slot - step) + step;
        const auto start = Clock::now();
        fsw::vkgs::setPoseFraction(fresh ? float(window.fraction(seconds(start))) : 1.0f);
        if (!fsw::vk::frame(overlay, pendingMs)) { gQuit = true; break; }
        pendingMs = 0;
        window.presented(std::chrono::duration<double>(Clock::now() - start).count());
        ++gPresentCount.presents;
    }
    ++gPresentCount.ticks;
    const auto now = Clock::now();
    const double elapsed = std::chrono::duration<double>(now - gPresentCount.since).count();
    if (elapsed >= 5) {
        fsw::log::print("presentation: %.2f frames/s, %.2f ticks/s (between ticks, display rate %d, refresh %d)",
                        gPresentCount.presents / elapsed, gPresentCount.ticks / elapsed, rate, refresh);
        gPresentCount = {now, 0, 0};
    }
}

// One VBlank: the platform's side of MMI::WaitVSync.
bool platformFrame() {
    if (gQuit || gStopped) return false;
    const bool hasWindow = fsw::window::handle() != nullptr;
    bool optionsOwnInput = fsw::options_page::IsOpen();
    if (hasWindow) {
        SDL_Event e;
        int ww = 1, wh = 1, dw = 1, dh = 1;
        SDL_GetWindowSize(fsw::window::handle(), &ww, &wh);
        fsw::window::drawableSize(&dw, &dh);
        const float scale = ww > 0 ? float(dw) / float(ww) : 1.0f;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) gQuit = true;
            // (Android: an app in the background is killed without a shutdown, so keep the pipelines made so far)
            if (e.type == SDL_APP_WILLENTERBACKGROUND || e.type == SDL_APP_TERMINATING) fsw::vkgs::flushPipelineCache();
            if (fsw::options_page::HandleEvent(e)) {
                fsw::pad::noteKeyboardMouse();
                continue;
            }
            if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                if (e.key.keysym.sym == SDLK_F2) {
                    if (fsw::options_page::IsOpen()) fsw::options_page::Close();
                    else fsw::options_page::Open(0);
                }
                if (e.key.keysym.sym == SDLK_F1) fsw::overlay::setVisible(!fsw::overlay::visible());
                if (e.key.keysym.sym == SDLK_F12) {
                    char name[64];
                    std::snprintf(name, sizeof name, "fsw_%06ld.png", gFrames);
                    screenshotNow(fsw::userDataDir("FSWLauncher") / "screenshots" / name);
                }
                if (e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)) fsw::window::toggleFullscreen();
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
    // input of this VBlank -> the pad layer's read buffers
    const uint32_t vblank = MMI::BOLTVBlankCount;
    // QoL: in a mission with the HUD taking input (no pause menu, no options page) the keyboard / mouse bindings
    // (game/kbm_input.h) make pad 1 instead of the platform's fixed keyboard pad
    const fsw::game::CHUDCmd* hud = fsw::game::CHUDCmd::Get();
    const bool missionHud = g_IsInShell == 0 && hud->state && (hud->flags & 1) && !MissionHandler::IsPaused() &&
                            !fsw::options_page::IsOpen();
    fsw::game::kbm::SetMissionHud(missionHud);
    using fsw::pad::Assignment;
    fsw::pad::assign(!fsw::coop::Split() ? Assignment::Active :
                     fsw::coop::controllers == fsw::coop::Controllers::Keyboard ? Assignment::Keyboard :
                     fsw::coop::controllers == fsw::coop::Controllers::Swapped ? Assignment::Swapped : Assignment::TwoPads);
    for (int player = 0; player < fsw::input::kPorts; ++player)
        fsw::pad::setButtonMap(fsw::game::kbm::PlayerButtonMap(player), player);
    fsw::input::InputFrame in;
    if (gReplaying) in = gReplay.at(vblank);
    else if (hasWindow) in = fsw::pad::poll(fsw::window::hasFocus() && !missionHud && !fsw::options_page::IsOpen());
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
    gTouchWinW = ww, gTouchWinH = wh;
    devTouches(false, long(vblank));
    const std::vector<fsw::touch::Event> touches = fsw::touch::take();
    ui::touch::Frame(!gReplaying && fsw::touch::enabled() && fsw::pad::touchActive(), touches, in, ww, wh, tw, th,
                     1.0f / float(MMI::VBlankRate()));
    gRecorder.add(vblank, in);
    if (missionHud) {
        auto view = fsw::render::Viewport{0, 0, ww, wh};
        if (fsw::coop::Split()) view = fsw::render::SplitViewport(ww, wh, fsw::coop::layout, false);
        fsw::game::kbm::MapToPad(fsw::game::kbm::Player(0), fsw::game::kbm::PlayerBindings(0), in.kbm,
                                 view.width, view.height, in.pad[0]);
    }
    ui::touch::AfterMapping();
    // The PC's mouse (game/kbm_input.h PointerState): captured for the camera in the mission, a pointer held in the
    // window in the movement cursor; free in the menus.
    if (hasWindow && !gReplaying) {
        const bool focus = fsw::window::hasFocus();
        const bool hudMouse = missionHud && focus && fsw::game::kbm::KeyboardPointer();
        fsw::pad::setCapturedMouse(fsw::window::handle(), hudMouse && fsw::game::kbm::Player(0).lookMode, ww / 2, wh / 2);
        static bool grabbed = false;
        if (grabbed != hudMouse) {
            grabbed = hudMouse;
            SDL_SetWindowGrab(fsw::window::handle(), hudMouse ? SDL_TRUE : SDL_FALSE);
        }
    }
    // Select opens PC options from these menus. A modal page owns the entire input tick, including its closing action.
    static uint16_t prevButtons = 0, capturedPadButtons = 0;
    const uint16_t buttons = in.pad[0].buttons;
    const uint16_t pressed = buttons & ~prevButtons;
    prevButtons = buttons;
    const uint32_t menu = MenuManager()->GetCurrentMenuCRC();
    if (!optionsOwnInput && !fsw::options_page::IsOpen() && (pressed & fsw::input::kSelect)) {
        if (menu == CalcStrCRC("ControlsMenu")) fsw::options_page::Open(1);
        else if (menu == CalcStrCRC("OptionsMenu") || menu == CalcStrCRC("PauseMenu")) fsw::options_page::Open(0);
    }
    optionsOwnInput |= fsw::options_page::IsOpen();
    {
        // Options > Controls > Keyboard / mouse or Controller: a row waits for its key, mouse button or wheel (Esc
        // cancels, Delete / Backspace clear; a pad's Circle cancels too) or controller button (Esc cancels). From the
        // frame's input, so routes drive it too; the menus see none of it (their edge state still follows).
        namespace kbm = fsw::game::kbm;
        static uint16_t prevPhysical = 0;
        static fsw::input::KbmState prevKbm;
        const uint16_t physical = fsw::pad::physicalButtons(0) | fsw::pad::physicalButtons(1) |
                                  (gReplaying ? in.pad[0].buttons : 0);
        const uint16_t edges = physical & ~prevPhysical;
        const fsw::input::KbmState& k = in.kbm;
        prevPhysical = physical;
        int key = -2;  // -2 none, -3 cancel
        for (int code = 1; code < 512 && key == -2; ++code)
            if (k.key(code) && !prevKbm.key(code)) key = code;
        for (int b = 1; b <= 8 && key == -2; ++b)
            if ((k.mouseButtons & ~prevKbm.mouseButtons) & (1u << b)) key = kbm::kMouseBase + b;
        if (key == -2 && k.wheel != prevKbm.wheel) key = k.wheel > prevKbm.wheel ? kbm::kWheelUp : kbm::kWheelDown;
        prevKbm = k;
        if (const int waiting = ui::RebindWaiting()) {
            optionsOwnInput = true;
            if (key == SDL_SCANCODE_ESCAPE) {
                ui::FinishRebind(0, true);
            } else if (waiting == 1 && key != -2) {
                ui::FinishRebind(key == SDL_SCANCODE_DELETE || key == SDL_SCANCODE_BACKSPACE ? kbm::kNoKey : key);
            } else {
                for (uint16_t bit : fsw::input::ButtonMap::kBits) {
                    if (!(edges & bit)) continue;
                    if (waiting == 2) ui::FinishRebind(bit);
                    else if (bit == fsw::input::kCircle) ui::FinishRebind(0, true);
                    break;
                }
            }
        }
    }

    auto family = std::optional<fsw::input::ControllerFamily>{};
    if (hasWindow && !gReplaying) family = fsw::pad::lastInputFamily();
    else if (ui::touch::Active()) family = fsw::input::ControllerFamily::PlayStation;  // (headless touch captures)
    ui::kbm::SetDualSense(family == fsw::input::ControllerFamily::PlayStation && fsw::pad::activeDualSense());
    ui::kbm::SetFrame(in, ww, wh, tw, th, family, optionsOwnInput);
    fsw::options_page::PadFrame(in.pad[0], ui::kbm::PromptFamily());
    fsw::overlay::setPageActive(fsw::options_page::IsOpen());
    capturedPadButtons &= buttons;
    if (optionsOwnInput) {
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
    MMI::VSyncInterrupt();
    MMI::DoBackgroundChores();
    if (gWav.IsOpen() || !fsw::audio::isOpen()) {
        // Frame-synchronous sound (--audio-wav or no audio device) follows the integer clock,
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
    auto plan = between ? fsw::Presentation{} : presentation.tick(gArgs.headless ? 0 : gIni.fpsLimit, simRate);
    // (catch_up: a VBlank that started behind the schedule presents no picture, between ticks either)
    const bool skip = gSkipNext;
    if (gSkipNext) {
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
    if (between) {
        if (!skip) presentBetweenTicks(overlay, fresh, simRate, pendingMs);
        else ++gPresentCount.ticks;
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
#ifdef __ANDROID__
    // The pipeline cache file when new pipelines were made (every 10 s at most): the next start compiles none of them.
    if (gFrames % 600 == 0 && fsw::vkgs::flushPipelineCache()) fsw::log::print("vk_gs: pipeline cache written");
#endif
    if (!gArgs.headless && !gUnpaced) {
        using namespace std::chrono_literals;
        gPacer.Wait(between ? simRate : plan.rate, false, 0, gIni.catchUp ? std::chrono::duration_cast<fsw::FramePacer::Clock::duration>(250ms)
                                                      : fsw::FramePacer::Clock::duration::zero());
        const auto halfTick = std::chrono::duration<double>(0.5 / std::max(1, MMI::VBlankRate()));
        gSkipNext = gPacer.Lateness() > halfTick && gSkipped < std::max(1, MMI::VBlankRate() / 10);
        static long logFrom = gFrames;
        if (gFrames - logFrom >= 600) {
            if (gSkippedLog) fsw::log::print("pacing: %d of the last %ld VBlanks presented no picture (behind schedule)",
                                             gSkippedLog, gFrames - logFrom);
            gSkippedLog = 0;
            logFrom = gFrames;
        }
    }
    workStart = Clock::now();
    gTickStart = workStart;
    return !gQuit && !gStopped;
}
}  // namespace

int main(int argc, char** argv) {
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
    fsw::log::print("fsw %s, data %s, log %s", FSW_VERSION_STRING, fsw::pathToUtf8(gArgs.data).c_str(), fsw::pathToUtf8(logFile).c_str());
    std::error_code ec;
    if (!fs::is_directory(gArgs.data, ec)) {
        fsw::log::print("fsw: the data folder %s does not exist", fsw::pathToUtf8(gArgs.data).c_str());
        return 3;
    }
    if (!fs::exists(gArgs.data / "fsw_install.ini", ec))
        fsw::log::print("fsw: %s has no install marker (fsw_install.ini): the launcher's install was not finished",
                        fsw::pathToUtf8(gArgs.data).c_str());
    loadIni(gArgs.settings);
#ifdef FSW_WARRIORSPY_DEV_SERVER
    if (const char* v = std::getenv("FSW_WARRIORSPY_HOST")) fsw::warriorspy::host = v;
    if (const char* v = std::getenv("FSW_WARRIORSPY_KEY")) fsw::warriorspy::serverKey = v;
    if (fsw::warriorspy::host.empty()) fsw::warriorspy::host = fsw::warriorspy::defaultHost;
    if (fsw::warriorspy::host != fsw::warriorspy::defaultHost)
        fsw::log::print("WarriorSpy: development server %s", fsw::warriorspy::host.c_str());
#endif
    ui::kbm::SetPromptStyle(gIni.prompts);
    fsw::options_page::SetSettingsFile(gArgs.settings);
    if (gArgs.optionsPage >= 0) fsw::options_page::Open(gArgs.optionsPage);
    // The Online menu's Open Link (ui/discord_menu.h): the desktop's default handler / Android's ACTION_VIEW, on a
    // worker thread. Dev (screen checks): FSW_DEV_OPEN_URL=ok / fail answers so without opening anything.
    if (const char* dev = std::getenv("FSW_DEV_OPEN_URL"); dev && *dev) {
        const bool ok = std::string_view(dev) == "ok";
        ui::discord::SetLinkOpener([ok](const char*) { return ok; }, true);
    } else {
        ui::discord::SetLinkOpener(fsw::platform::openUrl, true);
    }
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
        if (!gRecorder.open(gArgs.record, MMI::VBlankRate())) {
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
    if (const char* lost = std::getenv("FSW_DEV_PADLOST"); lost && *lost) {
        static uint32_t from;
        from = uint32_t(std::strtoul(lost, nullptr, 10));
        ControllerReconnectManager::SetLostQuery([](int port) { return port == 0 && MMI::BOLTVBlankCount >= from; });
    }
    // Co-op voice chat's microphone, loudspeaker and push-to-talk key.
    // (Push to talk is a keyboard key: every pad button, R3 included, has a game action; pads and touch use open mic.)
    fsw::coop::voiceDevice = {fsw::audio::voice::openCapture, fsw::audio::voice::closeCapture,
                              fsw::audio::voice::readCapture, fsw::audio::voice::play,
                              [] { return fsw::audio::voice::keyHeld(ui::AudioOptions().voiceKey.c_str()); },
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
    if (!fsw::vk::init(vo)) {
        fsw::log::print("fsw: no Vulkan display");
        return 4;
    }
    fsw::vkgs::setPipelineCache(fsw::userDataDir("FSWLauncher") / "cache" / "vk_pipelines.bin");
    fsw::vkgs::init();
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
        fsw::options_page::Save();
    };
    fsw::overlay::init();
    fsw::overlay::setVisible(gArgs.overlay);
    ui::kbm::SetAtlasLoader(fsw::prompts::atlas);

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
        return gArgs.headless || (!gSkipNext && preview.tick(gIni.fpsLimit, MMI::VBlankRate()).count != 0);
    };
    MMI::SetVSyncHook(platformFrame);

    // The language (no language menu): fsw.ini's language when the install has it, else the system's, else English
    // (ShellInit, PickLanguage).
    {
        const int preset = gIni.language == "system" ? 0 : LanguageFromCode(gIni.language);
        SetPresetLanguage(preset);
        SetSystemLanguage(systemLanguage());
        fsw::log::print("language: setting %s (%d), system %d", gIni.language.c_str(), preset, systemLanguage());
    }

    if (!gArgs.saves.empty()) CProfileManager::SetSaveRoot(gArgs.saves);
    fsw::log::print("saves: %s", fsw::pathToUtf8(CProfileManager::SaveRoot()).c_str());
#ifdef FSW_LEVEL_CYCLER
    // (headless, or a hidden window: an online pair with the real presentation pacing)
    if (std::getenv("FSW_DEV_CYCLE") && ((!gArgs.headless && !gArgs.hidden) || gArgs.saves.empty() || !fsw::cycle::Start()))
        return 2;
#endif
    parseDevShots();
    PreConstructorInit();
    SetGameOptions(SettingsGameOptions());
    const BootResult boot = FswMain(nullptr);
    gSeam = boot.seam;
    if (boot.quit) fsw::log::print("boot: the platform stopped in the level (VBlank %u)", unsigned(MMI::BOLTVBlankCount));
    else fsw::log::print("boot: stopped at seam: %s (VBlank %u)", boot.seam.c_str(), unsigned(MMI::BOLTVBlankCount));
    // The original is inside the next step now (loading the front end) with the loading picture on screen; the port
    // keeps the frame clock, input and display running until the window closes or --frames ends.
    if (!boot.quit && !fsw::cycle::shell)
        while (platformFrame()) {
        }
    if (!gArgs.screenshot.empty() && gArgs.screenshotFrame == -1) screenshotNow(gArgs.screenshot);
    fsw::log::print("fsw: exit after %ld frames%s", gFrames, gStopped ? " (--frames)" : "");
    gRecorder.close();
    if (gWav.IsOpen()) {
        fsw::log::print("audio: %llu frames written", (unsigned long long)(gWav.Samples() / 2));
        gWav.Close();
    }
    fsw::options_page::Close();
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
