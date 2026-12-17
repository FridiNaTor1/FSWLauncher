// The SPU2 voices and mixer. See spu2.h.
#include "spu2.h"

#include <algorithm>
#include <cstring>

namespace fsw::spu2 {
namespace {

const int16_t kGauss[512] = {
#include "audio/gauss_table.inc"
};

const int kFilterPos[5] = {0, 60, 115, 98, 122};
const int kFilterNeg[5] = {0, 0, -52, -55, -60};

int Clamp16(int v) { return std::clamp(v, -0x8000, 0x7fff); }

// One step of the envelope generator (psx-spx "Envelope Operation depending on Shift/Step/Mode/Direction"), run
// once per output sample. `rate` = shift << 2 | step (7 bits).
void EnvelopeStep(int32_t& level, int32_t& counter, int rate, bool exponential, bool decreasing, bool phaseNegative) {
    const int shift = (rate >> 2) & 0x1f;
    const int stepValue = rate & 3;
    int32_t step = 7 - stepValue;
    if (decreasing != phaseNegative) step = ~step;
    step <<= std::max(0, 11 - shift);
    int32_t inc = 0x8000 >> std::max(0, shift - 11);
    if (exponential && !decreasing && level > 0x6000) {
        if (shift < 10) {
            step >>= 2;
        } else if (shift >= 11) {
            inc >>= 2;
        } else {
            step >>= 1;
            inc >>= 1;
        }
    } else if (exponential && decreasing) {
        step = int32_t((int64_t(step) * level) >> 15);
    }
    if ((rate & 0x7f) != 0x7f) inc = std::max(inc, 1);
    else return;  // rate all ones: never steps
    counter += inc;
    if (!(counter & 0x8000)) return;
    counter = 0;
    level += step;
    if (!decreasing) level = std::clamp(level, -0x8000, 0x7fff);
    else if (phaseNegative) level = std::clamp(level, -0x8000, 0);
    else level = std::max(level, 0);
}
}  // namespace

void Volume::Set(uint16_t v) {
    reg = v;
    counter = 0;
    if (!(v & 0x8000)) level = int16_t(uint16_t(v << 1));  // direct: bits 0-14 = volume / 2, signed
}

void Volume::Tick() {
    if (!(reg & 0x8000)) return;
    EnvelopeStep(level, counter, reg & 0x7f, reg & 0x4000, reg & 0x2000, reg & 0x1000);
}

void Envelope::Tick() {
    switch (phase) {
    case Off:
        return;
    case Attack:
        EnvelopeStep(level, counter, (adsr1 >> 8) & 0x7f, adsr1 & 0x8000, false, false);
        if (level >= 0x7fff) {
            level = 0x7fff;
            phase = Decay;
            counter = 0;
        }
        return;
    case Decay: {
        const int32_t sustain = ((adsr1 & 0xf) + 1) * 0x800;
        if (level <= sustain) {
            phase = Sustain;
            counter = 0;
            return;
        }
        EnvelopeStep(level, counter, ((adsr1 >> 4) & 0xf) << 2, true, true, false);
        if (level <= sustain) {
            phase = Sustain;
            counter = 0;
        }
        return;
    }
    case Sustain:
        EnvelopeStep(level, counter, (adsr2 >> 6) & 0x7f, adsr2 & 0x8000, adsr2 & 0x4000, false);
        return;
    case Release:
        EnvelopeStep(level, counter, (adsr2 & 0x1f) << 2, adsr2 & 0x20, true, false);
        if (level <= 0) {
            level = 0;
            phase = Off;
        }
        return;
    }
}

Spu2::Spu2() : m_ram(kRamBytes / 2, 0) { Init(); }

void Spu2::Init() {
    // sceSdInit (libsd 0x4034): the 16 bytes {0x00, 0x07, 0...} (a silent block with loop start + end + repeat) at
    // word 0x2800 (byte 0x5000); every voice: volumes 0, pitch 0x3fff, ADSR 0, SSA = 0x2800; all voices mixed to
    // the dry and wet outputs; ENDX cleared.
    std::fill(m_ram.begin(), m_ram.end(), 0);
    m_ram[0x2800] = 0x0700;
    for (auto& c : m_core) {
        c = Core{};
        for (auto& v : c.voice) {
            v.pitch = 0x3fff;
            v.ssa = 0x2800;
        }
        c.vmixL = c.vmixR = c.vmixEL = c.vmixER = 0xffffff;
        c.mvolL.Set(0);
        c.mvolR.Set(0);
    }
    // libsd 0x1638: MMIX core 0 = 0xff0 (voices and the PCM input to the outputs), core 1 = 0xffc (the same plus
    // core 0's output, its "input"); core 1's input volume AVOL = 0x7fff, every other AVOL / BVOL 0.
    m_core[0].mmix = 0xff0;
    m_core[1].mmix = 0xffc;
    m_core[1].avolL = m_core[1].avolR = 0x7fff;
    m_input[0].clear();
    m_input[1].clear();
    m_inputPos[0] = m_inputPos[1] = 0;
}

void Spu2::SetParam(uint16_t param, uint16_t value) {
    Core& c = m_core[param & 1];
    if (param & 0x80) {
        switch (param & 0xff00) {
        case SD_P_MMIX & 0xff00: c.mmix = value; break;
        case SD_P_MVOLL & 0xff00: c.mvolL.Set(value); break;
        case SD_P_MVOLR & 0xff00: c.mvolR.Set(value); break;
        case SD_P_EVOLL & 0xff00: c.evolL = int16_t(value); break;
        case SD_P_EVOLR & 0xff00: c.evolR = int16_t(value); break;
        case SD_P_AVOLL & 0xff00: c.avolL = int16_t(value); break;
        case SD_P_AVOLR & 0xff00: c.avolR = int16_t(value); break;
        case SD_P_BVOLL & 0xff00: c.bvolL = int16_t(value); break;
        case SD_P_BVOLR & 0xff00: c.bvolR = int16_t(value); break;
        default: break;
        }
        return;
    }
    Voice& v = c.voice[(param >> 1) & 0x1f];
    switch (param & 0xff00) {
    case SD_VP_VOLL: v.volL.Set(value); break;
    case SD_VP_VOLR: v.volR.Set(value); break;
    case SD_VP_PITCH: v.pitch = value; break;
    case SD_VP_ADSR1: v.env.adsr1 = value; break;
    case SD_VP_ADSR2: v.env.adsr2 = value; break;
    case SD_VP_ENVX: v.env.level = int16_t(value); break;
    default: break;
    }
}

uint16_t Spu2::GetParam(uint16_t param) const {
    const Core& c = m_core[param & 1];
    if (param & 0x80) {
        switch (param & 0xff00) {
        case SD_P_MMIX & 0xff00: return c.mmix;
        case SD_P_MVOLL & 0xff00: return c.mvolL.reg;
        case SD_P_MVOLR & 0xff00: return c.mvolR.reg;
        case 0x1100: return uint16_t(c.mvolL.level);
        case 0x1200: return uint16_t(c.mvolR.level);
        default: return 0;
        }
    }
    const Voice& v = c.voice[(param >> 1) & 0x1f];
    switch (param & 0xff00) {
    case SD_VP_VOLL: return v.volL.reg;
    case SD_VP_VOLR: return v.volR.reg;
    case SD_VP_PITCH: return v.pitch;
    case SD_VP_ADSR1: return v.env.adsr1;
    case SD_VP_ADSR2: return v.env.adsr2;
    case SD_VP_ENVX: return uint16_t(v.env.level);
    case SD_VP_VOLXL: return uint16_t(v.volL.level);
    case SD_VP_VOLXR: return uint16_t(v.volR.level);
    default: return 0;
    }
}

void Spu2::SetSwitch(uint16_t entry, uint32_t value) {
    const int ci = entry & 1;
    Core& c = m_core[ci];
    value &= 0xffffff;
    switch (entry & 0xff00) {
    case SD_S_PMON: c.pmon = value; break;
    case SD_S_NON: c.non = value; break;
    case SD_S_KON:
        for (int v = 0; v < kVoicesPerCore; ++v)
            if (value >> v & 1) KeyOn(ci, v);
        break;
    case SD_S_KOFF:
        for (int v = 0; v < kVoicesPerCore; ++v)
            if (value >> v & 1) c.voice[v].env.KeyOff();
        break;
    case SD_S_ENDX: c.endx = 0; break;  // a write clears the end flags
    case SD_S_VMIXL: c.vmixL = value; break;
    case SD_S_VMIXEL: c.vmixEL = value; break;
    case SD_S_VMIXR: c.vmixR = value; break;
    case SD_S_VMIXER: c.vmixER = value; break;
    default: break;
    }
}

uint32_t Spu2::GetSwitch(uint16_t entry) const {
    const Core& c = m_core[entry & 1];
    switch (entry & 0xff00) {
    case SD_S_PMON: return c.pmon;
    case SD_S_NON: return c.non;
    case SD_S_ENDX: return c.endx;
    case SD_S_VMIXL: return c.vmixL;
    case SD_S_VMIXEL: return c.vmixEL;
    case SD_S_VMIXR: return c.vmixR;
    case SD_S_VMIXER: return c.vmixER;
    default: return 0;
    }
}

void Spu2::SetAddr(uint16_t entry, uint32_t byteAddr) {
    Core& c = m_core[entry & 1];
    const uint32_t w = (byteAddr >> 1) & 0xfffff;
    switch (entry & 0xff00) {
    case SD_A_ESA: c.esa = w; return;
    case SD_A_EEA: c.eea = w; return;
    case SD_A_TSA: c.tsa = w; return;
    case SD_A_IRQA: c.irqa = w; return;
    default: break;
    }
    Voice& v = c.voice[(entry >> 1) & 0x1f];
    switch (entry & 0xff00) {
    case SD_VA_SSA & 0xff00: v.ssa = w & ~7u; break;
    case SD_VA_LSAX & 0xff00: v.lsa = w & ~7u; break;
    case SD_VA_NAX & 0xff00: v.nax = w & ~7u; break;
    default: break;
    }
}

uint32_t Spu2::GetAddr(uint16_t entry) const {
    const Core& c = m_core[entry & 1];
    switch (entry & 0xff00) {
    case SD_A_ESA: return c.esa << 1;
    case SD_A_EEA: return c.eea << 1;
    case SD_A_TSA: return c.tsa << 1;
    case SD_A_IRQA: return c.irqa << 1;
    default: break;
    }
    const Voice& v = c.voice[(entry >> 1) & 0x1f];
    switch (entry & 0xff00) {
    case SD_VA_SSA & 0xff00: return v.ssa << 1;
    case SD_VA_LSAX & 0xff00: return v.lsa << 1;
    case SD_VA_NAX & 0xff00: return v.nax << 1;
    default: return 0;
    }
}

void Spu2::SetCoreAttr(uint16_t entry, uint16_t value) {
    Core& c = m_core[entry & 1];
    const int bit = (entry >> 1) & 7;
    if (value) c.attr |= uint16_t(1u << bit);
    else c.attr &= uint16_t(~(1u << bit));
}

uint16_t Spu2::GetCoreAttr(uint16_t entry) const { return (m_core[entry & 1].attr >> ((entry >> 1) & 7)) & 1; }

void Spu2::WriteRam(uint32_t byteAddr, const void* data, size_t bytes) {
    const uint32_t start = byteAddr & ~1u;
    if (start >= kRamBytes) return;
    bytes = std::min<size_t>(bytes, kRamBytes - start);
    std::memcpy(reinterpret_cast<uint8_t*>(m_ram.data()) + start, data, bytes);
}

void Spu2::ReadRam(uint32_t byteAddr, void* data, size_t bytes) const {
    const uint32_t start = byteAddr & ~1u;
    if (start >= kRamBytes) return;
    bytes = std::min<size_t>(bytes, kRamBytes - start);
    std::memcpy(data, reinterpret_cast<const uint8_t*>(m_ram.data()) + start, bytes);
}

void Spu2::PushInput(int core, const int16_t* stereo, size_t frames) {
    auto& q = m_input[core & 1];
    size_t& pos = m_inputPos[core & 1];
    if (pos > 0 && pos == q.size()) {
        q.clear();
        pos = 0;
    }
    q.insert(q.end(), stereo, stereo + frames * 2);
}

void Spu2::DecodeBlock(Voice& vc) {
    const uint16_t* w = &m_ram[vc.nax & 0xffff8];
    uint8_t b[16];
    std::memcpy(b, w, 16);
    const uint8_t flags = b[1];
    if (flags & 4) vc.lsa = vc.nax & 0xffff8;  // loop start: the current address becomes the loop address
    int shift = b[0] & 0x0f;
    if (shift > 12) shift = 9;
    const int filter = std::min(b[0] >> 4, 4);
    for (int i = 0; i < 28; ++i) {
        const int nib = (b[2 + i / 2] >> ((i & 1) * 4)) & 0x0f;
        int s = int(int16_t(uint16_t(nib << 12))) >> shift;
        s += (vc.s1 * kFilterPos[filter] + vc.s2 * kFilterNeg[filter] + 32) >> 6;
        s = Clamp16(s);
        vc.block[i] = int16_t(s);
        vc.s2 = vc.s1;
        vc.s1 = s;
    }
    vc.blockFlags = flags;
    vc.blockAddr = vc.nax & 0xffff8;
}

void Spu2::KeyOn(int core, int v) {
    Voice& vc = m_core[core].voice[v];
    vc.nax = vc.ssa;
    vc.env.KeyOn();
    vc.counter = 0;
    vc.s1 = vc.s2 = 0;
    vc.on = true;
    m_core[core].endx &= ~(1u << v);
    DecodeBlock(vc);
    vc.hist[0] = vc.hist[1] = vc.hist[2] = 0;
    vc.hist[3] = vc.block[0];
}

// One output sample of a voice (before its volumes): the interpolated sample times the envelope; then the pitch
// counter advances, decoding the next block (with its loop flags) when the current one is used up.
int Spu2::StepVoice(Core& c, int v, int prevOut) {
    Voice& vc = c.voice[v];
    if (!vc.on) return 0;
    vc.env.Tick();
    vc.volL.Tick();
    vc.volR.Tick();
    const int i = (vc.counter >> 4) & 0xff;
    int s = (kGauss[0xff - i] * vc.hist[0]) >> 15;
    s += (kGauss[0x1ff - i] * vc.hist[1]) >> 15;
    s += (kGauss[0x100 + i] * vc.hist[2]) >> 15;
    s += (kGauss[0x000 + i] * vc.hist[3]) >> 15;
    const int out = (s * vc.env.level) >> 15;
    uint32_t step = vc.pitch;
    if (v > 0 && (c.pmon >> v & 1)) {
        int32_t st = int16_t(vc.pitch);
        st = (st * (prevOut + 0x8000)) >> 15;
        step = uint32_t(st) & 0xffff;
    }
    if (step > 0x3fff) step = 0x4000;
    // counter bits 12+ = sample index within the block (0..27)
    uint32_t pos = vc.counter >> 12;
    vc.counter = (vc.counter & 0xfff) + step;
    uint32_t adv = vc.counter >> 12;
    vc.counter &= 0xfff;
    while (adv--) {
        if (++pos == 28) {
            pos = 0;
            if (vc.blockFlags & 1) {  // loop end: ENDX, jump to the loop address
                c.endx |= 1u << v;
                vc.nax = vc.lsa;
                if (!(vc.blockFlags & 2)) {  // without repeat: release, envelope 0
                    vc.env.level = 0;
                    vc.env.phase = Envelope::Off;
                }
            } else {
                vc.nax = vc.blockAddr + 8;
            }
            DecodeBlock(vc);
        }
        vc.hist[0] = vc.hist[1];
        vc.hist[1] = vc.hist[2];
        vc.hist[2] = vc.hist[3];
        vc.hist[3] = vc.block[pos];
    }
    vc.counter |= pos << 12;
    if (vc.env.phase == Envelope::Off) vc.on = false;
    vc.out = out;
    return out;
}

void Spu2::Render(int16_t* out, size_t frames) {
    // The SPU2's mixing: each core mixes its voices (VMIX masks, MMIX bits 7/6 "MSND"), its PCM input at BVOL
    // (MMIX bits 11/10 "SIN") and its input from the other core at AVOL (bits 3/2 "MIN"), then applies its main
    // volume. Core 0's output is core 1's input; core 1's output is the SPU2's output.
    for (size_t f = 0; f < frames; ++f) {
        int inL = 0, inR = 0;
        for (int ci = 0; ci < 2; ++ci) {
            Core& c = m_core[ci];
            int l = 0, r = 0, prev = 0;
            for (int v = 0; v < kVoicesPerCore; ++v) {
                const int o = StepVoice(c, v, prev);
                prev = o;
                if (c.vmixL >> v & 1) l += (o * c.voice[v].volL.level) >> 15;
                if (c.vmixR >> v & 1) r += (o * c.voice[v].volR.level) >> 15;
            }
            if (!(c.mmix & 0x80)) l = 0;
            if (!(c.mmix & 0x40)) r = 0;
            auto& q = m_input[ci];
            size_t& pos = m_inputPos[ci];
            if (pos + 1 < q.size()) {
                if (c.mmix & 0x800) l += (q[pos] * c.bvolL) >> 15;
                if (c.mmix & 0x400) r += (q[pos + 1] * c.bvolR) >> 15;
                pos += 2;
            }
            if (c.mmix & 0x8) l += (inL * c.avolL) >> 15;
            if (c.mmix & 0x4) r += (inR * c.avolR) >> 15;
            c.mvolL.Tick();
            c.mvolR.Tick();
            inL = (Clamp16(l) * c.mvolL.level) >> 15;
            inR = (Clamp16(r) * c.mvolR.level) >> 15;
        }
        out[f * 2] = int16_t(Clamp16(inL));
        out[f * 2 + 1] = int16_t(Clamp16(inR));
    }
}

}  // namespace fsw::spu2
