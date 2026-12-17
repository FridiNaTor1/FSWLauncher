#include "platform/frame_profile.h"
// MPEG-2 video decoding through FFmpeg's libavcodec (parser + decoder only). Built when FSW_HAVE_FFMPEG is set.
#include "media/mpeg2video.h"

#include "media/ipu.h"

#if FSW_HAVE_FFMPEG
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
}

namespace MMI {
namespace {

class FfmpegMpeg2Decoder final : public Mpeg2VideoDecoder {
public:
    bool Init() {
        const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_MPEG2VIDEO);
        if (!codec) return false;
        m_parser = av_parser_init(AV_CODEC_ID_MPEG2VIDEO);
        m_ctx = avcodec_alloc_context3(codec);
        m_frame = av_frame_alloc();
        m_pkt = av_packet_alloc();
        if (!m_parser || !m_ctx || !m_frame || !m_pkt) return false;
        m_ctx->thread_count = 1;
        return avcodec_open2(m_ctx, codec, nullptr) == 0;
    }
    ~FfmpegMpeg2Decoder() override {
        if (m_parser) av_parser_close(m_parser);
        avcodec_free_context(&m_ctx);
        av_frame_free(&m_frame);
        av_packet_free(&m_pkt);
    }
    bool Feed(const uint8_t* data, size_t size, const FrameSink& sink) override {
        while (size > 0) {
            uint8_t* out = nullptr;
            int outSize = 0;
            const int used = av_parser_parse2(m_parser, m_ctx, &out, &outSize, data, int(size), AV_NOPTS_VALUE,
                                              AV_NOPTS_VALUE, 0);
            if (used < 0) return false;
            data += used;
            size -= size_t(used);
            if (outSize > 0 && !Decode(out, outSize, sink)) return false;
        }
        return true;
    }
    bool Flush(const FrameSink& sink) override {
        uint8_t* out = nullptr;
        int outSize = 0;
        av_parser_parse2(m_parser, m_ctx, &out, &outSize, nullptr, 0, AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
        if (outSize > 0 && !Decode(out, outSize, sink)) return false;
        return Decode(nullptr, 0, sink);
    }
    const char* Name() const override { return "libavcodec mpeg2video"; }

private:
    bool Decode(uint8_t* data, int size, const FrameSink& sink) {
        int r;
        if (data) {
            m_pkt->data = data;
            m_pkt->size = size;
            { fsw::profile::Scope timer(fsw::profile::Video); r = avcodec_send_packet(m_ctx, m_pkt); }
        } else {
            r = avcodec_send_packet(m_ctx, nullptr);
        }
        if (r < 0 && r != AVERROR(EAGAIN) && r != AVERROR_EOF) return false;
        for (;;) {
            { fsw::profile::Scope timer(fsw::profile::Video); r = avcodec_receive_frame(m_ctx, m_frame); }
            if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return true;
            if (r < 0) return false;
            if (m_frame->format != AV_PIX_FMT_YUV420P) return false;  // PSS movies are 4:2:0
            YuvFrame f;
            f.width = m_frame->width;
            f.height = m_frame->height;
            f.y = m_frame->data[0];
            f.cb = m_frame->data[1];
            f.cr = m_frame->data[2];
            f.yStride = m_frame->linesize[0];
            f.cStride = m_frame->linesize[1];
            f.index = m_count++;
            sink(f);
        }
    }
    AVCodecParserContext* m_parser = nullptr;
    AVCodecContext* m_ctx = nullptr;
    AVFrame* m_frame = nullptr;
    AVPacket* m_pkt = nullptr;
    int64_t m_count = 0;
};

}  // namespace

std::unique_ptr<Mpeg2VideoDecoder> CreateMpeg2VideoDecoder() {
    auto d = std::make_unique<FfmpegMpeg2Decoder>();
    if (!d->Init()) return nullptr;
    return d;
}

}  // namespace MMI
#else
namespace MMI {
std::unique_ptr<Mpeg2VideoDecoder> CreateMpeg2VideoDecoder() { return nullptr; }
}  // namespace MMI
#endif

namespace MMI {
void YuvFrameToRgba(const YuvFrame& f, uint8_t* rgba) {
    for (int y = 0; y < f.height; ++y) {
        const uint8_t* yl = f.y + size_t(y) * f.yStride;
        const uint8_t* cbl = f.cb + size_t(y / 2) * f.cStride;
        const uint8_t* crl = f.cr + size_t(y / 2) * f.cStride;
        uint8_t* o = rgba + size_t(y) * f.width * 4;
        for (int x = 0; x < f.width; ++x, o += 4) {
            IpuCsc(yl[x], cbl[x / 2], crl[x / 2], o, o + 1, o + 2);
            o[3] = 0x80;
        }
    }
}
}  // namespace MMI
