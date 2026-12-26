#pragma once
// Installing Full Spectrum Warrior from a PS2 or Xbox image, PC folder or GOG installer. Identify the source,
// check files against the selected manifest, repair, verify, uninstall. No GUI here: the launcher's pages and
// its headless command line (main.cpp) both drive these functions, and the tests (tests/launcher_tests.cpp) too.
//
// An install folder is good only when its marker file (kMarkerName) exists: it is removed before any file is written
// and written last, after every file was checked, so an interrupted install or repair is never taken as good. Files are
// written as "<name>.part" and renamed into place once their SHA-256 matched.
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fsw_manifest.h"

namespace fsw::install {
namespace fs = std::filesystem;

inline constexpr const char* kMarkerName = "fsw_install.ini";
inline constexpr const char* kPartSuffix = ".part";

// The files and the disc a manifest describes. The default is the real one (fsw_manifest.h); the tests pass their own.
struct Manifest {
    std::span<const ManifestFile> files;
    DiscIdentity disc;
    const char* game = "fsw";  // the marker's `game`: "fsw", or "fswth" for Ten Hammers
    // An earlier list of the same release: an install made with it is still good; the files only it had go with the
    // next repair or uninstall.
    const char* formerId = "";
    std::span<const char* const> formerFiles = {};
};
const Manifest& defaultManifest();
const Manifest& pcManifest();
const Manifest& ps2UsaManifest();
// The PAL retail disc (ps2_pal_manifest.h): SLES-53114 like the review build (defaultManifest()), told apart by SYSTEM.CNF.
const Manifest& ps2PalManifest();
const Manifest& ps2JapanManifest();
const Manifest& ps2KoreaManifest();
// The PS2 releases besides the review build: `folder` is the release's id (upgrade.h) and names the ".partial" marker
// an install keeps while it runs.
struct Ps2Release {
    const char* folder;
    const Manifest* manifest;
};
std::span<const Ps2Release> ps2Releases();
// Full Spectrum Warrior: Ten Hammers (th_manifest.h): Xbox and PS2 images, the Steam folder, GOG's installer. `folder` is
// the release's id and names the ".partial" marker.
struct ThRelease {
    enum class Platform { Xbox, Pc, Ps2 };
    const char* folder;
    Platform platform;
    Manifest manifest;
};
std::span<const ThRelease> thReleases();
// Asked for, this one means "any release of Ten Hammers"; on its own it is the Xbox USA release, the port's reference.
// Never asked for by default: only the Ten Hammers page and the command line's own check pass it.
const Manifest& thManifest();
bool isTh(const Manifest& manifest);
// The release a Ten Hammers folder holds, whole or interrupted (thManifest() when none).
const ThRelease& installedThRelease(const fs::path& dest);
// The folder holds a Ten Hammers install, whole or interrupted.
bool holdsTh(const fs::path& dest);
// One of ps2Releases().
bool ps2ReleaseManifest(const Manifest& manifest);
// Select by marker, including interrupted PC installs. Unmanaged folders keep the PS2 default. (Both games.)
const Manifest& installedManifest(const fs::path& dest);
// A short fingerprint of a manifest (SHA-256 of its lines, first 16 hex digits), stored in the marker so an install made
// for another manifest is noticed.
std::string manifestId(const Manifest& manifest);

// Which disc files the port uses (the rule the manifest was made with, tools: --print-manifest): the main executable,
// SYSTEM.CNF, FSW.BLT, MODULES.BLT and the files in BOLT/, CINEMATI/, VIDEO/ and LANGUAGE/. Not DNAS300.IMG, NETGUI*,
// CNF/ or MODULES/*.IRX: the port has no DNAS, no Sony network GUI and loads no IOP modules.
bool portUsesDiscPath(std::string_view discPath, std::string_view bootFile);

// ---------------------------------------------------------------- disc identification
struct DiscCheck {
    enum class Kind {
        Unreadable,   // cannot be opened
        NotIso,       // not an ISO 9660 image
        NotPs2,       // no SYSTEM.CNF with a BOOT2 line
        OtherGame,    // a PS2 disc, but another boot file
        OtherBuild,   // the right boot file, but a different executable (another release or build of the game)
        Incomplete,   // the right executable, but a file of the manifest is missing or has another size
        Supported,
    };
    enum class Source { Disc, PcFolder, Gog, Xbox, ThFolder };  // ThFolder: a folder with a Ten Hammers release's files
    const Manifest* release = nullptr;  // Xbox XBE, PS2 boot file or PAL retail SYSTEM.CNF
    bool pc() const { return source == Source::PcFolder || source == Source::Gog; }
    const Manifest& dataManifest() const { return release ? *release : pc() ? pcManifest() : defaultManifest(); }
    Source source = Source::Disc;
    Kind kind = Kind::Unreadable;
    std::string bootFile;  // from SYSTEM.CNF
    std::string detail;    // what is wrong, for messages
    bool th = false;       // a release of Ten Hammers was asked for
    uint64_t imageSize = 0;
};
DiscCheck checkDisc(const fs::path& image, const Manifest& manifest = defaultManifest());
std::string describe(const DiscCheck& check);  // one sentence for the user

// ---------------------------------------------------------------- progress and results
struct Progress {
    enum class Phase { Checking, Copying, Verifying, Finishing };
    Phase phase = Phase::Checking;
    uint64_t bytesDone = 0, bytesTotal = 0;
    size_t fileIndex = 0, fileCount = 0;
    std::string file;  // manifest path being worked on
    bool preparing = false;  // progress in levels instead of bytes
    bool packing = false;  // the pack step that ends an install or import (assets.h installPacked / finishPacked)
};
// Called often (at least once per MB); returning false cancels.
using ProgressFn = std::function<bool(const Progress&)>;

enum class Status {
    Ok,
    Cancelled,
    DiscRejected,    // checkDisc did not say Supported
    NoSpace,         // not enough free space at the destination
    IoError,         // reading the image or writing the destination failed
    BadData,         // the image's data did not match the manifest (a damaged dump)
    Busy,            // another install into the same folder is running
};
struct Result {
    Status status = Status::Ok;
    std::string message;
    size_t filesWritten = 0, filesKept = 0;  // re-extracted / already good
    uint64_t bytesWritten = 0;
};

// Installs into `dest` (created when missing). Files already there and matching the manifest are kept, so the same
// call repairs a damaged install. `requiredFreeMargin` is kept free on top of the data (bytes).
Result install(const fs::path& image, const fs::path& dest, const ProgressFn& progress = {},
               const Manifest& manifest = defaultManifest(), uint64_t requiredFreeMargin = 64ull << 20);

// ---------------------------------------------------------------- verification
struct FileState {
    enum class Kind { Ok, Missing, WrongSize, WrongHash };
    std::string path;
    Kind kind = Kind::Ok;
};
struct VerifyReport {
    enum class Kind {
        NotInstalled,  // no folder, or none of the files
        Incomplete,    // files there, but no marker (an interrupted install)
        Damaged,       // marker there, but files missing or different
        Ok,
        Cancelled,
    };
    Kind kind = Kind::NotInstalled;
    std::vector<FileState> bad;  // every file that is not Ok
    std::string markerManifest;  // the manifest id the marker names
    size_t checked = 0;
};
// Full check: every file's size and SHA-256, and the marker.
VerifyReport verify(const fs::path& dest, const ProgressFn& progress = {}, const Manifest& manifest = defaultManifest());
// Quick check for the launcher's start (no hashing): the marker names this manifest and every file has its size.
VerifyReport quickCheck(const fs::path& dest, const Manifest& manifest = defaultManifest());
std::string describe(const VerifyReport& report);

// The source the install in `dest` was made from (the marker's `source_path`: the disc image, PC folder or GOG
// installer install() read; empty for installs made before 2026-12-15).
fs::path installSource(const fs::path& dest);
// A source as the install's records keep it: its absolute path, or a picked document's address (iso::isDocument).
fs::path sourceRecord(const fs::path& source);
bool sourceExists(const fs::path& source);

// Removes what install() wrote (the manifest's files, their ".part" leftovers, the marker) and then the folders that
// became empty. Other files in the folder are left alone. False with `error` when something could not be removed.
bool uninstall(const fs::path& dest, std::string* error = nullptr, const Manifest& manifest = defaultManifest());

// Bytes the manifest's files take.
uint64_t totalBytes(const Manifest& manifest = defaultManifest());

// SHA-256 of a whole file on disk ("" when it cannot be read). `progress(bytes)` is called per chunk; false cancels.
std::string hashFile(const fs::path& file, const std::function<bool(uint64_t)>& progress = {});

// Writes a manifest header for the files of `image` that portUsesDiscPath() selects (developer use: --print-manifest).
bool writeManifestHeader(const fs::path& image, std::string& out, std::string* error);
}  // namespace fsw::install
