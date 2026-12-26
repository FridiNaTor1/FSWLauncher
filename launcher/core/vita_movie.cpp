#include "vita.h"
#include "platform/vita_pack.h"
#include "platform/vita_formats.h"
#include "media/bink.h"
#include "media/pss.h"
#include <algorithm>
#include <cmath>
#include "media/ipustream.h"
#include "video/video_table.h"
#include <cstring>
#ifdef FSW_VITA_MOVIES
#include "vita_encoder.h"
#include "import/pc/pak.h"
#include "interface/crc.h"
#include <array>
#include <cctype>
#include <map>
#endif

namespace fsw::vita {
namespace {
// One IPU stream frame's own Y / Cb / Cr samples (before the IPU's colour conversion) as tightly packed 4:2:0
// planes: Y (w x h), then Cb and Cr (w / 2 x h / 2).
struct IpuPlanes {
    MMI::IPUSTREAM& stream;
    const int w, h;
    const size_t area;
    const bool columns;
    std::vector<uint8_t> blocks, planes, rgba, data;
    MMI::IpuCore core;
    explicit IpuPlanes(MMI::IPUSTREAM& s)
        : stream(s), w(s.Width()), h(s.Height()), area(size_t(w) * h), columns(s.Header().flags & 1),
          blocks(area * 3 / 2), planes(area * 3 / 2), rgba(area * 4) {
        core.yuvSink = blocks.data();
    }
    bool frame(int i) {
        if (!stream.ReadFrame(i, &data) ||
            !MMI::DecodeIPUFrame(core, data.data(), data.size(), w, h, true, rgba.data(), nullptr, columns))
            return false;
        for (int y = 0; y < h / 16; ++y) {
            for (int x = 0; x < w / 16; ++x) {
                const int block = columns ? x * (h / 16) + y : y * (w / 16) + x;
                const auto* src = blocks.data() + block * 384;
                auto copy = [&](size_t offset, int side, int pitch) {
                    auto* dst = planes.data() + offset + y * side * pitch + x * side;
                    for (int row = 0; row < side; ++row, src += side)
                        std::memcpy(dst + row * pitch, src, side);
                };
                copy(0, 16, w);
                copy(area, 8, w / 2);
                copy(area + area / 4, 8, w / 2);
            }
        }
        return true;
    }
    MMI::YuvFrame yuv(int index) const {
        const auto* y = planes.data();
        return {w, h, y, y + area, y + area + area / 4, w, w / 2, index};
    }
};
}

// Preserve the original stacked 4:2:0 samples. Every picture is independently
// addressable, including the first one after a jump or loop.
bool panels(const std::filesystem::path& root, const std::filesystem::path& archive,
            const std::function<bool()>& progress) {
    MMI::BOLTLib* raw = nullptr;
    if (!MMI::OpenBOLTLib(&raw, MMI::DefaultBOLTProcs(), archive.string())) return false;
    auto close = [](MMI::BOLTLib* lib) { MMI::CloseBOLTLib(&lib); };
    std::unique_ptr<MMI::BOLTLib, decltype(close)> lib(raw, close);
    if (lib->groups.empty()) return false;
    const auto* reel = std::find_if(std::begin(kVideoTable), std::end(kVideoTable),
                                    [](const auto& entry) { return entry.panelReel(); });
    if (reel == std::end(kVideoTable)) return false;
    MMI::IPUSTREAM stream;
    const auto member = VideoStreamMember(*reel, lib->groups[0].entry.numMembers == 19);
    if (!stream.Open(raw, MMI::BOLTId(0, member))) return false;
    const int w = stream.Width(), h = stream.Height();
    if (w > 2048 || h > 2048 || !(stream.Fps() <= 60)) return false;
    std::ofstream output(root / panelPath, std::ios::binary);
    if (!output) return false;
    IpuPlanes frames(stream);
    for (int i = 0; i < stream.NumFrames(); ++i) {
        if (!progress() || !frames.frame(i)) return false;
        if (!output.write(reinterpret_cast<const char*>(frames.planes.data()), frames.planes.size())) return false;
    }
    output.close();
    return bool(output);
}

std::vector<const VideoEntry*> ipuMovieEntries() {
    std::vector<const VideoEntry*> out;
    for (const auto& v : kVideoTable)
        if (v.type == 1 && v.member >= 0 && !v.panelReel()) out.push_back(&v);
    return out;
}

#ifdef FSW_VITA_MOVIES
// The in-game movies with an IPU stream of their own (FSWINTRO, FSWOUTRO, TRAINING1-5, FSWCONCEPT): the IPU's own
// samples of every frame, one AVC picture each (ipuMoviePath), for the Vita's hardware decoder. The streams' timing,
// range and sound stay the archive's. The panel reel keeps its lossless cache (panels()).
bool ipuMovies(const std::filesystem::path& root, const std::filesystem::path& archive,
               const std::function<bool(const std::string&)>& progress) {
    MMI::BOLTLib* raw = nullptr;
    if (!MMI::OpenBOLTLib(&raw, MMI::DefaultBOLTProcs(), archive.string())) return false;
    auto close = [](MMI::BOLTLib* lib) { MMI::CloseBOLTLib(&lib); };
    std::unique_ptr<MMI::BOLTLib, decltype(close)> lib(raw, close);
    if (lib->groups.empty()) return false;
    const bool usa = lib->groups[0].entry.numMembers == 19;
    std::error_code ec;
    for (const auto* v : ipuMovieEntries()) {
        MMI::IPUSTREAM stream;
        if (!stream.Open(raw, MMI::BOLTId(0, uint32_t(VideoStreamMember(*v, usa))))) return false;
        const int w = stream.Width(), h = stream.Height();
        if (w > 1920 || h > 1088 || !(stream.Fps() > 0 && stream.Fps() <= 60) || stream.NumFrames() <= 0) return false;
        const auto base = root / ipuMoviePath(v->name);
        std::filesystem::create_directories(base.parent_path(), ec);
        Encoder encoder(base, kIpuMovieQp);
        encoder.info.scale = 100000;
        encoder.info.rate = uint32_t(std::lround(double(stream.Fps()) * encoder.info.scale));
        IpuPlanes frames(stream);
        for (int i = 0; i < stream.NumFrames(); ++i)
            if (!progress(v->name) || !frames.frame(i) || !encoder.frame(frames.yuv(i))) return false;
        if (!encoder.finish()) return false;
    }
    return true;
}

static bool convert(const std::filesystem::path& path, pc::Bytes embedded, const std::filesystem::path& base,
                    bool pss, const std::function<bool()>& progress) {
    Encoder encoder(base);
    std::ofstream sound(std::filesystem::path(base) += ".pcm", std::ios::binary);
    auto audio = [&](const std::vector<int16_t>& pcm) {
        sound.write(reinterpret_cast<const char*>(pcm.data()), pcm.size() * 2);
        sound.close();
        return bool(sound);
    };
    auto& info = encoder.info;
    if (pss) {
        MMI::PssMovie input;
        if (!input.Open(path)) return false;
        std::vector<int16_t> pcm;
        if (input.Audio().present && (input.Audio().channels != 2 || input.Audio().rate != 48000 ||
            !input.DecodeAudio(&pcm))) return false;
        if (!audio(pcm)) return false;
        if (input.FirstVideoPts() >= 0 && input.FirstAudioPts() >= 0)
            info.audioDelayUs = int32_t(std::lround((input.FirstAudioPts() - input.FirstVideoPts()) * 1e6));
        if (!input.FrameRate(&info.rate, &info.scale)) info.rate = 30000, info.scale = 1001;
        if (!input.DecodeYuv([&](const auto& f) { return progress() && encoder.frame(f); })) return false;
    } else {
        media::Bink input;
        // XMV picture timestamps advance in 1/30 s steps with holds. The export clock
        // is independent of the launcher's default VBlank rate.
        if (!input.open(path, embedded, 30) || !audio(input.pcm)) return false;
        info.scale = 100000;
        info.rate = uint32_t(std::lround(input.fps * info.scale));
        MMI::YuvFrame picture;
        for (int i = 0; i < input.frames; ++i)
            if (!progress() || !input.nextYuv(picture) || !encoder.frame(picture)) return false;
    }
    return encoder.finish();
}

bool movie(const std::filesystem::path& path, bool pss, const std::function<bool()>& progress) {
    return convert(path, {}, path, pss, progress);
}

// The six 180x130 clips play together. Use one lossless reel in the same strip order
// as the menu's six UV ranges, avoiding six simultaneous hardware decoders.
static bool writeReel(const std::filesystem::path& root, std::array<media::Bink, 6>& panels,
                      const std::function<bool(const std::string&)>& progress) {
    const auto& first = panels.front();
    Movie info;
    info.width = first.width;
    info.height = first.height * panels.size();
    info.frames = first.frames;
    info.scale = 100000;
    info.rate = uint32_t(std::lround(first.fps * info.scale));
    if (!info.valid() || ((first.width | first.height) & 1)) return false;
    for (const auto& panel : panels)
        if (panel.width != first.width || panel.height != first.height || panel.fps != first.fps ||
            panel.frames != first.frames || !panel.pcm.empty()) return false;
    std::ofstream reel(root / panelPath, std::ios::binary);
    for (int i = 0; i < first.frames; ++i) {
        if (!progress(panelPath)) return false;
        std::array<MMI::YuvFrame, 6> pictures;
        for (size_t j = 0; j < panels.size(); ++j)
            if (!panels[j].nextYuv(pictures[j])) return false;
        for (int plane = 0; plane < 3; ++plane) {
            for (const auto& f : pictures) {
                const auto* src = plane == 0 ? f.y : plane == 1 ? f.cb : f.cr;
                const int step = plane ? 2 : 1;
                for (int y = 0; y < f.height / step; ++y, src += plane ? f.cStride : f.yStride)
                    if (!reel.write(reinterpret_cast<const char*>(src), f.width / step)) return false;
            }
        }
    }
    reel.close();
    std::ofstream index(root / panelInfo, std::ios::binary);
    index.write(reinterpret_cast<const char*>(&info), sizeof info);
    index.close();
    return reel && index;
}

bool pcMovies(const std::filesystem::path& root, const std::vector<std::string>& names,
              const std::function<bool(const std::string&)>& progress) {
    namespace fs = std::filesystem;
    fs::create_directories(root / "vita/video");
    std::map<std::string, fs::path> files;
    for (const auto& name : names) {
        auto stem = fs::path(name).stem().string();
        for (char& c : stem) c = char(std::toupper(static_cast<unsigned char>(c)));
        files.emplace(stem, root / name);
    }
    pc::Pak pak;
    std::vector<uint8_t> shell;
    if (!progress("Chapters/Shell.pak")) return false;
    const auto path = root / "Chapters/Shell.pak";
    shell.resize(fs::file_size(path));
    if (!std::ifstream(path, std::ios::binary).read(reinterpret_cast<char*>(shell.data()), shell.size()) ||
        !pak.load(shell)) return false;
    std::array<media::Bink, 6> panels;
    size_t count = 0;
    for (const auto& v : kVideoTable) {
        const bool panel = v.panelReel() || (v.type == 1 && v.member < 0);
        pc::Bytes embedded;
        if (pak.xbox()) {
            const auto crc = CalcLowerCRC(v.name);
            for (const auto& system : pak.fileSystems())
                for (const auto& member : system)
                    if (member.crc == crc) embedded = member.data;
        }
        if (panel) {
            if (count == panels.size() || !progress(v.name)) return false;
            auto& input = panels[count++];
            if (pak.xbox()) {
                if (embedded.empty() || !input.open(v.name, embedded, 30)) return false;
            } else {
                const auto it = files.find(SeparateMovieName(v));
                if (it == files.end() || !input.open(it->second)) return false;
                files.erase(it);
            }
        } else if (!embedded.empty()) {
            auto next = [&] { return progress(v.name); };
            if (!next() || !convert(v.name, embedded, root / ipuMoviePath(v.name), false, next)) return false;
        }
    }
    if (count != panels.size() || !writeReel(root, panels, progress)) return false;
    for (const auto& [stem, file] : files) {
        auto next = [&] { return progress(file.filename().string()); };
        if (!next() || !convert(file, {}, root / ipuMoviePath(stem), false, next)) return false;
    }
    return true;
}
#endif
}
