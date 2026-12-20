// PSS movies: program stream demuxing, SShd/SSbd audio. See pss.h.
#include "media/pss.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace MMI {

static uint32_t Le32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

bool PssDemuxer::Open(const std::filesystem::path& path) {
    fsw::iso::ImageFile f;
    if (!f.open(path)) return false;
    std::vector<uint8_t> d(f.size());
    if (!f.read(0, d.data(), d.size())) return false;
    return Open(std::move(d));
}

bool PssDemuxer::Open(std::vector<uint8_t> data) {
    m_data = std::move(data);
    m_pos = 0;
    m_error = false;
    return m_data.size() >= 4;
}

bool PssDemuxer::Next(PssPacket* p) {
    const uint8_t* d = m_data.data();
    const size_t n = m_data.size();
    while (m_pos + 4 <= n) {
        if (d[m_pos] != 0 || d[m_pos + 1] != 0 || d[m_pos + 2] != 1) {
            m_error = true;  // lost sync: every pack / packet follows the previous one directly
            return false;
        }
        const uint8_t id = d[m_pos + 3];
        if (id == 0xb9) return false;  // program end code
        if (id == 0xba) {              // pack header
            if (m_pos + 12 > n) break;
            if ((d[m_pos + 4] & 0xc0) == 0x40) {  // MPEG-2: 14 bytes + stuffing
                if (m_pos + 14 > n) break;
                m_pos += 14 + (d[m_pos + 13] & 7);
            } else {  // MPEG-1: 12 bytes
                m_pos += 12;
            }
            continue;
        }
        if (id < 0xbb) {
            m_error = true;
            return false;
        }
        if (m_pos + 6 > n) break;
        const size_t len = size_t(d[m_pos + 4]) << 8 | d[m_pos + 5];
        const size_t start = m_pos, end = m_pos + 6 + len;
        if (end > n) {
            m_error = true;
            return false;
        }
        m_pos = end;
        if (id == 0xbb || id == 0xbe || id == 0xbf || id == 0xbc) continue;  // system header, padding, ...
        // PES packet
        size_t h = start + 6;
        int64_t pts = -1;
        if ((d[h] & 0xc0) == 0x80) {  // MPEG-2 PES header
            const int flags = d[h + 1];
            const size_t hl = d[h + 2];
            if (h + 3 + hl > end) {
                m_error = true;
                return false;
            }
            if (flags & 0x80) {
                const uint8_t* t = d + h + 3;
                pts = int64_t(t[0] >> 1 & 7) << 30 | int64_t(t[1]) << 22 | int64_t(t[2] >> 1) << 15 |
                      int64_t(t[3]) << 7 | int64_t(t[4] >> 1);
            }
            h += 3 + hl;
        } else {  // MPEG-1 packet header
            while (h < end && d[h] == 0xff) ++h;
            if (h < end && (d[h] & 0xc0) == 0x40) h += 2;
            if (h < end && (d[h] & 0xf0) == 0x20) h += 5;
            else if (h < end && (d[h] & 0xf0) == 0x30) h += 10;
            else ++h;
        }
        p->streamId = id;
        p->pts = pts;
        p->fileOffset = start;
        p->payload = d + h;
        p->size = end - h;
        return true;
    }
    return false;
}

bool PssMovie::Open(const std::filesystem::path& path) {
    PssDemuxer dm;
    if (!dm.Open(path)) return false;
    m_video.clear();
    m_audioData.clear();
    m_audio = PssAudioHeader{};
    m_videoPackets = m_audioPackets = 0;
    m_firstVideoPts = m_firstAudioPts = -1;
    std::vector<uint8_t> audio;  // the concatenated audio sub-stream
    PssPacket p;
    while (dm.Next(&p)) {
        if (p.streamId == 0xe0) {
            m_video.insert(m_video.end(), p.payload, p.payload + p.size);
            if (m_videoPackets++ == 0 && p.pts >= 0) m_firstVideoPts = double(p.pts) / 90000.0;
        } else if (p.streamId == 0xbd && p.size >= 4 && (p.payload[1] & 0xf0) == 0xa0) {
            if (m_audio.substream < 0) m_audio.substream = p.payload[1];
            if (p.payload[1] != m_audio.substream) continue;
            audio.insert(audio.end(), p.payload + 4, p.payload + p.size);
            if (m_audioPackets++ == 0 && p.pts >= 0) m_firstAudioPts = double(p.pts) / 90000.0;
        }
    }
    if (dm.Error()) return false;
    // SShd chunk, SSbd chunk
    if (audio.size() >= 8 && std::memcmp(audio.data(), "SShd", 4) == 0) {
        const uint32_t hs = Le32(audio.data() + 4);
        if (hs < 0x18 || audio.size() < 8 + hs + 8 || std::memcmp(audio.data() + 8 + hs, "SSbd", 4) != 0) return false;
        const uint8_t* h = audio.data() + 8;
        m_audio.present = true;
        m_audio.type = Le32(h);
        m_audio.rate = Le32(h + 4);
        m_audio.channels = Le32(h + 8);
        m_audio.interleave = Le32(h + 12);
        m_audio.loopStart = int32_t(Le32(h + 16));
        m_audio.loopEnd = int32_t(Le32(h + 20));
        m_audio.dataSize = Le32(audio.data() + 8 + hs + 4);
        const size_t data = 8 + hs + 8;
        m_audioData.assign(audio.begin() + long(data), audio.end());
    }
    return !m_video.empty();
}

bool DecodePssAudio(const PssAudioHeader& h, const uint8_t* data, size_t size, std::vector<int16_t>* pcm) {
    pcm->clear();
    if (!h.present || h.channels == 0 || h.channels > 8 || h.interleave == 0) return false;
    if (h.type != 0x10 && h.type != 0x01) return false;
    const size_t ch = h.channels, il = h.interleave;
    if (size > h.dataSize) size = h.dataSize;
    const size_t round = il * ch;
    std::vector<SpuAdpcm> dec(ch);
    std::vector<int16_t> tmp;
    for (size_t base = 0; base + round <= size; base += round) {
        const size_t frames = h.type == 0x10 ? il / 16 * 28 : il / 2;
        const size_t at = pcm->size();
        pcm->resize(at + frames * ch);
        for (size_t c = 0; c < ch; ++c) {
            const uint8_t* src = data + base + c * il;
            if (h.type == 0x10) {
                int16_t s[28];
                for (size_t b = 0; b < il / 16; ++b) {
                    dec[c].DecodeBlock(src + b * 16, s);
                    for (int i = 0; i < 28; ++i) (*pcm)[at + (b * 28 + i) * ch + c] = s[i];
                }
            } else {
                for (size_t i = 0; i < frames; ++i)
                    (*pcm)[at + i * ch + c] = int16_t(src[i * 2] | src[i * 2 + 1] << 8);
            }
        }
    }
    return true;
}

bool PssMovie::DecodeAudio(std::vector<int16_t>* pcm) const {
    return DecodePssAudio(m_audio, m_audioData.data(), m_audioData.size(), pcm);
}

bool PssMovie::DecodeYuv(const std::function<bool(const YuvFrame&)>& sink) const {
    auto dec = CreateMpeg2VideoDecoder();
    if (!dec) return false;
    bool more = true;
    auto frame = [&](const YuvFrame& f) { if (more) more = sink(f); };
    const size_t chunk = 64 * 1024;
    for (size_t off = 0; off < m_video.size() && more; off += chunk)
        if (!dec->Feed(m_video.data() + off, std::min(chunk, m_video.size() - off), frame)) return false;
    return more && dec->Flush(frame) && more;
}

size_t PssMovie::PictureCount() const {
    uint32_t window = ~0u;
    size_t count = 0;
    for (uint8_t byte : m_video) {
        window = (window << 8) | byte;
        if (window == 0x00000100) ++count;
    }
    return count;
}

bool PssMovie::FrameRate(uint32_t* rate, uint32_t* scale) const {
    // ISO 13818-2 6.3.3 frame_rate_code (the low nibble of the sequence header's eighth byte)
    static constexpr uint32_t kRates[9][2] = {{0, 0},         {24000, 1001}, {24, 1}, {25, 1}, {30000, 1001},
                                              {30, 1},        {50, 1},       {60000, 1001}, {60, 1}};
    for (size_t i = 0; i + 8 <= m_video.size(); ++i) {
        if (m_video[i] || m_video[i + 1] || m_video[i + 2] != 1 || m_video[i + 3] != 0xb3) continue;
        const unsigned code = m_video[i + 7] & 15;
        if (code == 0 || code > 8) return false;
        *rate = kRates[code][0], *scale = kRates[code][1];
        return true;
    }
    return false;
}

double PssMovie::FrameRate() const {
    uint32_t rate = 0, scale = 0;
    return FrameRate(&rate, &scale) ? double(rate) / scale : 25.0;
}

bool PssMovie::DecodeVideo(const RgbaSink& sink, int64_t maxFrames) const {
    std::vector<uint8_t> rgba;
    int64_t count = 0;
    bool stop = false;
    bool ok = DecodeYuv([&](const YuvFrame& f) {
        rgba.resize(size_t(f.width) * f.height * 4);
        YuvFrameToRgba(f, rgba.data());
        sink(f.index, f.width, f.height, rgba.data());
        stop = maxFrames >= 0 && ++count >= maxFrames;
        return !stop;
    });
    return ok || stop;
}

}  // namespace MMI
