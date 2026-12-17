#pragma once
// File-system helpers shared by the launcher and the game runtime: atomic replace, the per-user data and config
// folders, the folder of the running executable. Linux/BSD code paths are the default; Windows and macOS have their
// own branches so the other platforms can follow.
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include "platform/windows_clean.h"
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <unistd.h>
#else
#include <unistd.h>
#endif

namespace fsw {
namespace fs = std::filesystem;

// Paths to and from UTF-8 text (settings files), the same on every platform.
inline fs::path pathFromUtf8(const std::string& text) {
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}
inline std::string pathToUtf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

// Replaces `destination` with `temporary` in one step (the old file stays whole until the rename).
inline bool atomicReplace(const fs::path& temporary, const fs::path& destination) {
#ifdef _WIN32
    return MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    std::error_code ec;
    fs::rename(temporary, destination, ec);
    return !ec;
#endif
}

namespace detail {
inline fs::path envPath(const char* name) {
    const char* value = std::getenv(name);
    return value && *value ? fs::path(value) : fs::path();
}
inline fs::path home() {
#ifdef _WIN32
    fs::path p = envPath("USERPROFILE");
#else
    fs::path p = envPath("HOME");
#endif
    return p.empty() ? fs::current_path() : p;
}
#ifdef _WIN32
inline fs::path knownFolder(REFKNOWNFOLDERID id) {
    PWSTR raw = nullptr;
    fs::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &raw)) && raw) out = raw;
    if (raw) CoTaskMemFree(raw);
    return out;
}
#endif
}  // namespace detail

// The per-user folder for program data (game installs): $XDG_DATA_HOME/<app> (default ~/.local/share/<app>),
// %LOCALAPPDATA%\<app>, ~/Library/Application Support/<app>.
inline fs::path userDataDir(const std::string& app) {
#ifdef _WIN32
    fs::path base = detail::knownFolder(FOLDERID_LocalAppData);
    if (base.empty()) base = detail::home() / "AppData" / "Local";
#elif defined(__APPLE__)
    fs::path base = detail::home() / "Library" / "Application Support";
#else
    fs::path base = detail::envPath("XDG_DATA_HOME");
    if (base.empty() || !base.is_absolute()) base = detail::home() / ".local" / "share";
#endif
    return base / app;
}

// The per-user folder for settings: $XDG_CONFIG_HOME/<app> (default ~/.config/<app>), %APPDATA%\<app>,
// ~/Library/Application Support/<app>.
inline fs::path userConfigDir(const std::string& app) {
#ifdef _WIN32
    fs::path base = detail::knownFolder(FOLDERID_RoamingAppData);
    if (base.empty()) base = detail::home() / "AppData" / "Roaming";
#elif defined(__APPLE__)
    fs::path base = detail::home() / "Library" / "Application Support";
#else
    fs::path base = detail::envPath("XDG_CONFIG_HOME");
    if (base.empty() || !base.is_absolute()) base = detail::home() / ".config";
#endif
    return base / app;
}

// The folder holding the running executable (empty when it cannot be found).
inline fs::path executableDir() {
#ifdef _WIN32
    wchar_t buffer[32768];
    const DWORD n = GetModuleFileNameW(nullptr, buffer, DWORD(std::size(buffer)));
    if (n == 0 || n >= std::size(buffer)) return {};
    return fs::path(buffer).parent_path();
#elif defined(__APPLE__)
    char buffer[4096];
    uint32_t size = sizeof(buffer);
    if (_NSGetExecutablePath(buffer, &size) != 0) return {};
    std::error_code ec;
    fs::path p = fs::canonical(buffer, ec);
    return ec ? fs::path(buffer).parent_path() : p.parent_path();
#else
    std::error_code ec;
    fs::path p = fs::read_symlink("/proc/self/exe", ec);
    return ec ? fs::path() : p.parent_path();
#endif
}

// Name of an executable on this platform ("fsw" -> "fsw.exe" on Windows).
inline std::string executableName(const std::string& base) {
#ifdef _WIN32
    return base + ".exe";
#else
    return base;
#endif
}
}  // namespace fsw
