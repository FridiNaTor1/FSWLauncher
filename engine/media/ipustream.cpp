#include "platform/frame_profile.h"
// MMI::IPUSTREAM: Bolt3d IPU movie streams. See ipustream.h.
#include "media/ipustream.h"
#include "render/workers.h"

#include <cstring>

namespace MMI {

static uint32_t Rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

bool ParseIPUStreamHeader(const uint8_t* p, size_t size, IPUStreamHeader* hdr, std::vector<IPUFrameEntry>* frames) {
    if (size < 0x20) return false;
    IPUStreamHeader h;
    std::memcpy(h.magic, p, 4);
    h.flags = Rd32(p + 4);
    h.maxFrameSize = Rd32(p + 8);
    h.dataOffset = Rd32(p + 0xc);
    h.dataSize = Rd32(p + 0x10);
    h.width = int16_t(p[0x14] | p[0x15] << 8);
    h.height = int16_t(p[0x16] | p[0x17] << 8);
    h.numFrames = int32_t(Rd32(p + 0x18));
    const uint32_t f = Rd32(p + 0x1c);
    std::memcpy(&h.fps, &f, 4);
    if (h.numFrames < 0 || h.width <= 0 || h.height <= 0 || (h.width & 15) || (h.height & 15) || !(h.fps > 0)) return false;
    if (size < 0x20 + size_t(h.numFrames) * 8) return false;
    if (frames) {
        frames->resize(size_t(h.numFrames));
        for (int i = 0; i < h.numFrames; ++i) {
            (*frames)[i].offset = Rd32(p + 0x20 + i * 8);
            (*frames)[i].size = Rd32(p + 0x24 + i * 8);
        }
    }
    *hdr = h;
    return true;
}

// No archive access, playback state or live texture on the decoding thread.
// The member bytes and the destination belong exclusively to this job.
struct IPUSTREAM::Pending {
    int index = -1, width = 0, height = 0;
    bool rgb32 = false, columns = false, ok = false;
    std::vector<uint8_t> data, pixels;
#ifdef __vita__
    // The two decode workers and the renderer share the same application cores.
    fsw::render::ReserveHelpers reserve;
#endif
    fsw::render::Worker worker;

    static void decode(void* input) {
        auto& p = *static_cast<Pending*>(input);
        IpuCore core;
        p.ok = DecodeIPUFrame(core, p.data.data(), p.data.size(), p.width, p.height, p.rgb32,
                              p.pixels.data(), nullptr, p.columns);
    }
};

bool IPUSTREAM::SetFrameDecoder(FrameDecoder decoder, int bytesPerPixel) {
    if (!m_lib || m_bpp != bytesPerPixel || m_pending[0] || m_cur >= 0 || !decoder) return false;
    m_decoder = std::move(decoder);
    return true;
}

bool IPUSTREAM::SetPlaneDecoder(FrameDecoder decoder) {
    if (!SetFrameDecoder(std::move(decoder), m_bpp)) return false;
    SetupPixels(true);
    return true;
}

void IPUSTREAM::DecodeAhead() {
    if (!m_lib || m_decoder || m_pending[0] || fsw::render::threadCount() < 2) return;
    // IPU frames are all intra: independent frames overlap on two
    // helpers (lanes 1 and 2), the menu reel and cutscenes alike. A
    // mission's cutscene video on the Vita kept one lane at 97% and the
    // game waiting on it with the other lane idle.
    const unsigned count = fsw::render::threadCount() >= 3 ? 2 : 1;
    for (unsigned i = 0; i < count; ++i) {
        m_pending[i] = std::make_unique<Pending>();
        auto& p = *m_pending[i];
        p.width = m_width;
        p.height = m_height;
        p.rgb32 = m_bpp == 4;
        p.columns = (m_header.flags & 1) != 0;
        p.pixels.resize(m_pixels.size());
    }
    QueueFrames(m_next);
}

// Keep the matching slot running across ticks. On jumps or changes to
// the loop range, join only the obsolete jobs whose storage we reuse.
void IPUSTREAM::QueueFrames(int first) {
    if (!m_pending[0] || m_failed) return;
    int next = first;
    for (unsigned i = 0; i < 2 && m_pending[i]; ++i) {
        if (next == m_rangeEnd && Loops()) next = m_rangeStart;
        if (!IsFrameInBuffer(next) || next == m_cur || (i && next == first)) break;
        if (m_pending[i]->index != next) {
            auto& other = m_pending[1 - i];
            if (i == 0 && other && other->index == next) {
                std::swap(m_pending[0], other);
            } else {
                auto& p = *m_pending[i];
                p.worker.wait();
                p.index = -1;
                if (!ReadFrame(next, &p.data)) break;
                p.index = next;
                p.worker.start(Pending::decode, &p, i + 1);
            }
        }
        ++next;
    }
}

IPUSTREAM::IPUSTREAM(int flags) {
    m_bpp = (flags & 1) ? 4 : 2;
    if (flags & 2) m_status |= kLoop;
    if (flags & 4) m_status |= kNoBlend;
}

IPUSTREAM::~IPUSTREAM() { Close(); }

bool IPUSTREAM::Open(BOLTLib* lib, uint32_t id) {
    if (IsOpen()) Close();
    // ResetVars
    m_cur = -1;
    m_played = 0;
    m_time = 0;
    m_status &= 0xffc061c4u;
    m_failed = false;
    const BOLTMember* mem = SetupMemberInfo(lib, id);
    // (Ten Hammers has them as plain files)
    if (!mem || (mem->entry.type != BOLT_IPUStream && mem->entry.type != BOLT_LoadFile) || mem->entry.size < 0x20) return false;
    // InitIPUStream: the 0x20-byte header, then 8 bytes per frame.
    uint8_t head[0x20];
    if (!lib->file.read(mem->entry.offset, head, sizeof(head))) return false;
    const uint32_t n = Rd32(head + 0x18);
    if (n > (mem->entry.size - 0x20) / 8) return false;
    std::vector<uint8_t> table(0x20 + size_t(n) * 8);
    if (!lib->file.read(mem->entry.offset, table.data(), table.size())) return false;
    if (!ParseIPUStreamHeader(table.data(), table.size(), &m_header, &m_frames)) return false;
    for (const IPUFrameEntry& e : m_frames)
        if (uint64_t(m_header.dataOffset) + e.offset + e.size > mem->entry.size) return false;
    m_lib = lib;
    m_id = id;
    m_memberOffset = mem->entry.offset;
    SetupFrames();
    return true;
}

bool IPUSTREAM::OpenFrames(int width, int height, int frames, float fps, FrameDecoder decoder, bool planes) {
    if (!decoder || width < 1 || height < 1 || width > 2048 || height > 2048 ||
        frames <= 0 || !(fps > 0 && fps <= 60)) return false;
    Close();
    m_header = {};
    m_header.width = int16_t(width);
    m_header.height = int16_t(height);
    m_header.numFrames = frames;
    m_header.fps = fps;
    m_failed = false;
    m_decoder = std::move(decoder);
    SetupFrames();
    if (planes) SetupPixels(true);
    return true;
}

void IPUSTREAM::SetupFrames() {
    m_status |= kOpen | kHeaderRead;
    m_rangeStart = 0;
    m_rangeEnd = m_rangeLen = m_header.numFrames;
    m_next = m_rangeStart;
    m_width = m_header.width;
    m_height = m_header.height;
    SetupPixels(false);
    m_status |= kTexture;
    // IsReady: every frame is readable at once here.
    m_status |= kReady;
}

// SetupNewTexture: width x height x bytes per pixel, filled with 0x80 (grey as planes too).
void IPUSTREAM::SetupPixels(bool planes) {
    m_planar = planes;
    const size_t area = size_t(m_width) * m_height;
    m_pixels.assign(planes ? area * 3 / 2 : area * m_bpp, 0x80);
}

bool IPUSTREAM::Close() {
    m_decoder = {};
    for (auto& slot : m_pending) {
        if (slot) slot->worker.wait();
        slot.reset();
    }
    m_cur = -1;
    m_played = 0;
    m_next = -1;
    m_time = 0;
    m_status &= 0xffc061c4u;
    m_status &= ~uint32_t(kOpen | kHeaderRead | kTexture);
    m_lib = nullptr;
    m_frames.clear();
    m_pixels.clear();
    return true;
}

void IPUSTREAM::SetLoop(bool loop) {
    if (loop) m_status |= kLoop;
    else m_status &= ~uint32_t(kLoop);
}

bool IPUSTREAM::ReadFrame(int index, std::vector<uint8_t>* data) {
    if (!m_lib || index < 0 || index >= int(m_frames.size())) return false;
    const IPUFrameEntry& e = m_frames[size_t(index)];
    // DecodeFrame sends the size rounded up to a quadword; the padding is never decoded.
    data->resize(e.size);
    return m_lib->file.read(m_memberOffset + m_header.dataOffset + e.offset, data->data(), e.size);
}

bool IPUSTREAM::DecodeFrameTo(int index, uint8_t* out, uint8_t* mbOrder) {
    std::vector<uint8_t> d;
    if (!ReadFrame(index, &d)) return false;
    return DecodeIPUFrame(m_ipu, d.data(), d.size(), m_width, m_height, m_bpp == 4, out, mbOrder,
                          (m_header.flags & 1) != 0);
}

bool IPUSTREAM::IsFrameInBuffer(int frame) const {
    // The original answers 1 (in a filled buffer), 0 (being read) or -1 (not buffered, outside the play range).
    return frame >= m_rangeStart && frame < m_rangeEnd;
}

void IPUSTREAM::DecodeFrame(int frame) {
    fsw::profile::Scope timer(fsw::profile::Video);
    Pending* ready = nullptr;
    for (auto& slot : m_pending) {
        if (slot && slot->index == frame) {
            ready = slot.get();
            ready->worker.wait();
            ready->index = -1;
            break;
        }
    }
    const bool external = m_decoder && m_decoder(frame, m_pixels.data());
    if (m_decoder && !external) {
        m_decoder = {};  // release the failed cache before reading the original
        if (m_lib && m_planar) SetupPixels(false);
    }
    if (ready && ready->ok) {
        m_pixels.swap(ready->pixels);
    } else if (!external) {
        // First frame, jump, skipped frame or speculative read failure.
        if (!ReadFrame(frame, &m_frameData) ||
            !DecodeIPUFrame(m_ipu, m_frameData.data(), m_frameData.size(), m_width, m_height, m_bpp == 4,
                            m_pixels.data(), nullptr, (m_header.flags & 1) != 0))
            m_failed = true;
    }
    m_cur = frame;
    QueueFrames(frame + 1);
    m_status |= kDecoded;
}

void IPUSTREAM::DoneWithCurFrame() {
    const int prev = m_next;
    ++m_next;
    if (m_next == m_rangeEnd) m_next = (m_status & kLoop) ? m_rangeStart : prev;
}

void IPUSTREAM::DumpFramesUntil(int frame) {
    int i = m_cur + 1;
    if (i == m_rangeEnd) i = m_rangeStart;
    while (i != frame) {
        ++i;
        DoneWithCurFrame();
        if (i == m_rangeEnd) i = m_rangeStart;
    }
}

int IPUSTREAM::Play(float seconds) {
    if (!(m_status & kOpen)) return -1;
    if (!(m_status & kReady)) {
        if (m_status & kEnded) return m_rangeEnd;
        if (!IsOpen()) return -1;
        m_status |= kReady;  // IsReady
    }
    const float spf = 1.0f / m_header.fps;
    int target = m_played % m_rangeLen + m_rangeStart;
    if (seconds < 0.0f) return m_cur;
    if (!(m_status & kLoop)) {
        if (m_rangeEnd <= m_next) return m_rangeEnd;
        if (m_status & kEnded) return m_rangeEnd;
    }
    if ((m_status & (kPaused | kReady)) != kReady) return m_played + m_rangeStart;
    if (m_status & kDecoded) {
        DoneWithCurFrame();
        m_status &= ~uint32_t(kDecoded);
    }
    m_time += seconds;
    if (!(m_status & kLoop)) {
        if (target <= m_rangeEnd) {
            do {
                if (m_time < spf) break;
                ++target;
                m_time -= spf;
                ++m_played;
            } while (target <= m_rangeEnd);
        }
        if (target >= m_rangeEnd) {
            target = m_rangeEnd - 1;
            m_played = m_rangeLen - 1;
            m_status = (m_status & ~uint32_t(kReady)) | kEnded;
        }
    } else if (spf <= m_time) {
        float t;
        do {
            ++target;
            ++m_played;
            if (target == m_rangeEnd) target = m_rangeStart;
            t = m_time;
            m_time = t - spf;
        } while (spf <= t - spf);
    }
    if (target == m_cur) return target;
    if ((m_status & kLoop) && m_rangeStart + m_played >= m_rangeEnd) m_played %= m_rangeLen;
    if (!IsFrameInBuffer(target)) return m_cur;
    if (target >= 0) {
        if (target != m_next) DumpFramesUntil(target);
        DecodeFrame(m_next);  // TEXTURE::DeleteBuffer + GimmeCurFrame
    }
    return m_cur;
}

bool IPUSTREAM::SetPlayRange(int first, int count) {
    if (!(m_status & kHeaderRead) || (first >= 0 && first + count <= m_header.numFrames)) {
        m_rangeStart = first;
        m_rangeEnd = first + count;
        m_status |= kRangeSet;
    } else {
        m_status &= ~uint32_t(kRangeSet);
        m_rangeStart = 0;
        m_rangeEnd = m_header.numFrames;
    }
    if (m_next < m_rangeStart || m_next > m_rangeEnd) m_next = m_rangeStart;
    m_rangeLen = m_rangeEnd - m_rangeStart;
    return m_status & kRangeSet;
}

int IPUSTREAM::JumpToFrame(int frame) {
    if (!(m_status & kReady) && IsOpen()) m_status |= kReady;
    if ((m_status & 0xe00) != 0xe00) return -1;
    if (frame >= m_rangeEnd) {
        m_played = m_rangeLen;
        m_status |= kEnded;
        return m_cur;
    }
    if (frame == m_cur) return frame;
    m_time = 0;
    m_status &= ~uint32_t(kReady | kDecoded | kEnded);
    m_played = frame - m_rangeStart;
    if (frame < m_next) m_next = frame;
    else
        while (m_next < frame) DoneWithCurFrame();
    return IsFrameInBuffer(m_next) ? m_next : -1;
}

}  // namespace MMI
