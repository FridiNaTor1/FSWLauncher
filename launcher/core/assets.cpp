// See assets.h.
#include "assets.h"
#include "data/finger_patch.h"
#include "epilogue3.h"
#include "languages.h"
#include "prepare.h"
#include "upgrade.h"
#include "folder_lock.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <mutex>

#include "assets/vfs.h"
#include "assets/writer.h"
#include "bolt/bolt.h"
#include "platform/fs_util.h"
#include "platform/iso9660.h"
#include "platform/settings_ini.h"
#include "platform/sha256.h"

namespace fsw::install {
namespace {
std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
bool endsWith(std::string_view s, std::string_view suffix) {
    return s.size() >= suffix.size() && lower(s.substr(s.size() - suffix.size())) == lower(suffix);
}
std::string stem(std::string_view path) {
    auto slash = path.find_last_of("/\\");
    auto name = path.substr(slash == std::string_view::npos ? 0 : slash + 1);
    auto dot = name.rfind('.');
    return std::string(name.substr(0, dot));
}
std::string dirOf(std::string_view path) {
    auto slash = path.find_last_of("/\\");
    return slash == std::string_view::npos ? std::string() : lower(path.substr(0, slash));
}
bool isLevelName(const std::string& s) {  // chapter1_1, chap1_1, training1, train1, dl1, shell
    return s.starts_with("chap") || s.starts_with("train") || (s.starts_with("dl") && s.size() == 3) || s == "shell";
}
uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
void put32(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = uint8_t(v >> (8 * i));
}
constexpr const char* kRawBolt = "FSW.BLT";  // the PS2 archive the packages keep with raw members
}  // namespace

bool needsRepack(const fs::path& dest) {
    if (epilogue3Loose(dest) || languagesLoose(dest)) return true;
    auto lib = assets::Library::Load(dest / assets::kFolder, assets::kIndexName);
    if (!lib) return false;  // (verify / repair first)
    const auto index = lib->find(kRussianTable);
    if (!index || !lib->find(assets::LanguageInfoPath("Russian"))) return true;
    Sha256 hash;
    hash.update(russianTable().data(), russianTable().size());
    uint8_t digest[32];
    hash.digest(digest);
    return std::memcmp(digest, lib->info(*index).sha256, sizeof digest) != 0;
}

bool packed(const fs::path& dest) {
    std::error_code ec;
    return fs::is_regular_file(dest / assets::kFolder / assets::kIndexName, ec);
}

InstallFormat installFormat(const fs::path& dest) {
    if (!packed(dest)) return InstallFormat::Plain;
    std::string text;
    if (!ini::readFile(dest / kMarkerName, text)) return InstallFormat::Old;
    const ini::Document doc = ini::parse(text);
    const auto* format = doc.find("assets", "format");
    return format && *format == std::to_string(assets::kFormatVersion) ? InstallFormat::Current : InstallFormat::Old;
}

bool isOverrideFile(std::string_view name) {
    return name == assets::kOverrideIndexName || name.substr(0, 9) == "override-";
}

bool removePackages(const fs::path& dest) {
    std::error_code ec;
    const fs::path dir = dest / assets::kFolder;
    if (!fs::is_directory(dir, ec)) return !fs::exists(dir, ec);
    bool ok = true;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        if (isOverrideFile(e.path().filename().string())) continue;
        std::error_code r;
        fs::remove_all(e.path(), r);
        if (r) ok = false;
    }
    if (fs::is_empty(dir, ec)) fs::remove(dir, ec);
    return ok && !packed(dest);
}

fs::path modsDir(const fs::path& dest) { return dest / "mods"; }
fs::path editFolder(const fs::path& dest) { return modsDir(dest) / "edit"; }

std::vector<fs::path> modFolders(const fs::path& dest) {
    std::vector<fs::path> mods;
    std::error_code ec;
    if (fs::is_directory(modsDir(dest), ec))
        for (const auto& e : fs::directory_iterator(modsDir(dest), ec))
            if (e.path().filename() != "edit" && (fs::is_regular_file(e.path() / "extracted.tsv", ec) ||
                                                  fs::is_directory(e.path() / "languages", ec)))  // (a language mod)
                mods.push_back(e.path());
    std::sort(mods.begin(), mods.end());
    if (fs::is_regular_file(editFolder(dest) / "extracted.tsv", ec)) mods.push_back(editFolder(dest));
    return mods;
}

std::vector<std::string> extractArguments(const fs::path& dest, const fs::path& folder, const std::string& kinds) {
    std::vector<std::string> args = {"--extract-assets", pathToUtf8(folder), "--data", pathToUtf8(dest)};
    if (!kinds.empty()) args.insert(args.end(), {"--kinds", kinds});
    return args;
}

std::vector<std::string> rebuildArguments(const fs::path& dest, const std::vector<fs::path>& folders) {
    std::vector<std::string> args = {"--rebuild-assets"};
    for (const fs::path& f : folders) args.push_back(pathToUtf8(f));
    args.insert(args.end(), {"--data", pathToUtf8(dest)});
    return args;
}

bool keepsLoose(std::string_view path) {
    const auto dir = dirOf(path);
    return dir == "movies" || dir == "attract";
}

std::string packageGroup(std::string_view path) {
    const auto dir = dirOf(path);
    const auto name = lower(stem(path));
    if (dir == "chapters" || dir == "cinematics" || dir == "cinemati")
        return isLevelName(name) ? "level-" + name : "";
    if (dir == "audio") {
        if (name.ends_with("-hd") && isLevelName(name.substr(0, name.size() - 3)))
            return "level-" + name.substr(0, name.size() - 3);
        return "audio";
    }
    if (dir == "bolt") return name == "fswaudio" ? "audio" : "video";
    if (dir == "video") return "video";
    return "";
}

std::string boltMemberGroup(std::string_view memberName) {
    const auto name = lower(stem(memberName));
    if ((endsWith(memberName, ".pak") || endsWith(memberName, ".ptr") || endsWith(memberName, ".lm")) && isLevelName(name))
        return "level-" + name;
    return "";
}

bool writeRawBolt(const fs::path& in, const fs::path& out, std::vector<uint64_t>* memberOffsets,
                  std::vector<std::string>* memberNames, std::string* error,
                  const std::function<bool(std::string_view name)>& keep,
                  const std::function<bool(uint32_t id)>& keepId) {
    auto fail = [&](std::string what) {
        if (error) *error = std::move(what);
        return false;
    };
    MMI::BOLTLib* lib = nullptr;
    if (!MMI::OpenBOLTLib(&lib, MMI::DefaultBOLTProcs(), in.string())) return fail("cannot open " + in.string());
    struct Close {
        MMI::BOLTLib*& lib;
        ~Close() {
            if (lib) lib->refCount = 0, MMI::CloseBOLTLib(&lib);
        }
    } close{lib};
    std::vector<std::vector<MMI::BOLTMemberEntry>> members(lib->groups.size());
    for (size_t g = 0; g < lib->groups.size(); ++g) {
        const auto& ge = lib->groups[g].entry;
        std::vector<uint8_t> dir(size_t(ge.numMembers) * MMI::kBOLTEntrySize);
        if (!dir.empty() && !lib->stream.LibRead(ge.offset, dir.data(), dir.size())) return fail("cannot read " + in.string());
        for (unsigned m = 0; m < ge.numMembers; ++m) members[g].push_back(MMI::ParseBOLTMemberEntry(dir.data() + m * 16));
    }
    // A member's data, decompressed.
    auto readMember = [&](const MMI::BOLTMemberEntry& me, std::vector<uint8_t>& data) {
        data.assign(me.size, 0);
        if (!me.size) return true;
        bool ok = lib->stream.FirstBlock(me.offset);
        if (ok && (me.flags & MMI::BOLT_MEMBER_STREAM) && !(me.flags & MMI::BOLT_MEMBER_RAW)) {
            // StreamFile members: independently compressed 0x8000-byte chunks (MMIFILE::Read).
            for (uint32_t done = 0; ok && done < me.size; done += 0x8000)
                ok = lib->stream.Decompress(data.data() + done, std::min<uint32_t>(0x8000, me.size - done), me.flags) != nullptr;
        } else if (ok) {
            ok = lib->stream.Decompress(data.data(), me.size, me.flags) != nullptr;
        }
        return ok;
    };
    // FSW.BLT's member 0 is its name list (VarStrings): name i is member i + 1.
    std::vector<std::string> names;
    auto parseNames = [&](const std::vector<uint8_t>& data) {
        names.clear();
        if (data.size() < 4) return;
        const uint32_t count = le32(data.data());
        size_t p = 4 + size_t(count) * 4;
        for (uint32_t i = 0; i < count && p < data.size(); ++i) {
            const auto* s = reinterpret_cast<const char*>(data.data() + p);
            const size_t len = strnlen(s, data.size() - p);
            names.emplace_back(s, len);
            p += len + 1;
        }
    };
    if (keep && !members.empty() && !members[0].empty() && members[0][0].type == MMI::BOLT_VarStrings) {
        std::vector<uint8_t> list;
        if (!readMember(members[0][0], list)) return fail("cannot read the name list of " + in.string());
        parseNames(list);
        for (size_t m = 1; m < members[0].size(); ++m)
            if (!keep(m - 1 < names.size() ? std::string_view(names[m - 1]) : std::string_view())) members[0][m].size = 0;
    }
    if (keepId)
        for (size_t g = 0; g < members.size(); ++g)
            for (size_t m = 0; m < members[g].size(); ++m)
                if (!keepId(MMI::BOLTId(uint32_t(g), uint32_t(m)))) members[g][m].size = 0;
    // Layout: header, group directory, then per group its member directory and the members' raw data.
    uint64_t at = MMI::kBOLTHeaderSize + lib->groups.size() * MMI::kBOLTEntrySize;
    std::vector<uint8_t> header(at, 0);
    std::vector<uint8_t> original(MMI::kBOLTHeaderSize);
    if (!lib->stream.LibRead(0, original.data(), original.size())) return fail("cannot read " + in.string());
    std::memcpy(header.data(), original.data(), MMI::kBOLTHeaderSize);
    std::vector<uint64_t> dirOffsets(lib->groups.size());
    std::vector<std::vector<uint64_t>> dataOffsets(lib->groups.size());
    for (size_t g = 0; g < lib->groups.size(); ++g) {
        dirOffsets[g] = at;
        at += members[g].size() * MMI::kBOLTEntrySize;
        for (const auto& m : members[g]) {
            dataOffsets[g].push_back(at);
            at += m.size;
        }
    }
    if (at > 0xffffffffull) return fail("the raw archive would be larger than 4 GB");
    put32(header.data() + 12, uint32_t(at));
    std::FILE* f =
#ifdef _WIN32
        _wfopen(out.c_str(), L"wb");
#else
        std::fopen(out.c_str(), "wb");
#endif
    if (!f) return fail("cannot write " + out.string());
    bool ok = true;
    for (size_t g = 0; g < lib->groups.size(); ++g) {
        uint8_t* e = header.data() + MMI::kBOLTHeaderSize + g * 16;
        const auto& ge = lib->groups[g].entry;
        e[0] = ge.flags;
        e[1] = ge.unk1;
        e[2] = uint8_t(ge.numMembers), e[3] = uint8_t(ge.numMembers >> 8);
        const uint64_t end = g + 1 < lib->groups.size() ? dirOffsets[g + 1] : at;
        put32(e + 4, uint32_t(end - dirOffsets[g]));
        put32(e + 8, uint32_t(dirOffsets[g]));
        put32(e + 12, ge.unk0c);
    }
    ok = std::fwrite(header.data(), 1, header.size(), f) == header.size();
    std::vector<uint8_t> data;
    for (size_t g = 0; ok && g < lib->groups.size(); ++g) {
        std::vector<uint8_t> dir(members[g].size() * 16);
        for (size_t m = 0; m < members[g].size(); ++m) {
            const auto& me = members[g][m];
            uint8_t* e = dir.data() + m * 16;
            e[0] = uint8_t(me.flags | MMI::BOLT_MEMBER_RAW);
            e[1] = me.preProc, e[2] = me.freeProc, e[3] = me.type;
            put32(e + 4, me.size);
            put32(e + 8, uint32_t(dataOffsets[g][m]));
            put32(e + 12, me.unk0c);
        }
        ok = std::fwrite(dir.data(), 1, dir.size(), f) == dir.size();
        for (size_t m = 0; ok && m < members[g].size(); ++m) {
            const auto& me = members[g][m];
            ok = readMember(me, data);
            if (!ok) break;
            if (memberOffsets) memberOffsets->push_back(dataOffsets[g][m]);
            if (g == 0 && m == 0 && me.type == MMI::BOLT_VarStrings) parseNames(data);
            ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
        }
    }
    ok = std::fclose(f) == 0 && ok;
    if (!ok) return fail("cannot convert " + in.string());
    if (memberNames) {
        memberNames->clear();
        for (size_t g = 0; g < members.size(); ++g)
            for (size_t m = 0; m < members[g].size(); ++m)
                memberNames->push_back(g == 0 && m >= 1 && m - 1 < names.size() ? names[m - 1] : std::string());
    }
    return true;
}

PackResult pack(const fs::path& dest, const PackOptions& options, const ProgressFn& report) {
    PackResult result;
    auto finish = [&](Status status, std::string message) {
        result.status = status;
        result.message = std::move(message);
        return result;
    };
    // A packed install is packed again only to take in loose Epilogue 3 import files (epilogue3.h) or language files
    // (languages.h), or to build the language packages of an install packed before them.
    const bool repack = packed(dest);
    if (repack && !needsRepack(dest)) return finish(Status::Ok, "Already packed.");
    const auto& manifest = installedManifest(dest);
    if (quickCheck(dest, manifest).kind != VerifyReport::Kind::Ok)
        return finish(Status::BadData, "Verify or repair the installation first.");
    FolderLock lock;
    if (!lock.acquire(dest)) return finish(Status::Busy, "Another install or repair is using " + dest.string() + ".");
    std::error_code ec;
    const fs::path stage = dest / "assets.partial";
    fs::remove_all(stage, ec);
    fs::create_directories(stage, ec);
    if (ec) return finish(Status::IoError, "Cannot create " + stage.string() + ".");
    struct Cleanup {
        fs::path dir;
        ~Cleanup() {
            std::error_code e;
            if (!dir.empty()) fs::remove_all(dir, e);
        }
    } cleanup{stage};
    std::shared_ptr<assets::Library> current;  // the packages of a packed install (the source of a repack)
    std::string error;
    if (repack && !(current = assets::Library::Load(dest / assets::kFolder, assets::kIndexName, &error)))
        return finish(Status::BadData, "Verify or repair the installation first: " + error);
    const auto imported = epilogue3Files(dest);

    // Free space: the packages are never larger than the files plus the raw FSW.BLT.
    uint64_t need = totalBytes(manifest) + (64ull << 20);
    for (const auto& f : manifest.files)
        if (lower(f.path) == lower(kRawBolt)) need += f.size * 3;
    for (const auto& f : imported) need += f.size;
    if (fs::space(dest, ec).available < need && !ec)
        return finish(Status::NoSpace, "Not enough free space to pack " + dest.string() + ".");

    Progress p;
    p.phase = Progress::Phase::Copying;
    p.fileCount = manifest.files.size() + imported.size();
    std::vector<assets::Source> sources;
    struct Packed {
        std::string path;
        uint64_t size = 0;
        std::string sha256;  // what the bytes must hash to; empty: a derived file (the index's own SHA-256)
        bool loose = false;  // a file of the folder, removed once the packages hold it
    };
    std::vector<Packed> packedFiles;
    // A logical file of the current packages (one reader for the writer's threads).
    auto librarySource = [&](uint32_t index, std::string group) {
        const auto& info = current->info(index);
        assets::Source s;
        s.path = info.path;
        s.group = std::move(group);
        s.flags = info.flags;
        s.size = info.size;
        struct Reader {
            std::unique_ptr<assets::File> file;
            std::mutex m;
        };
        auto r = std::make_shared<Reader>();
        r->file = current->open(index);
        s.read = [r](uint64_t offset, void* data, size_t size) {
            std::lock_guard l(r->m);
            return r->file && r->file->read(offset, data, size);
        };
        return s;
    };
    auto hexOf = [](const uint8_t (&sha)[32]) {
        static const char* digits = "0123456789abcdef";
        std::string hex;
        for (uint8_t b : sha) hex += digits[b >> 4], hex += digits[b & 15];
        return hex;
    };
    // the language packages (languages.h): the primary's tables / fonts / per-language movies go to their language's
    // package; the install's own language files and every language's language.ini come after the import's files
    std::map<std::string, std::string> languageGroups;
    for (const auto& f : manifest.files)
        if (auto g = languageGroup(manifest, f.path); !g.empty()) languageGroups[lower(f.path)] = std::move(g);
    auto groupOf = [&](const std::string& path) {
        const auto it = languageGroups.find(lower(path));
        return it != languageGroups.end() ? it->second : packageGroup(path);
    };
    for (const auto& f : manifest.files) {
        if (keepsLoose(f.path)) {
            result.looseBytes += f.size;
            continue;
        }
        result.sourceBytes += f.size;
        if (repack) {
            const auto index = current->find(f.path);
            if (!index) return finish(Status::BadData, std::string("Verify or repair the installation first: the packages lack ") + f.path + ".");
            const bool derived = current->info(*index).flags & assets::kDerived;
            packedFiles.push_back({f.path, f.size, derived ? std::string() : f.sha256, false});
            sources.push_back(librarySource(*index, lower(f.path) == lower(kRawBolt) ? "" : groupOf(f.path)));
            continue;
        }
        packedFiles.push_back({f.path, f.size, f.sha256, true});
        if (lower(f.path) == lower(kRawBolt)) {
            packedFiles.back().sha256.clear();
            p.file = f.path;
            if (report && !report(p)) return finish(Status::Cancelled, "Cancelled.");
            std::vector<uint64_t> offsets;
            std::vector<std::string> names;
            const auto raw = stage / "FSW.BLT.raw";
            if (!writeRawBolt(dest / f.path, raw, &offsets, &names, &error)) return finish(Status::IoError, error);
            auto s = assets::FileSource(raw, f.path, "");
            s.flags = assets::kDerived;
            s.segments = offsets;
            for (const auto& n : names) s.segmentGroups.push_back(boltMemberGroup(n));
            sources.push_back(std::move(s));
            continue;
        }
        sources.push_back(assets::FileSource(dest / f.path, f.path, groupOf(f.path)));
    }
    // The Epilogue 3 import's files (the marker stays loose): from the folder, or from the current packages. Groups as
    // the PS2 install's own: the speech / samples archive with the audio, Epilogue 3's cinematics and the import's
    // FSW.BLT (its sound banks, DL3 level and the shell pictures) in Epilogue 3's level package.
    for (const auto& f : imported) {
        const std::string disc = f.path.substr(std::string(kPs2ImportDir).size() + 1);
        const std::string group = lower(disc) == lower(kRawBolt) ? "level-dl3" : packageGroup(disc);
        result.sourceBytes += f.size;
        if (fs::is_regular_file(dest / f.path, ec)) {
            packedFiles.push_back({f.path, f.size, f.sha256, true});
            auto s = assets::FileSource(dest / f.path, f.path, group);
            // (not the disc's bytes: FSW.BLT and FSWAUDIO.BLT with the members the imported levels need, raw)
            if (lower(disc) == lower(kRawBolt) || lower(disc) == "bolt/fswaudio.blt") s.flags = assets::kDerived;
            sources.push_back(std::move(s));
        } else if (const auto index = current ? current->find(f.path) : std::nullopt) {
            packedFiles.push_back({f.path, f.size, f.sha256, false});
            sources.push_back(librarySource(*index, group));
        } else {
            return finish(Status::BadData, "Import Epilogue 3 again: " + f.path + " is missing.");
        }
    }
    std::vector<std::string> looseLanguageInfo;  // removed with the other loose files (each is written again below)
    {
        const InstallLanguages langs = installLanguages(dest, current.get());
        const Release* release = releaseOf(manifest);
        const auto packs = mergeLanguagePacks(manifest, release ? release->id : "", langs.packs);
        auto folderGroup = [](const std::string& path) {  // Languages/<Folder>/...
            const size_t a = path.find('/'), b = path.find('/', a + 1);
            return assets::LanguagePackGroup(path.substr(a + 1, b - a - 1));
        };
        auto isInfo = [](const std::string& path) { return lower(path).ends_with("/" + lower(assets::kLanguageInfoName)); };
        std::set<std::string> loose;
        for (const auto& path : langs.loose) {
            loose.insert(lower(path));
            if (lower(path) == lower(kRussianTable)) continue;  // regenerated below
            if (isInfo(path)) {
                looseLanguageInfo.push_back(path);
                continue;
            }
            const uint64_t size = fs::file_size(dest / path, ec);
            if (ec) return finish(Status::IoError, "Cannot read " + (dest / path).string() + ".");
            result.sourceBytes += size;
            packedFiles.push_back({path, size, {}, true});
            auto s = assets::FileSource(dest / path, path, folderGroup(path));
            s.flags = assets::kDerived;
            sources.push_back(std::move(s));
        }
        for (const auto& path : langs.packaged) {
            if (loose.count(lower(path)) || isInfo(path) || lower(path) == lower(kRussianTable)) continue;
            const auto index = current->find(path);
            result.sourceBytes += current->info(*index).size;
            packedFiles.push_back({path, current->info(*index).size, {}, false});
            sources.push_back(librarySource(*index, folderGroup(path)));
        }
        for (const auto& pack : packs) {
            for (auto& source : languageSources(pack)) {
                packedFiles.push_back({source.path, source.size, {}, loose.count(lower(source.path)) != 0});
                sources.push_back(std::move(source));
            }
        }
    }
    auto glove=assets::BytesSource(finger::package(),finger::path,"");
    glove.flags=assets::kDerived;
    packedFiles.push_back({glove.path,glove.size,{},false});
    sources.push_back(std::move(glove));
    assets::WriteOptions wo;
    wo.compress = options.compress != PackOptions::Compress::None;
    if (options.compress == PackOptions::Compress::Media)
        wo.compressPackage = [](const std::string& package) { return package == "audio" || package == "video"; };
    wo.progress = [&](uint64_t done, uint64_t total, const std::string& what) {
        p.bytesDone = done;
        p.bytesTotal = total;
        p.file = what;
        return !report || report(p);
    };
    assets::WriteStats stats;
    if (!assets::Write(stage, assets::kIndexName, "", sources, wo, &stats, &error))
        return finish(error == "cancelled" ? Status::Cancelled : Status::IoError, error);
    sources.clear();  // closes the raw archive and the current packages' files
    fs::remove(stage / "FSW.BLT.raw", ec);

    // Read every logical file back through the packages.
    auto lib = assets::Library::Load(stage, assets::kIndexName, &error);
    if (!lib) return finish(Status::IoError, error);
    p.phase = Progress::Phase::Verifying;
    p.bytesDone = 0;
    p.bytesTotal = stats.logicalBytes;
    std::vector<uint8_t> buffer(1u << 20);
    p.fileIndex = 0;
    p.fileCount = packedFiles.size();
    for (const auto& f : packedFiles) {
        auto index = lib->find(f.path);
        if (!index) return finish(Status::IoError, "The packages lack " + f.path + ".");
        const auto& info = lib->info(*index);
        auto file = lib->open(*index);
        Sha256 h;
        p.file = f.path;
        for (uint64_t at = 0; at < info.size; at += buffer.size()) {
            const size_t n = size_t(std::min<uint64_t>(buffer.size(), info.size - at));
            if (!file->read(at, buffer.data(), n)) return finish(Status::IoError, "Cannot read back " + f.path + ".");
            h.update(buffer.data(), n);
            p.bytesDone += n;
            if (report && !report(p)) return finish(Status::Cancelled, "Cancelled.");
        }
        uint8_t digest[32];
        h.digest(digest);
        if (std::memcmp(digest, info.sha256, 32) != 0 ||
            (!f.sha256.empty() && (info.size != f.size || hexOf(digest) != f.sha256)))
            return finish(Status::BadData, f.path + " reads back differently from the packages.");
        ++p.fileIndex;
    }
    lib.reset();

    // Swap in: the packages, the marker, then the originals go.
    p.phase = Progress::Phase::Finishing;
    if (report && !report(p)) return finish(Status::Cancelled, "Cancelled.");
    std::string marker;
    if (!ini::readFile(dest / kMarkerName, marker)) return finish(Status::IoError, "Cannot read the install marker.");
    // the rebuilt mods (override files in assets/) move into the new folder; a repack's old packages go
    current.reset();
    const fs::path old = dest / "assets.old";
    fs::remove_all(old, ec);
    if (fs::is_directory(dest / assets::kFolder, ec)) {
        for (const auto& e : fs::directory_iterator(dest / assets::kFolder, ec))
            if (isOverrideFile(e.path().filename().string())) fs::rename(e.path(), stage / e.path().filename(), ec);
        if (repack) fs::rename(dest / assets::kFolder, old, ec);
        else fs::remove(dest / assets::kFolder, ec);
    }
    ec.clear();
    fs::rename(stage, dest / assets::kFolder, ec);
    if (ec) {
        std::error_code e;
        if (repack) fs::rename(old, dest / assets::kFolder, e);
        fs::create_directories(dest / assets::kFolder, e);
        for (const auto& f : fs::directory_iterator(stage, e))  // the rebuilt mods go back
            if (isOverrideFile(f.path().filename().string())) fs::rename(f.path(), dest / assets::kFolder / f.path().filename(), e);
        return finish(Status::IoError, "Cannot move the packages into place.");
    }
    cleanup.dir.clear();
    fs::remove_all(old, ec);
    result.packedBytes = stats.packageBytes.empty() ? 0 : [&] {
        uint64_t t = 0;
        for (const auto& [name, bytes] : stats.packageBytes) t += bytes;
        return t;
    }();
    if (auto pos = marker.find("\n[assets]"); pos != std::string::npos) marker.resize(pos + 1);
    if (!marker.empty() && marker.back() != '\n') marker += '\n';
    marker += "\n[assets]\nformat = " + std::to_string(assets::kFormatVersion) + "\nsource = " +
              std::to_string(result.sourceBytes) + "\npacked = " + std::to_string(result.packedBytes) + "\n";
    if (!ini::writeFileAtomic(dest / kMarkerName, marker)) return finish(Status::IoError, "Cannot update the install marker.");
    size_t kept = 0;
    for (const auto& path : looseLanguageInfo) {
        fs::remove(dest / path, ec);
        packedFiles.push_back({path, 0, {}, true});  // (its folders go below when empty)
    }
    for (const auto& f : packedFiles)
        if (f.loose && !f.path.ends_with(assets::kLanguageInfoName) && (!fs::remove(dest / f.path, ec) || ec)) ++kept;
    for (const auto& f : packedFiles)
        if (f.loose)
            for (fs::path parent = (dest / f.path).parent_path(); parent != dest && parent.has_parent_path();
                 parent = parent.parent_path())
                if (fs::is_empty(parent, ec)) fs::remove(parent, ec);
    char text[160];
    std::snprintf(text, sizeof text, "Packed %.1f MB into %.1f MB (%zu files, %zu of %zu chunks unique).",
                  double(result.sourceBytes) / (1 << 20), double(result.packedBytes) / (1 << 20), stats.files,
                  stats.uniqueChunks, stats.chunks);
    std::string message = text;
    if (kept) message += " " + std::to_string(kept) + " original files could not be removed (read-only?); the game reads the packages.";
    return finish(Status::Ok, message);
}

Result finishPacked(Result done, const fs::path& dest, const InstallOptions& options, const ProgressFn& progress,
                    std::string* packNote) {
    if (packNote) packNote->clear();
    auto finish = [&] {
        if (!options.prepareGraphics) return done;
        return finishPrepared(std::move(done), dest, progress, packNote);
    };
    if (done.status != Status::Ok || options.keepPlain || (packed(dest) && !needsRepack(dest))) return finish();
    const PackResult r = pack(dest, options.pack, [&](const Progress& p) {
        if (!progress) return true;
        Progress q = p;
        q.packing = true;
        return progress(q);
    });
    std::string first = done.message;
    while (!first.empty() && (first.back() == '.' || first.back() == ' ')) first.pop_back();
    std::string note;
    if (r.status == Status::Ok) {
        note = r.message;
    } else if (r.status == Status::Cancelled) {
        done.status = Status::Cancelled;
        note = "Packing cancelled: the plain files stay (UPGRADE packs them later).";
    } else {
        note = "The files stay plain: " + r.message;
    }
    done.message = first + ". " + note;
    if (packNote) *packNote = note;
    return finish();
}

size_t unpackIntact(const fs::path& dest, const Manifest& manifest, const ProgressFn& progress) {
    std::error_code ec;
    if (!packed(dest)) return 0;
    std::string error;
    auto lib = assets::Library::Load(dest / assets::kFolder, assets::kIndexName, &error);
    if (!lib) return 0;
    // Room for the plain files next to the packages (the packages go right after; else every file comes from the source).
    const fs::space_info space = fs::space(dest, ec);
    if (ec || space.available < totalBytes(manifest) + (256ull << 20)) return 0;
    Progress p;
    p.phase = Progress::Phase::Verifying;
    p.fileCount = manifest.files.size();
    p.bytesTotal = totalBytes(manifest);
    std::vector<char> buffer(1u << 20);
    size_t kept = 0;
    for (size_t i = 0; i < manifest.files.size(); ++i) {
        const auto& f = manifest.files[i];
        p.fileIndex = i;
        p.file = f.path;
        if (progress && !progress(p)) break;
        p.bytesDone += f.size;
        const auto index = lib->find(f.path);
        const fs::path to = dest / f.path;
        if (!index || fs::exists(to, ec)) continue;  // loose files (movies) are checked where they are
        const auto& info = lib->info(*index);
        if ((info.flags & assets::kDerived) || info.size != f.size) continue;  // not the source's bytes
        const fs::path part = fs::path(to).concat(".part");
        fs::create_directories(to.parent_path(), ec);
        auto in = lib->open(*index);
        std::ofstream out(part, std::ios::binary);
        Sha256 h;
        bool ok = bool(out);
        for (uint64_t at = 0; ok && at < info.size;) {
            const size_t n = size_t(std::min<uint64_t>(info.size - at, buffer.size()));
            ok = in->read(at, buffer.data(), n) && out.write(buffer.data(), std::streamsize(n));
            h.update(buffer.data(), n);
            at += n;
        }
        out.close();
        if (ok && out && h.hex() == f.sha256) {
            fs::rename(part, to, ec);
            if (!ec) ++kept;
        }
        fs::remove(part, ec);
    }
    return kept;
}

Result installPacked(const fs::path& source, const fs::path& dest, const InstallOptions& options, const ProgressFn& progress,
                     const Manifest& manifest, std::string* packNote) {
    Result r = install(source, dest, progress, manifest);
    if (r.status == Status::Ok && r.message.empty()) r.message = "Installed.";
    return finishPacked(std::move(r), dest, options, progress, packNote);
}

uint64_t installPeakBytes(const Manifest& manifest, const InstallOptions& options) {
    const uint64_t plain = totalBytes(manifest);
    if (options.keepPlain) return plain;
    uint64_t peak = plain * 2 + (64ull << 20);  // the plain files, then the packages next to them (pack())
    for (const auto& f : manifest.files)
        if (lower(f.path) == lower(kRawBolt)) peak += f.size * 3;
    return peak;
}

VerifyReport checkPacked(const fs::path& dest, const Manifest& manifest, const ProgressFn* progress) {
    VerifyReport report;
    std::string error;
    auto lib = assets::Library::Load(dest / assets::kFolder, assets::kIndexName, &error);
    Progress p;
    p.phase = Progress::Phase::Verifying;
    p.fileCount = manifest.files.size();
    p.bytesTotal = totalBytes(manifest);
    std::vector<uint8_t> buffer(1u << 20);
    for (size_t i = 0; i < manifest.files.size(); ++i) {
        const auto& f = manifest.files[i];
        p.fileIndex = i;
        p.file = f.path;
        if (progress && *progress && !(*progress)(p)) {
            report.kind = VerifyReport::Kind::Cancelled;
            return report;
        }
        ++report.checked;
        auto index = lib ? lib->find(f.path) : std::nullopt;
        if (!index) {
            // Loose files (movies) are checked as in a plain install.
            std::error_code ec;
            const uint64_t size = fs::file_size(dest / f.path, ec);
            if (ec) report.bad.push_back({f.path, FileState::Kind::Missing});
            else if (size != f.size) report.bad.push_back({f.path, FileState::Kind::WrongSize});
            else if (progress && hashFile(dest / f.path) != f.sha256) report.bad.push_back({f.path, FileState::Kind::WrongHash});
            p.bytesDone += f.size;
            continue;
        }
        const auto& info = lib->info(*index);
        const bool derived = info.flags & assets::kDerived;
        if (!derived && info.size != f.size) {
            report.bad.push_back({f.path, FileState::Kind::WrongSize});
            p.bytesDone += f.size;
            continue;
        }
        if (progress) {
            auto file = lib->open(*index);
            Sha256 h;
            bool readOk = true;
            for (uint64_t at = 0; at < info.size && readOk; at += buffer.size()) {
                const size_t n = size_t(std::min<uint64_t>(buffer.size(), info.size - at));
                readOk = file->read(at, buffer.data(), n);
                h.update(buffer.data(), n);
            }
            uint8_t digest[32];
            h.digest(digest);
            std::string hex;
            static const char* digits = "0123456789abcdef";
            for (uint8_t b : digest) hex += digits[b >> 4], hex += digits[b & 15];
            if (!readOk || (derived ? std::memcmp(digest, info.sha256, 32) != 0 : hex != f.sha256))
                report.bad.push_back({f.path, FileState::Kind::WrongHash});
        }
        p.bytesDone += f.size;
    }
    if (!lib) report.bad.push_back({assets::kIndexName, FileState::Kind::WrongHash});
    return report;
}

}  // namespace fsw::install
