// The Vita's data folder of Ten Hammers, from any copy of it (notes/PACK_FORMAT.md): the levels ready for the console,
// films for its hardware decoder, and of the rest what the game streams from the card, as it is.
#include "vita.h"
#include "vita_encoder.h"
#include "vita_stage.h"
#include "prepared_set.h"
#include "import/cinematic.h"
#include "import/ps2disc.h"
#include "prepared/sounds.h"
#include "prepared/writer.h"
#include "interface/crc.h"
#include "media/bink.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#ifdef FSW_VITA_MOVIES
extern "C" {
#include <libswscale/swscale.h>
}
#endif

namespace fsw::vita {
namespace fs = std::filesystem;
using namespace install;
namespace {
std::string lower(std::string_view name) {
    std::string out;
    for (char c : name) out += char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// What the port shows of the films: no battle drills 20 to 25 (CBattleDrillsManager::IsShown), and of the logos two
bool shown(const std::string& film) {
    int drill = 0;
    if (std::sscanf(film.c_str(), "battledrill_%d", &drill) == 1) return drill < 20;
    return film != "nvidia" && film != "creative";
}

// An earlier export of this game, whole by its list
bool olderSet(const fs::path& dir) {
    if (fs::is_symlink(dir / inventory)) return false;
    std::ifstream file(dir / inventory, std::ios::binary);
    return verifyTh(file, [&](const std::string& name, const std::string&) { return fs::is_regular_file(dir / name); }, true);
}

#ifdef FSW_VITA_MOVIES
bool writeSound(const fs::path& path, const std::vector<int16_t>& pcm) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(pcm.data()), std::streamsize(pcm.size() * 2));
    out.close();
    return bool(out);
}

// The pictures of a film for the decoder. The PC's have 800x600, more lines than the console's screen: 720x544 is decoded
// in less time and memory. The PS2's have 512 columns and about 220 lines, which fill the screen as the Xbox's 640x480 do.
struct Pictures {
    media::Movie& movie;
    SwsContext* scaler = nullptr;
    std::vector<uint8_t> planes[3];
    explicit Pictures(media::Movie& movie) : movie(movie) {}
    ~Pictures() { sws_freeContext(scaler); }
    bool next(MMI::YuvFrame& f) {
        constexpr int most = 544;
        if (auto* bink = dynamic_cast<media::Bink*>(&movie)) {
            if (!bink->nextYuv(f)) return false;
            if (f.height <= most) return true;
            const uint8_t* from[] = {f.y, f.cb, f.cr};
            const int strides[] = {f.yStride, f.cStride, f.cStride};
            return scale(f, AV_PIX_FMT_YUV420P, from, strides, (f.width * most / f.height) & ~15, most);
        }
        if (!movie.next()) return false;
        f.width = movie.width, f.height = movie.height, f.index = movie.frame;
        const uint8_t* from[] = {reinterpret_cast<const uint8_t*>(movie.pixels.data())};
        const int strides[] = {movie.width * 4};
        return scale(f, AV_PIX_FMT_RGB0, from, strides, 640, 480);
    }

private:
    bool scale(MMI::YuvFrame& f, AVPixelFormat format, const uint8_t* const* from, const int* strides, int width, int lines) {
        if (!scaler) scaler = sws_getContext(f.width, f.height, format, width, lines, AV_PIX_FMT_YUV420P, SWS_LANCZOS, nullptr, nullptr, nullptr);
        planes[0].resize(size_t(width) * size_t(lines));
        planes[1].resize(planes[0].size() / 4), planes[2].resize(planes[1].size());
        const int to[] = {width, width / 2, width / 2};
        uint8_t* out[] = {planes[0].data(), planes[1].data(), planes[2].data()};
        if (!scaler || sws_scale(scaler, from, strides, 0, f.height, out, to) != lines) return false;
        f = {width, lines, out[0], out[1], out[2], width, width / 2, f.index};
        return true;
    }
};

// vita/video/<name>.{avc,h264,pcm}; <name>.clean.pcm: a film that is also spoken without strong language
bool film(const fs::path& root, const std::string& name, media::Movie& input, const media::Movie& clean, const std::function<bool()>& progress) {
    const auto base = root / ipuMoviePath(name);
    if (!writeSound(fs::path(base) += ".pcm", input.pcm)) return false;
    if (clean.pcm != input.pcm && !writeSound(fs::path(base) += ".clean.pcm", clean.pcm)) return false;
    Encoder encoder(base);
    encoder.info.scale = 100000;
    encoder.info.rate = uint32_t(std::lround(input.fps * encoder.info.scale));
    Pictures pictures(input);
    MMI::YuvFrame picture;
    for (int i = 0; i < input.frames; ++i)
        if (!progress() || !pictures.next(picture) || !encoder.frame(picture)) return false;
    return encoder.finish();
}
bool film(const fs::path& root, const std::string& name, const fs::path& path, std::span<const uint8_t> embedded,
          const std::function<bool()>& progress) {
    media::Bink input, clean;
    clean.centreTrack = 4;
    return input.open(path, embedded) && clean.open(path, embedded) && film(root, name, input, clean, progress);
}
#endif
}  // namespace

Result prepareTh(const fs::path& source, const fs::path& output, const ProgressFn& report) try {
    const auto& release = installedThRelease(source);
    if (quickCheck(source, release.manifest).kind != VerifyReport::Kind::Ok)
        return {Status::BadData, "Verify or repair the selected installation first."};
    fswth::import::Ps2Disc disc;
    const bool ps2 = release.platform == ThRelease::Platform::Ps2;
    if (ps2 && !disc.open(source)) return {Status::BadData, "Cannot read the PS2 disc's files."};
    Stage folder;
    if (auto r = folder.open(output, "FSWTH", source, olderSet); r.status != Status::Ok) return r;

    // What the game streams goes along; the levels and the films are made anew. The PS2's disc has the small files in its
    // archive and in another form: they get the names and the form of the Xbox's.
    std::vector<const ManifestFile*> copies;
    std::vector<std::string> films, levels, unpacked, lists;
    Progress p{Progress::Phase::Copying, 0, 0, 0, 0, {}};
    uint64_t converted = 0;
    for (const auto& file : (ps2 ? thManifest() : release.manifest).files) {
        const auto name = lower(file.path);
        if (name.ends_with(".bik")) {
            if (shown(fs::path(name).stem().string())) films.push_back(file.path), converted += file.size * 3;
        } else if (name.ends_with(".pak")) {
            levels.push_back(file.path), converted += 40ull << 20;
        } else if (!ps2 && name.ends_with(".cin")) {
            unpacked.push_back(file.path), converted += file.size;
        } else if (ps2) {
            if (disc.exists(name)) unpacked.push_back(file.path), converted += file.size;
        } else if (name != "main.tex") {
            copies.push_back(&file), p.bytesTotal += file.size;
        }
    }
    if (ps2) {
        for (const auto& file : release.manifest.files)
            if (const auto name = lower(file.path); name.starts_with("bolt/fsw2a")) copies.push_back(&file), lists.push_back(fs::path(name).stem().string()), p.bytesTotal += file.size;
        for (const char* mark : {"us.sku", "europe.sku", "german.sku"})
            if (disc.exists(mark) && std::ranges::find(unpacked, mark) == unpacked.end()) unpacked.push_back(mark);
    }
    if (auto r = folder.reserve(p.bytesTotal + converted + (64ull << 20)); r.status != Status::Ok) return r;
#ifndef FSW_VITA_MOVIES
    return {Status::IoError, "Vita preparation requires a launcher built with movie decoding."};
#else
    if (!fs::is_regular_file(encoderPath()))
        return {Status::IoError, "Vita movie encoder missing. Restore the bundled ffmpeg next to the launcher."};
    if (auto r = folder.create(); r.status != Status::Ok) return r;
    // One half of the bar for the copies, the other for the conversion
    const uint64_t half = p.bytesTotal;
    p.bytesTotal *= 2;
    p.fileCount = copies.size();
    for (const auto* file : copies) {
        p.file = file->path;
        std::ifstream in(source / file->path, std::ios::binary);
        auto r = folder.copy(file->path, file->size, file->sha256,
            [&](uint64_t, char* to, size_t n) { return bool(in.read(to, std::streamsize(n))); },
            [&](uint64_t n) { p.bytesDone += n; return n || !report || report(p); });
        if (r.status != Status::Ok) return r;
        ++p.fileIndex;
    }
    p.phase = Progress::Phase::Finishing;
    p.fileIndex = 0;
    p.fileCount = levels.size() + films.size() + lists.size();
    bool cancelled = false;
    const auto progress = [&](const std::string& name) {
        p.file = name;
        p.bytesDone = half + half * p.fileIndex / std::max<size_t>(p.fileCount, 1);
        if (report && !report(p)) cancelled = true;
        return !cancelled;
    };
    const auto failed = [&](const std::string& what) -> Result {
        if (cancelled) return {Status::Cancelled, "Preparation cancelled."};
        return {Status::IoError, "Conversion failed for " + p.file + (what.empty() ? what : ": " + what)};
    };
    const auto read = [&](const std::string& name) {
        std::vector<uint8_t> data;
        if (!ps2) return fswth::import::ReadInstalled(source, name);
        return disc.read(name, data) ? data : std::vector<uint8_t>{};
    };
    for (const auto& name : unpacked) {
        std::vector<uint8_t> data = read(name);
        p.file = name;
        if (std::string error; lower(name).ends_with(".cin") && !fswth::import::CinematicFile::unpackClips(data, &error)) return failed(error);
        fs::create_directories((folder.dir / name).parent_path());
        std::ofstream out(folder.dir / name, std::ios::binary);
        out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
        if (out.close(); !out) return failed(name);
    }
    std::string error;
    const std::vector<uint8_t> texels = read("main.tex");
    fswth::import::MainTex shared;
    if (!ps2 && !shared.load(texels, &error)) return failed(error);
    const std::vector<uint8_t> common = read("cinematics/common.cin");
    fs::create_directories(folder.dir / "prepared");
    fs::create_directories(folder.dir / "vita/video");
    for (const auto& list : lists) {
        if (!progress(list)) return failed({});
        const auto r = prepareThSounds(source, list, folder.dir / fswth::prepared::fileName(list + ".mma"));
        if (r.status != Status::Ok) return r;
        ++p.fileIndex;
    }
    for (const auto& file : levels) {
        if (!progress(file)) return failed({});
        const std::vector<uint8_t> data = read(file);
        const auto level = fs::path(file).stem().string();
        const std::vector<uint8_t> scenes = read("cinematics/" + level + ".cin");
        fswth::import::WldPak pak;
        if (!pak.load(data, &error) || (pak.needsMainTex() && !pak.loadTextures(shared, &error))) return failed(error);
        // The logos are films inside the menu's pak
        for (const char* logo : {"Pandemic.bik", "THQ.bik"})
            if (const auto* f = pak.findFile(logo))
                if (!film(folder.dir, lower(logo), logo, f->data, [&] { return progress(file); })) return failed(logo);
        fswth::prepared::Report made;
        const auto name = fswth::prepared::fileName(file);
        std::ofstream out(folder.dir / name, std::ios::binary);
        if (!fswth::prepared::writeLevel(out, pak, fswth::prepared::identify(data, data.size(), texels.size()), {fswth::prepared::Target::Vita, level, {scenes, common}},
                &made, &error)) return failed(error);
        out.close();
        if (made.sizes.video() > fswth::prepared::kVitaVideo || made.sizes.block + made.sizes.load > fswth::prepared::kVitaBlock) return failed("it does not fit into the Vita's memory");
        std::ifstream in(folder.dir / name, std::ios::binary);
        fsw::prepared::Reader reader;
        if (!out || !reader.open(in, nullptr) || !reader.verify([&](size_t) { return progress(file); })) return failed({});
        ++p.fileIndex;
    }
    for (const auto& file : films) {
        const auto stem = lower(fs::path(file).stem().string());
        const auto poll = [&] { return progress(file); };
        if (!poll()) return failed({});
        if (!ps2) {
            if (!film(folder.dir, stem, source / file, {}, poll)) return failed({});
        } else if (stem == "attract1") {
            // One film, on some discs in several languages: attract1 for all others, attract1.f for the French
            bool first = true;
            for (const char letter : {'1', 'G', 'J', 'F', 'I', 'S'}) {
                if (!fs::is_regular_file(source / "VIDEO" / (std::string("ATTRACT") + letter + ".PSS"))) continue;
                const auto movie = disc.film(stem, false, letter);
                const auto name = first ? stem : stem + "." + lower(std::string_view(&letter, 1));
                if (!movie || !film(folder.dir, name, *movie, *movie, poll)) return failed({});
                first = false;
            }
        } else if (const auto movie = disc.film(stem, false, '1'); movie && !stem.starts_with("attract")) {
            const auto clean = disc.film(stem, true, '1');
            if (!clean || !film(folder.dir, stem, *movie, *clean, poll)) return failed({});
        }
        ++p.fileIndex;
    }
    fs::copy_file(source / kMarkerName, folder.dir / kMarkerName);
    return folder.publish(thVersion, progress, {"fswth.ini", "saves", "warriorspy-accounts.txt"}, "warriorspy-accounts.txt");
#endif
} catch (const std::exception& e) {
    return {Status::IoError, e.what()};
}
}  // namespace fsw::vita
