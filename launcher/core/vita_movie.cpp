#include "vita.h"
#include "platform/vita_pack.h"
#include "media/bink.h"
#include "media/pss.h"
#include <algorithm>
#include <cmath>
#include "media/ipustream.h"
#include "video/video_table.h"
#include <cstring>
#ifdef FSW_OPENH264
#include <wels/codec_api.h>
extern "C" {
#include <libswscale/swscale.h>
}
#endif

namespace fsw::vita {
#ifdef FSW_OPENH264
namespace {
struct Encoder {
    ISVCEncoder* codec = nullptr;
    Movie info;
    std::ofstream video, index;
    int qp = 23;
    explicit Encoder(const std::filesystem::path& base, int quantiser = 23)
        : video(std::filesystem::path(base) += ".h264", std::ios::binary),
          index(std::filesystem::path(base) += ".avc", std::ios::binary), qp(quantiser) {
        index.write(reinterpret_cast<const char*>(&info), sizeof info);
    }
    ~Encoder() {
        if (codec) {
            codec->Uninitialize();
            WelsDestroySVCEncoder(codec);
        }
    }
    bool start(int w, int h) {
        if (!video || !index || WelsCreateSVCEncoder(&codec)) return false;
        SEncParamExt options{};
        if (codec->GetDefaultParams(&options)) return false;
        info.width = w;
        info.height = h;
        options.iUsageType = CAMERA_VIDEO_REAL_TIME;
        options.iPicWidth = w;
        options.iPicHeight = h;
        options.fMaxFrameRate = float(info.rate) / info.scale;
        options.iRCMode = RC_OFF_MODE;
        options.iMultipleThreadIdc = 1;
        options.bEnableFrameSkip = false;
        options.iTemporalLayerNum = options.iSpatialLayerNum = 1;
        options.uiIntraPeriod = 60;
        auto& layer = options.sSpatialLayers[0];
        layer.uiProfileIdc = PRO_BASELINE;
        layer.iVideoWidth = w;
        layer.iVideoHeight = h;
        layer.fFrameRate = options.fMaxFrameRate;
        layer.iDLayerQp = qp;
        return !codec->InitializeExt(&options);
    }
    bool frame(const MMI::YuvFrame& f) {
        if (!codec && !start(f.width, f.height)) return false;
        if (unsigned(f.width) != info.width || unsigned(f.height) != info.height) return false;
        SSourcePicture pic{};
        pic.iColorFormat = videoFormatI420;
        pic.iPicWidth = f.width;
        pic.iPicHeight = f.height;
        pic.iStride[0] = f.yStride;
        pic.iStride[1] = pic.iStride[2] = f.cStride;
        pic.pData[0] = const_cast<uint8_t*>(f.y);
        pic.pData[1] = const_cast<uint8_t*>(f.cb);
        pic.pData[2] = const_cast<uint8_t*>(f.cr);
        pic.uiTimeStamp = uint64_t(info.frames) * 1000 * info.scale / info.rate;
        SFrameBSInfo encoded{};
        if (codec->EncodeFrame(&pic, &encoded)) return false;
        uint32_t size = 0;
        for (int i = 0; i < encoded.iLayerNum; ++i) {
            const auto& layer = encoded.sLayerInfo[i];
            int n = 0;
            for (int j = 0; j < layer.iNalCount; ++j) n += layer.pNalLengthInByte[j];
            video.write(reinterpret_cast<const char*>(layer.pBsBuf), n);
            size += n;
        }
        index.write(reinterpret_cast<const char*>(&size), sizeof size);
        ++info.frames;
        return size && video && index;
    }
    bool finish() {
        index.seekp(0);
        index.write(reinterpret_cast<const char*>(&info), sizeof info);
        index.close();
        video.close();
        return info.valid() && index && video;
    }
};
}

#endif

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

#ifdef FSW_OPENH264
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
#endif

#ifdef FSW_OPENH264
bool movie(const std::filesystem::path& path, bool pss, const std::function<bool()>& progress) {
    Encoder encoder(path);
    std::ofstream sound(std::filesystem::path(path) += ".pcm", std::ios::binary);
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
        if (!input.open(path) || !audio(input.pcm)) return false;
        info.scale = 100000;
        info.rate = uint32_t(std::lround(input.fps * info.scale));
        const int w = input.width, h = input.height;
        if ((w | h) & 1) return false;
        std::unique_ptr<SwsContext, decltype(&sws_freeContext)> scale(
            sws_getContext(w,h,AV_PIX_FMT_RGBA,w,h,AV_PIX_FMT_YUV420P,SWS_BILINEAR,nullptr,nullptr,nullptr),
            sws_freeContext);
        if (!scale) return false;
        std::vector<uint8_t> pixels(w*h*3/2);
        uint8_t* dst[] = {pixels.data(), pixels.data()+w*h, pixels.data()+w*h*5/4, nullptr};
        int stride[] = {w,w/2,w/2,0};
        for (int i = 0; i < input.frames; ++i) {
            if (!progress() || !input.next()) return false;
            const uint8_t* src[] = {reinterpret_cast<const uint8_t*>(input.pixels.data()),nullptr,nullptr,nullptr};
            int pitch[] = {w*4,0,0,0};
            if (sws_scale(scale.get(),src,pitch,0,h,dst,stride) != h ||
                !encoder.frame({w,h,dst[0],dst[1],dst[2],w,w/2,i})) return false;
        }
    }
    return encoder.finish();
}
#endif
}
