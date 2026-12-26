#pragma once
// Bolt3d IPU movie streams (BOLT member type IPUStream, BOLT/MMIVIDEF.BLT group 0): the container, frame decoding
// and the frame scheduling of MMI::IPUSTREAM, ported from SLES_531.14:
//   MMI::InitIPUStream 0x3d2aa0 (BOLT loader: the header + frame table), MMI::IPUSTREAM::IPUSTREAM 0x3d2d90,
//   Open 0x3d30d8, Close 0x3d34d8, SetupNewTexture 0x3d4058, DecodeFrame 0x3d43b8, GimmeCurFrame 0x3d4688,
//   DoneWithCurFrame 0x3d46e8, DumpFramesUntil 0x3d4788, IsReady 0x3d4a38, SetPlayRange 0x3d4bb8,
//   JumpToFrame 0x3d4c70, Play 0x3d4e40; the per-frame IPU programming of MMI::BOLTIPUStreamKick 0x3d2420.
//
// Member layout (little endian): a 0x20-byte header
//   +0x00 "BIPU", +0x04 u32 flags (bit 0: macroblocks column by column; SetupNewTexture then makes TEXTURE format
//   9 / 11 instead of 8 / 10, which the upload sends as 16-pixel-wide columns, see ipu.h IpuMacroblocksToRaster),
//   +0x08 u32 largest frame, +0x0c u32 offset of the frame data from the member start, +0x10 u32 frame data bytes,
//   +0x14 s16 width, +0x16 s16 height, +0x18 s32 frame count, +0x1c f32 frames per second,
// then frame count x {u32 offset from the frame data start, u32 size} (frames start on 16-byte boundaries; the IPU
// DMA reads the size rounded up to 16), then the frames. A frame = one byte of IPU_CTRL flags (see ipu.h) followed
// by an IDEC bit stream of (width / 16) * (height / 16) intra macroblocks, ending with a sequence end code.
//
// Differences from the PS2 code, none visible to a caller: the original streams the member through 3 x 256 KB
// buffers with asynchronous IOP reads and has a catch-up path (InitCatchUp / CatchUp, MultiRead tickets) for when the
// disc falls behind; here frames are read from the archive when they are decoded, so every frame is always
// "in buffer" and IsReady is true once the stream is open. Playback can decode the next independent frame on a worker.
// Only Play advances the clock and publishes pixels, including when a seek discards the prediction.
#include <cstdint>
#include <memory>
#include <functional>
#include <vector>

#include "bolt/bolt.h"
#include "media/ipu.h"

namespace MMI {

struct IPUStreamHeader {
    char magic[4] = {};
    uint32_t flags = 0;
    uint32_t maxFrameSize = 0;
    uint32_t dataOffset = 0;
    uint32_t dataSize = 0;
    int16_t width = 0, height = 0;
    int32_t numFrames = 0;
    float fps = 0;
};
struct IPUFrameEntry {
    uint32_t offset = 0, size = 0;
};

// Parses the header + frame table (InitIPUStream's 0x20 + 8 * n bytes). False when malformed.
bool ParseIPUStreamHeader(const uint8_t* p, size_t size, IPUStreamHeader* hdr, std::vector<IPUFrameEntry>* frames);

class IPUSTREAM {
public:
    // IPUSTREAM(int bufferSize, int numBuffers, int flags): flags & 1 = RGB32 frames (else RGB16 dithered),
    // flags & 2 = loop (status 0x40), flags & 4 = status 0x400000 (the material layer without blend bit 0x80).
    // CVideoObject::Load uses (0x40000, 3, CSettings+0x1019 != 0). The buffer arguments only size the original's
    // read-ahead and are not needed here.
    explicit IPUSTREAM(int flags = 1);
    ~IPUSTREAM();
    IPUSTREAM(const IPUSTREAM&) = delete;
    IPUSTREAM& operator=(const IPUSTREAM&) = delete;

    // Open(BOLTLib*, id): the member must be an IPUStream. Reads the header, sets the play range to the whole movie
    // (or the range set before), creates the frame buffer filled with 0x80 (SetupNewTexture). False on a bad member.
    bool Open(BOLTLib* lib, uint32_t id);
    bool Close();
    void DecodeAhead();
    // Install immediately after Open, instead of DecodeAhead. Play still
    // selects the exact frame and the stream owns the destination, in the
    // stream's own format (`bytesPerPixel` must match BytesPerPixel()).
    // False releases the decoder and retries that frame from the archive.
    using FrameDecoder = std::function<bool(int, uint8_t*)>;
    bool SetFrameDecoder(FrameDecoder decoder, int bytesPerPixel = 4);
    // The same for a decoder that delivers a picture's 4:2:0 planes instead of pixels (Planar).
    bool SetPlaneDecoder(FrameDecoder decoder);
    // A prepared movie without a BOLT member uses the same playback clock and ranges.
    bool OpenFrames(int width, int height, int frames, float fps, FrameDecoder decoder, bool planes = false);
    bool IsOpen() const { return m_status & kOpen; }
    // IsReady: true once the header is read and the next frame is buffered (always, once open, here); like the
    // original it sets the ready status again after a movie ended, so the following Play reports the end.
    bool IsReady() {
        if (!IsOpen()) return false;
        m_status |= kReady;
        return true;
    }

    // Play(float seconds): advances the movie clock and decodes the frame due; returns the frame shown (or the range
    // end once a non-looping movie has finished, -1 when not open). Ported with the original's rounding: the clock is
    // a float accumulator stepped by 1 / fps.
    int Play(float seconds);
    bool SetPlayRange(int first, int count);
    int JumpToFrame(int frame);
    void SetLoop(bool loop);
    bool Loops() const { return m_status & kLoop; }

    // The frame buffer (TEXTURE data): width * height pixels, raster order, RGBA8 (BytesPerPixel 4) or little-endian
    // A1B5G5R5 (2). Alpha is the IPU's: 0x80 / 1 = opaque.
    // Planar: width * height luma bytes, then the quarter-size Cb and Cr planes.
    const uint8_t* Pixels() const { return m_pixels.data(); }
    bool Planar() const { return m_planar; }
    int Width() const { return m_width; }
    int Height() const { return m_height; }
    int BytesPerPixel() const { return m_bpp; }
    int CurrentFrame() const { return m_cur; }       // +0x14: the frame in the buffer, -1 before the first
    int FramesPlayed() const { return m_played; }    // +0x18
    int NumFrames() const { return m_header.numFrames; }
    float Fps() const { return m_header.fps; }
    const IPUStreamHeader& Header() const { return m_header; }
    const std::vector<IPUFrameEntry>& Frames() const { return m_frames; }
    bool Failed() const { return m_failed; }  // a frame did not read or decode (the original would hang)

    // Decodes frame `index` into `out` (width * height * BytesPerPixel), independent of the play state: for tools.
    bool DecodeFrameTo(int index, uint8_t* out, uint8_t* mbOrder = nullptr);
    // Reads frame `index`'s bytes.
    bool ReadFrame(int index, std::vector<uint8_t>* data);

    // The status bits as in the original (+0x3b0).
    enum : uint32_t {
        kReady = 0x1, kDecoded = 0x2, kAllRead = 0x8, kEnded = 0x10, kPaused = 0x20, kLoop = 0x40,
        kOpen = 0x200, kHeaderRead = 0xc00, kRangeSet = 0x1000, kTexture = 0x8000, kNoBlend = 0x400000,
    };

private:
    void SetupFrames();
    void SetupPixels(bool planes);
    void DecodeFrame(int frame);  // DecodeFrame + the IPU work it queues
    void DoneWithCurFrame();
    void DumpFramesUntil(int frame);
    bool IsFrameInBuffer(int frame) const;

    BOLTLib* m_lib = nullptr;
    uint32_t m_id = 0;
    uint64_t m_memberOffset = 0;
    IPUStreamHeader m_header;
    std::vector<IPUFrameEntry> m_frames;
    IpuCore m_ipu;
    int m_width = 0, m_height = 0, m_bpp = 4;  // +8, +0xc, +0x10
    int m_cur = -1;      // +0x14
    int m_played = 0;    // +0x18
    int m_next = -1;     // +0x1c
    int m_rangeStart = 0, m_rangeEnd = 0, m_rangeLen = 0;  // +0x378, +0x37c, +0x380
    float m_time = 0;    // +0x374
    uint32_t m_status = 0;  // +0x3b0
    FrameDecoder m_decoder;
    bool m_planar = false;
    bool m_failed = false;
    std::vector<uint8_t> m_pixels;
    std::vector<uint8_t> m_frameData;
    struct Pending;
    std::unique_ptr<Pending> m_pending[2];
    void QueueFrames(int first);
};

}  // namespace MMI
