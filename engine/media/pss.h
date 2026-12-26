#pragma once
// PSS movies (VIDEO/*.PSS): Sony's PS2 movie container, an MPEG-2 program stream with
//   - video: MPEG-2 video in PES stream 0xE0,
//   - audio: in private stream 1 (0xBD) packets, each payload starting with 4 bytes (0xff, the sub-stream number
//     0xA0 + n, two zero bytes) followed by a slice of one continuous audio stream: an "SShd" chunk (u32 size 0x18,
//     then u32 type, rate, channels, interleave, loop start, loop end; little endian), an "SSbd" chunk header
//     (u32 data size) and the data. Type 0x10 = SPU ADPCM (vag.h), 0x01 = 16-bit PCM; channels interleaved in
//     `interleave`-byte blocks (0x20 in this game's movies: 48 kHz stereo ADPCM).
// The original plays them with Sony's sceMpeg library through MMI::PlayMovie 0x3d5ce0 / MMI::PlayMovieFileStream
// 0x3d5dd8 (IPU decoding, fmvaudio_multistream.c for the sound) and stops early when the callback
// (mmivCheckForButton) reports a button.
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "media/mpeg2video.h"
#include "media/vag.h"
#include "platform/iso9660.h"

namespace MMI {

struct PssAudioHeader {
    bool present = false;
    uint32_t type = 0;        // 0x10 SPU ADPCM, 0x01 PCM16 little endian
    uint32_t rate = 0;
    uint32_t channels = 0;
    uint32_t interleave = 0;  // bytes per channel block
    int32_t loopStart = -1, loopEnd = -1;
    uint32_t dataSize = 0;    // SSbd size: all channels
    int substream = -1;       // 0xA0 + n
};

// A PES packet of the program stream.
struct PssPacket {
    uint8_t streamId = 0;
    int64_t pts = -1;          // 90 kHz, -1 when absent
    uint64_t fileOffset = 0;   // of the packet's start code
    const uint8_t* payload = nullptr;
    size_t size = 0;
};

// Walks the program stream's packs and PES packets (MPEG-1 or MPEG-2 pack headers).
class PssDemuxer {
public:
    bool Open(const std::filesystem::path& path);
    bool Open(std::vector<uint8_t> data);  // from memory (tests)
    // The next PES packet; false at the end code / end of data. `Error()` tells a broken stream from the end.
    bool Next(PssPacket* p);
    bool Error() const { return m_error; }
    void Rewind() { m_pos = 0; m_error = false; }
    uint64_t Size() const { return m_data.size(); }

private:
    std::vector<uint8_t> m_data;
    size_t m_pos = 0;
    bool m_error = false;
};

// A whole movie: video frames (RGBA8 through the IPU colour conversion) and the audio (16-bit PCM, interleaved).
class PssMovie {
public:
    // Opens and scans the file: video elementary stream, audio header and data.
    bool Open(const std::filesystem::path& path);
    const PssAudioHeader& Audio() const { return m_audio; }
    // The audio, decoded whole (interleaved int16, Audio().channels channels at Audio().rate).
    bool DecodeAudio(std::vector<int16_t>* pcm) const;
    // Decodes every video frame in display order, calling `sink(index, width, height, rgba)`. Needs a video backend
    // (CreateMpeg2VideoDecoder); false without one or on a decode error.
    using RgbaSink = std::function<void(int64_t index, int width, int height, const uint8_t* rgba)>;
    bool DecodeYuv(const std::function<bool(const YuvFrame&)>& sink) const;
    bool DecodeVideo(const RgbaSink& sink, int64_t maxFrames = -1) const;
    // The video's frame rate from its first sequence header, read from the opened data (packed installs too);
    // rate / scale as a fraction (25 / 1, 30000 / 1001). FrameRate(): frames per second, 25 (PAL) without a header.
    bool FrameRate(uint32_t* rate, uint32_t* scale) const;
    double FrameRate() const;
    // MPEG-2 picture starts in demuxed order, including those split across PES packets.
    size_t PictureCount() const;
    const std::vector<uint8_t>& Video() const { return m_video; }
    size_t VideoBytes() const { return m_video.size(); }
    size_t AudioBytes() const { return m_audioData.size(); }
    int VideoPackets() const { return m_videoPackets; }
    int AudioPackets() const { return m_audioPackets; }
    double FirstVideoPts() const { return m_firstVideoPts; }   // seconds, -1 when none
    double FirstAudioPts() const { return m_firstAudioPts; }

private:
    std::vector<uint8_t> m_video;      // MPEG-2 elementary stream
    std::vector<uint8_t> m_audioData;  // the SSbd data
    PssAudioHeader m_audio;
    int m_videoPackets = 0, m_audioPackets = 0;
    double m_firstVideoPts = -1, m_firstAudioPts = -1;
};

// Decodes PSS audio data (SShd type 0x10: SPU ADPCM blocks interleaved per channel; 0x01: PCM16) to interleaved PCM.
bool DecodePssAudio(const PssAudioHeader& h, const uint8_t* data, size_t size, std::vector<int16_t>* pcm);

}  // namespace MMI
