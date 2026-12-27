// Entry point of the port: options, then the original's main().
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>
#include <string>

// Where SDL has the program's real entry it calls ours by this name; the original's main() keeps its own.
#include <SDL.h>
#ifdef main
#undef main
#define ENTRY SDL_main
#else
#define ENTRY main
#endif

#include "engine/platform/fatal.h"
#include "engine/platform/fs_util.h"
#include "engine/platform/discord_link.h"
#include "engine/platform/log.h"
#include "engine/platform/open_url.h"
#include "engine/platform/pad.h"
#include "engine/platform/voice_io.h"
#include "engine/platform/android_files.h"
#include "engine/platform/wifi_multicast.h"
#include "engine/version.h"
#include "fswth/libraries/graphic/graphicxb/XBKnownDraws.h"
#include "fswth/libraries/graphic/graphicxb/XBTwoLists.h"
#include "fswth/libraries/graphic/graphicxb/gxm/programs.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/MainXBox.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/StandingScene.h"
#include "fswth/managers/occlusion.h"
#include "fswth/network/live_service.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/course_log.h"
#include "fswth/runtime/debug_menu.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/hash_log.h"
#include "fswth/runtime/late_camera.h"
#include "fswth/runtime/picture.h"
#include "fswth/runtime/settings.h"
#include "fswth/runtime/sound_output.h"
#include "fswth/runtime/trace.h"
#include "fswth/runtime/unported_list.h"
#include "fswth/runtime/xbox_types.h"
#include "fswth/runtime/xhv.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/sound/speech_lengths.h"
#include "fswth/ui/video/CStartFilm.h"
#include "fswth/utility/OS.h"
#include "network/account_store.h"
#include "network/lan.h"
#include "platform/display_modes.h"
#ifdef __vita__
#include "fswth/runtime/vita_main.h"
#else
#include "engine/platform/vk_gpu.h"
#endif

#ifndef __vita__
// The PS Vita compiles nothing: what is drawn with a program its list lacks isn't there at all
static bool HasVitaPrograms(const char *file) {
    std::ifstream list(fsw::pathFromUtf8(file));
    std::set<uint64_t> keys{0};
    for (std::string line; std::getline(list, line);)
        keys.insert(std::strtoull(line.c_str(), nullptr, 16));
    size_t missing = keys.size() == 1;
    for (const fsw::gpu::ProgramInfo &program : fsw::gpu::Get().Programs())
        for (const uint64_t key : fswth::gxm_programs::KeyOf(program))
            if (keys.insert(key).second) {
                missing++;
                fsw::log::print("the PS Vita has no program %016llx for %s", static_cast<unsigned long long>(key), program.name.c_str());
            }
    fsw::log::print("PS Vita: %u programs needed, %u missing", static_cast<unsigned>(fsw::gpu::Get().Programs().size()), static_cast<unsigned>(missing));
    return !missing;
}
#endif

static void Usage() {
    std::puts(
        "fswth [options]\n"
        "  --data DIR      the installed game (chapters, campaigns, audio, video, main.tex)\n"
        "  --user DIR      profiles and saves (default: FSWLauncher/saves_th in the user's data folder)\n"
        "  --settings FILE window and picture (default: FSWLauncher/fswth.ini in the user's config folder);\n"
        "                  with --hidden only if it is given, and without the window's part\n"
        "  --level NAME    start this level, .save or .replay in place of the menus\n"
        "  --hidden        no window and no sound\n"
        "  --silent        no sound\n"
        "  --wav FILE      no sound device: writes what would be heard to a file\n"
        "  --sound-log FILE  lists the sounds that start and stop\n"
        "  --sound-clock N lets sounds without a device pass N times as fast (0: never end): the mission must stay the same\n"
        "  --size WxH      the window's size (or, hidden, the pictures')\n"
        "  --screenshot FILE N[,N...]  FILE-N.png: the picture of these frames\n"
        "  --fps N         so many pictures a second in place of the settings', 0: no limit; the game keeps its speed\n"
        "  --subframes N   with --step: N pictures for every step, FILE-N.I.png the ones on the way to the next\n"
        "  --picture LIST  occlusion, leave_out, short_bloom, curve, known_draws and others (runtime/picture.h), each =0 or =1, with\n"
        "                  commas in between. one_pass is made for the PS Vita and unfinished elsewhere: for tests only\n"
        "  --check-draws   compare every draw that is known from the pictures before with the one made anew; 4: they differ\n"
        "  --vita-programs FILE  name the programs this run has needed that FILE (graphicxb/gxm/programs.txt), from which the PS\n"
        "                  Vita's are compiled, lacks; 4: there are some\n"
        "  --picture-each N  only every Nth step has a picture, and those to be written: the mission must stay the same\n"
        "                  N:SHIFT others of them, none, or uneven: now each step, now none for a while\n"
        "  --input FILE    play a recorded input file or a text route\n"
        "  --course FILE   a mission's course step by step: men, cursor, camera\n"
        "  --seed-at MS:N  other random numbers from that moment of a mission on\n"
        "  --step MS       this many ms per frame in place of the real time\n"
        "  --first-step MS a mission's first step (30; the original started at a level has 100)\n"
        "  --seed N        where a mission's random numbers begin (0, as in the original)\n"
        "  --difficulty D  with --level: easy (as without it), hard or iron\n"
        "  --frames N      end after N frames\n"
        "  --states FILE   write down the states of the menus\n"
        "  --hashes FILE   write down the state hash of every second with its parts\n"
        "  --lines FILE    how long the spoken lines take, for all copies that get the same file; the first one writes it\n"
        "  --step-camera   the pictures wait for the steps' camera and don't get the mouse's newest motion (to compare)\n"
        "  --debug-menu    start with the debug menu open (F9, or both sticks pressed for a second)\n"
        "  --debug-commands FILE  run commands of the debug menu, one to a line: FRAME[-LAST[/EVERY]] COMMAND; \"help\" lists them\n"
        "  --no-prepared   read the original levels, not the ones the launcher prepared\n"
        "  --unported      list the functions this run reached that are not ported yet, in order\n"
        "  --version");
}

#ifdef __vita__
int fswth::GameMain(int argc, char **argv) {
#else
int ENTRY(int argc, char **argv) {
#endif
#ifdef __ANDROID__
    fsw::platform::setFilesFolder();
#endif
    bool unported = false;
    int fps = -1;
    const char *pictures = "";
    [[maybe_unused]] const char *vitaPrograms = "";  // the PS Vita itself has no such option
    fswth::frame::Options options;
    fswth::debug_menu::Options debugMenu;
    fswth::display::Options display;
    fswth::sound_output::Options sound;
    std::filesystem::path settings = fswth::settings::DefaultFile();
    bool bSettings = false;
    for (int i = 1; i < argc; i++) {
        const auto value = [&](const char *name) -> const char * {
            return !std::strcmp(argv[i], name) && i + 1 < argc ? argv[++i] : nullptr;
        };
        if (const char *v = value("--data")) {
            fswth::files::SetDataFolder(fsw::pathFromUtf8(v));
        } else if (const char *v = value("--user")) {
            fswth::files::SetUserFolder(fsw::pathFromUtf8(v));
        } else if (const char *v = value("--settings")) {
            settings = fsw::pathFromUtf8(v);
            bSettings = true;
        } else if (const char *v = value("--level")) {
            fswth::g_LaunchDataType = 3;
            std::snprintf(reinterpret_cast<char *>(fswth::g_LaunchData.Data), sizeof fswth::g_LaunchData.Data, "%s", v);
        } else if (const char *v = value("--input")) {
            options.input = v;
        } else if (const char *v = value("--step")) {
            options.step = static_cast<uint32_t>(std::strtoul(v, nullptr, 10));
        } else if (const char *v = value("--first-step")) {
            options.firstStep = static_cast<uint32_t>(std::strtoul(v, nullptr, 10));
        } else if (const char *v = value("--seed")) {
            fswth::CRandomManager::Get().ResetSeeds(static_cast<unsigned>(std::strtoul(v, nullptr, 10)));
        } else if (const char *v = value("--difficulty")) {
            using namespace fswth;
            CRulesManager::Get()._Difficulty = !std::strcmp(v, "hard") ? DIFFICULTY_HARD : !std::strcmp(v, "iron") ? DIFFICULTY_IRON : DIFFICULTY_EASY;
        } else if (const char *v = value("--frames")) {
            options.last = static_cast<uint32_t>(std::strtoul(v, nullptr, 10));
        } else if (const char *v = value("--states")) {
            if (!fswth::trace::Open(v)) {
                std::fprintf(stderr, "can't write %s\n", v);
                return 1;
            }
        } else if (const char *v = value("--hashes")) {
            if (!fswth::hash_log::Open(v)) {
                std::fprintf(stderr, "can't write %s\n", v);
                return 1;
            }
        } else if (const char *v = value("--lines")) {
            fswth::speech_lengths::Share(v);
        } else if (const char *v = value("--course")) {
            if (!fswth::course_log::Open(v)) {
                std::fprintf(stderr, "can't write %s\n", v);
                return 1;
            }
        } else if (const char *v = value("--seed-at")) {
            unsigned int ms = 0, seed = 0;
            if (std::sscanf(v, "%u:%u", &ms, &seed) != 2 || !ms) {
                Usage();
                return 2;
            }
            fswth::course_log::SeedAt(ms, seed);
        } else if (const char *v = value("--size")) {
            std::sscanf(v, "%dx%d", &display.width, &display.height);
        } else if (const char *v = value("--fps")) {
            fps = static_cast<int>(std::strtoul(v, nullptr, 10));
        } else if (const char *v = value("--picture")) {
            pictures = v;
        } else if (const char *v = value("--picture-each")) {
            if (!display.pictures.Read(v)) {
                Usage();
                return 2;
            }
        } else if (const char *v = value("--subframes")) {
            display.subframes = std::clamp(static_cast<int>(std::strtoul(v, nullptr, 10)), 1, 64);
        } else if (!std::strcmp(argv[i], "--screenshot") && i + 2 < argc) {
            display.screenshot = argv[++i];
            char *next = argv[++i];
            while (*next >= '0' && *next <= '9') {
                display.screenshotFrames.push_back(static_cast<uint32_t>(std::strtoul(next, &next, 10)));
                next += *next == ',';
            }
        } else if (!std::strcmp(argv[i], "--hidden")) {
            options.hidden = display.hidden = true;
            sound.device = false;
        } else if (!std::strcmp(argv[i], "--silent")) {
            sound.device = false;
        } else if (const char *v = value("--wav")) {
            sound.device = false;
            sound.wav = v;
        } else if (const char *v = value("--sound-log")) {
            sound.log = v;
        } else if (const char *v = value("--sound-clock")) {
            sound.clock = static_cast<unsigned>(std::atoi(v));
        } else if (!std::strcmp(argv[i], "--step-camera")) {
            fswth::late_camera::SetEnabled(false);
        } else if (!std::strcmp(argv[i], "--check-draws")) {
            fswth::XBKnownDraws::Get()._bCheck = fswth::ZeroObject::s_bCheckSettled = fswth::CHavokUtils::s_bCheckBlocked =
                    fswth::hkWorld::s_bCheckRays = fswth::CScriptManager::s_bCheckConditions = true;
        } else if (const char *v = value("--vita-programs")) {
            vitaPrograms = v;
        } else if (!std::strcmp(argv[i], "--debug-menu")) {
            debugMenu.open = true;
        } else if (const char *v = value("--debug-commands")) {
            debugMenu.commands = fsw::pathFromUtf8(v);
        } else if (!std::strcmp(argv[i], "--no-prepared")) {
            fswth::g_bUsePrepared = false;
        } else if (!std::strcmp(argv[i], "--unported")) {
            unported = true;
        } else if (!std::strcmp(argv[i], "--version")) {
            std::printf("fswth %s\n", fsw::VersionLabel().c_str());
            return 0;
        } else {
            Usage();
            return std::strcmp(argv[i], "--help") ? 2 : 0;
        }
    }
    fswth::SetUnportedQuiet(unported);
#ifndef __vita__  // has its own
    fsw::fatal::watch();
#endif
    fsw::fatal::beforeTheEnd(fswth::files::Settle);
    if (fswth::files::UserFolder().empty())
        fswth::files::SetUserFolder(fswth::settings::DefaultUserFolder());
#ifdef __ANDROID__
    // Fingers are no mouse, and the back button is a key (as in the first game)
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    SDL_InitSubSystem(SDL_INIT_VIDEO);  // the settings ask for the display's size
    fsw::lan::holdBroadcasts = fsw::platform::holdWifiMulticast;
#endif
    if (!display.hidden) {
#ifndef __vita__
        if (!fsw::log::open(fsw::userDataDir("FSWLauncher") / "logs" / "fswth.log"))
            std::fprintf(stderr, "no log file\n");
        fsw::vkgpu::setPipelineCache(fsw::userDataDir("FSWLauncher") / "cache" / "vk_pipelines_th.bin");
#endif
        if (options.input.empty() && debugMenu.commands.empty() && !options.last && !options.step)  // somebody plays
            fsw::fatal::showBoxes("Full Spectrum Warrior: Ten Hammers");
        fsw::log::print("fswth %s, data %s, saves %s, settings %s", fsw::VersionLabel().c_str(),
                        fsw::pathToUtf8(fswth::files::DataFolder()).c_str(),
                        fsw::pathToUtf8(fswth::files::UserFolder()).c_str(), fsw::pathToUtf8(settings).c_str());
        const fswth::settings::Display wanted = fswth::settings::Load(settings);
        display.mode = display.width ? fsw::window::Mode::Windowed : wanted.mode;  // --size
        if (!display.width) {
            display.width = wanted.width;
            display.height = wanted.height;
        }
        display.monitor = wanted.monitor;
        display.shape = fsw::display::ratios[wanted.aspect];
        display.vsync = wanted.vsync;
        display.fps = wanted.fps;
        display.smooth = wanted.smooth;
        if (wanted.language != fswth::LANGUAGE_NONE)
            fswth::LocationSetConsoleLanguage(wanted.language);
    } else if (bSettings) {  // language and controls; the picture is that of the options
        if (const fswth::TLanguage language = fswth::settings::Load(settings).language; language != fswth::LANGUAGE_NONE)
            fswth::LocationSetConsoleLanguage(language);
    }
    if (!fswth::picture::Set(pictures)) {
        Usage();
        return 2;
    }
    if (fps >= 0) {
        display.fps = fps;
        display.vsync = false;
    }
    std::error_code ec;
    if (!std::filesystem::is_directory(fswth::files::DataFolder(), ec)) {
        fsw::fatal::quit(("The game's folder does not exist: " + fsw::pathToUtf8(fswth::files::DataFolder())).c_str(), 3);
    }
    fswth::CStartFilm::Prepare();
    if (!fswth::display::Init(display))
        fsw::fatal::quit("The game can't open its window.");
    if (!fswth::frame::Init(options))
        fsw::fatal::quit("The input can't be read.");
    if (!fswth::debug_menu::Init(debugMenu)) {
        fsw::fatal::quit(("can't read " + fsw::pathToUtf8(debugMenu.commands)).c_str());
    }
    fswth::sound_output::Init(sound);
    if (!display.hidden)
        fswth::voice_chat::UseDevices([] {
            return !fsw::pad::typing() && fsw::audio::voice::keyHeld(fswth::voice_chat::GetTalkKey().c_str());
        });
    fsw::discord::SetLinkOpener(fsw::platform::openUrl);
    // The first game's accounts file. A run from a route or without a window never signs in by itself.
#ifdef FSW_WARRIORSPY_DEV_SERVER
    if (fswth::live_service::UseDevelopmentServer(settings.parent_path()))
        fsw::log::print("WarriorSpy: development server");
#endif
    if (!options.hidden && options.input.empty())
        fswth::live_service::Begin(settings.parent_path() / fsw::warriorspy::accountsFile);
    const auto start = std::chrono::steady_clock::now();
    int result = fswth::main();
    fsw::fatal::showBoxes("");
    fswth::occlusion::Report();
    if (fsw::gpu::Get().HalfPrimitives() && !result)
        result = 4;
    // All reports, whatever the first one says
    if (const bool known = fswth::XBKnownDraws::Get().Report(), standing = fswth::StandingScene::Get().Report(),
                mirrored = fswth::StandingScene::GetMirrored().Report(), settled = fswth::ZeroObject::ReportSettled(),
                blocked = fswth::CHavokUtils::ReportBlocked(), conditions = fswth::CScriptManager::ReportConditions(),
                lists = fswth::XBTwoLists::Get().Report();
            !(known && standing && mirrored && settled && blocked && conditions && lists) && !result)
        result = 4;
#ifndef __vita__
    if (*vitaPrograms && !HasVitaPrograms(vitaPrograms) && !result)
        result = 4;
#endif
    if (const auto &count = fswth::display::GetCount(); count.steps && !options.step)
        fsw::log::print("%.1f s: %llu steps, %llu pictures, %llu steps without one, %.1f s lost",
                        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(),
                        static_cast<unsigned long long>(count.steps), static_cast<unsigned long long>(count.pictures),
                        static_cast<unsigned long long>(count.empty), count.lost);
    fswth::live_service::End();
    fswth::trace::Close();
    fswth::hash_log::Close();
    fswth::course_log::Close();
    fswth::files::Settle();
    fswth::sound_output::Shutdown();
    fswth::debug_menu::Shutdown();
    fswth::frame::Shutdown();
    fswth::display::Shutdown();
    if (unported)
        for (const char *name : fswth::GetUnportedCalls())
            std::puts(name);
#ifdef __vita__
    return result;
#else
    // The original never ends: there is no order its globals could be destroyed in.
    std::fflush(nullptr);
    std::_Exit(result);
#endif
}
