#include "xbox_manifest.h"
// See settings.h.
#include "settings.h"
#include "upgrade.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <mutex>

#include "platform/display_modes.h"
#include "platform/fs_util.h"
#include "platform/settings_ini.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace fsw::launcher {
namespace {
int toInt(const std::string* value, int fallback, int lo, int hi) {
    if (!value || value->empty()) return fallback;
    char* end = nullptr;
    const long v = std::strtol(value->c_str(), &end, 10);
    if (!end || *end != '\0') return fallback;
    return static_cast<int>(std::clamp<long>(v, lo, hi));
}
bool toBool(const std::string* value, bool fallback) {
    if (!value) return fallback;
    const std::string v = ini::lower(*value);
    if (v == "1" || v == "true" || v == "yes" || v == "on") return true;
    if (v == "0" || v == "false" || v == "no" || v == "off") return false;
    return fallback;
}
const char* promptName(PromptStyle style) {
    switch (style) {
    case PromptStyle::Xbox: return "xbox";
    case PromptStyle::PlayStation: return "playstation";
    case PromptStyle::Nintendo: return "nintendo";
    case PromptStyle::SteamDeck: return "steamdeck";
    case PromptStyle::Auto: break;
    }
    return "auto";
}
PromptStyle promptFrom(const std::string* value) {
    if (!value) return PromptStyle::Auto;
    const std::string v = ini::lower(*value);
    if (v == "xbox") return PromptStyle::Xbox;
    if (v == "playstation") return PromptStyle::PlayStation;
    if (v == "nintendo") return PromptStyle::Nintendo;
    if (v == "steamdeck") return PromptStyle::SteamDeck;
    return PromptStyle::Auto;
}
const char* windowModeName(WindowMode mode) {
    switch (mode) {
    case WindowMode::Windowed: return "windowed";
    case WindowMode::Fullscreen: return "fullscreen";
    case WindowMode::Borderless: break;
    }
    return "borderless";
}
WindowMode windowModeFrom(const std::string* value) {
    if (!value) return WindowMode::Borderless;
    const std::string v = ini::lower(*value);
    if (v == "windowed") return WindowMode::Windowed;
    if (v == "fullscreen") return WindowMode::Fullscreen;
    return WindowMode::Borderless;
}
// A language code: the game's (ENG FRE ...) or a language package's (letters / digits, notes/ASSETS.md section 9).
bool knownLanguage(std::string_view code) {
    if (code.empty() || code.size() > 16 || ini::equalNoCase(code, "system")) return false;
    for (char c : code)
        if (!std::isalnum(static_cast<unsigned char>(c))) return false;
    return true;
}
ini::Document readDocument(const fs::path& file, FileRead* how = nullptr) {
    std::string text;
    const FileRead read = readWholeFile(file, text);
    if (how) *how = read;
    return ini::parse(text);
}

void write(const LauncherSettings& s, ini::Document& doc);
void write(const GameSettings& s, ini::Document& doc);

// Of the files that were there and couldn't be read when they were loaded (settings_ini.h)
std::mutex unreadMutex;
std::map<fs::path, ini::Unread> unreadFiles;

template <class Settings>
void loaded(const Settings& s, const fs::path& file, FileRead read) {
    std::lock_guard lock(unreadMutex);
    auto& unread = unreadFiles[file];
    unread.reset();
    if (read == FileRead::Failed) write(s, unread.emplace());
}

template <class Settings>
bool save(const Settings& s, const fs::path& file, std::string_view header) {
    std::lock_guard lock(unreadMutex);
    return ini::save(file, unreadFiles[file], [&](ini::Document& doc) { write(s, doc); }, header);
}
}  // namespace

namespace {
// The system locale's language, two lowercase letters ("de")
std::string systemLocale() {
    std::string locale;
#ifdef _WIN32
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
    if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) > 0)
        for (const wchar_t* p = name; *p; ++p) locale += static_cast<char>(*p);
#else
    for (const char* var : { "LC_ALL", "LC_MESSAGES", "LANG" })
        if (const char* v = std::getenv(var); v && *v) {
            locale = v;
            break;
        }
#endif
    return ini::lower(locale.substr(0, 2));
}
}  // namespace

std::string systemGameLanguage() {
    const std::string locale = systemLocale();
    if (locale == "fr") return "FRE";
    if (locale == "de") return "GER";
    if (locale == "it") return "ITA";
    if (locale == "ru") return "RUS";
    if (locale == "es") return "SPA";
    if (locale == "ja") return "JPN";
    if (locale == "ko") return "KOR";
    return "ENG";
}

std::string launcherLanguage(const LauncherSettings& s) {
    for (const GameLanguage& l : kLauncherLanguages)
        if (s.language == l.code) return s.language;
    return systemGameLanguage();
}

std::string GameSettings::effectiveLanguage() const {
    return knownLanguage(language) ? language : systemGameLanguage();
}

#ifdef __ANDROID__
// The app's private files ($XDG_DATA_HOME, MainActivity), laid out as GameActivity passes them to the game.
fs::path configDir() { return std::getenv("XDG_DATA_HOME"); }
fs::path defaultInstallDir() { return configDir() / "game"; }
#else
fs::path configDir() { return userConfigDir(kAppFolder); }
fs::path defaultInstallDir() { return userDataDir(kAppFolder) / "games" / "fsw"; }
#endif
fs::path defaultThInstallDir() { return userDataDir(kAppFolder) / "games" / "fswth"; }
fs::path launcherIniPath() { return configDir() / "launcher.ini"; }
fs::path gameIniPath() { return configDir() / "fsw.ini"; }
fs::path thIniPath() { return configDir() / "fswth.ini"; }

LauncherSettings loadLauncherSettings(const fs::path& file) {
    FileRead read;
    const ini::Document doc = readDocument(file, &read);
    LauncherSettings s;
    if (auto* v = doc.find("vita", "asset_url")) s.vitaUrl = *v;
    if (auto* v = doc.find("vita", "sha256")) s.vitaSha256 = *v;
    if (auto* v = doc.find("vita", "th_asset_url")) s.vitaThUrl = *v;
    if (auto* v = doc.find("vita", "th_sha256")) s.vitaThSha256 = *v;
    if (const std::string* v = doc.find("launcher", "install_dir")) s.installDir = pathFromUtf8(*v);
    if (const std::string* v = doc.find("launcher", "runtime")) s.runtimePath = pathFromUtf8(*v);
    if (const std::string* v = doc.find("tenhammers", "install_dir")) s.thInstallDir = pathFromUtf8(*v);
    if (const std::string* v = doc.find("tenhammers", "runtime")) s.thRuntimePath = pathFromUtf8(*v);
    if (const std::string* v = doc.find("launcher", "last_image")) s.lastImage = pathFromUtf8(*v);
    s.pcData = toInt(doc.find("launcher", "pc_data"), 0, 0, 1) == 1;
    // (ps2_usa / ps2_pal_retail: launchers before 0.1.2)
    if (toInt(doc.find("launcher", "ps2_usa"), 0, 0, 1)) selectData(s, install::ps2UsaManifest());
    if (toInt(doc.find("launcher", "ps2_pal_retail"), 0, 0, 1)) selectData(s, install::ps2PalManifest());
    if (auto* id = doc.find("launcher", "ps2_release"))
        for (const auto& r : install::ps2Releases())
            if (*id == r.folder) selectData(s, *r.manifest);
    if (auto* id = doc.find("launcher", "xbox_release"))
        for (const auto& r : install::kXboxReleases)
            if (*id == r.folder) selectData(s, r.manifest);
    s.vrView = toInt(doc.find("launcher", "vr_view"), 0, 0, 2);
    s.vrInput = toInt(doc.find("launcher", "vr_input"), 0, 0, 2);
    s.vrSeated = toInt(doc.find("launcher", "vr_seated"), 0, 0, 1) == 1;
    s.vrSmooth = toInt(doc.find("launcher", "vr_smooth"), 0, 0, 1) == 1;
    s.keepPlainFiles = toInt(doc.find("launcher", "keep_plain_files"), 0, 0, 1) == 1;
    s.prompts = promptFrom(doc.find("launcher", "button_prompts"));
    s.uiScalePercent = toInt(doc.find("launcher", "ui_scale"), 0, 0, 200);
    if (const std::string* v = doc.find("launcher", "language")) {
        std::string code;
        for (char c : *v) code += char(std::toupper(static_cast<unsigned char>(c)));
        for (const GameLanguage& l : kLauncherLanguages)
            if (code == l.code) s.language = code;
    }
    if (s.uiScalePercent != 0) s.uiScalePercent = std::clamp(s.uiScalePercent, 100, 200);
    s.checkUpdates = toInt(doc.find("updates", "check"), 1, 0, 1) == 1;
    loaded(s, file, read);
    return s;
}

namespace {
void write(const LauncherSettings& s, ini::Document& doc) {
    doc.set("vita", "asset_url", s.vitaUrl);
    doc.set("vita", "sha256", s.vitaSha256);
    doc.set("vita", "th_asset_url", s.vitaThUrl);
    doc.set("vita", "th_sha256", s.vitaThSha256);
    doc.set("launcher", "install_dir", pathToUtf8(s.installDir));
    doc.set("launcher", "runtime", pathToUtf8(s.runtimePath));
    doc.set("tenhammers", "install_dir", pathToUtf8(s.thInstallDir));
    doc.set("tenhammers", "runtime", pathToUtf8(s.thRuntimePath));
    doc.set("launcher", "ps2_usa", s.ps2Release == "ps2-usa" ? "1" : "0");
    doc.set("launcher", "ps2_pal_retail", s.ps2Release == "ps2-eu-retail" ? "1" : "0");
    doc.set("launcher", "ps2_release", s.ps2Release);
    doc.set("launcher", "xbox_release", s.xboxRelease);
    doc.set("launcher", "pc_data", s.pcData ? "1" : "0");
    doc.set("launcher", "last_image", pathToUtf8(s.lastImage));
    doc.set("launcher", "vr_view", std::to_string(s.vrView));
    doc.set("launcher", "vr_input", std::to_string(s.vrInput));
    doc.set("launcher", "vr_seated", s.vrSeated ? "1" : "0");
    doc.set("launcher", "vr_smooth", s.vrSmooth ? "1" : "0");
    doc.set("launcher", "keep_plain_files", s.keepPlainFiles ? "1" : "0");
    doc.set("launcher", "button_prompts", promptName(s.prompts));
    doc.set("launcher", "ui_scale", std::to_string(s.uiScalePercent));
    doc.set("launcher", "language", s.language);
    doc.set("updates", "check", s.checkUpdates ? "1" : "0");
}
}  // namespace

bool saveLauncherSettings(const LauncherSettings& s, const fs::path& file) {
    return save(s, file, "FSW launcher settings (fsw-launcher). Empty paths: the defaults.");
}

GameSettings loadGameSettings(const fs::path& file, int displayHeight) {
    FileRead read;
    const ini::Document doc = readDocument(file, &read);
    GameSettings s;
    if (const std::string* v = doc.find("game", "language")) {
        std::string code = *v;
        for (char& c : code) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        s.language = knownLanguage(code) ? code : "system";
    }
    s.width = toInt(doc.find("display", "width"), 0, 0, 16384);
    s.height = toInt(doc.find("display", "height"), 0, 0, 16384);
    if (s.width == 0 || s.height == 0) s.width = s.height = 0;
    s.windowMode = windowModeFrom(doc.find("display", "window_mode"));
    s.aspect = toInt(doc.find("display", "aspect_ratio"), 0, 0, 5);
    s.internalHeight = toInt(doc.find("display", "internal_height"), display::defaultHeight(displayHeight), 0, 16384);
    s.fsr = toBool(doc.find("display", "fsr"), false);
    s.dynamic = toBool(doc.find("display", "dynamic_resolution"), false);
    s.vsync = toBool(doc.find("display", "vsync"), true);
    s.fpsLimit = toInt(doc.find("display", "fps_limit"), display::defaultCap, 0, 1000);
    s.smoothMotion = toBool(doc.find("display", "smooth_motion"), true);
    // Same values as the game (fsw/ui/display_menu.h ToneFromSettings); an older ps2_colours = 1 still means PS2.
    if (const std::string* v = doc.find("display", "colours")) s.colours = *v == "ps2" ? 1 : *v == "port" ? 0 : 2;
    else if (const std::string* v = doc.find("display", "ps2_colours")) s.colours = *v == "1" ? 1 : 2;
    s.prepared = toInt(doc.find("game", "prepared"), 1, 0, 1) != 0;
    s.simHz = toInt(doc.find("game", "sim_hz"), 60, 50, 60) == 50 ? 50 : 60;
    s.prompts = promptFrom(doc.find("input", "button_prompts"));
    s.graphics = game::ReadOptions(doc);
    s.upnp = toBool(doc.find("warriorspy", "upnp"), true);
    loaded(s, file, read);
    return s;
}

namespace {
void write(const GameSettings& s, ini::Document& doc) {
    doc.set("game", "language", s.language);
    doc.set("game", "prepared", s.prepared ? "1" : "0");
    doc.set("game", "sim_hz", s.simHz == 50 ? "50" : "60");
    doc.set("display", "width", std::to_string(s.width));
    doc.set("display", "height", std::to_string(s.height));
    doc.set("display", "window_mode", windowModeName(s.windowMode));
    doc.set("display", "aspect_ratio", std::to_string(s.aspect));
    doc.set("display", "internal_height", std::to_string(s.internalHeight));
    doc.set("display", "fsr", s.fsr ? "1" : "0");
    doc.set("display", "dynamic_resolution", s.dynamic ? "1" : "0");
    doc.set("display", "vsync", s.vsync ? "1" : "0");
    doc.set("display", "fps_limit", std::to_string(s.fpsLimit));
    doc.set("display", "smooth_motion", s.smoothMotion ? "1" : "0");
    doc.set("display", "colours", s.colours == 1 ? "ps2" : s.colours == 0 ? "port" : "pc");
    doc.set("input", "button_prompts", promptName(s.prompts));
    game::WriteOptions(s.graphics, doc);
    doc.erase("warriorspy", "host");
    doc.erase("warriorspy", "key");
    doc.set("warriorspy", "upnp", s.upnp ? "1" : "0");
}
}  // namespace

bool saveGameSettings(const GameSettings& s, const fs::path& file) {
    return save(s, file, "Full Spectrum Warrior settings, read by the game (fsw --settings).\n"
                         "language: system or ENG/FRE/GER/ITA/SPA/RUS/JPN/KOR (the game falls back to the system's language, then English); width/height 0: desktop size;\n"
                         "window_mode: windowed/borderless/fullscreen. sim_hz: the game's VBlank rate, 60 (NTSC) or 50 (PAL).\n"
                         "warriorspy upnp: 0/1 (the host asks its router to open the game's port).");
}

int loadThFrameRate(const fs::path& file) {
    const ini::Document doc = readDocument(file);
    return display::rateIndex(toInt(doc.find("display", "fps_limit"), display::defaultCap, 0, 1000), toBool(doc.find("display", "vsync"), true));
}

template <class Fill>
static bool saveTh(const fs::path& file, const Fill& fill) {
    ini::Unread none;  // (only what the player has just changed is written here)
    return ini::save(file, none, fill, "Full Spectrum Warrior: Ten Hammers settings, read by the game (fswth --settings).");
}

bool saveThFrameRate(int rate, const fs::path& file) {
    return saveTh(file, [&](ini::Document& doc) {
        doc.set("display", "vsync", display::rates[rate].vsync ? "1" : "0");
        doc.set("display", "fps_limit", std::to_string(display::rates[rate].fps));
    });
}

bool saveThStartFilm(StartFilm film, const fs::path& file) {
    return saveTh(file, [&](ini::Document& doc) { doc.set("extras", "start_film", StartFilmName(film)); });
}

fs::path dataDir(const LauncherSettings& settings, bool pc) {
    auto base = installDir(settings);
    return pc ? base / "pc" : base;
}

void selectData(LauncherSettings& s, const install::Manifest& m) {
    s.pcData = &m == &install::pcManifest();
    s.ps2Release.clear();
    for (const auto& r : install::ps2Releases())
        if (r.manifest == &m) s.ps2Release = r.folder;
    s.xboxRelease.clear();
    for (const auto& r : install::kXboxReleases)
        if (&r.manifest == &m) s.xboxRelease = r.folder;
}

const install::Manifest& selectedManifest(const LauncherSettings& s) {
    for (const auto& r : install::kXboxReleases)
        if (s.xboxRelease == r.folder) return r.manifest;
    for (const auto& r : install::ps2Releases())
        if (s.ps2Release == r.folder) return *r.manifest;
    return s.pcData ? install::pcManifest() : install::defaultManifest();
}

fs::path legacyDataDir(const LauncherSettings& s) {
    for (const auto& r : install::kXboxReleases)
        if (s.xboxRelease == r.folder) return installDir(s) / r.folder;
    if (s.ps2Release == "ps2-usa") return installDir(s) / "ps2-usa";
    return dataDir(s, s.pcData);
}

std::string legacyFolderName(const LauncherSettings& s) {
    const fs::path dir = legacyDataDir(s);
    return dir == installDir(s) ? std::string() : pathToUtf8(dir.filename());
}

fs::path dataDir(const LauncherSettings& s) { return installDir(s); }

const install::Manifest& installedManifest(const LauncherSettings& s) { return install::installedManifest(dataDir(s)); }

bool migrateInstall(const LauncherSettings& s) { return install::migrateLegacyInstall(installDir(s), legacyFolderName(s)); }

fs::path installDir(const LauncherSettings& settings) {
    return settings.installDir.empty() ? defaultInstallDir() : settings.installDir;
}

fs::path thInstallDir(const LauncherSettings& settings) {
    return settings.thInstallDir.empty() ? defaultThInstallDir() : settings.thInstallDir;
}

namespace {
fs::path runtime(const fs::path& chosen, const char* name) {
#ifdef __ANDROID__
    return name;  // (the games are activities of the package: process.h)
#endif
    std::error_code ec;
    if (!chosen.empty()) return fs::is_regular_file(chosen, ec) ? chosen : fs::path();
    const fs::path dir = executableDir();
    if (dir.empty()) return {};
    // Next to the launcher, or in bin/ below it (the Linux package's top-level "FSW Launcher" copy).
    for (const fs::path& candidate : { dir / executableName(name), dir / "bin" / executableName(name) })
        if (fs::is_regular_file(candidate, ec)) {
#ifdef __APPLE__
            // An update that 0.1.3 or an older launcher put in place made only the programs it knew executable.
            fs::permissions(candidate, fs::perms::owner_exec, fs::perm_options::add, ec);
#endif
            return candidate;
        }
    return {};
}
}  // namespace
fs::path findRuntime(const LauncherSettings& settings) { return runtime(settings.runtimePath, "fsw"); }
fs::path findThRuntime(const LauncherSettings& settings) { return runtime(settings.thRuntimePath, "fswth"); }
}  // namespace fsw::launcher
