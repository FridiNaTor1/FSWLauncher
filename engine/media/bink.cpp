#include "platform/frame_profile.h"
#include "media/bink.h"
#include "media/mpeg2video.h"
#include "mmi/controller.h"
#include <algorithm>
#include <cstring>

#ifdef FSW_HAVE_BINK
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}
#endif

namespace fsw::media {
#ifdef FSW_HAVE_BINK
struct Bink::Decoder {
    AVFormatContext* file = nullptr;
    AVCodecContext* codec = nullptr;
    AVPacket* packet = av_packet_alloc();
    AVFrame* image = av_frame_alloc();
    AVFrame* held = av_frame_alloc();
    SwsContext* scale = nullptr;
    SwrContext* resample = nullptr;
    int stream = -1;
    std::filesystem::path xmvPath;
    using Member = std::shared_ptr<const std::vector<uint8_t>>;
    Member member;
    size_t cursor = 0;
    AVIOContext* io = nullptr;
    static int readBytes(void* user, uint8_t* dst, int count) {
        auto& d = *static_cast<Decoder*>(user);
        size_t n = std::min(size_t(count), d.member->size() - d.cursor);
        if (!n) return AVERROR_EOF;
        std::memcpy(dst, d.member->data() + d.cursor, n);
        d.cursor += n;
        return int(n);
    }
    static int64_t seek(void* user, int64_t offset, int origin) {
        auto& d = *static_cast<Decoder*>(user);
        const auto size = int64_t(d.member->size());
        if (origin == AVSEEK_SIZE) return size;
        const int64_t base = origin == SEEK_CUR ? int64_t(d.cursor) : origin == SEEK_END ? size : 0;
        if (offset < -base || offset > size - base) return AVERROR(EINVAL);
        return d.cursor = size_t(base + offset);
    }
    AVRational rate{};
    int pending = -1;
    bool ended = false;
    ~Decoder() {
        sws_freeContext(scale);
        swr_free(&resample);
        av_frame_free(&image);
        av_frame_free(&held);
        av_packet_free(&packet);
        avcodec_free_context(&codec);
        avformat_close_input(&file);
        if (io) {
            av_freep(&io->buffer);
            avio_context_free(&io);
        }
    }
    // `track`: the sound track of a Bink movie with several (Xbox 5.1), -1 the only one.
    bool open(const std::filesystem::path& path, AVMediaType type, Member data = {}, int track = -1) {
        if (data) {
            member = std::move(data);
            file = avformat_alloc_context();
            if (!file) return false;
            auto* buffer = static_cast<uint8_t*>(av_malloc(32768));
            if (!buffer) return false;
            io = avio_alloc_context(buffer, 32768, 0, this, readBytes, nullptr, seek);
            if (!io) {
                av_free(buffer);
                return false;
            }
            file->pb = io;
            file->flags |= AVFMT_FLAG_CUSTOM_IO;
        }
        const bool bink = member && member->size() >= 3 && !std::memcmp(member->data(), "BIK", 3);
        const bool xmv = !bink && (member || path.extension() == ".stream");
        if (xmv) xmvPath = path;
        auto* input = av_find_input_format(xmv ? "xmv" : "bink");
        if (!packet || !image || !held || !input ||
            avformat_open_input(&file,path.string().c_str(),input,nullptr) < 0) return false;
        if (xmv && avformat_find_stream_info(file, nullptr) < 0) return false;
        if (track < 0) stream = av_find_best_stream(file,type,-1,-1,nullptr,0);
        else
            for (unsigned i = 0, n = 0; i < file->nb_streams && stream < 0; ++i)
                if (file->streams[i]->codecpar->codec_type == type && int(n++) == track) stream = int(i);
        if (stream < 0) return false;
        const auto* params = file->streams[stream]->codecpar;
        const auto video = xmv ? AV_CODEC_ID_WMV2 : AV_CODEC_ID_BINKVIDEO;
        const auto audio = xmv ? AV_CODEC_ID_PCM_S16LE : AV_CODEC_ID_BINKAUDIO_DCT;
        if (params->codec_id != (type == AVMEDIA_TYPE_VIDEO ? video : audio))
            return false;
        auto* backend = avcodec_find_decoder(params->codec_id);
        if (!backend) return false;
        codec = avcodec_alloc_context3(backend);
        return codec && avcodec_parameters_to_context(codec,params) >= 0 && avcodec_open2(codec,backend,nullptr) >= 0;
    }
    int read() {
        fsw::profile::Scope timer(fsw::profile::Video);
        for (;;) {
            const int result = avcodec_receive_frame(codec,image);
            if (result != AVERROR(EAGAIN)) return result;
            int rc = av_read_frame(file,packet);
            // FFmpeg 7.1 xmv_fetch_new_packet seeks to the end of the last packet,
            // then reports EIO for its zero next-packet size. Drain only at the
            // exact end of an XMV with no underlying I/O error (also Shell.pak).
            if (rc == AVERROR(EIO) && !xmvPath.empty() && file->pb && !file->pb->error) {
                const auto end = avio_tell(file->pb);
                if (end > 0 && end == avio_size(file->pb)) rc = AVERROR_EOF;
            }
            if (rc == AVERROR_EOF) rc = avcodec_send_packet(codec,nullptr);
            else if (rc >= 0) {
                if (packet->stream_index == stream) rc = avcodec_send_packet(codec,packet);
                av_packet_unref(packet);
            }
            if (rc < 0) return rc;
        }
    }
    bool audio(std::vector<int16_t>& output) {
        AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
        const int channels = codec->ch_layout.nb_channels;
        if (codec->sample_rate < 8000 || codec->sample_rate > 48000 ||
            (xmvPath.empty() ? channels < 1 || channels > 2 : channels != 2 && channels != 6) ||
            swr_alloc_set_opts2(&resample,&stereo,AV_SAMPLE_FMT_S16,48000,&codec->ch_layout,codec->sample_fmt,
                                codec->sample_rate,0,nullptr) < 0 || swr_init(resample) < 0) return false;
        for (;;) {
            int rc = read();
            if (rc < 0 && rc != AVERROR_EOF) return false;
            bool end = rc == AVERROR_EOF;
            int count = end ? 0 : image->nb_samples;
            const int capacity = swr_get_out_samples(resample,count);
            if (capacity < 0 || capacity > 65536 || output.size() > 48000*2*600) return false;
            const auto begin = output.size();
            output.resize(begin+2*capacity);
            uint8_t* dst = reinterpret_cast<uint8_t*>(output.data()+begin);
            const uint8_t* src[] = {image->data[0], image->data[1]};
            const int n = swr_convert(resample,&dst,capacity,end ? nullptr : src,count);
            if (n < 0) return false;
            output.resize(begin+2*n);
            if (end) return !output.empty();
        }
    }
};

bool Bink::available() { return true; }
bool Bink::open(const std::filesystem::path& path, std::span<const uint8_t> embedded, int xmvRate) {
    Decoder::Member member;
    if (!embedded.empty()) member = std::make_shared<std::vector<uint8_t>>(embedded.begin(), embedded.end());
    auto d = std::make_unique<Decoder>();
    if (!d->open(path,AVMEDIA_TYPE_VIDEO,member)) return false;
    auto* video = d->file->streams[d->stream];
    width = d->codec->width;
    height = d->codec->height;
    const bool xmv = !d->xmvPath.empty();
    // XMV timestamps are milliseconds, with long holds and no reliable constant fps.
    // Sample at playback VBlank rate, or the requested export cadence.
    const auto rate = xmv ? AVRational{xmvRate > 0 ? xmvRate : MMI::VBlankRate(), 1} : av_inv_q(video->time_base);
    d->rate = rate;
    fps = av_q2d(rate);
    if (width <= 0 || width > 2048 || height <= 0 || height > 2048 ||
        !(fps > 0 && fps <= 120) || video->duration <= 0) return false;
    const auto count = av_rescale_q(video->duration, video->time_base, av_inv_q(rate));
    if (count <= 0 || count > 72000) return false;
    frames = int(count);
    frame = -1;
    pixels.resize(size_t(width)*height);
    pcm.clear();
    if (d->file->nb_streams > 1) {
        const int tracks = xmv ? 1 : int(d->file->nb_streams) - 1;
        if (tracks < 5) {
            Decoder audio;
            if (!audio.open(path,AVMEDIA_TYPE_AUDIO,member) || !audio.audio(pcm)) return false;
        } else {
            // The Xbox's 5.1 movies: track 0 front pair, 1 centre, 2 low frequencies, 3 rear pair, 4 the centre without
            // strong language (CBinkDecoder::LoadFile gives each its mix bin). As stereo: the centre and the rear
            // pair 3 dB down, no low frequency track (ITU-R BS.775). A mono track comes out at 0.707 on both sides
            // already (swresample's centre).
            std::vector<int32_t> mix;
            for (const int track : {0, centreTrack == 4 ? 4 : 1, 3}) {
                Decoder audio;
                std::vector<int16_t> part;
                if (!audio.open(path,AVMEDIA_TYPE_AUDIO,member,track) || !audio.audio(part)) return false;
                if (mix.size() < part.size()) mix.resize(part.size());
                for (size_t i = 0; i < part.size(); ++i) mix[i] += track == 3 ? part[i] * 23170 / 32768 : part[i];
            }
            pcm.resize(mix.size());
            for (size_t i = 0; i < mix.size(); ++i) pcm[i] = int16_t(std::clamp(mix[i], -32768, 32767));
        }
    }
    decoder = std::move(d);
    return true;
}

bool Bink::rewind() {
    if (decoder && !decoder->xmvPath.empty()) {
        // The XMV demuxer has no random access index.
        auto d = std::make_unique<Decoder>();
        if (!d->open(decoder->xmvPath, AVMEDIA_TYPE_VIDEO, decoder->member)) return false;
        d->rate = decoder->rate;
        decoder = std::move(d);
        frame = -1;
        return true;
    }
    if (!decoder || av_seek_frame(decoder->file,decoder->stream,0,AVSEEK_FLAG_BACKWARD) < 0) return false;
    avcodec_flush_buffers(decoder->codec);
    frame = -1;
    return true;
}

bool Bink::nextYuv(MMI::YuvFrame& out) {
    if (!decoder || frame+1 >= frames) return false;
    auto& d = *decoder;
    if (d.xmvPath.empty()) {
        if (d.read() < 0) return false;
    } else {
        // XMV leaves gaps for repeated pictures. Hold the last image until
        // the next decoded frame's timestamp, keeping audio on the same clock.
        if (d.pending < 0 && !d.ended) {
            int rc = d.read();
            if (rc == AVERROR_EOF) d.ended = true;
            else if (rc < 0 || d.image->pts == AV_NOPTS_VALUE) return false;
            else {
                const auto* video = d.file->streams[d.stream];
                auto at = av_rescale_q(d.image->pts, video->time_base, av_inv_q(d.rate));
                if (at < 0 || at > frames) return false;
                d.pending = int(at);
            }
        }
        if (d.pending >= 0 && d.pending <= frame + 1) {
            av_frame_unref(d.held);
            av_frame_move_ref(d.held, d.image);
            d.pending = -1;
        }
    }
    auto* f = d.xmvPath.empty() ? d.image : d.held;
    if (f->width != width || f->height != height || f->format != AV_PIX_FMT_YUV420P ||
        f->linesize[1] != f->linesize[2]) return false;
    out = {width,height,f->data[0],f->data[1],f->data[2],f->linesize[0],f->linesize[1],++frame};
    return true;
}

bool Bink::next() {
    MMI::YuvFrame picture;
    if (!nextYuv(picture)) return false;
    auto& d = *decoder;
    auto* f = d.xmvPath.empty() ? d.image : d.held;
    if (!d.scale) d.scale = sws_getContext(width,height,AV_PIX_FMT_YUV420P,width,height,AV_PIX_FMT_RGBA,
                                          SWS_BILINEAR,nullptr,nullptr,nullptr);
    uint8_t* dest[] = {reinterpret_cast<uint8_t*>(pixels.data()),nullptr,nullptr,nullptr};
    int stride[] = {width*4,0,0,0};
    if (!d.scale || sws_scale(d.scale,f->data,f->linesize,0,height,dest,stride) != height) return false;
    for (auto& p : pixels) p = (p & 0xffffffu) | 0x80000000u;
    return true;
}
#else
struct Bink::Decoder {};
bool Bink::available() { return false; }
bool Bink::open(const std::filesystem::path&, std::span<const uint8_t>, int) { return false; }
bool Bink::nextYuv(MMI::YuvFrame&) { return false; }
bool Bink::next() { return false; }
bool Bink::rewind() { return false; }
#endif
Bink::Bink() = default;
Bink::~Bink() = default;
}  // namespace fsw::media
