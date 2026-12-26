#pragma once
// The asset pipeline over an install (notes/ASSETS.md): pack a plain install into the native packages (shared
// library + per-level packages), unpack it again, and the checks the launcher's verify uses for packed installs.
// No GUI here: the launcher's pages, its command line and the tests drive these functions.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "install.h"

namespace fsw::install {

struct PackOptions {
    // Which packages get zlib chunks (where it saves space): stored chunks load fastest (no inflate), compressed ones
    // save disk. Media = the audio and video packages only (streamed, read a little at a time): level data loads at
    // full speed while the big media files still shrink.
    enum class Compress { None, Media, All };
    Compress compress = Compress::Media;
};
struct PackResult {
    Status status = Status::Ok;
    std::string message;
    uint64_t sourceBytes = 0;  // the plain install's packed files
    uint64_t packedBytes = 0;  // index + packages
    uint64_t looseBytes = 0;   // files that stay loose (movies FFmpeg opens by path)
};

// Whether `dest` holds native packages (assets/index.fswi).
bool packed(const fs::path& dest);
// Whether a packed install must be packed again: loose Epilogue 3 import or language files to take in, or packages
// with missing or outdated project translations.
bool needsRepack(const fs::path& dest);
// The format of an install's files: plain, the current native packages, or packages of an older format version (the
// marker's [assets] format). The launcher shows UPGRADE in place of PLAY for Plain (pack()) and Old (a repair from
// the original source re-extracts and packs again) unless the user keeps plain files.
enum class InstallFormat { Plain, Current, Old };
InstallFormat installFormat(const fs::path& dest);
// The files of an asset override build (overrides.fswi, override-*.fswp): rebuilt mods, kept by pack and repair.
bool isOverrideFile(std::string_view name);
// A repair of a packed install: the files whose bytes in the packages are still the source's (SHA-256 of the
// manifest) come out as plain files, so only the damaged ones are read from the source again. Nothing when there is
// no room for them next to the packages. Returns the files written.
size_t unpackIntact(const fs::path& dest, const Manifest& manifest, const ProgressFn& progress = {});
// Removes the packages of `dest` (assets/ without its override files; the folder goes when empty).
bool removePackages(const fs::path& dest);
// Extract -> edit -> rebuild (notes/ASSETS.md sections 4, 5): the game runtime does the work
// (`fsw --extract-assets` / `--rebuild-assets`, fsw/modding/asset_tool.h); these give its folders and arguments.
// <install>/mods/edit is the owner's extracted copy; every other <install>/mods/<name> with an extracted.tsv or a
// languages/ folder (a language mod: fsw/modding/asset_tool.h) is a mod.
fs::path modsDir(const fs::path& dest);
fs::path editFolder(const fs::path& dest);
// The folders a rebuild uses, later ones winning: the mods by name, then the edit folder.
std::vector<fs::path> modFolders(const fs::path& dest);
std::vector<std::string> extractArguments(const fs::path& dest, const fs::path& folder, const std::string& kinds = {});
std::vector<std::string> rebuildArguments(const fs::path& dest, const std::vector<fs::path>& folders);

// Whether a manifest file stays a loose file in a packed install (FFmpeg opens these by path).
bool keepsLoose(std::string_view path);
// The package group of a manifest file ("" = the shared library), and for FSW.BLT the group of each member name.
std::string packageGroup(std::string_view path);
std::string boltMemberGroup(std::string_view memberName);

// Converts the plain install in `dest` (it must pass quickCheck) into native packages: writes assets/, checks
// every logical file read back from the packages against the manifest (derived files against the index), then
// removes the packed originals and records the packages in the marker. Interrupted or failed runs leave the
// plain install untouched. The Epilogue 3 import's files (epilogue3.h; not its marker) go into the packages too; a
// packed install with loose import files (an import after the pack) is packed again from its packages and those files.
PackResult pack(const fs::path& dest, const PackOptions& options = {}, const ProgressFn& progress = {});

// The pack step that ends every install path (owner, 2026-12-15): a fresh install, a repair and the Epilogue 3 import
// leave the shared library + per-level packages unless the user asked to keep the plain files.
struct InstallOptions {
    bool keepPlain = false;  // the Install page's "Keep plain files" (launcher.ini [launcher] keep_plain_files)
    bool prepareGraphics = true;  // Android defers this until the temporary image is gone
    PackOptions pack;
};
// After `done` (the result of install() or importEpilogue3() into `dest`): packs `dest` unless `done` failed, keepPlain
// is set or `dest` is packed already (and has no loose Epilogue 3 import files). Progress of the pack step comes with Progress::packing set. The install stays
// good when the pack step fails (pack() only removes the plain files once the packages read back right): the status
// stays Ok and the message says the files stayed plain; a cancelled pack step gives Cancelled. `packNote` gets the
// pack step's own sentence (empty when it did not run).
Result finishPacked(Result done, const fs::path& dest, const InstallOptions& options, const ProgressFn& progress = {},
                    std::string* packNote = nullptr);
// install() followed by the pack step (`manifest` as for install(): the tests pass their own).
Result installPacked(const fs::path& source, const fs::path& dest, const InstallOptions& options = {},
                     const ProgressFn& progress = {}, const Manifest& manifest = defaultManifest(),
                     std::string* packNote = nullptr);
// Free space a fresh install with the pack step needs at its peak (the plain files, the packages being written and
// the raw FSW.BLT stage), for the Install page.
uint64_t installPeakBytes(const Manifest& manifest, const InstallOptions& options = {});

// Writes `in` (a BOLT archive) to `out` with every member stored raw (flags | 0x08), the same groups, members and
// types; `memberOffsets` / `memberNames` get each member's data offset in `out` and its FSW.BLT name ("" when the
// archive has no name list). With `keep`, a member of group 0 after the name list whose name `keep` refuses is
// written empty (size 0): the directory, the member numbers and the name list stay those of `in`, so FindFSWFile
// still finds every kept member and finds the dropped ones empty. With `keepId`, a member whose id (group << 16 |
// member) it refuses is written empty the same way (archives without a name list: FSWAUDIO.BLT). The members are
// written one after another (no alignment padding). False with `error` on a read or write failure.
bool writeRawBolt(const fs::path& in, const fs::path& out, std::vector<uint64_t>* memberOffsets,
                  std::vector<std::string>* memberNames, std::string* error,
                  const std::function<bool(std::string_view name)>& keep = {},
                  const std::function<bool(uint32_t id)>& keepId = {});

// The packed install's check for verify / quickCheck: every manifest file is a logical file of the packages (or a
// loose file) with the right size; with `hash`, every logical file's SHA-256 read back through the packages.
VerifyReport checkPacked(const fs::path& dest, const Manifest& manifest, const ProgressFn* progress);

}  // namespace fsw::install
