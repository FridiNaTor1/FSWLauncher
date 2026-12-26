#include "vita.h"
#include "vita_stage.h"
#include "data/finger_patch.h"
#include "vita_encoder.h"
#include "prepare_gxm.h"
#include "assets/languages.h"
#include "platform/sha256.h"
#include "platform/fs_util.h"
#include "main/collision_patch.h"
#include "main/motion_patch.h"
#include <fstream>
#include <map>
#include "platform/vita_pack.h"
#include "platform/vita_formats.h"
#include "assets.h"
#include "languages.h"
#include "epilogue3.h"
#include "upgrade.h"
#include "assets/vfs.h"
#include "assets/writer.h"
#include <algorithm>
#include <cstring>
#include <mutex>
#include <set>

namespace fsw::vita {
namespace fs = std::filesystem;
using namespace install;

static bool isMovie(std::string_view name) {
    return name.ends_with(".PSS") || name.ends_with(".bik") || name.ends_with(".stream");
}

static bool packageSource(const assets::Library& library, uint32_t i, assets::Source& s) {
    const auto& info = library.info(i);
    s.path = info.path;
    s.flags = info.flags;
    s.size = info.size;
    // (one open file per source, read by one writer thread at a time)
    auto file = std::shared_ptr<assets::File>(library.open(i));
    auto lock = std::make_shared<std::mutex>();
    if (!file) return false;
    s.read = [file, lock](uint64_t offset, void* data, size_t size) {
        std::lock_guard guard(*lock);
        return file->read(offset, data, size);
    };
    return true;
}

// The decoder needs seekable files. Copy the winning language movie to the
// private stage, even when the desktop reads it from an override package.
static bool copyMovie(const fs::path& root, const assets::Source& source,
                      std::vector<std::string>& movies, std::string* error) {
    const auto relative = pathFromUtf8(source.path);
    if (relative.has_root_path() || relative.lexically_normal() != relative ||
        !assets::NormalizePath(source.path).starts_with("LANGUAGES/")) return false;
    const auto out = root / relative;
    std::error_code ec;
    fs::create_directories(out.parent_path(), ec);
    std::ofstream copy(out, std::ios::binary);
    std::vector<char> buffer(1 << 20);
    uint64_t at = 0;
    while (copy && at < source.size) {
        const auto n = size_t(std::min<uint64_t>(source.size - at, buffer.size()));
        if (!source.read(at, buffer.data(), n) || !copy.write(buffer.data(), std::streamsize(n))) break;
        at += n;
    }
    copy.close();
    if (!copy || at != source.size) {
        if (error) *error = "cannot copy " + source.path;
        return false;
    }
    if (std::find(movies.begin(), movies.end(), source.path) == movies.end()) movies.push_back(source.path);
    return true;
}

bool overrides(const fs::path& install, const fs::path& root, std::string* error, std::vector<std::string>* movies) {
    std::error_code ec;
    const auto dir = install / assets::kFolder;
    if (!fs::is_regular_file(dir / assets::kOverrideIndexName, ec)) return true;
    auto library = assets::Library::Load(dir, assets::kOverrideIndexName, error);
    if (!library) return false;
    std::vector<assets::Source> sources;
    for (uint32_t i = 0; i < library->fileCount(); ++i) {
        auto& source = sources.emplace_back();
        if (!packageSource(*library, i, source)) return false;
        const auto key = assets::NormalizePath(source.path);
        if (movies && key.starts_with("LANGUAGES/") && key.find("/MOVIES/") != std::string::npos &&
            !copyMovie(root, source, *movies, error)) return false;
    }
    for (const auto& a : library->assetEntries()) {
        if (a.file >= sources.size()) return false;
        sources[a.file].assetKind = a.kind;
        std::memcpy(sources[a.file].assetKey, a.key, 32);
    }
    assets::WriteOptions options;
    options.compress = false;
    fs::create_directories(root / assets::kFolder, ec);
    return assets::Write(root / assets::kFolder, assets::kOverrideIndexName, "override-", sources, options, nullptr, error);
}

bool languages(const fs::path& install, const fs::path& root, std::string* error, std::vector<std::string>* movies) {
    std::error_code ec;
    const auto dir = install / assets::kFolder;
    std::shared_ptr<assets::Library> library;
    if (fs::is_regular_file(dir / assets::kIndexName, ec)) {
        library = assets::Library::Load(dir, assets::kIndexName, error);
        if (!library) return false;
    }
    std::vector<assets::Source> sources;
    // Use the same case-insensitive precedence as the upgrade planner.
    const auto have = installLanguages(install, library.get());
    std::set<std::string> copied;
    std::vector<std::string> local;
    for (const auto* paths : {&have.loose, &have.packaged}) {
        for (const auto& path : *paths) {
            const auto key = assets::NormalizePath(path);
            if (!key.starts_with("LANGUAGES/") || key == "LANGUAGES/RUSSIAN/TEXT.LNG" ||
                key == "LANGUAGES/RUSSIAN/LANGUAGE.INI") continue;
            const size_t a = path.find('/'), b = path.find('/', a + 1);
            if (b == std::string::npos) continue;
            const auto group = assets::LanguagePackGroup(path.substr(a + 1, b - a - 1));
            assets::Source source;
            if (paths == &have.loose) {
                const auto relative = pathFromUtf8(path);
                if (relative.has_root_path() || relative.lexically_normal() != relative) return false;
                source = assets::FileSource(install / relative, path, group);
            } else {
                const auto index = library->find(path);
                if (!index || !packageSource(*library, *index, source)) return false;
                source.group = group;
            }
            if (key.find("/MOVIES/") != std::string::npos) {
                if (!copyMovie(root, source, movies ? *movies : local, error)) return false;
            } else {
                copied.insert(key);
                sources.push_back(std::move(source));
            }
        }
    }
    // Keep existing descriptors, including mods. Generate missing ones
    // and refresh the project's Russian translation on each export.
    const auto& manifest = installedManifest(install);
    const auto* release = releaseOf(manifest);
    for (const auto& pack : mergeLanguagePacks(manifest, release ? release->id : "", have.packs)) {
        if (copied.contains(assets::NormalizePath(assets::LanguageInfoPath(pack.folder)))) continue;
        for (auto& source : languageSources(pack)) sources.push_back(std::move(source));
    }
    if (sources.empty()) return true;
    assets::WriteOptions options;
    options.compress = false;  // (no zlib on the Vita)
    fs::create_directories(root / assets::kFolder, ec);
    return assets::Write(root / assets::kFolder, assets::kIndexName, "", sources, options, nullptr, error);
}

// The game's file of signed-in accounts (fsw/network/account_store.h), beside its fsw.ini.
static constexpr char accountsFile[] = "warriorspy-accounts.txt";

// Only rotate a recognised older export. Keep the entire original until
// after conversion, including files outside the launcher's inventory.
static bool olderPack(const fs::path& dir) {
    if (fs::is_symlink(dir) || fs::is_symlink(dir / inventory)) return false;
    std::ifstream input(dir / inventory, std::ios::binary);
    std::string header;
    constexpr std::string_view prefix = "FSW-VITA-";
    constexpr auto current = std::string_view(version).substr(prefix.size());
    constexpr auto revision = current.substr(0, current.find('-'));
    if (!std::getline(input, header) || !header.starts_with(prefix)) return false;
    const auto rest = std::string_view(header).substr(prefix.size());
    const auto number = rest.substr(0, rest.find('-'));
    if (number.empty() || number.front() == '0' || number.find_first_not_of("0123456789") != number.npos ||
        number.size() > revision.size() || (number.size() == revision.size() && number >= revision) ||
        rest.size() != number.size() + 1 + 64 + 1 + 64) return false;
    const auto patch = rest.substr(number.size() + 1, 64);
    if (patch.find_first_not_of("0123456789abcdef") != patch.npos || rest[rest.size() - 65] != ' ') return false;
    bool install = false;
    return verifyRecords(input, header.substr(header.size() - 64), [&](const std::string& path, const std::string&) {
        if (path == "fsw_install.ini") install = true;
        return true;
    }) && install;
}

Result prepare(const fs::path& source, const fs::path& output, const ProgressFn& report) try {
    if (holdsTh(source)) return prepareTh(source, output, report);
    const auto& manifest = installedManifest(source);
    if (quickCheckAll(source).kind != VerifyReport::Kind::Ok)
        return {Status::BadData, "Verify or repair the selected installation first."};
    Stage folder;
    if (auto r = folder.open(output, "FSW", source, olderPack); r.status != Status::Ok) return r;
    // An upgraded install (upgrade.h): the PS2 levels it was upgraded with (<install>/PS2, epilogue3.h) go along.
    const auto imported = epilogue3Files(source);
    uint64_t importBytes = 0;
    for (const auto& f : imported) importBytes += f.size;
    Progress p{Progress::Phase::Copying, 0, totalBytes(manifest) + importBytes, 0, manifest.files.size() + imported.size(), {}};
    // Raw data, texture cache and converted movie tracks. Check actual
    // writes as well, as encoded size depends on the source material.
    // BOLT/MMIVIDEF.BLT, or the region's own name (US, JP, KR); a release without one has separate movies.
    std::string videoArchive = "BOLT/MMIVIDEF.BLT";
    for (const auto& file : manifest.files)
        if (std::string_view(file.path).starts_with("BOLT/MMIVID")) videoArchive = file.path;
    uint64_t reserve = 64ull << 20;
    for (const auto& file : manifest.files) {
        std::string_view path = file.path;
        // PAL menu reel in YUV420, and the in-game movies' AVC (about the archive's own size at kIpuMovieQp)
        if (path == videoArchive) reserve += 176ull * 768 * 3 / 2 * 451 + file.size;
        if (isMovie(path)) reserve += file.size * 2;
        if (path == "FSW.BLT" || path.ends_with(".PAK") || path.ends_with(".pak")) reserve += file.size;
    }
    if (auto r = folder.reserve(p.bytesTotal + reserve); r.status != Status::Ok) return r;
    if (auto r = folder.create(); r.status != Status::Ok) return r;
    const auto& stage = folder.dir;
    auto& hashes = folder.hashes;
#ifndef FSW_VITA_MOVIES
    // Keep the GUI and the rest of the launcher available on decoder-only builds.
    if (!report || report(p))
        return {Status::IoError, "Vita preparation requires a launcher built with movie decoding."};
    return {Status::Cancelled, "Preparation cancelled."};
#else
    if (!fs::is_regular_file(encoderPath())) {
        if (report && !report(p)) return {Status::Cancelled, "Preparation cancelled."};
        return {Status::IoError, "Vita movie encoder missing. Restore the bundled ffmpeg next to the launcher."};
    }
#endif
    // A packed install (notes/ASSETS.md) gives its files back from the packages; the Vita keeps plain files.
    std::shared_ptr<assets::Library> library;
    if (packed(source)) {
        std::string error;
        library = assets::Library::Load(source / assets::kFolder, assets::kIndexName, &error);
        if (!library) return {Status::BadData, "Cannot read the packages: " + error};
    }
    // Reserve the remaining progress range for texture decoding and encoding (the import counts as copied data).
    const auto sourceSize = p.bytesTotal;
    p.bytesTotal *= 2;
    for (const auto& file : manifest.files) {
        p.file = file.path;
        // The importer does not use the disc boot executable or boot configuration.
        if (p.file == "SYSTEM.CNF" || (manifest.disc.bootFile && p.file == manifest.disc.bootFile)) {
            p.bytesDone += file.size;
            ++p.fileIndex;
            continue;
        }
        std::unique_ptr<assets::File> logical;
        std::string expected = file.sha256;
        uint64_t size = file.size;
        if (auto index = library ? library->find(file.path) : std::nullopt) {
            logical = library->open(*index);
            size = logical->size();
            if (library->info(*index).flags & assets::kDerived) {  // e.g. FSW.BLT with raw members
                static const char* digits = "0123456789abcdef";
                expected.clear();
                for (uint8_t b : library->info(*index).sha256) expected += digits[b >> 4], expected += digits[b & 15];
            }
        }
        std::ifstream in;
        if (!logical) in.open(source / file.path, std::ios::binary);
        uint64_t left = file.size;  // (a derived file may have another size)
        auto r = folder.copy(file.path, size, expected, [&](uint64_t at, char* to, size_t n) {
            return logical ? logical->read(at, to, n) : bool(in.read(to, std::streamsize(n)));
        }, [&](uint64_t n) {
            const auto counted = std::min(n, left);
            left -= counted, p.bytesDone += counted;
            return n || !report || report(p);
        });
        if (r.status != Status::Ok) return r;
        ++p.fileIndex;
    }
    // the PS2 import's files, checked against its marker (derived files: their own SHA-256 there), then the marker
    for (const auto& f : imported) {
        p.file = f.path;
        std::unique_ptr<assets::File> logical;
        if (auto index = library ? library->find(f.path) : std::nullopt) logical = library->open(*index);
        std::ifstream in;
        if (!logical) in.open(source / f.path, std::ios::binary);
        if (!logical && !in) return {Status::BadData, "Repair the source file " + p.file};
        auto r = folder.copy(f.path, f.size, f.sha256, [&](uint64_t at, char* to, size_t n) {
            return logical ? logical->read(at, to, n) : bool(in.read(to, std::streamsize(n)));
        }, [&](uint64_t n) {
            p.bytesDone += n;
            return n || !report || report(p);
        });
        if (r.status != Status::Ok) return r;
        ++p.fileIndex;
    }
    if (!imported.empty())
        fs::copy_file(source / kPs2ImportDir / kPs2ImportMarker, stage / kPs2ImportDir / kPs2ImportMarker);
    if (fs::is_regular_file(source / kUpgradeRecord)) fs::copy_file(source / kUpgradeRecord, stage / kUpgradeRecord);
    fs::copy_file(source / kMarkerName, stage / kMarkerName);
    p.phase = Progress::Phase::Finishing;
    p.fileIndex = 0;
    const bool hasPanels = hashes.contains(videoArchive);
    p.fileCount = hasPanels ? 3 : 1;
    for (const auto& file : manifest.files)
        if (isMovie(file.path)) ++p.fileCount;
    bool cancelled = false;
    auto progress = [&](const std::string& name) {
        p.file = name;
        if (report && !report(p)) cancelled = true;
        return !cancelled;
    };
    auto failed = [&]() -> Result {
        return cancelled ? Result{Status::Cancelled, "Preparation cancelled."}
                         : Result{Status::IoError, "Conversion failed for " + p.file};
    };
    const auto patches = stage / "vita/patches";
    fs::create_directories(patches);
    auto writePatch = [&](const std::string& name, std::span<const char> bytes) {
        if (!progress(name) || bytes.empty()) return false;
        std::ofstream file(patches / name, std::ios::binary);
        file.write(bytes.data(), bytes.size());
        file.close();
        return bool(file);
    };
    if (!writePatch("soldier.fsm", MotionPatch())) return failed();
    const auto glove=finger::package();
    if (!writePatch("fingers.fsh",{reinterpret_cast<const char*>(glove.data()),glove.size()})) return failed();
    static constexpr const char* levels[] = {
#include "vita_levels.inc"
    };
    for (auto level : levels)
        if (!writePatch(std::string(level) + ".fsc", CollisionPatch(level))) return failed();
    // the language packages (stored chunks), before the texture cache mounts the stage
    std::vector<std::string> languageMovies;
    if (std::string error; !progress("assets/index.fswi") || !languages(source, stage, &error, &languageMovies)) {
        if (cancelled) return failed();
        return {Status::IoError, "Cannot write the languages for the Vita: " + error};
    }
    // the owner's edits and mods: on the Vita too, and in its level streams (stageGxm mounts them)
    if (std::string error; !progress("assets/overrides.fswi") || !overrides(source, stage, &error, &languageMovies)) {
        if (cancelled) return failed();
        return {Status::IoError, "Cannot write the mods for the Vita: " + error};
    }
    // One checked graphics stream per level and look. The PC / Xbox level
    // paks lose the texels their streams hold and are hashed again below.
    if (!stageGxm(stage, hashes, progress)) return failed();
    p.bytesDone = sourceSize + sourceSize * ++p.fileIndex / p.fileCount;
#ifdef FSW_VITA_MOVIES
    if (hasPanels) {
        if (!panels(stage, stage / videoArchive, [&] { return progress(videoArchive); })) return failed();
        p.bytesDone = sourceSize + sourceSize * ++p.fileIndex / p.fileCount;
        // the in-game movies (Chapter 1's intro, the finale, the lessons' and the bonus films) for the hardware decoder
        if (!ipuMovies(stage, stage / videoArchive, [&](const std::string& name) { return progress(name); }))
            return failed();
        p.bytesDone = sourceSize + sourceSize * ++p.fileIndex / p.fileCount;
    }
    std::vector<std::string> clips;
    for (const auto& file : manifest.files) {
        std::string name = file.path;
        if (!isMovie(name)) continue;
        if (!name.ends_with(".PSS")) {
            clips.push_back(name);
            continue;
        }
        if (!progress(name) || !movie(stage / name, true, [&] { return progress(name); })) return failed();
        p.bytesDone = sourceSize + sourceSize * ++p.fileIndex / p.fileCount;
    }
    if (!clips.empty()) {
        const auto start = p.fileIndex;
        // Report each new input once, including the shell's embedded clips.
        size_t inputs = 0;
        std::string last;
        if (!pcMovies(stage, clips, [&](const std::string& name) {
            if (name != last) {
                last = name;
                p.fileIndex = start + std::min(inputs++, clips.size() - 1);
                p.bytesDone = sourceSize + sourceSize * p.fileIndex / p.fileCount;
            }
            return progress(name);
        })) return failed();
        // Only the converted tracks are read on Vita. Leave the source install untouched.
        for (const auto& name : clips) {
            fs::remove(stage / name);
            hashes.erase(name);
        }
        p.fileIndex = start + clips.size();
        p.bytesDone = sourceSize + sourceSize * p.fileIndex / p.fileCount;
    }
    // the language packages' own movies (an upgrade's kept attract loops, a mod's): converted the same way
    for (const auto& name : languageMovies) {
        std::string lower = name;
        for (char& c : lower) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (!lower.ends_with(".pss") && !lower.ends_with(".bik") && !lower.ends_with(".stream")) continue;
        const auto path = stage / pathFromUtf8(name);
        if (!progress(name) || !movie(path, lower.ends_with(".pss"), [&] { return progress(name); })) return failed();
        fs::remove(path);  // the language descriptor resolves to the three prepared tracks
    }
#endif
    return folder.publish(version, progress, {"fsw.ini", "fsw.ini.fsw-prev", "saves", accountsFile}, accountsFile);
} catch (const std::exception& e) {
    return {Status::IoError, e.what()};
}
}
