#pragma once
// The launcher's update check and in-place update of its own release package. Adapted from SafeHouse's
// launcher/update.h (MIT, same author); RELEASING.md describes the releases it reads.
//
// Check: GitHub's API for the latest release of FridiNaTor1/FSWLauncher (drafts and pre-releases are never "latest").
// Every release carries FSWLauncher-update.json (tools/release/release_manifest.py): its version, commit and UTC
// build date, each package's file name, size and SHA-256, and which package updates which kind of installation. The
// manifest's notes (CHANGELOG.md's section for that version) are what the launcher shows as "what's new".
//
// The release packaging identifies self-updating installations with fsw-package.ini:
//   Linux AppImage    (kind linux-appimage, $APPIMAGE set by the AppImage runtime): the new AppImage is downloaded
//                     beside the old one, checked, and renamed over it (one atomic rename, the old file's permissions).
//   Windows portable  (kind windows-portable): the zip is downloaded into <folder>\.update, checked and unpacked. The
//                     running fsw-launcher.exe cannot replace itself, so a copy of the new one (with the package's
//                     DLLs) runs from <folder>\.update\helper, waits for the launcher to exit, swaps the files (each
//                     replaced file kept aside until the whole swap succeeded; any failure puts every old file back),
//                     and starts the launcher again.
//   macOS arm64       (kind macos-arm64, marker in Contents/Resources): verify the new app and atomically exchange
//                     whole bundles on the same volume, keeping all signed resources together.
//   Android           (kind android-package, the phones' and tablets' APK): the APK is downloaded into the app's own
//                     files and checked: size, SHA-256, package name, a higher version and this app's signing key. Then
//                     Android's installer gets it (android/java-phone SelfUpdate); it asks the player when it has to,
//                     and replaces the app, whose data stays. The Quest package (another package name) has no check.
// The Vita has no update check (its package is a plain download on the release page).
// Nothing outside the package's own files is touched: settings, saves and the game install live in the user's
// config / data folders (settings.h), never in the package folder, and extra files beside the programs in a
// Windows portable install are left alone. A failed update keeps the old version and says why (update-result.ini,
// shown by the next start).
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "http.h"

namespace fsw::update {
namespace fs = std::filesystem;

inline constexpr const char* kApiUrl = "https://api.github.com/repos/FridiNaTor1/FSWLauncher/releases/latest";
inline constexpr const char* kReleasesPage = "https://github.com/FridiNaTor1/FSWLauncher/releases/latest";
inline constexpr const char* kManifestName = "FSWLauncher-update.json";
inline constexpr const char* kPackageMarker = "fsw-package.ini";
// Test hooks: another API address (a local server), and with it a pretended version of this build (so a development
// build can be tested). The version hook is ignored without the address.
inline constexpr const char* kApiUrlEnv = "FSW_UPDATE_URL";
inline constexpr const char* kTestVersionEnv = "FSW_UPDATE_TEST_VERSION";

using Log = std::function<void(const std::string&)>;

// ------------------------------------------------------------ versions
// This build's version (VersionString(), or the test hook's).
std::string currentVersion();
// Release builds check for updates; development builds only when a test points the check at its own server.
bool checksAllowed();
// "v0.1.42" / "0.1.42" -> {0, 1, 42}; empty when it is not a version ("0.2.0-rc1": the numbers before the suffix).
std::vector<int> versionParts(std::string version);
// <0, 0, >0 like strcmp; missing parts count as 0.
int compareVersions(const std::string& a, const std::string& b);

// ------------------------------------------------------------ releases
struct Package {
    std::string key, file, sha256, url;
    uint64_t size = 0;
};
struct Release {
    std::string tag, version, commit, date, notes, page;
    std::map<std::string, Package> packages;     // by key ("linux-appimage", "windows-portable", ...)
    std::map<std::string, std::string> updater;  // installation kind -> package key
};
// Reads a release from GitHub's API answer and the release's FSWLauncher-update.json (no network; tests).
// Throws with a short reason.
Release parseRelease(const std::string& apiJson, const std::string& manifestJson);
// The latest release and its manifest. Throws with a short reason (offline, no manifest, ...).
Release fetchLatest(const std::atomic<bool>* cancel = nullptr);

// ------------------------------------------------------------ this installation
enum class Kind { Unsupported, AppImage, WindowsPortable, MacBundle, AndroidPackage };
const char* kindKey(Kind kind);
Kind kindFromKey(const std::string& key);
struct Install {
    Kind kind = Kind::Unsupported;
    fs::path target;   // the AppImage file or the package folder that is replaced
    fs::path staging;  // where the download goes: beside the target, on the same drive
    std::string reason;  // why this copy cannot update itself
};
Install detectInstall();
#ifdef __ANDROID__
// Android's own look at a downloaded package (android/launcher_platform.cpp): "" when it can replace this app.
extern std::string (*checkPackage)(const std::string& file);
#endif
// The package a release offers for this installation, or nothing.
std::optional<Package> packageFor(const Release& release, const Install& install);

// ------------------------------------------------------------ staging and the swap
struct Plan {
    Kind kind = Kind::Unsupported;
    fs::path source;   // the new AppImage, or the unpacked package folder
    fs::path target;
    fs::path staging;
    std::string version, fromVersion;
};
void savePlan(const Plan& plan, const fs::path& file);
Plan loadPlan(const fs::path& file);  // throws when it is not a plan
// Downloads the package beside the installation, checks its size and SHA-256 against the manifest and unpacks it.
// Nothing of the installation changes. Throws with a reason (the download is removed again).
Plan stage(const Release& release, Install install, const net::Progress& progress, const std::atomic<bool>* cancel,
           const Log& log);
// The swap. Throws with a message for the player; the previous version stays in place on failure.
void apply(const Plan& plan, const Log& log, int attempts = 40);
// The launcher of the updated installation, started on its own (it outlives this process).
void startLauncher(const Plan& plan);
#ifdef _WIN32
// Windows: starts the helper (a copy of the new launcher in <staging>\helper) that waits for this process to end,
// applies the plan and (restart) starts the launcher. Throws when it cannot be started.
void launchHelper(const Plan& plan, bool restart);
#endif
// --apply-update PLAN [--wait-pid PID] [--restart] [--attempts N]: the swap as its own process (the Windows helper;
// tests). Writes the result file; returns the exit code (0 updated, 1 failed, 2 bad arguments).
int applyMain(const std::vector<std::string>& args);
// After the launcher's window closed with a staged plan: Linux and macOS apply it here, Windows hands it to the helper; the
// result is written for the next start, and (restart) the launcher starts again (the new one, or the old one after a
// failure, which then shows why).
void finish(const Plan& plan, bool restart);

// The result the next start shows ("Updated to 0.2.0" / why it failed), in the launcher's config folder.
struct Result {
    bool ok = false;
    std::string version, fromVersion, message;
};
fs::path resultFile();
void writeResult(const Plan& plan, bool ok, const std::string& message);
// (Android: written as ok before the installer takes the package, for it ends this process; an update that did not
// happen is a failed one at the next start.)
// The last update's result (and forgets it), or nothing.
std::optional<Result> takeResult();
// Leftovers of an earlier update (the old files, the helper, a download that was not used).
void cleanup(const Install& install);
}  // namespace fsw::update
