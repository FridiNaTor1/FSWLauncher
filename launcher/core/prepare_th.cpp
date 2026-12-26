// The prepared levels of Ten Hammers (fswth/prepared/level.h).
#include "prepared_set.h"
#include "bolt/bolt.h"
#include "import/ps2disc.h"
#include "platform/fs_util.h"
#include "prepared/sounds.h"
#include "prepared/writer.h"
#include <fstream>

namespace fsw::install {
using namespace fswth::prepared;
using fswth::import::ReadInstalled;

std::string thPreparedVersion() { return " " + std::to_string(kRevision) + " " + std::to_string(fswth::import::kCanonicalVersion) + " " + std::to_string(kSoundRevision); }

// Every copy has the same levels.
static std::vector<std::string> paks() {
    std::vector<std::string> names;
    for (const auto& file : thManifest().files)
        if (std::string_view(file.path).ends_with(".pak")) names.push_back(file.path);
    return names;
}

// The PS2's lists of sounds: the menus', and one per chapter
constexpr const char* LISTS[] = {"fsw2ashl", "fsw2ach1", "fsw2ach2", "fsw2ach3", "fsw2ach4"};

std::vector<std::string> thLevels() {
    auto names = paks();
    for (const char* list : LISTS) names.push_back(std::string(list) + ".mma");
    for (auto& name : names) name = fileName(name).filename().string();
    return names;
}

static Result readThSounds(const fs::path& root, const std::string& list, fswth::import::Ps2Sounds& sounds, prepared::Source& source) {
    const std::vector<uint8_t> data = ReadInstalled(root, "audio/" + list + ".mma");
    std::string name = list + ".BLT", error;
    for (char& c : name) if (c >= 'a' && c <= 'z') c = char(c - 32);
    const auto path = root / "BOLT" / name;
    MMI::BOLTLib* archive = nullptr;
    if (data.empty() || !MMI::OpenBOLTLib(&archive, MMI::DefaultBOLTProcs(), pathToUtf8(path))) return {Status::BadData, "Cannot read the sounds of " + name + "."};
    const bool good = fswth::import::ReadPs2Sounds(data, archive, sounds, &error);
    MMI::CloseBOLTLib(&archive);
    source = identifySounds(data, fs::file_size(path));
    return good ? Result{} : Result{Status::BadData, "Cannot import " + name + ": " + error};
}

Result prepareThSounds(const fs::path& root, const std::string& list, const fs::path& file) {
    fswth::import::Ps2Sounds sounds;
    prepared::Source source{};
    if (auto r = readThSounds(root, list, sounds, source); r.status != Status::Ok) return r;
    std::ofstream out(file, std::ios::binary);
    if (!writeSounds(out, source, sounds) || !out.flush()) return {Status::IoError, "Cannot write " + pathToUtf8(file)};
    return {};
}

Result prepareTh(const fs::path& root, const ProgressFn& progress) try {
    PreparedSet set;
    if (auto r = set.open(root); r.status != Status::Ok) return r;
    const auto names = paks();
    const std::vector<std::string> lists = fs::is_regular_file(root / "FSW.BLT") ? std::vector<std::string>(std::begin(LISTS), std::end(LISTS)) : std::vector<std::string>{};
    Progress p;
    p.phase = Progress::Phase::Copying;
    p.preparing = true;
    p.fileCount = p.bytesTotal = names.size() + lists.size();
    const auto poll = [&] { return !progress || progress(p); };
    std::string error;
    const std::vector<uint8_t> texels = ReadInstalled(root, "main.tex"), common = ReadInstalled(root, "cinematics/common.cin");
    fswth::import::MainTex shared;
    fs::create_directories(set.dir);
    for (const auto& name : names) {
        p.file = name;
        p.bytesDone = p.fileIndex;
        if (!poll()) return {Status::Cancelled, "Preparation cancelled."};
        const std::vector<uint8_t> data = ReadInstalled(root, name);
        const auto level = fs::path(name).stem().string();
        const std::vector<uint8_t> scenes = ReadInstalled(root, "cinematics/" + level + ".cin");
        fswth::import::WldPak pak;
        if (!pak.load(data, &error) ||
            (pak.needsMainTex() && !((!shared.entries().empty() || shared.load(texels, &error)) && pak.loadTextures(shared, &error))))
            return {Status::BadData, "Cannot import " + name + ": " + error};
        // as the game sees the file without reading it (fswth/main/LoadPAK.cpp): the PS2's lies packed in an archive
        std::vector<uint8_t> start;
        uint64_t size = 0;
        fswth::import::StartInstalled(root, name, kStart, start, size);
        const auto source = identify(start, size, texels.size());
        const auto r = set.add(fileName(name).filename().string(), name, source, [&](std::ostream& out, const auto&) {
            return writeLevel(out, pak, source, {Target::Desktop, level, {scenes, common}}, nullptr, &error);
        }, poll);
        if (r.status != Status::Ok) return r;
        ++p.fileIndex;
    }
    for (const auto& list : lists) {
        p.file = list;
        p.bytesDone = p.fileIndex;
        fswth::import::Ps2Sounds sounds;
        prepared::Source source{};
        if (auto r = readThSounds(root, list, sounds, source); r.status != Status::Ok) return r;
        const auto r = set.add(fileName(list + ".mma").filename().string(), list, source, [&](std::ostream& out, const auto&) { return writeSounds(out, source, sounds); }, poll);
        if (r.status != Status::Ok) return r;
        ++p.fileIndex;
    }
    auto done = set.finish();
    p.phase = Progress::Phase::Finishing;
    p.file = "levels.txt";
    p.bytesDone = p.bytesTotal;
    poll();
    return done;
} catch (const std::exception& e) {
    return {Status::IoError, std::string("Preparation failed. ") + e.what()};
}
}  // namespace fsw::install
