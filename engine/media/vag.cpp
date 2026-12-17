// PS2 SPU ADPCM / VAG audio. See vag.h.
#include "media/vag.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace MMI {

// Prediction filters (in 1/64 units) of the SPU's ADPCM decoder.
static const int kFilterPos[5] = {0, 60, 115, 98, 122};
static const int kFilterNeg[5] = {0, 0, -52, -55, -60};

uint8_t SpuAdpcm::DecodeBlock(const uint8_t block[16], int16_t out[28]) {
    int shift = block[0] & 0x0f;
    if (shift > 12) shift = 9;  // the SPU treats shift values 13..15 as 9
    int filter = block[0] >> 4;
    if (filter > 4) filter = 4;
    const int f0 = kFilterPos[filter], f1 = kFilterNeg[filter];
    for (int i = 0; i < 28; ++i) {
        const int nib = (block[2 + i / 2] >> ((i & 1) * 4)) & 0x0f;
        int s = int(int16_t(uint16_t(nib << 12))) >> shift;
        s += (s1 * f0 + s2 * f1 + 32) >> 6;
        s = std::clamp(s, -32768, 32767);
        out[i] = int16_t(s);
        s2 = s1;
        s1 = s;
    }
    return block[1];
}

static uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
static uint32_t Le32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

bool ParseVagHeader(const uint8_t head[0x30], uint32_t memberOffset, uint32_t streamBufferSize, AudioSampleInfo* out) {
    AudioSampleInfo a;
    a.magic.assign(reinterpret_cast<const char*>(head), 4);
    const char* nm = reinterpret_cast<const char*>(head + 0x20);
    a.name.assign(nm, strnlen(nm, 16));
    const uint32_t size = Be32(head + 0x0c);
    a.rate = uint16_t(Be32(head + 0x10));
    if (a.magic == "VAGp") {
        a.size = size - 0x10;
        a.dataOffset = memberOffset + 0x40;
    } else if (a.magic == "VAGs") {
        a.size = (size - 0x10) * 2;
        a.flags |= kAudioStereo;
        a.dataOffset = memberOffset + 0x40;
    } else if (a.magic == "VAGm") {
        a.size = size;
        a.flags |= kAudioStream;
        a.dataOffset = memberOffset + 0x800;
        if (a.dataOffset & 0x7ff) return false;
    } else if (a.magic == "VAGi") {
        const uint32_t il = Le32(head + 0x08);
        if ((il & 0xfff0000f) != 0 || il == 0 || il << 2 != streamBufferSize) return false;
        a.interleave = il;
        a.flags |= kAudioStream | kAudioStereo;
        a.size = size * 2;
        a.dataOffset = memberOffset + 0x800;
    } else {
        return false;
    }
    *out = a;
    return true;
}

bool ReadMemberVagInfo(BOLTLib* lib, uint32_t id, AudioSampleInfo* out) {
    const BOLTMember* m = SetupMemberInfo(lib, id);
    if (!m || m->entry.size < 0x30) return false;
    uint8_t head[0x30];
    if (!lib->file.read(m->entry.offset, head, sizeof(head))) return false;
    AudioSampleInfo info;
    if (!ParseVagHeader(head, m->entry.offset, 0x8000, &info)) return false;
    // InitAudioSample 0x3e8998 and InitAudioStream 0x3e87b0 set opposite
    // modes for ReadCurMemberVAGheader. VAGp/s also require a zero lead
    // block followed by a nonzero first block (0x3e8598..0x3e8604).
    const bool stream = (info.flags & kAudioStream) != 0;
    if (stream != (m->entry.type == BOLT_AudioStream)) return false;
    if (!stream) {
        uint8_t blocks[32];
        if (m->entry.size < 0x50 || !lib->file.read(m->entry.offset + 0x30, blocks, sizeof(blocks))) return false;
        constexpr uint8_t zero[16] = {};
        if (std::memcmp(blocks, zero, 16) != 0 || std::memcmp(blocks + 16, zero, 16) == 0) return false;
    }
    *out = std::move(info);
    return true;
}

bool CreateAudioStreamInfoForBOLTMember(BOLTLib* lib, uint32_t id, int rate, int flags, AudioSampleInfo* out,
                                        uint32_t streamBufferSize) {
    const BOLTMember* m = SetupMemberInfo(lib, id);
    if (!m || m->entry.size < 0x800) return false;
    AudioSampleInfo a;
    a.magic = "stream";
    int size = int(m->entry.size) - 0x800;
    a.rate = uint16_t(rate);
    a.dataOffset = m->entry.offset + 0x800;
    a.flags = kAudioStream;
    a.interleave = streamBufferSize / 4;
    if (flags & 4) {
        a.flags |= kAudioStereo;
        const int il = int(streamBufferSize >> 2);
        const int part = size % il;
        const int pad = il - part;
        if (part != 0) size = ((size + pad) / 2 - pad) * 2;
    }
    a.size = uint32_t(size);
    *out = a;
    return true;
}

void DecodeAdpcmMono(const uint8_t* data, size_t size, bool stopAtEnd, std::vector<int16_t>* pcm) {
    SpuAdpcm d;
    int16_t s[28];
    for (size_t off = 0; off + 16 <= size; off += 16) {
        const uint8_t flags = d.DecodeBlock(data + off, s);
        pcm->insert(pcm->end(), s, s + 28);
        if (stopAtEnd && (flags & 1) && !(flags & 2)) break;
    }
}

bool AudioStreamDecoder::Open(BOLTLib* lib, const AudioSampleInfo& info) {
    m_lib = lib;
    m_info = info;
    m_ch[0] = m_ch[1] = SpuAdpcm{};
    m_consumed = 0;
    m_perChannel = (info.flags & kAudioStereo) ? info.size / 2 : info.size;
    m_pcm.clear();
    m_pcmPos = 0;
    m_done = lib == nullptr;
    if ((info.flags & kAudioStereo) && (info.flags & kAudioStream) && info.interleave == 0) m_done = true;
    return !m_done;
}

// Decodes the next block pair (stereo stream), the next stereo halves chunk, or the next mono chunk.
bool AudioStreamDecoder::Refill() {
    if (m_consumed >= m_perChannel) return false;
    const bool stereo = m_info.flags & kAudioStereo;
    const uint32_t chunk = stereo && m_info.interleave ? m_info.interleave : 0x2000;
    const uint64_t n = std::min<uint64_t>(chunk, m_perChannel - m_consumed) & ~uint64_t(15);
    if (n == 0) {
        m_consumed = m_perChannel;
        return false;
    }
    int16_t s[28];
    m_pcm.clear();
    m_pcmPos = 0;
    if (!stereo) {
        m_raw.resize(n);
        if (!m_lib->file.read(m_info.dataOffset + m_consumed, m_raw.data(), n)) return false;
        for (uint64_t o = 0; o < n; o += 16) {
            m_ch[0].DecodeBlock(m_raw.data() + o, s);
            m_pcm.insert(m_pcm.end(), s, s + 28);
        }
    } else {
        uint64_t off[2];
        if (m_info.flags & kAudioStream) {  // interleaved: block k of channel c at (2k + c) * interleave
            const uint64_t k = m_consumed / m_info.interleave;
            off[0] = m_info.dataOffset + (2 * k) * m_info.interleave + m_consumed % m_info.interleave;
            off[1] = off[0] + m_info.interleave;
        } else {  // two halves: the right one 16 bytes after the left one's end (MMI::InitAudioSample)
            off[0] = m_info.dataOffset + m_consumed;
            off[1] = off[0] + m_perChannel + 0x10;
        }
        m_raw.resize(n * 2);
        if (!m_lib->file.read(off[0], m_raw.data(), n) || !m_lib->file.read(off[1], m_raw.data() + n, n)) return false;
        m_pcm.resize(size_t(n / 16 * 28 * 2));
        int16_t r[28];
        for (uint64_t o = 0, j = 0; o < n; o += 16, j += 28) {
            m_ch[0].DecodeBlock(m_raw.data() + o, s);
            m_ch[1].DecodeBlock(m_raw.data() + n + o, r);
            for (int i = 0; i < 28; ++i) {
                m_pcm[(j + i) * 2] = s[i];
                m_pcm[(j + i) * 2 + 1] = r[i];
            }
        }
    }
    m_consumed += n;
    return true;
}

size_t AudioStreamDecoder::Read(int16_t* out, size_t frames) {
    const int ch = Channels();
    size_t done = 0;
    while (done < frames && !m_done) {
        if (m_pcmPos >= m_pcm.size() && !Refill()) {
            m_done = true;
            break;
        }
        const size_t avail = (m_pcm.size() - m_pcmPos) / ch;
        const size_t take = std::min(avail, frames - done);
        std::memcpy(out + done * ch, m_pcm.data() + m_pcmPos, take * ch * sizeof(int16_t));
        m_pcmPos += take * ch;
        done += take;
    }
    return done;
}

bool DecodeAudioSample(BOLTLib* lib, const AudioSampleInfo& info, std::vector<int16_t>* pcm, int* channels) {
    pcm->clear();
    if (!(info.flags & kAudioStream) && !(info.flags & kAudioStereo)) {
        // a one-shot mono sample: up to its loop-end block
        std::vector<uint8_t> raw(info.size);
        if (!lib->file.read(info.dataOffset, raw.data(), raw.size())) return false;
        DecodeAdpcmMono(raw.data(), raw.size(), true, pcm);
        *channels = 1;
        return true;
    }
    AudioStreamDecoder d;
    if (!d.Open(lib, info)) return false;
    *channels = d.Channels();
    std::vector<int16_t> buf(4096 * 2);
    for (;;) {
        const size_t n = d.Read(buf.data(), 4096);
        if (n == 0) break;
        pcm->insert(pcm->end(), buf.begin(), buf.begin() + n * d.Channels());
    }
    // a read error ends the stream early: report it
    const uint64_t perCh = (info.flags & kAudioStereo) ? info.size / 2 : info.size;
    return pcm->size() / size_t(*channels) == size_t(perCh / 16 * 28);
}

}  // namespace MMI
