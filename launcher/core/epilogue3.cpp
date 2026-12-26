// See epilogue3.h.
#include "epilogue3.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <set>
#include <vector>

#include "assets.h"
#include "assets/vfs.h"
#include "bolt/bolt.h"
#include "folder_lock.h"
#include "platform/settings_ini.h"
#include "platform/sha256.h"
#include "import/ps2/mma.h"
#include "sound/ps2_world_music.h"

namespace fsw::install {
namespace {
std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
std::string hex(const uint8_t (&sha)[32]) {
    static const char* digits = "0123456789abcdef";
    std::string out;
    for (uint8_t b : sha) out += digits[b >> 4], out += digits[b & 15];
    return out;
}
bool ps2Manifest(const Manifest& m) { return &m == &defaultManifest() || ps2ReleaseManifest(m); }

// The PS2 names of a level: its FSW.BLT members' stem ("DL3": DL3.pak / .ptr / .lm) and its cinematics file.
struct Ps2LevelName {
    const char* level;  // the runtime's name ("Epilogue3"), as the marker lists it
    const char* stem;   // FSW.BLT member stem and CINEMATI/<stem>.CIN
};
constexpr Ps2LevelName kPs2Levels[] = {
    {"Training1", "Train1"},   {"Chapter1_1", "Chap1_1"}, {"Chapter1_2", "Chap1_2"}, {"Chapter2_1", "Chap2_1"},
    {"Chapter2_2", "Chap2_2"}, {"Chapter3_1", "Chap3_1"}, {"Chapter3_2", "Chap3_2"}, {"Chapter4_1", "Chap4_1"},
    {"Chapter4_2", "Chap4_2"}, {"Chapter5_1", "Chap5_1"}, {"Chapter6_1", "Chap6_1"}, {"Chapter6_2", "Chap6_2"},
    {"Epilogue1", "DL1"},      {"Epilogue2", "DL2"},      {"Epilogue3", "DL3"},
};
std::vector<std::string> stemsOf(const std::vector<std::string>& levels) {
    std::vector<std::string> stems;
    for (const auto& l : levels)
        for (const auto& n : kPs2Levels)
            if (lower(l) == lower(n.level)) stems.push_back(lower(n.stem));
    return stems;
}

constexpr const char* kAudioPath = "bolt/fswaudio.blt";  // (lower case)

// The disc files the import copies as they are (the ones of these the PS2 release has): the text tables, the common
// cinematics and each imported level's. (FSW.BLT and FSWAUDIO.BLT are written with the members the levels need.)
bool copiedFile(std::string_view path, const std::vector<std::string>& stems) {
    const auto p = lower(path);
    if (p == "cinemati/common.cin" || (p.starts_with("language/text_") && p.ends_with(".lng"))) return true;
    for (const auto& stem : stems)
        if (p == "cinemati/" + stem + ".cin") return true;
    return false;
}
// The FSW.BLT members the imported levels read on a PC install: the sound banks, the small data members, the levels,
// and the PS2 shell for their pictures in the PC shell's deploy menu.
bool keptMember(std::string_view name, const std::vector<std::string>& stems) {
    const auto n = lower(name);
    if (n.ends_with(".mma") || n.ends_with(".bin") || n == "shell.pak") return true;  // (CS_DL<n>_* pictures)
    for (const auto& stem : stems)
        if (n == stem + ".pak" || n == stem + ".ptr" || n == stem + ".lm") return true;
    return false;
}

fs::path markerPath(const fs::path& dest) { return dest / kPs2ImportDir / kPs2ImportMarker; }

// The FSWAUDIO.BLT members the imported `levels` do not need: the music streams that only the world music
// (fsw/sound/ps2_world_music.h) of the levels left out plays. Every other bank's cues, the Music bank's other cues
// (the theme, the mission-end stingers, the shell / training music, the car radio) and the imported levels' own world
// music keep theirs. `blt` is an FSW.BLT with raw members (the import's): its sound banks are read from it.
bool unusedAudio(const fs::path& blt, const std::vector<std::string>& levels, std::set<uint32_t>* out, std::string* error) {
    out->clear();
    auto fail = [&](std::string what) {
        if (error) *error = std::move(what);
        return false;
    };
    std::ifstream in(blt, std::ios::binary);
    auto readAt = [&](uint64_t at, void* to, size_t n) {
        in.clear();
        in.seekg(std::streamoff(at));
        return bool(in.read(static_cast<char*>(to), std::streamsize(n)));
    };
    uint8_t raw[MMI::kBOLTHeaderSize];
    MMI::BOLTHeader header;
    if (!readAt(0, raw, sizeof raw) || !MMI::ParseBOLTHeader(raw, sizeof raw, &header) || header.numGroups == 0)
        return fail("Cannot read " + blt.string() + ".");
    uint8_t ge[MMI::kBOLTEntrySize];
    if (!readAt(MMI::kBOLTHeaderSize, ge, sizeof ge)) return fail("Cannot read " + blt.string() + ".");
    const MMI::BOLTGroupEntry group = MMI::ParseBOLTGroupEntry(ge);
    std::vector<uint8_t> dir(size_t(group.numMembers) * MMI::kBOLTEntrySize);
    if (dir.empty() || !readAt(group.offset, dir.data(), dir.size())) return fail("Cannot read " + blt.string() + ".");
    auto member = [&](unsigned m, std::vector<uint8_t>& data) {
        const MMI::BOLTMemberEntry e = MMI::ParseBOLTMemberEntry(dir.data() + size_t(m) * MMI::kBOLTEntrySize);
        data.resize(e.size);
        return (e.flags & MMI::BOLT_MEMBER_RAW) && (!e.size || readAt(e.offset, data.data(), e.size));
    };
    // group 0 member 0: the name list (VarStrings: count, offsets, names); name i is member i + 1
    std::vector<uint8_t> list;
    if (!member(0, list) || list.size() < 4) return fail("Cannot read the name list of " + blt.string() + ".");
    const uint32_t count = uint32_t(list[0] | list[1] << 8 | list[2] << 16 | uint32_t(list[3]) << 24);
    std::set<uint32_t> worldOthers, worldKept;
    for (const auto& w : sound::kPs2WorldMusic) {
        const bool imported = std::any_of(levels.begin(), levels.end(), [&](const std::string& l) { return lower(l) == lower(w.level); });
        (imported ? worldKept : worldOthers).insert(w.cue);
    }
    std::set<uint32_t> candidates, needed;
    size_t banks = 0;
    for (size_t i = 0, p = 4 + size_t(count) * 4; i < count && p < list.size() && i + 1 < group.numMembers; ++i) {
        const auto* name = reinterpret_cast<const char*>(list.data() + p);
        const std::string n(name, strnlen(name, list.size() - p));
        p += n.size() + 1;
        if (!lower(n).ends_with(".mma")) continue;
        std::vector<uint8_t> data;
        mma::Bank bank;
        std::string why;
        if (!member(unsigned(i + 1), data) || !bank.Parse(data.data(), data.size(), &why))
            return fail("Cannot read the sound bank " + n + ": " + why);
        ++banks;
        for (uint32_t c = 0; c < bank.Count(); ++c) {
            mma::Cue cue;
            if (!bank.ReadCue(c, &cue)) continue;  // (effects.mma's unusable record: the game never plays it)
            const bool other = worldOthers.count(cue.crc) && !worldKept.count(cue.crc);
            for (const auto& v : cue.variants)
                for (const auto& sample : v.samples) (other ? candidates : needed).insert(sample.member);
        }
    }
    if (banks == 0) return fail(blt.string() + " has no sound banks.");
    for (uint32_t m : candidates)
        if (!needed.count(m)) out->insert(m);
    return true;
}

// Writes the source's FSWAUDIO.BLT (a plain file) to `to` with raw members, without the members `levels` do not
// need (unusedAudio over the import's FSW.BLT `blt`). The member numbers stay the disc's: a sound bank finds every
// member it names, the left-out ones empty.
bool writeAudio(const fs::path& source, const fs::path& blt, const std::vector<std::string>& levels, const fs::path& to,
                std::string* error) {
    std::set<uint32_t> unused;
    if (!unusedAudio(blt, levels, &unused, error)) return false;
    std::error_code ec;
    fs::create_directories(to.parent_path(), ec);
    return writeRawBolt(source, to, nullptr, nullptr, error, {}, [&](uint32_t id) { return !unused.count(id); });
}

// A file of the source install: plain, or a logical file of its packages.
struct SourceFile {
    std::unique_ptr<assets::File> logical;
    std::ifstream plain;
    uint64_t size = 0;
    std::string sha256;  // what the bytes must hash to
    bool read(uint64_t at, char* data, size_t n) {
        if (logical) return logical->read(at, data, n);
        return bool(plain.read(data, std::streamsize(n)));
    }
};
bool openSource(const std::shared_ptr<assets::Library>& library, const fs::path& root, const ManifestFile& f,
                SourceFile& out) {
    out.size = f.size;
    out.sha256 = f.sha256;
    if (auto index = library ? library->find(f.path) : std::nullopt) {
        out.logical = library->open(*index);
        if (!out.logical) return false;
        out.size = out.logical->size();
        if (library->info(*index).flags & assets::kDerived) out.sha256 = hex(library->info(*index).sha256);
        return true;
    }
    out.plain.open(root / f.path, std::ios::binary);
    return bool(out.plain);
}
}  // namespace

bool acceptsEpilogue3(const fs::path& dest) {
    const auto& manifest = installedManifest(dest);
    return !ps2Manifest(manifest) && quickCheck(dest, manifest).kind == VerifyReport::Kind::Ok;
}

std::vector<std::string> importedPaks(const fs::path& dest) {
    const auto levels = importedLevels(dest);
    auto names = stemsOf(levels);
    if (names.empty() || names.size() != levels.size()) return {};
    for (auto& name : names) name += ".pak";
    names.push_back("shell.pak");
    return names;
}

bool hasEpilogue3(const fs::path& dest) {
    std::error_code ec;
    return fs::is_regular_file(markerPath(dest), ec);
}

Result importEpilogue3(const fs::path& ps2, const fs::path& dest, const ProgressFn& report) {
    Result result;
    auto finish = [&](Status status, std::string message) {
        result.status = status;
        result.message = std::move(message);
        return result;
    };
    const auto& source = installedManifest(ps2);
    if (!ps2Manifest(source) || quickCheck(ps2, source).kind != VerifyReport::Kind::Ok)
        return finish(Status::DiscRejected, "Choose a verified PS2 install of Full Spectrum Warrior.");
    const auto& target = installedManifest(dest);
    if (ps2Manifest(target)) return finish(Status::DiscRejected, "A PS2 install has Epilogue 3 already.");
    if (quickCheck(dest, target).kind != VerifyReport::Kind::Ok)
        return finish(Status::BadData, "Verify or repair the installation first.");
    FolderLock lock;
    if (!lock.acquire(dest)) return finish(Status::Busy, "Another install or repair is using " + dest.string() + ".");
    result = importPs2Levels(ps2, source, {"Epilogue3"}, dest, report);
    if (result.status == Status::Ok) result.message = "Epilogue 3 imported.";
    return result;
}

Result importPs2Levels(const fs::path& ps2, const Manifest& source, const std::vector<std::string>& levels,
                       const fs::path& into, const ProgressFn& report, const Manifest* release) {
    Result result;
    auto finish = [&](Status status, std::string message) {
        result.status = status;
        result.message = std::move(message);
        return result;
    };
    const std::vector<std::string> stems = stemsOf(levels);
    if (stems.empty() || stems.size() != levels.size()) return finish(Status::DiscRejected, "No PS2 level to import.");
    std::vector<const ManifestFile*> files;
    const ManifestFile* blt = nullptr;
    const ManifestFile* audio = nullptr;
    size_t cinematics = 0;
    for (const auto& f : source.files) {
        if (lower(f.path) == "fsw.blt") blt = &f;
        else if (lower(f.path) == kAudioPath) audio = &f;
        else if (copiedFile(f.path, stems)) {
            files.push_back(&f);
            for (const auto& stem : stems) cinematics += lower(f.path) == "cinemati/" + stem + ".cin";
        }
    }
    if (!blt || !audio || cinematics != stems.size()) return finish(Status::DiscRejected, "This PS2 release lacks a level to import.");
    std::error_code ec;
    fs::create_directories(into, ec);
    // Free space: the copied files, FSW.BLT and FSWAUDIO.BLT once as they are (a packed source) and once with raw members.
    uint64_t need = blt->size * 4 + audio->size * 2 + (64ull << 20);
    for (const auto* f : files) need += f->size;
    if (fs::space(into, ec).available < need && !ec)
        return finish(Status::NoSpace, "Not enough free space for the PS2 levels in " + into.string() + ".");
    const fs::path stage = into / (std::string(kPs2ImportDir) + ".partial");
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

    std::shared_ptr<assets::Library> library;
    if (packed(ps2)) {
        std::string error;
        library = assets::Library::Load(ps2 / assets::kFolder, assets::kIndexName, &error);
        if (!library) return finish(Status::BadData, "Cannot read the PS2 install's packages: " + error);
    }
    Progress p;
    p.phase = Progress::Phase::Copying;
    p.fileCount = files.size() + 2;
    p.bytesTotal = blt->size + audio->size;
    for (const auto* f : files) p.bytesTotal += f->size;
    std::vector<char> buffer(1 << 20);
    struct Written {
        std::string path;
        uint64_t size;
        std::string sha256;
    };
    std::vector<Written> written;
    // Copies one source file to `to`, checking its SHA-256.
    auto copy = [&](const ManifestFile& f, const fs::path& to) -> Status {
        SourceFile in;
        if (!openSource(library, ps2, f, in)) return Status::IoError;
        fs::create_directories(to.parent_path(), ec);
        std::ofstream out(to, std::ios::binary);
        Sha256 h;
        for (uint64_t at = 0; at < in.size;) {
            p.file = f.path;
            if (report && !report(p)) return Status::Cancelled;
            const size_t n = size_t(std::min<uint64_t>(in.size - at, buffer.size()));
            if (!in.read(at, buffer.data(), n) || !out.write(buffer.data(), std::streamsize(n))) return Status::IoError;
            h.update(buffer.data(), n);
            at += n;
            p.bytesDone += n;
        }
        out.close();
        if (!out) return Status::IoError;
        return h.hex() == in.sha256 ? Status::Ok : Status::BadData;
    };
    auto failed = [&](Status s, std::string_view path) {
        if (s == Status::Cancelled) return finish(s, "Cancelled.");
        if (s == Status::BadData) return finish(s, "Repair the PS2 install: " + std::string(path) + " is damaged.");
        return finish(s, "Cannot copy " + std::string(path) + ".");
    };
    for (const auto* f : files) {
        const fs::path to = stage / f->path;
        if (const Status s = copy(*f, to); s != Status::Ok) return failed(s, f->path);
        written.push_back({f->path, f->size, f->sha256});
        ++p.fileIndex;
    }
    // FSW.BLT: the source as a plain file (a packed source keeps it with raw members), then the kept members raw.
    fs::path bltSource = ps2 / blt->path;
    if (library && library->find(blt->path)) {
        bltSource = stage / "FSW.BLT.source";
        if (const Status s = copy(*blt, bltSource); s != Status::Ok) return failed(s, blt->path);
    } else {
        p.bytesDone += blt->size;
    }
    p.file = blt->path;
    if (report && !report(p)) return finish(Status::Cancelled, "Cancelled.");
    std::vector<std::string> names;
    std::vector<uint64_t> offsets;
    std::string error;
    if (!writeRawBolt(bltSource, stage / "FSW.BLT", &offsets, &names, &error,
                      [&](std::string_view name) { return keptMember(name, stems); }))
        return finish(Status::IoError, error);
    if (bltSource != ps2 / blt->path) fs::remove(bltSource, ec);
    for (const auto& stem : stems)
        for (const char* ext : {".pak", ".ptr", ".lm"})
            if (std::none_of(names.begin(), names.end(), [&](const std::string& n) { return lower(n) == stem + ext; }))
                return finish(Status::DiscRejected, "This PS2 release lacks a level to import.");
    const std::string bltHash = hashFile(stage / "FSW.BLT");
    const uint64_t bltSize = fs::file_size(stage / "FSW.BLT", ec);
    if (bltHash.empty() || ec) return finish(Status::IoError, "Cannot read back FSW.BLT.");
    written.push_back({"FSW.BLT", bltSize, bltHash});
    ++p.fileIndex;
    // FSWAUDIO.BLT: the source as a plain file (checked), then without the music only other levels play.
    fs::path audioSource = ps2 / audio->path;
    if (library && library->find(audio->path)) {
        audioSource = stage / "FSWAUDIO.BLT.source";
        if (const Status s = copy(*audio, audioSource); s != Status::Ok) return failed(s, audio->path);
    } else {
        p.file = audio->path;
        bool cancelled = false;
        const std::string sha = hashFile(audioSource, [&](uint64_t n) {
            p.bytesDone += n;
            cancelled = report && !report(p);
            return !cancelled;
        });
        if (cancelled) return finish(Status::Cancelled, "Cancelled.");
        if (sha != audio->sha256) return failed(sha.empty() ? Status::IoError : Status::BadData, audio->path);
    }
    if (!writeAudio(audioSource, stage / "FSW.BLT", levels, stage / audio->path, &error)) return finish(Status::IoError, error);
    if (audioSource != ps2 / audio->path) fs::remove(audioSource, ec);
    const std::string audioHash = hashFile(stage / audio->path);
    const uint64_t audioSize = fs::file_size(stage / audio->path, ec);
    if (audioHash.empty() || ec) return finish(Status::IoError, "Cannot read back " + std::string(audio->path) + ".");
    written.push_back({audio->path, audioSize, audioHash});
    ++p.fileIndex;

    // Into place: the old import goes first (its marker first of all), then the stage is renamed.
    p.phase = Progress::Phase::Finishing;
    p.file.clear();
    if (report) report(p);
    fs::remove(markerPath(into), ec);
    fs::remove_all(into / kPs2ImportDir, ec);
    if (ec) return finish(Status::IoError, "Cannot remove the earlier import in " + into.string() + ".");
    fs::rename(stage, into / kPs2ImportDir, ec);
    if (ec) return finish(Status::IoError, "Cannot rename " + stage.string() + ".");
    cleanup.dir.clear();
    ini::Writer marker;
    marker.comment("PS2 levels imported by fsw-launcher (notes/ASSETS.md sections 6 and 8). Do not edit:\n"
                   "the launcher writes this file last, after every file was checked.");
    marker.section("import");
    marker.value("game", "fsw");
    std::string list;
    for (const auto& l : levels) list += (list.empty() ? "" : ",") + l;
    marker.value("levels", list);
    const Manifest& named = release ? *release : source;
    marker.value("source", manifestId(named));
    marker.value("serial", named.disc.serial ? named.disc.serial : "");
    marker.section("files");
    for (const auto& w : written) marker.value(w.path, std::to_string(w.size) + " " + w.sha256);
    if (!ini::writeFileAtomic(markerPath(into), marker.str()))
        return finish(Status::IoError, "Cannot write " + markerPath(into).string() + ".");
    result.filesWritten = written.size();
    for (const auto& w : written) result.bytesWritten += w.size;
    return finish(Status::Ok, "PS2 levels imported.");
}

namespace {
// The marker's files ([files]: path = "<size> <sha256>"); false without a readable marker.
bool markerFiles(const fs::path& dest, std::vector<ImportedFile>& out, std::string* source = nullptr) {
    out.clear();
    std::string text;
    if (!ini::readFile(markerPath(dest), text)) return false;
    const ini::Document doc = ini::parse(text);
    if (source)
        if (const auto* s = doc.find("import", "source")) *source = *s;
    if (const auto* files = doc.section("files"))
        for (const auto& e : files->entries) {
            const auto space = e.value.find(' ');
            ImportedFile f;
            f.path = std::string(kPs2ImportDir) + "/" + e.key;
            f.size = space == std::string::npos ? 0 : std::strtoull(e.value.c_str(), nullptr, 10);
            f.sha256 = space == std::string::npos ? std::string() : e.value.substr(space + 1);
            out.push_back(std::move(f));
        }
    return true;
}
std::shared_ptr<assets::Library> packages(const fs::path& dest) {
    return packed(dest) ? assets::Library::Load(dest / assets::kFolder, assets::kIndexName) : nullptr;
}
}  // namespace

std::vector<std::string> importedLevels(const fs::path& dest, std::string* sourceManifest, std::string* serial) {
    std::vector<std::string> levels;
    std::string text;
    if (!ini::readFile(markerPath(dest), text)) return levels;
    const ini::Document doc = ini::parse(text);
    if (sourceManifest)
        if (const auto* s = doc.find("import", "source")) *sourceManifest = *s;
    if (serial)
        if (const auto* s = doc.find("import", "serial")) *serial = *s;
    if (const auto* list = doc.find("import", "levels")) {
        for (size_t at = 0; at <= list->size();) {
            const size_t comma = std::min(list->find(',', at), list->size());
            if (comma > at) levels.push_back(list->substr(at, comma - at));
            at = comma + 1;
        }
    } else if (const auto* level = doc.find("import", "level")) {
        levels.push_back(*level);
    }
    return levels;
}

bool trimPs2Import(const fs::path& from, const fs::path& into, const std::vector<std::string>& levels, std::string* error) {
    auto fail = [&](std::string what) {
        if (error) *error = std::move(what);
        return false;
    };
    const std::vector<std::string> stems = stemsOf(levels);
    if (stems.empty() || stems.size() != levels.size()) return fail("No PS2 level to keep.");
    const fs::path source = from / kPs2ImportDir;
    const fs::path dir = into / kPs2ImportDir;
    std::string text;
    if (!ini::readFile(source / kPs2ImportMarker, text)) return fail("No PS2 import in " + from.string() + ".");
    ini::Document doc = ini::parse(text);
    std::error_code ec;
    if (!fs::create_directory(dir, ec)) return fail("Cannot stage " + dir.string() + ".");
    std::vector<std::string> names;
    std::vector<uint64_t> offsets;
    std::string why;
    if (!writeRawBolt(source / "FSW.BLT", dir / "FSW.BLT.part", &offsets, &names, &why,
                      [&](std::string_view name) { return keptMember(name, stems); }))
        return fail(why);
    fs::rename(dir / "FSW.BLT.part", dir / "FSW.BLT", ec);
    if (ec) return fail("Cannot rename " + (dir / "FSW.BLT.part").string() + ".");
    // FSWAUDIO.BLT without the music the levels left out play (an import made before had all of it)
    std::string audioKey;
    if (const auto* files = doc.section("files"))
        for (const auto& e : files->entries)
            if (lower(e.key) == kAudioPath) audioKey = e.key;
    if (!audioKey.empty()) {
        const fs::path audio = dir / audioKey, part = fs::path(audio).concat(".part");
        fs::create_directories(audio.parent_path(), ec);
        if (!writeAudio(source / audioKey, dir / "FSW.BLT", levels, part, &why)) return fail(why);
        fs::rename(part, audio, ec);
        if (ec) return fail("Cannot rename " + part.string() + ".");
    }
    ini::Writer marker;
    marker.comment("PS2 levels imported by fsw-launcher (notes/ASSETS.md sections 6 and 8). Do not edit:\n"
                   "the launcher writes this file last, after every file was checked.");
    marker.section("import");
    std::string list;
    for (const auto& l : levels) list += (list.empty() ? "" : ",") + l;
    for (const auto& key : {"game", "levels", "source", "serial"}) {
        if (std::string_view(key) == "levels") marker.value("levels", list);
        else if (const auto* v = doc.find("import", key)) marker.value(key, *v);
    }
    marker.section("files");
    if (const auto* files = doc.section("files"))
        for (const auto& e : files->entries) {
            const std::string p = lower(e.key);
            if (p == "fsw.blt" || p == kAudioPath) {
                const std::string sha = hashFile(dir / e.key);
                if (sha.empty()) return fail("Cannot read back the trimmed " + e.key + ".");
                marker.value(e.key, std::to_string(fs::file_size(dir / e.key, ec)) + " " + sha);
            } else if (p.starts_with("cinemati/") && p != "cinemati/common.cin" &&
                       std::none_of(stems.begin(), stems.end(), [&](const std::string& st) { return p == "cinemati/" + st + ".cin"; })) {
                continue;  // a level that is no longer imported
            } else {
                const fs::path relative(e.key);
                if (relative.has_root_path() || std::find(relative.begin(), relative.end(), "..") != relative.end())
                    return fail("Invalid PS2 import path.");
                fs::create_directories((dir / relative).parent_path(), ec);
                if (!fs::copy_file(source / relative, dir / relative, ec)) return fail("Cannot stage " + e.key + ".");
                marker.value(e.key, e.value);
            }
        }
    if (!ini::writeFileAtomic(dir / kPs2ImportMarker, marker.str())) return fail("Cannot write the PS2 import marker.");
    return true;
}

std::vector<ImportedFile> epilogue3Files(const fs::path& dest) {
    std::vector<ImportedFile> files;
    markerFiles(dest, files);
    return files;
}

bool epilogue3Loose(const fs::path& dest) {
    std::error_code ec;
    for (const auto& f : epilogue3Files(dest))
        if (fs::is_regular_file(dest / f.path, ec)) return true;
    return false;
}

bool unpackEpilogue3(const fs::path& dest, std::string* error) {
    auto fail = [&](std::string what) {
        if (error) *error = std::move(what);
        return false;
    };
    std::vector<ImportedFile> files;
    if (!markerFiles(dest, files)) return true;  // no import
    std::shared_ptr<assets::Library> lib;
    std::vector<char> buffer(1 << 20);
    for (const auto& f : files) {
        std::error_code ec;
        if (fs::is_regular_file(dest / f.path, ec)) continue;
        if (!lib && !(lib = packages(dest))) return fail("The packages of " + dest.string() + " cannot be read.");
        const auto index = lib->find(f.path);
        if (!index) return fail("The packages lack " + f.path + ".");
        auto in = lib->open(*index);
        const fs::path to = dest / f.path, part = fs::path(to).concat(".part");
        fs::create_directories(to.parent_path(), ec);
        std::ofstream out(part, std::ios::binary);
        Sha256 h;
        for (uint64_t at = 0; at < in->size();) {
            const size_t n = size_t(std::min<uint64_t>(in->size() - at, buffer.size()));
            if (!in->read(at, buffer.data(), n) || !out.write(buffer.data(), std::streamsize(n)))
                return fail("Cannot write " + to.string() + ".");
            h.update(buffer.data(), n);
            at += n;
        }
        out.close();
        if (!out || in->size() != f.size || h.hex() != f.sha256) {
            fs::remove(part, ec);
            return fail(f.path + " reads back differently from the packages.");
        }
        fs::rename(part, to, ec);
        if (ec) return fail("Cannot rename " + part.string() + ".");
    }
    return true;
}

VerifyReport checkEpilogue3(const fs::path& dest, bool hash, const ProgressFn& progress) {
    VerifyReport report;
    std::vector<ImportedFile> files;
    if (!markerFiles(dest, files, &report.markerManifest)) {
        std::error_code ec;
        report.kind = fs::exists(dest / kPs2ImportDir, ec) ? VerifyReport::Kind::Incomplete : VerifyReport::Kind::NotInstalled;
        return report;
    }
    Progress p;
    p.phase = Progress::Phase::Verifying;
    p.fileCount = files.size();
    std::shared_ptr<assets::Library> lib;
    bool libTried = false;
    std::vector<char> buffer(1 << 20);
    for (const auto& f : files) {
        const std::string name = f.path.substr(std::string(kPs2ImportDir).size() + 1);  // as the marker lists it
        p.file = name;
        if (progress && !progress(p)) {
            report.kind = VerifyReport::Kind::Cancelled;
            return report;
        }
        ++report.checked;
        ++p.fileIndex;
        const fs::path file = dest / f.path;
        std::error_code ec;
        const uint64_t have = fs::file_size(file, ec);
        if (!ec) {
            if (have != f.size) report.bad.push_back({name, FileState::Kind::WrongSize});
            else if (hash && hashFile(file) != f.sha256) report.bad.push_back({name, FileState::Kind::WrongHash});
            continue;
        }
        // a packed install: a logical file of the packages
        if (!libTried) lib = packages(dest), libTried = true;
        const auto index = lib ? lib->find(f.path) : std::nullopt;
        if (!index) {
            report.bad.push_back({name, FileState::Kind::Missing});
            continue;
        }
        if (lib->info(*index).size != f.size) {
            report.bad.push_back({name, FileState::Kind::WrongSize});
            continue;
        }
        if (!hash) continue;
        auto in = lib->open(*index);
        Sha256 h;
        bool ok = bool(in);
        for (uint64_t at = 0; ok && at < f.size;) {
            const size_t n = size_t(std::min<uint64_t>(f.size - at, buffer.size()));
            ok = in->read(at, buffer.data(), n);
            h.update(buffer.data(), n);
            at += n;
        }
        if (!ok || h.hex() != f.sha256) report.bad.push_back({name, FileState::Kind::WrongHash});
    }
    report.kind = report.checked == 0 || !report.bad.empty() ? VerifyReport::Kind::Damaged : VerifyReport::Kind::Ok;
    return report;
}

bool removeEpilogue3(const fs::path& dest, std::string* error) {
    std::error_code ec;
    fs::remove(markerPath(dest), ec);  // first, so a half-removed import is not used
    for (const auto& dir : {dest / kPs2ImportDir, dest / (std::string(kPs2ImportDir) + ".partial")}) {
        fs::remove_all(dir, ec);
        if (ec) {
            if (error) *error = "Cannot remove " + dir.string() + ": " + ec.message();
            return false;
        }
    }
    return true;
}

}  // namespace fsw::install
