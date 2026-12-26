#pragma once
// The launcher's settings (launcher.ini) and the game settings it edits for the runtime (fsw.ini), both in the user's
// config folder ($XDG_CONFIG_HOME/FSWLauncher). INI like SafeHouse's settings files (engine/platform/settings_ini.h):
// unknown keys are kept, a missing or bad value falls back to its default.
#include <filesystem>

#include "game/display_modes.h"
#include "game/pc_options.h"
#include <string>
#include <string_view>

namespace fsw::install { struct Manifest; }
namespace fsw::launcher {
namespace fs = std::filesystem;

inline constexpr const char* kAppFolder = "FSWLauncher";

// The game's text languages (LANGUAGE/TEXT_<code>.LNG on the discs; the port has every language's menu text, so
// English, Japanese and Korean are offered on every release).
struct GameLanguage {
    const char* code;  // "ENG": the .LNG suffix, the value stored in fsw.ini
    const char* name;  // "English"
};
inline constexpr GameLanguage kGameLanguages[] = {
    { "ENG", "English" }, { "FRE", "Fran\xC3\xA7" "ais" }, { "GER", "Deutsch" }, { "ITA", "Italiano" }, { "SPA", "Espa\xC3\xB1ol" },
    { "RUS", "Русский" }, { "JPN", "日本語" }, { "KOR", "한국어" },
};
// The launcher's own languages: the same ones (Japanese and Korean drawn with the bundled CJK fonts).
inline constexpr auto& kLauncherLanguages = kGameLanguages;
// The game language for the system's locale (LANG / LC_ALL / LC_MESSAGES; Windows: the user's UI language), ENG when
// the locale is unsupported.
std::string systemGameLanguage();

enum class WindowMode { Windowed = 0, Borderless = 1, Fullscreen = 2 };
enum class PromptStyle { Auto = 0, Xbox = 1, PlayStation = 2, Nintendo = 3, SteamDeck = 4 };

// What the game runtime reads (fsw.ini). The display values are stored now so the runtime can read them once it
// exists; the launcher only edits them.
struct GameSettings {
    std::string language = "system";  // "system" or a language code (kGameLanguages or a language package's)
    int width = 0, height = 0;        // 0 x 0: the desktop's resolution
    WindowMode windowMode = WindowMode::Borderless;
    int aspect = 0, internalHeight = 0;
    bool fsr = false, dynamic = false;
    bool vsync = true;
    int fpsLimit = display::defaultCap;  // 0: none beyond vsync
    bool smoothMotion = true;         // [display] smooth_motion: frames between the 60 Hz ticks above a 60 cap
    int colours = 2;                  // [display] colours: 2 "pc" (the PC's gamma ramp, default), 1 "ps2", 0 "port"
    bool prepared = true;             // [game] prepared: load the derived level graphics
    int simHz = 60;                   // [game] sim_hz: 60 (the NTSC game's VBlank) or 50 (PAL)
    PromptStyle prompts = PromptStyle::Auto;
    game::PcOptions graphics;         // [graphics]: the game's PC options (fsw/game/pc_options.h; PS2 defaults)
    // [warriorspy] upnp: the host asks its router for a port mapping. The server itself is compiled in
    // (fsw/network/warriorspy.h): the old host / key entries are dropped on save.
    bool upnp = true;
    // The code to use for `language` ("system" resolved).
    std::string effectiveLanguage() const;
};

struct LauncherSettings {
    std::string vitaUrl = "https://github.com/FridiNaTor1/FSWLauncher/releases/latest/download/FSWPORT01.vpk";
    std::string vitaSha256;
    std::string vitaThUrl = "https://github.com/FridiNaTor1/FSWLauncher/releases/latest/download/FSWPORT02.vpk";  // Ten Hammers
    std::string vitaThSha256;
    fs::path installDir;              // empty: defaultInstallDir()
    fs::path runtimePath;             // empty: `fsw` next to the launcher
    fs::path thInstallDir, thRuntimePath;  // Ten Hammers: empty = defaultThInstallDir(), `fswth` next to the launcher
    PromptStyle prompts = PromptStyle::Auto;
    int uiScalePercent = 0;           // 0: follow the window's size; else 100..200
    bool pcData = false;
    std::string ps2Release;   // matching release id (install::ps2Releases), empty for the review build, PC and Xbox
    std::string xboxRelease;  // matching release folder, empty for PC and PS2
    fs::path lastImage;               // the disc image used last
    int vrView = 0;   // off, first person, close third person
    int vrInput = 0;  // auto, hands preferred, controllers
    bool vrSeated = false;
    bool vrSmooth = false;
    bool keepPlainFiles = false;      // installs leave plain files instead of the native packages (notes/ASSETS.md)
    std::string language = "system";  // the launcher's own language: "system" or a kLauncherLanguages code
    // [updates] check: a release package (Linux AppImage, Windows portable) looks for a newer release at start
    // (launcher/core/update.h). Off: only the CHECK FOR UPDATES button does.
    bool checkUpdates = true;
};
// The launcher's language: its setting, else the system's (English when it is none of kLauncherLanguages).
std::string launcherLanguage(const LauncherSettings& settings);

fs::path configDir();                 // $XDG_CONFIG_HOME/FSWLauncher
fs::path defaultInstallDir();         // $XDG_DATA_HOME/FSWLauncher/games/fsw
fs::path defaultThInstallDir();       // $XDG_DATA_HOME/FSWLauncher/games/fswth
fs::path launcherIniPath();
fs::path gameIniPath();
fs::path thIniPath();                 // Ten Hammers' settings (fswth.ini)

LauncherSettings loadLauncherSettings(const fs::path& file = launcherIniPath());
bool saveLauncherSettings(const LauncherSettings& settings, const fs::path& file = launcherIniPath());
// `displayHeight`: the display's lines, for the internal height a phone starts with (display::defaultHeight).
GameSettings loadGameSettings(const fs::path& file = gameIniPath(), int displayHeight = 0);
bool saveGameSettings(const GameSettings& settings, const fs::path& file = gameIniPath());

// Ten Hammers' pictures a second ([display] vsync and fps_limit of fswth.ini). The game itself always runs at 30 steps.
// One of display::rates; loadThFrameRate: the nearest one of a file edited by hand.
int loadThFrameRate(const fs::path& file = thIniPath());
bool saveThFrameRate(int rate, const fs::path& file = thIniPath());
// The launcher has one choice for both games ([extras] start_film); the first game's is in GameSettings::graphics.
bool saveThStartFilm(StartFilm film, const fs::path& file = thIniPath());

// The install folder the settings name (default when empty).
fs::path installDir(const LauncherSettings& settings);
// The game's one install (owner, 2026-12-15: one install, upgraded with other releases; launcher/core/upgrade.h): the
// install folder itself, whatever release it holds.
fs::path dataDir(const LauncherSettings& settings);
// Older launchers kept one folder per release (the PS2 Europe install in the install folder, the others in pc/,
// ps2-usa/, xbox-eu10/, ...) and remembered the selected one (pc_data, ps2_release, xbox_release). These give that
// folder, for the migration into the one install (install::migrateLegacyInstall) and old scripts.
fs::path dataDir(const LauncherSettings& settings, bool pc);
fs::path legacyDataDir(const LauncherSettings& settings);
std::string legacyFolderName(const LauncherSettings& settings);  // "pc", "ps2-usa", "xbox-eu10", ... ("" = PS2 Europe)
const install::Manifest& selectedManifest(const LauncherSettings& settings);  // the remembered release
void selectData(LauncherSettings& settings, const install::Manifest& manifest);
// The release installed in dataDir() (the PS2 Europe manifest when none).
const install::Manifest& installedManifest(const LauncherSettings& settings);
// Moves an older launcher's per-release install into the one install folder when that holds none (the selected
// release's folder, else the only one). True when it moved.
bool migrateInstall(const LauncherSettings& settings);
// The runtime the Play button starts (settings, else `fsw` next to the launcher). Empty when it does not exist.
fs::path findRuntime(const LauncherSettings& settings);
fs::path thInstallDir(const LauncherSettings& settings);
fs::path findThRuntime(const LauncherSettings& settings);
}  // namespace fsw::launcher
