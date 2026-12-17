#pragma once
// MPEG-2 video elementary-stream decoding for the PSS movies, behind an interface so the backend can change: the
// default backend uses FFmpeg's libavcodec (the system library now; a minimal bundled build with only the
// mpeg2video decoder and parser later). Only decoding is delegated; demuxing (pss.h) and the colour conversion
// (the IPU's, ipu.h) are the port's own.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

namespace MMI {

// A decoded picture in display order, 4:2:0, studio-range YCbCr as the stream carries it.
struct YuvFrame {
    int width = 0, height = 0;
    const uint8_t* y = nullptr;
    const uint8_t* cb = nullptr;
    const uint8_t* cr = nullptr;
    int yStride = 0, cStride = 0;
    int64_t index = 0;  // display order, from 0
};

class Mpeg2VideoDecoder {
public:
    using FrameSink = std::function<void(const YuvFrame&)>;
    virtual ~Mpeg2VideoDecoder() = default;
    // Feeds elementary-stream bytes (any split); decoded frames go to `sink` in display order. False on a fatal
    // decoder error.
    virtual bool Feed(const uint8_t* data, size_t size, const FrameSink& sink) = 0;
    // End of stream: delivers the frames still held for reordering.
    virtual bool Flush(const FrameSink& sink) = 0;
    virtual const char* Name() const = 0;
};

// The default backend, or null when the build has none (then PSS video cannot be decoded; audio still can).
std::unique_ptr<Mpeg2VideoDecoder> CreateMpeg2VideoDecoder();

// Converts a 4:2:0 frame to RGBA8 (alpha 0x80, as the IPU's RGB32 output) with the IPU colour conversion; each
// chroma sample covers a 2x2 square, as the IPU's CSC.
void YuvFrameToRgba(const YuvFrame& f, uint8_t* rgba);

}  // namespace MMI
