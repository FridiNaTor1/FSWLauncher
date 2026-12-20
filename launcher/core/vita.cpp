#include "vita.h"
#include "vita_encoder.h"
#include "assets/languages.h"
#include "platform/sha256.h"
#include "platform/fs_util.h"
#include "main/collision_patch.h"
#include "main/motion_patch.h"
#include <fstream>
#include <map>
#include "platform/vita_pack.h"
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

// Only rotate a recognised older export. Keep the entire original until
// after conversion, including files outside the launcher's inventory.
static bool olderPack(const fs::path& dir) {
    if (fs::is_symlink(dir) || fs::is_symlink(dir / inventory)) return false;
    std::ifstream input(dir / inventory, std::ios::binary);
    std::string header;
    if (!std::getline(input, header) || !header.starts_with("FSW-VITA-") ||
        header.size() != sizeof(version) + 64 || header[9] < '1' || header[9] >= version[9] ||
        header[10] != '-' || header[sizeof(version) - 1] != ' ') return false;
    const std::string_view patch(header.data() + 11, sizeof(version) - 12);
    if (patch.find_first_not_of("0123456789abcdef") != std::string_view::npos) return false;
    bool install = false;
    return verifyRecords(input, header.substr(sizeof(version)), [&](const std::string& path, const std::string&) {
        if (path == "fsw_install.ini") install = true;
        return true;
    }) && install;
}

Result prepare(const fs::path& source, const fs::path& output, const ProgressFn& report) try {
    const auto& manifest = installedManifest(source);
    if (quickCheckAll(source).kind != VerifyReport::Kind::Ok)
        return {Status::BadData, "Verify or repair the selected installation first."};
    if (output.empty() || !fs::is_directory(output))
        return {Status::IoError, "Choose an existing output folder."};
    auto root = output / "data";
    const auto dest = root / "FSW", backup = root / "FSW.previous";
    if (fs::is_symlink(root) || fs::is_symlink(dest))
        return {Status::Busy, "Choose an output folder without links to another installation."};
    const bool upgrade = fs::exists(dest);
    if (upgrade && (!olderPack(dest) || fs::equivalent(source, dest)))
        return {Status::Busy, "Choose another folder or move the existing data/FSW first."};
    if (upgrade && (fs::exists(backup) || fs::is_symlink(backup)))
        return {Status::Busy, "Move the previous backup data/FSW.previous before preparing again."};
    fs::create_directories(root);
    // An upgraded install (upgrade.h): the PS2 levels it was upgraded with (<install>/PS2, epilogue3.h) go along.
    const auto imported = epilogue3Files(source);
    uint64_t importBytes = 0;
    for (const auto& f : imported) importBytes += f.size;
    Progress p{Progress::Phase::Copying, 0, totalBytes(manifest) + importBytes, 0, manifest.files.size() + imported.size(), {}};
    // Raw data, texture cache and converted movie tracks. Check actual
    // writes as well, as encoded size depends on the source material.
    const auto videoArchive = std::any_of(manifest.files.begin(), manifest.files.end(), [](const auto& file) {
        return std::string_view(file.path) == "BOLT/MMIVIDUS.BLT";
    }) ? "BOLT/MMIVIDUS.BLT" : "BOLT/MMIVIDEF.BLT";
    uint64_t reserve = 64ull << 20;
    for (const auto& file : manifest.files) {
        std::string_view path = file.path;
        // PAL menu reel in YUV420, and the in-game movies' AVC (about the archive's own size at kIpuMovieQp)
        if (path == videoArchive) reserve += 176ull * 768 * 3 / 2 * 451 + file.size;
        if (isMovie(path)) reserve += file.size * 2;
        if (path == "FSW.BLT" || path.ends_with(".PAK") || path.ends_with(".pak")) reserve += file.size;
    }
    if (fs::space(root).available < p.bytesTotal + reserve)
        return {Status::NoSpace, "Insufficient space. Allow " + std::to_string((p.bytesTotal + reserve + 1048575) >> 20) + " MiB for data and conversion."};
    const auto stage = root / "FSW.partial";
    if (!fs::create_directory(stage))
        return {Status::Busy, "A preparation folder already exists. Check data/FSW.partial."};
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ec; if (!dir.empty()) fs::remove_all(dir, ec); }
    } cleanup{stage};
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
    std::vector<char> buffer(1 << 20);
    std::map<std::string, std::string> hashes;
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
        fs::create_directories((stage / file.path).parent_path());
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
        std::ofstream out(stage / file.path, std::ios::binary);
        Sha256 hash;
        for (uint64_t at = 0; at < size;) {
            if (report && !report(p)) return {Status::Cancelled, "Preparation cancelled."};
            auto n = std::min<uint64_t>(size - at, buffer.size());
            if (!(logical ? logical->read(at, buffer.data(), n) : bool(in.read(buffer.data(), n))) || !out.write(buffer.data(), n))
                return {Status::IoError, "Cannot copy " + p.file};
            hash.update(buffer.data(), n);
            at += n;
            p.bytesDone += std::min(n, file.size - std::min(file.size, at - n));
        }
        out.close();
        if (!out) return {Status::IoError, "Cannot finish " + p.file};
        if (hash.hex() != expected) return {Status::BadData, "Repair the source file " + p.file};
        hashes[file.path] = expected;
        ++p.fileIndex;
    }
    // the PS2 import's files, checked against its marker (derived files: their own SHA-256 there), then the marker
    for (const auto& f : imported) {
        p.file = f.path;
        fs::create_directories((stage / f.path).parent_path());
        std::unique_ptr<assets::File> logical;
        if (auto index = library ? library->find(f.path) : std::nullopt) logical = library->open(*index);
        std::ifstream in;
        if (!logical) in.open(source / f.path, std::ios::binary);
        if (!logical && !in) return {Status::BadData, "Repair the source file " + p.file};
        std::ofstream out(stage / f.path, std::ios::binary);
        Sha256 hash;
        for (uint64_t at = 0; at < f.size;) {
            if (report && !report(p)) return {Status::Cancelled, "Preparation cancelled."};
            const auto n = std::min<uint64_t>(f.size - at, buffer.size());
            if (!(logical ? logical->read(at, buffer.data(), n) : bool(in.read(buffer.data(), n))) || !out.write(buffer.data(), n))
                return {Status::IoError, "Cannot copy " + p.file};
            hash.update(buffer.data(), n);
            at += n;
            p.bytesDone += n;
        }
        out.close();
        if (!out) return {Status::IoError, "Cannot finish " + p.file};
        if (hash.hex() != f.sha256) return {Status::BadData, "Repair the source file " + p.file};
        hashes[f.path] = f.sha256;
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
    // the owner's edits and mods: on the Vita too, and in its texture cache (textures() mounts them)
    if (std::string error; !progress("assets/overrides.fswi") || !overrides(source, stage, &error, &languageMovies)) {
        if (cancelled) return failed();
        return {Status::IoError, "Cannot write the mods for the Vita: " + error};
    }
    if (!textures(stage, progress)) return failed();
    // textures() rewrote the PC / Xbox level paks without the texels their vita/pc cache holds: hashed again below
    for (auto it = hashes.begin(); it != hashes.end();) {
        const fs::path path(it->first);
        const bool rewritten = it->first.starts_with("Chapters/") &&
                               fs::is_regular_file(stage / "vita/pc" / path.filename().replace_extension(".gxm"));
        it = rewritten ? hashes.erase(it) : std::next(it);
    }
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
    for (auto& entry : fs::recursive_directory_iterator(stage)) {
        if (!entry.is_regular_file()) continue;
        auto name = entry.path().lexically_relative(stage).generic_string();
        if (hashes.contains(name)) continue;
        auto digest = hashFile(entry.path(), [&](uint64_t) { return progress(name); });
        if (digest.empty()) return failed();
        hashes.emplace(name, digest);
    }
    std::string rows;
    for (const auto& [path, digest] : hashes) rows += digest + " " + path + "\n";
    std::ofstream index(stage / inventory, std::ios::binary);
    index << vita::manifest(rows);
    index.close();
    if (!index) return {Status::IoError, "Cannot write the Vita manifest."};
    if (report && !report(p)) return {Status::Cancelled, "Preparation cancelled."};
    if (upgrade) {
        // A mounted card can also hold profiles and settings. Leave the
        // backup intact and carry them into the replacement off to the side.
        for (const char* item : {"fsw.ini", "fsw.ini.fsw-prev", "saves"}) {
            if (fs::exists(dest / item))
                fs::copy(dest / item, stage / item, fs::copy_options::recursive | fs::copy_options::skip_symlinks);
        }
        fs::rename(dest, backup);
    }
    std::error_code ec;
    fs::rename(stage, dest, ec);
    if (ec) {
        if (upgrade) fs::rename(backup, dest);
        return {Status::IoError, "Cannot publish the prepared folder: " + ec.message()};
    }
    cleanup.dir.clear();
    if (upgrade) return {Status::Ok, "Prepared data/FSW. The previous folder is in data/FSW.previous."};
    return {Status::Ok, "Prepared data/FSW. Copy the data folder to ux0:."};
} catch (const std::exception& e) {
    return {Status::IoError, e.what()};
}
}
