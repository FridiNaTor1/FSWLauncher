#include "xbox_manifest.h"
// See settings.h.
#include "settings.h"
#include "upgrade.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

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
ini::Document readDocument(const fs::path& file) {
    std::string text;
    return ini::readFile(file, text) ? ini::parse(text) : ini::Document{};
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
    return "ENG";
}

std::string systemLauncherLanguage() {
    const std::string locale = systemLocale();
    return locale == "ja" ? "JPN" : locale == "ko" ? "KOR" : systemGameLanguage();
}

std::string launcherLanguage(const LauncherSettings& s) {
    for (const GameLanguage& l : kLauncherLanguages)
        if (s.language == l.code) return s.language;
    return systemLauncherLanguage();
}

std::string GameSettings::effectiveLanguage() const {
    return knownLanguage(language) ? language : systemGameLanguage();
}

fs::path configDir() { return userConfigDir(kAppFolder); }
fs::path defaultInstallDir() { return userDataDir(kAppFolder) / "games" / "fsw"; }
fs::path launcherIniPath() { return configDir() / "launcher.ini"; }
fs::path gameIniPath() { return configDir() / "fsw.ini"; }

LauncherSettings loadLauncherSettings(const fs::path& file) {
    const ini::Document doc = readDocument(file);
    LauncherSettings s;
    if (auto* v = doc.find("vita", "asset_url")) s.vitaUrl = *v;
    if (auto* v = doc.find("vita", "sha256")) s.vitaSha256 = *v;
    if (const std::string* v = doc.find("launcher", "install_dir")) s.installDir = pathFromUtf8(*v);
    if (const std::string* v = doc.find("launcher", "runtime")) s.runtimePath = pathFromUtf8(*v);
    if (const std::string* v = doc.find("launcher", "last_image")) s.lastImage = pathFromUtf8(*v);
    s.pcData = toInt(doc.find("launcher", "pc_data"), 0, 0, 1) == 1;
    if (toInt(doc.find("launcher", "ps2_usa"), 0, 0, 1)) selectData(s, install::ps2UsaManifest());
    if (toInt(doc.find("launcher", "ps2_pal_retail"), 0, 0, 1)) selectData(s, install::ps2PalManifest());
    if (auto* id = doc.find("launcher", "xbox_release"))
        for (const auto& r : install::kXboxReleases)
            if (*id == r.folder) selectData(s, r.manifest);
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
    return s;
}

bool saveLauncherSettings(const LauncherSettings& s, const fs::path& file) {
    ini::Document doc = readDocument(file);
    doc.set("vita", "asset_url", s.vitaUrl);
    doc.set("vita", "sha256", s.vitaSha256);
    doc.set("launcher", "install_dir", pathToUtf8(s.installDir));
    doc.set("launcher", "runtime", pathToUtf8(s.runtimePath));
    doc.set("launcher", "ps2_usa", s.ps2Usa ? "1" : "0");
    doc.set("launcher", "ps2_pal_retail", s.ps2PalRetail ? "1" : "0");
    doc.set("launcher", "xbox_release", s.xboxRelease);
    doc.set("launcher", "pc_data", s.pcData ? "1" : "0");
    doc.set("launcher", "last_image", pathToUtf8(s.lastImage));
    doc.set("launcher", "keep_plain_files", s.keepPlainFiles ? "1" : "0");
    doc.set("launcher", "button_prompts", promptName(s.prompts));
    doc.set("launcher", "ui_scale", std::to_string(s.uiScalePercent));
    doc.set("launcher", "language", s.language);
    doc.set("updates", "check", s.checkUpdates ? "1" : "0");
    return ini::writeFileAtomic(file, ini::serialize(doc, "FSW launcher settings (fsw-launcher). Empty paths: the defaults."));
}

GameSettings loadGameSettings(const fs::path& file) {
    const ini::Document doc = readDocument(file);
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
    s.internalHeight = toInt(doc.find("display", "internal_height"), 0, 0, 16384);
    s.fsr = toBool(doc.find("display", "fsr"), false);
    s.dynamic = toBool(doc.find("display", "dynamic_resolution"), false);
    s.vsync = toBool(doc.find("display", "vsync"), true);
    s.fpsLimit = toInt(doc.find("display", "fps_limit"), 0, 0, 1000);
    s.smoothMotion = toBool(doc.find("display", "smooth_motion"), true);
    // Same values as the game (fsw/ui/display_menu.h ToneFromSettings); an older ps2_colours = 1 still means PS2.
    if (const std::string* v = doc.find("display", "colours")) s.colours = *v == "ps2" ? 1 : *v == "port" ? 0 : 2;
    else if (const std::string* v = doc.find("display", "ps2_colours")) s.colours = *v == "1" ? 1 : 2;
    s.simHz = toInt(doc.find("game", "sim_hz"), 60, 50, 60) == 50 ? 50 : 60;
    s.prompts = promptFrom(doc.find("input", "button_prompts"));
    s.graphics = game::ReadOptions(doc);
    s.upnp = toBool(doc.find("warriorspy", "upnp"), true);
    return s;
}

bool saveGameSettings(const GameSettings& s, const fs::path& file) {
    ini::Document doc = readDocument(file);
    doc.set("game", "language", s.language);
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
    return ini::writeFileAtomic(file, ini::serialize(doc, "Full Spectrum Warrior settings, read by the game (fsw --settings).\n"
                                                     "language: system or ENG/FRE/GER/ITA/SPA/RUS (the game falls back to the system's language, then English); width/height 0: desktop size;\n"
                                                     "window_mode: windowed/borderless/fullscreen. sim_hz: the game's VBlank rate, 60 (NTSC) or 50 (PAL).\n"
                                                     "warriorspy upnp: 0/1 (the host asks its router to open the game's port)."));
}

fs::path dataDir(const LauncherSettings& settings, bool pc) {
    auto base = installDir(settings);
    return pc ? base / "pc" : base;
}

void selectData(LauncherSettings& s, const install::Manifest& m) {
    s.pcData = &m == &install::pcManifest();
    s.ps2Usa = &m == &install::ps2UsaManifest();
    s.ps2PalRetail = &m == &install::ps2PalManifest();
    s.xboxRelease.clear();
    for (const auto& r : install::kXboxReleases)
        if (&r.manifest == &m) s.xboxRelease = r.folder;
}

const install::Manifest& selectedManifest(const LauncherSettings& s) {
    for (const auto& r : install::kXboxReleases)
        if (s.xboxRelease == r.folder) return r.manifest;
    if (s.ps2Usa) return install::ps2UsaManifest();
    if (s.ps2PalRetail) return install::ps2PalManifest();
    return s.pcData ? install::pcManifest() : install::defaultManifest();
}

fs::path legacyDataDir(const LauncherSettings& s) {
    for (const auto& r : install::kXboxReleases)
        if (s.xboxRelease == r.folder) return installDir(s) / r.folder;
    if (s.ps2Usa) return installDir(s) / "ps2-usa";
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

fs::path findRuntime(const LauncherSettings& settings) {
    std::error_code ec;
    if (!settings.runtimePath.empty())
        return fs::is_regular_file(settings.runtimePath, ec) ? settings.runtimePath : fs::path();
    const fs::path dir = executableDir();
    if (dir.empty()) return {};
    // Next to the launcher, or in bin/ below it (the Linux package's top-level "FSW Launcher" copy).
    for (const fs::path& candidate : { dir / executableName("fsw"), dir / "bin" / executableName("fsw") })
        if (fs::is_regular_file(candidate, ec)) return candidate;
    return {};
}
}  // namespace fsw::launcher
