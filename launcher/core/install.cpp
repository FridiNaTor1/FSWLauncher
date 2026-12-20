// See install.h.
#include "install.h"
#include "languages.h"
#include "pc_manifest.h"
#include "ps2_pal_manifest.h"
#include "ps2_usa_manifest.h"
#include "xbox_manifest.h"
#include "gog.h"
#include "epilogue3.h"
#include "upgrade.h"
#include "folder_lock.h"
#include "assets.h"
#include "assets/format.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <set>
#include <sstream>

#include "platform/fs_util.h"
#include "platform/iso9660.h"
#include "platform/settings_ini.h"
#include "platform/sha256.h"

#ifdef _WIN32
#include <io.h>
#include "platform/fs_util.h"
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace fsw::install {
namespace {
constexpr size_t kChunk = 1u << 20;

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}
std::string formatBytes(uint64_t bytes) {
    char buffer[64];
    if (bytes >= (1ull << 30)) std::snprintf(buffer, sizeof buffer, "%.2f GB", double(bytes) / double(1ull << 30));
    else std::snprintf(buffer, sizeof buffer, "%.1f MB", double(bytes) / double(1ull << 20));
    return buffer;
}
fs::path partPath(const fs::path& file) {
    fs::path p = file;
    p += kPartSuffix;
    return p;
}

// Writes a file and makes sure it reached the disk before it is renamed into place.
class OutputFile {
public:
    ~OutputFile() { close(); }
    bool open(const fs::path& path) {
#ifdef _WIN32
        m_file = _wfopen(path.c_str(), L"wb");
#else
        m_file = std::fopen(path.c_str(), "wb");
#endif
        return m_file != nullptr;
    }
    bool write(const void* data, size_t size) { return m_file && std::fwrite(data, 1, size, m_file) == size; }
    bool finish() {
        if (!m_file) return false;
        bool ok = std::fflush(m_file) == 0;
#ifdef _WIN32
        ok = ok && _commit(_fileno(m_file)) == 0;
#else
        ok = ok && ::fsync(fileno(m_file)) == 0;
#endif
        ok = std::fclose(m_file) == 0 && ok;
        m_file = nullptr;
        return ok;
    }
    void close() {
        if (m_file) std::fclose(m_file), m_file = nullptr;
    }

private:
    std::FILE* m_file = nullptr;
};

struct MarkerInfo {
    bool present = false, pc = false;
    std::string manifest;
};
MarkerInfo readMarker(const fs::path& dest) {
    MarkerInfo info;
    std::string text;
    if (!ini::readFile(dest / kMarkerName, text)) return info;
    const ini::Document doc = ini::parse(text);
    if (const std::string* game = doc.find("install", "game"); !game || *game != "fsw") return info;
    info.present = true;
    if (const auto* serial = doc.find("install", "serial")) info.pc = *serial == "PC";
    if (const std::string* manifest = doc.find("install", "manifest")) info.manifest = *manifest;
    return info;
}
}  // namespace

const Manifest& defaultManifest() {
    static const Manifest manifest{ std::span<const ManifestFile>(kFswManifest), kFswDisc };
    return manifest;
}

const Manifest& ps2UsaManifest() {
    static const Manifest manifest{kPs2UsaFiles, kPs2UsaDisc};
    return manifest;
}

const Manifest& ps2PalManifest() {
    static const Manifest manifest{kPs2PalFiles, kPs2PalDisc};
    return manifest;
}

bool ps2ReleaseManifest(const Manifest& manifest) { return &manifest == &ps2UsaManifest() || &manifest == &ps2PalManifest(); }

namespace {
// The marker an install of a release other than the review build keeps while it runs (installedManifest()).
const char* ps2PartialName(const Manifest& manifest) {
    return &manifest == &ps2PalManifest() ? "ps2-eu-retail.partial" : "ps2-usa.partial";
}
}  // namespace

const Manifest& pcManifest() {
    static const Manifest manifest{kPcFiles, {"", "PC", "Full Spectrum Warrior", "", 0}};
    return manifest;
}

const Manifest& installedManifest(const fs::path& dest) {
    const auto marker = readMarker(dest);
    for (const auto& release : kXboxReleases) {
        if (marker.manifest == manifestId(release.manifest)) return release.manifest;
        std::error_code error;
        if (!marker.present && fs::exists(dest / (std::string(release.folder) + ".partial"), error))
            return release.manifest;
    }
    for (const Manifest* ps2 : {&ps2UsaManifest(), &ps2PalManifest()}) {
        std::error_code partialError;
        if (marker.manifest == manifestId(*ps2) || (!marker.present && fs::exists(dest / ps2PartialName(*ps2), partialError)))
            return *ps2;
    }
    if (marker.pc || marker.manifest == manifestId(pcManifest())) return pcManifest();
    std::error_code ec;
    if (fs::exists(dest / "fsw_pc.partial", ec)) return pcManifest();
    return defaultManifest();
}

std::string manifestId(const Manifest& manifest) {
    Sha256 h;
    for (const ManifestFile& f : manifest.files) {
        const std::string line = std::string(f.path) + "\t" + std::to_string(f.size) + "\t" + f.sha256 + "\n";
        h.update(line.data(), line.size());
    }
    return h.hex().substr(0, 16);
}

uint64_t totalBytes(const Manifest& manifest) {
    uint64_t total = 0;
    for (const ManifestFile& f : manifest.files) total += f.size;
    return total;
}

bool portUsesDiscPath(std::string_view discPath, std::string_view bootFile) {
    const std::string path = iso::normalizePath(discPath);
    const std::string boot = upper(bootFile);
    if (path == boot || path == "SYSTEM.CNF" || path == "FSW.BLT" || path == "MODULES.BLT") return true;
    for (const char* dir : { "BOLT/", "CINEMATI/", "VIDEO/", "LANGUAGE/" }) {
        const size_t n = std::strlen(dir);
        if (path.size() > n && path.compare(0, n, dir) == 0 && path.find('/', n) == std::string::npos) return true;
    }
    return false;
}

// ---------------------------------------------------------------- disc identification
namespace {
struct OpenedDisc {
    iso::ImageFile file;
    iso::Volume volume;
    GogArchive gog;
    std::vector<fs::path> paths;
};

// Resolve the two manifest components case-insensitively on case-sensitive hosts.
// Never recurse into other folders or follow links in an installation source.
fs::path child(const fs::path& dir, const fs::path& name) {
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (upper(it->path().filename().string()) == upper(name.string()) && !it->is_symlink(ec) && !ec)
            return it->path();
    }
    return {};
}

DiscCheck inspectPc(const fs::path& image, OpenedDisc& disc, bool folder) {
    DiscCheck check;
    check.source = folder ? DiscCheck::Source::PcFolder : DiscCheck::Source::Gog;
    check.kind = DiscCheck::Kind::Incomplete;
    if (folder) {
        for (const auto& f : kPcFiles) {
            const fs::path path(f.path);
            const auto parent = child(image, path.parent_path());
            const auto file = parent.empty() ? fs::path{} : child(parent, path.filename());
            std::error_code ec;
            if (file.empty() || !fs::is_regular_file(file, ec) || fs::file_size(file, ec) != f.size || ec) {
                check.detail = std::string(f.path) + " is missing or has another size";
                return check;
            }
            disc.paths.push_back(file);
        }
    } else if (!disc.gog.open(image, kPcFiles)) {
        check.detail = "Expected the GOG 2.1.0.7 offline installer";
        return check;
    }
    check.kind = DiscCheck::Kind::Supported;
    return check;
}
DiscCheck inspect(const fs::path& image, const Manifest& requested, OpenedDisc& disc) {
    std::error_code ec;
    bool folder = fs::is_directory(image, ec);
    if ((&requested == &defaultManifest() || &requested == &pcManifest()) && (folder || upper(image.extension().string()) == ".EXE"))
        return inspectPc(image, disc, folder);
    DiscCheck check;
    std::string error;
    if (!disc.file.open(image, &error)) {
        check.detail = error;
        return check;
    }
    check.imageSize = disc.file.size();
    const iso::Reader read = disc.file.reader();
    if (disc.volume.loadXbox(read, check.imageSize)) {
        check.source = DiscCheck::Source::Xbox;
        check.kind = DiscCheck::Kind::OtherBuild;
        check.detail = "Unrecognised Xbox release";
        const auto* exe = disc.volume.find("default.xbe");
        if (!exe || exe->directory) return check;
        for (const auto& release : kXboxReleases) {
            if (exe->size != release.executable.size) continue;
            std::string bytes;
            if (!iso::Volume::readWhole(read, *exe, bytes, exe->size)) return check;
            Sha256 digest;
            digest.update(bytes.data(), bytes.size());
            if (digest.hex() != release.executable.sha256) continue;
            check.release = &release.manifest;
            check.bootFile = release.executable.path;
            for (const auto& file : check.release->files) {
                const auto* entry = disc.volume.find(file.path);
                if (!entry || entry->directory || entry->size != file.size) {
                    check.kind = DiscCheck::Kind::Incomplete;
                    check.detail = std::string("Missing or damaged Xbox file ") + file.path;
                    return check;
                }
            }
            check.kind = DiscCheck::Kind::Supported;
            check.detail.clear();
            return check;
        }
        return check;
    }
    if (!disc.volume.load(read, &error)) {
        check.kind = DiscCheck::Kind::NotIso;
        check.detail = error;
        return check;
    }
    const iso::Entry* cnf = disc.volume.find("SYSTEM.CNF");
    std::string cnfText;
    if (!cnf || !iso::Volume::readWhole(read, *cnf, cnfText, 4096) ||
        (check.bootFile = iso::bootFileFromSystemCnf(cnfText)).empty()) {
        check.kind = DiscCheck::Kind::NotPs2;
        return check;
    }
    if ((&requested == &defaultManifest() || &requested == &ps2UsaManifest()) &&
        check.bootFile == kPs2UsaDisc.bootFile) check.release = &ps2UsaManifest();
    // The PAL retail disc boots the same file as the review build; its SYSTEM.CNF (VER 1.02) tells it apart.
    if ((&requested == &defaultManifest() || &requested == &ps2PalManifest()) && check.bootFile == kPs2PalDisc.bootFile &&
        sha256Hex(cnfText.data(), cnfText.size()) == kPs2PalDisc.systemCnfSha256) check.release = &ps2PalManifest();
    const auto& manifest = check.release ? *check.release : requested;
    if (check.bootFile != upper(manifest.disc.bootFile)) {
        check.kind = DiscCheck::Kind::OtherGame;
        return check;
    }
    if (manifest.disc.systemCnfSha256 && *manifest.disc.systemCnfSha256 &&
        sha256Hex(cnfText.data(), cnfText.size()) != manifest.disc.systemCnfSha256) {
        check.kind = DiscCheck::Kind::OtherBuild;
        check.detail = "SYSTEM.CNF differs";
        return check;
    }
    // The executable decides the build: hash it (a few MB) before anything else.
    const ManifestFile* exe = nullptr;
    for (const ManifestFile& f : manifest.files)
        if (iso::normalizePath(f.path) == check.bootFile) exe = &f;
    const iso::Entry* exeEntry = disc.volume.find(check.bootFile);
    if (exe && exeEntry) {
        Sha256 h;
        std::vector<uint8_t> buffer(kChunk);
        bool ok = exeEntry->size == exe->size;
        for (uint64_t at = 0; ok && at < exeEntry->size; at += buffer.size()) {
            const size_t take = static_cast<size_t>(std::min<uint64_t>(buffer.size(), exeEntry->size - at));
            ok = iso::Volume::readFile(read, *exeEntry, at, buffer.data(), take);
            if (ok) h.update(buffer.data(), take);
        }
        if (!ok || h.hex() != exe->sha256) {
            check.kind = DiscCheck::Kind::OtherBuild;
            check.detail = ok ? "executable differs" : "executable unreadable";
            return check;
        }
    } else if (exe) {
        check.kind = DiscCheck::Kind::OtherBuild;
        check.detail = "no " + check.bootFile;
        return check;
    }
    for (const ManifestFile& f : manifest.files) {
        const iso::Entry* e = disc.volume.find(f.path);
        if (!e || e->directory || e->size != f.size) {
            check.kind = DiscCheck::Kind::Incomplete;
            check.detail = std::string(f.path) + (e ? " has another size" : " is missing");
            return check;
        }
        for (const iso::Extent& extent : e->extents)
            if (uint64_t(extent.sector) * iso::kSector + extent.size > check.imageSize) {
                check.kind = DiscCheck::Kind::Incomplete;
                check.detail = std::string(f.path) + " lies past the end of the image (truncated dump)";
                return check;
            }
    }
    check.kind = DiscCheck::Kind::Supported;
    return check;
}
}  // namespace

DiscCheck checkDisc(const fs::path& image, const Manifest& manifest) {
    OpenedDisc disc;
    return inspect(image, manifest, disc);
}

std::string describe(const DiscCheck& check) {
    if (check.source != DiscCheck::Source::Disc) {
        if (check.kind != DiscCheck::Kind::Supported) return check.detail + ".";
        if (check.release) return std::string("Full Spectrum Warrior (") + check.release->disc.title + ") recognised.";
        return check.source == DiscCheck::Source::Gog ? "Full Spectrum Warrior (GOG 2.1.0.7) recognised."
                                                      : "Full Spectrum Warrior (PC folder) recognised.";
    }
    switch (check.kind) {
    case DiscCheck::Kind::Unreadable: return "The disc image cannot be opened (" + check.detail + ").";
    case DiscCheck::Kind::NotIso: return "That file is not an Xbox or ISO 9660 disc image (" + check.detail + ").";
    case DiscCheck::Kind::NotPs2: return "That disc image is not a PlayStation 2 game disc.";
    case DiscCheck::Kind::OtherGame:
        return "That disc image is another game (" + check.bootFile + "). Choose your Full Spectrum Warrior disc image.";
    case DiscCheck::Kind::OtherBuild:
        return "That is Full Spectrum Warrior, but another release (" + check.detail +
               "). Choose SLES-53114 (PAL retail or review) or SLUS-21145 (USA).";
    case DiscCheck::Kind::Incomplete: return "The disc image is incomplete or damaged: " + check.detail + ".";
    case DiscCheck::Kind::Supported:
        if (check.release == &ps2PalManifest()) return "Full Spectrum Warrior (PS2 Europe SLES-53114) recognised.";
        if (check.release) return "Full Spectrum Warrior (PS2 USA SLUS-21145) recognised.";
        return "Full Spectrum Warrior (PAL review build SLES-53114) recognised.";
    }
    return {};
}

// ---------------------------------------------------------------- hashing
std::string hashFile(const fs::path& file, const std::function<bool(uint64_t)>& progress) {
#ifdef _WIN32
    std::FILE* in = _wfopen(file.c_str(), L"rb");
#else
    std::FILE* in = std::fopen(file.c_str(), "rb");
#endif
    if (!in) return {};
    std::unique_ptr<std::FILE, int (*)(std::FILE*)> guard(in, &std::fclose);
    std::vector<uint8_t> buffer(kChunk);
    Sha256 h;
    while (true) {
        const size_t n = std::fread(buffer.data(), 1, buffer.size(), in);
        if (n) h.update(buffer.data(), n);
        if (progress && n && !progress(n)) return {};
        if (n < buffer.size()) break;
    }
    if (std::ferror(in)) return {};
    return h.hex();
}

// ---------------------------------------------------------------- install
Result install(const fs::path& image, const fs::path& dest, const ProgressFn& progress, const Manifest& requested,
               uint64_t requiredFreeMargin) {
    Result result;
    auto finish = [&](Status status, std::string message) {
        result.status = status;
        result.message = std::move(message);
        return result;
    };
    Progress p;
    auto report = [&]() { return !progress || progress(p); };
    OpenedDisc disc;
    const DiscCheck check = inspect(image, requested, disc);
    const bool pc = check.pc();
    const auto& manifest = pc || check.release ? check.dataManifest() : requested;
    p.fileCount = manifest.files.size();
    p.bytesTotal = totalBytes(manifest);
    if (!report()) return finish(Status::Cancelled, "Cancelled.");
    if (check.kind != DiscCheck::Kind::Supported) return finish(Status::DiscRejected, describe(check));
    const iso::Reader read = disc.file.reader();

    std::error_code ec;
    if (check.source == DiscCheck::Source::PcFolder) {
        auto source = fs::canonical(image, ec);
        if (ec) return finish(Status::IoError, "Cannot resolve the PC source folder.");
        auto relative = fs::weakly_canonical(fs::absolute(dest, ec), ec).lexically_relative(source);
        if (ec || (!relative.empty() && *relative.begin() != ".."))
            return finish(Status::IoError, "Choose a destination outside the PC source folder.");
    }
    fs::create_directories(dest, ec);
    if (ec || !fs::is_directory(dest)) return finish(Status::IoError, "Cannot create the folder " + dest.string() + ".");
    FolderLock lock;
    if (!lock.acquire(dest)) return finish(Status::Busy, "Another install or repair is already using " + dest.string() + ".");

    const bool ps2Release = check.release && ps2ReleaseManifest(*check.release);
    auto partial = dest / (ps2Release ? ps2PartialName(*check.release) : "fsw_pc.partial");
    for (const auto& release : kXboxReleases)
        if (&release.manifest == check.release) partial = dest / (std::string(release.folder) + ".partial");
    const auto& existing = installedManifest(dest);
    if (pc || check.release) {
        if ((fs::exists(dest / "FSW.BLT", ec) && (!ps2Release || &existing != &manifest)) ||
            !child(dest, "FSW.dll").empty() ||
            ((&existing != &defaultManifest() || readMarker(dest).present) && &existing != &manifest))
            return finish(Status::IoError, "Choose a separate folder for each release.");
        for (const auto& f : manifest.files) {
            if (fs::is_symlink((dest / f.path).parent_path(), ec) || fs::is_symlink(dest / f.path, ec) ||
                fs::is_symlink(partPath(dest / f.path), ec))
                return finish(Status::IoError, "Cannot install through a symbolic link.");
        }
        if (fs::is_symlink(fs::path(partial).concat(".tmp"), ec) || fs::is_symlink(dest / "fsw_install.ini.tmp", ec) ||
            !ini::writeFileAtomic(partial, manifest.disc.serial))
            return finish(Status::IoError, "Cannot mark the install in progress.");
    } else if (&existing != &defaultManifest()) {
        return finish(Status::IoError, "Choose a separate folder for PS2 data.");
    }

    // From here on the folder is not a good install until the marker is written again.
    fs::remove(dest / kMarkerName, ec);
    if (fs::exists(dest / kMarkerName)) return finish(Status::IoError, "Cannot update " + (dest / kMarkerName).string() + ".");
    // A repair of a packed install: the files still right in the packages come out (unpackIntact), the source gives
    // the rest (pack() converts them afterwards).
    fs::remove_all(dest / "assets.partial", ec);
    // The Epilogue 3 import's files in the packages come out first (the pack step afterwards takes them in again); an
    // import that cannot be read back is removed (the Install page offers the import again).
    if (packed(dest) && !unpackEpilogue3(dest)) removeEpilogue3(dest);
    // (the install's own language files: kept by an upgrade; the pack step takes them in again)
    if (packed(dest)) unpackLanguages(dest, nullptr);
    if (packed(dest)) unpackIntact(dest, manifest, progress);
    if (packed(dest) && !removePackages(dest))  // (rebuilt asset overrides stay)
        return finish(Status::IoError, "Cannot remove the old packages in " + dest.string() + ".");

    // Free space: every file that is missing or has the wrong size is written in full. (A file with the right size but
    // wrong contents is removed before its replacement is written, so it needs no extra space.)
    uint64_t needed = 0;
    for (const ManifestFile& f : manifest.files) {
        const fs::path target = dest / f.path;
        std::error_code sizeError;
        const uint64_t size = fs::file_size(target, sizeError);
        if (sizeError || size != f.size) needed += f.size;
        fs::remove(partPath(target), ec);  // leftovers of an interrupted run
    }
    const fs::space_info space = fs::space(dest, ec);
    if (!ec && needed + requiredFreeMargin > space.available)
        return finish(Status::NoSpace, "Not enough free space in " + dest.string() + ": " + formatBytes(needed) +
                                           " needed, " + formatBytes(space.available) + " free.");

    std::vector<uint8_t> buffer(kChunk);
    for (size_t index = 0; index < manifest.files.size(); ++index) {
        const ManifestFile& f = manifest.files[index];
        const fs::path target = dest / f.path;
        p.fileIndex = index;
        p.file = f.path;

        // Keep a file that is already right (a repair, or an install over an earlier one).
        std::error_code sizeError;
        if (fs::file_size(target, sizeError) == f.size && !sizeError) {
            p.phase = Progress::Phase::Checking;
            const uint64_t start = p.bytesDone;
            bool cancelled = false;
            const std::string hash = hashFile(target, [&](uint64_t n) {
                p.bytesDone += n;
                if (!report()) cancelled = true;
                return !cancelled;
            });
            if (cancelled) return finish(Status::Cancelled, "Cancelled.");
            p.bytesDone = start;
            if (hash == f.sha256) {
                p.bytesDone += f.size;
                ++result.filesKept;
                continue;
            }
        }
        // (re)extract it
        p.phase = Progress::Phase::Copying;
        const iso::Entry* entry = pc ? nullptr : disc.volume.find(f.path);
        iso::ImageFile source;
        if ((!pc && !entry) ||
            (check.source == DiscCheck::Source::Gog && !disc.gog.begin(index)) ||
            (check.source == DiscCheck::Source::PcFolder && !source.open(disc.paths[index])))
            return finish(Status::IoError, std::string("Cannot open ") + f.path + ".");
        fs::create_directories(target.parent_path(), ec);
        if (fs::exists(target)) fs::remove(target, ec);
        const fs::path part = partPath(target);
        OutputFile out;
        if (!out.open(part)) return finish(Status::IoError, "Cannot write " + part.string() + ".");
        Sha256 h;
        for (uint64_t at = 0; at < f.size; at += buffer.size()) {
            const size_t take = static_cast<size_t>(std::min<uint64_t>(buffer.size(), f.size - at));
            bool ok = entry ? iso::Volume::readFile(read, *entry, at, buffer.data(), take)
                            : check.source == DiscCheck::Source::Gog ? disc.gog.read({buffer.data(), take})
                                                                    : source.read(at, buffer.data(), take);
            if (!ok) {
                out.close();
                fs::remove(part, ec);
                return finish(Status::IoError, "Cannot read " + std::string(f.path) + " from the source.");
            }
            h.update(buffer.data(), take);
            if (!out.write(buffer.data(), take)) {
                out.close();
                fs::remove(part, ec);
                return finish(Status::IoError, "Cannot write " + part.string() + " (disk full?).");
            }
            p.bytesDone += take;
            if (!report()) {
                out.close();
                fs::remove(part, ec);
                return finish(Status::Cancelled, "Cancelled.");
            }
        }
        if (!out.finish()) {
            fs::remove(part, ec);
            return finish(Status::IoError, "Cannot write " + part.string() + " (disk full?).");
        }
        if (h.hex() != f.sha256) {
            fs::remove(part, ec);
            return finish(Status::BadData, std::string(f.path) +
                                               " does not match the expected SHA-256.");
        }
        fs::rename(part, target, ec);
        if (ec) {
            fs::remove(part, ec);
            return finish(Status::IoError, "Cannot rename " + part.string() + ".");
        }
        ++result.filesWritten;
        result.bytesWritten += f.size;
    }

    p.phase = Progress::Phase::Finishing;
    p.file.clear();
    report();
    ini::Writer marker;
    marker.comment("Full Spectrum Warrior install made by fsw-launcher. Do not edit: the launcher writes this file last,\n"
                   "after every file was checked, and removes it before it changes anything here.");
    marker.section("install");
    marker.value("game", "fsw");
    marker.value("serial", manifest.disc.serial);
    marker.value("manifest", manifestId(manifest));
    marker.value("files", std::to_string(manifest.files.size()));
    marker.value("bytes", std::to_string(totalBytes(manifest)));
    // where the files came from: a repair of an upgraded install takes every release from its own source (upgrade.h)
    if (const fs::path from = fs::absolute(image, ec); !ec) marker.value("source_path", pathToUtf8(from));
    if (!ini::writeFileAtomic(dest / kMarkerName, marker.str()))
        return finish(Status::IoError, "Cannot write " + (dest / kMarkerName).string() + ".");
    if (pc || check.release) fs::remove(partial, ec);
    return finish(Status::Ok, result.filesWritten ? "Installed." : "Every file was already in place.");
}

fs::path installSource(const fs::path& dest) {
    std::string text;
    if (!ini::readFile(dest / kMarkerName, text)) return {};
    const ini::Document doc = ini::parse(text);
    const auto* path = doc.find("install", "source_path");
    return path ? pathFromUtf8(*path) : fs::path();
}

// ---------------------------------------------------------------- verification
namespace {
VerifyReport check(const fs::path& dest, const ProgressFn* progress, const Manifest& manifest) {
    VerifyReport report;
    if (packed(dest)) {
        // A packed install (notes/ASSETS.md): the files are logical files of the packages.
        report = checkPacked(dest, manifest, progress);
        if (report.kind == VerifyReport::Kind::Cancelled) return report;
        const MarkerInfo marker = readMarker(dest);
        report.markerManifest = marker.manifest;
        if (!marker.present) report.kind = VerifyReport::Kind::Incomplete;
        else if (!report.bad.empty() || marker.manifest != manifestId(manifest)) report.kind = VerifyReport::Kind::Damaged;
        else report.kind = VerifyReport::Kind::Ok;
        return report;
    }
    Progress p;
    p.phase = Progress::Phase::Verifying;
    p.fileCount = manifest.files.size();
    p.bytesTotal = totalBytes(manifest);
    size_t present = 0;
    for (size_t index = 0; index < manifest.files.size(); ++index) {
        const ManifestFile& f = manifest.files[index];
        const fs::path file = dest / f.path;
        p.fileIndex = index;
        p.file = f.path;
        if (progress && *progress && !(*progress)(p)) {
            report.kind = VerifyReport::Kind::Cancelled;
            return report;
        }
        std::error_code ec;
        const uint64_t size = fs::file_size(file, ec);
        ++report.checked;
        if (ec) {
            report.bad.push_back({ f.path, FileState::Kind::Missing });
            p.bytesDone += f.size;
            continue;
        }
        ++present;
        if (size != f.size) {
            report.bad.push_back({ f.path, FileState::Kind::WrongSize });
            p.bytesDone += f.size;
            continue;
        }
        if (progress) {
            const uint64_t start = p.bytesDone;
            bool cancelled = false;
            const std::string hash = hashFile(file, [&](uint64_t n) {
                p.bytesDone += n;
                if (*progress && !(*progress)(p)) cancelled = true;
                return !cancelled;
            });
            if (cancelled) {
                report.kind = VerifyReport::Kind::Cancelled;
                return report;
            }
            p.bytesDone = start + f.size;
            if (hash != f.sha256) report.bad.push_back({ f.path, FileState::Kind::WrongHash });
        } else {
            p.bytesDone += f.size;
        }
    }
    const MarkerInfo marker = readMarker(dest);
    report.markerManifest = marker.manifest;
    if (present == 0 && !marker.present) report.kind = VerifyReport::Kind::NotInstalled;
    else if (!marker.present) report.kind = VerifyReport::Kind::Incomplete;
    else if (!report.bad.empty() || marker.manifest != manifestId(manifest)) report.kind = VerifyReport::Kind::Damaged;
    else report.kind = VerifyReport::Kind::Ok;
    return report;
}
}  // namespace

VerifyReport verify(const fs::path& dest, const ProgressFn& progress, const Manifest& manifest) {
    // (an empty std::function still means "hash every file": wrap it in one that always continues)
    const ProgressFn always = progress ? progress : ProgressFn([](const Progress&) { return true; });
    return check(dest, &always, manifest);
}

VerifyReport quickCheck(const fs::path& dest, const Manifest& manifest) { return check(dest, nullptr, manifest); }

std::string describe(const VerifyReport& report) {
    switch (report.kind) {
    case VerifyReport::Kind::NotInstalled: return "Not installed.";
    case VerifyReport::Kind::Incomplete:
        return "The install is incomplete (it was interrupted). Install again from the source to finish it.";
    case VerifyReport::Kind::Cancelled: return "Verification cancelled.";
    case VerifyReport::Kind::Ok: return "All " + std::to_string(report.checked) + " files verified.";
    case VerifyReport::Kind::Damaged: {
        if (report.bad.empty()) return "The install was made for another file list. Repair it from the source.";
        std::string text = std::to_string(report.bad.size()) + " of " + std::to_string(report.checked) +
                           " files are missing or damaged. Repair re-extracts only those.";
        return text;
    }
    }
    return {};
}

bool uninstall(const fs::path& dest, std::string* error, const Manifest& manifest) {
    std::error_code ec;
    if (!fs::exists(dest, ec)) return true;
    FolderLock lock;
    if (!lock.acquire(dest)) {
        if (error) *error = "Another install or repair is using " + dest.string() + ".";
        return false;
    }
    bool ok = true;
    auto remove = [&](const fs::path& p) {
        std::error_code removeError;
        fs::remove(p, removeError);
        if (removeError) {
            ok = false;
            if (error) *error = "Cannot remove " + p.string() + ": " + removeError.message();
        }
    };
    for (const auto& release : kXboxReleases)
        if (&manifest == &release.manifest) remove(dest / (std::string(release.folder) + ".partial"));
    if (ps2ReleaseManifest(manifest)) remove(dest / ps2PartialName(manifest));
    if (&manifest == &pcManifest()) remove(dest / "fsw_pc.partial");
    remove(dest / kMarkerName);  // first, so a half-done uninstall is not a good install
    remove(dest / kUpgradeRecord);  // what the install was upgraded with (upgrade.h)
    if (&manifest != &defaultManifest() && !ps2ReleaseManifest(manifest)) {
        std::string removeError;  // Epilogue 3 imported from a PS2 install (epilogue3.h)
        if (!removeEpilogue3(dest, &removeError)) {
            ok = false;
            if (error) *error = removeError;
        }
    }
    for (const char* dir : {"assets", "assets.partial", "Languages"}) {  // the native packages (notes/ASSETS.md), loose language files
        std::error_code removeError;
        fs::remove_all(dest / dir, removeError);
        if (removeError) {
            ok = false;
            if (error) *error = "Cannot remove " + (dest / dir).string() + ": " + removeError.message();
        }
    }
    std::set<fs::path> folders;
    for (const ManifestFile& f : manifest.files) {
        remove(dest / f.path);
        remove(partPath(dest / f.path));
        for (fs::path parent = (dest / f.path).parent_path(); parent != dest && parent.has_parent_path();
             parent = parent.parent_path())
            folders.insert(parent);
    }
    // deepest first
    std::vector<fs::path> ordered(folders.begin(), folders.end());
    std::sort(ordered.begin(), ordered.end(), [](const fs::path& a, const fs::path& b) {
        return a.native().size() > b.native().size();
    });
    for (const fs::path& folder : ordered)
        if (fs::is_empty(folder, ec)) fs::remove(folder, ec);
#ifdef _WIN32
    lock.release();  // Remove the temporary lock before checking the directory.
#endif
    if (fs::is_empty(dest, ec)) fs::remove(dest, ec);
    return ok;
}

// ---------------------------------------------------------------- manifest generation
bool writeManifestHeader(const fs::path& image, std::string& out, std::string* error) {
    iso::ImageFile file;
    if (!file.open(image, error)) return false;
    iso::Volume volume;
    const iso::Reader read = file.reader();
    if (!volume.load(read, error)) return false;
    const iso::Entry* cnf = volume.find("SYSTEM.CNF");
    std::string cnfText;
    if (!cnf || !iso::Volume::readWhole(read, *cnf, cnfText, 4096)) {
        if (error) *error = "no SYSTEM.CNF";
        return false;
    }
    const std::string boot = iso::bootFileFromSystemCnf(cnfText);
    std::ostringstream s;
    const bool usa = boot == kPs2UsaDisc.bootFile;
    const bool retail = !usa && sha256Hex(cnfText.data(), cnfText.size()) == kPs2PalDisc.systemCnfSha256;
    const auto& id = usa ? kPs2UsaDisc : retail ? kPs2PalDisc : kFswDisc;
    if (boot != id.bootFile) {
        if (error) *error = "Unrecognised PS2 serial";
        return false;
    }
    s << "#pragma once\n"
         "// Generated by fsw-launcher --print-manifest. Paths, sizes and SHA-256 only.\n"
         "#include \"manifest_types.h\"\n\nnamespace fsw::install {\n";
    s << "inline constexpr DiscIdentity " << (usa ? "kPs2UsaDisc" : retail ? "kPs2PalDisc" : "kFswDisc") << " = { \"" << boot
      << "\", \"" << id.serial << "\", \"" << id.title << "\", \""
      << sha256Hex(cnfText.data(), cnfText.size()) << "\", " << volume.blocks() << "u };\n";
    s << "inline constexpr ManifestFile " << (usa ? "kPs2UsaFiles" : retail ? "kPs2PalFiles" : "kFswManifest") << "[] = {\n";
    std::vector<uint8_t> buffer(kChunk);
    for (const iso::Entry& e : volume.entries()) {
        if (e.directory || !portUsesDiscPath(e.path, boot)) continue;
        Sha256 h;
        for (uint64_t at = 0; at < e.size; at += buffer.size()) {
            const size_t take = static_cast<size_t>(std::min<uint64_t>(buffer.size(), e.size - at));
            if (!iso::Volume::readFile(read, e, at, buffer.data(), take)) {
                if (error) *error = "cannot read " + e.path;
                return false;
            }
            h.update(buffer.data(), take);
        }
        s << "    { \"" << e.path << "\", " << e.size << "ull, \"" << h.hex() << "\" },\n";
    }
    s << "};\n}  // namespace fsw::install\n";
    out = s.str();
    return true;
}
}  // namespace fsw::install
