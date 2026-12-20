#pragma once
// TEST REFERENCE ONLY (tools/spu2-ref, linked into engine/tests/audio_tests, never into the game): the runtime plays
// sound through the native mixer (engine/audio/mixer.h); this model shows that the mixer sounds as the SPU2 would.
//
// The PS2 sound processor (SPU2) as the game's sound driver programs it: 2 MB of sound memory, two cores with 24
// voices each (channel c = core c / 24, voice c % 24), SPU ADPCM voices with pitch, ADSR envelope, left/right
// volume, key on / key off / end flags, the main volume per core, and the cores' PCM input (what libsd's block
// transfer feeds: the PSS movie sound).
//
// The game never touches SPU registers itself: its IOP sound driver (MultiStream V7.2, MODULES.BLT member 10, on top
// of Sony's libsd, member 7) does, through libsd's sceSdSetParam / sceSdSetSwitch / sceSdSetAddr / sceSdSetCoreAttr
// and their Get forms. This class offers those calls with libsd's argument encoding (the same values the IRX
// sends):
//   param  = (register << 8) | (voice << 1) | core          (voice registers; global ones have bit 7 set: 0x80)
//            0x00 VOLL, 0x01 VOLR, 0x02 PITCH, 0x03 ADSR1, 0x04 ADSR2, 0x05 ENVX, 0x06 VOLXL, 0x07 VOLXR,
//            0x08 MMIX, 0x09 MVOLL, 0x0a MVOLR, 0x0b EVOLL, 0x0c EVOLR, 0x0d AVOLL, 0x0e AVOLR, 0x0f BVOLL,
//            0x10 BVOLR, 0x11 MVOLXL, 0x12 MVOLXR
//   switch = (register << 8) | core: 0x13 PMON, 0x14 NON, 0x15 KON, 0x16 KOFF, 0x17 ENDX, 0x18 VMIXL, 0x19 VMIXEL,
//            0x1a VMIXR, 0x1b VMIXER (a 24-bit voice mask)
//   addr   = (register << 8) | (voice << 1) | core: 0x1c ESA, 0x1d EEA, 0x1e TSA, 0x1f IRQA (global, | 0x80 not
//            used by libsd for these), 0x20 SSA, 0x21 LSAX, 0x22 NAX (voice; libsd adds 0x40: 0x2040 / 0x2140 / 0x2240);
//            addresses in bytes (the SPU2 counts 16-bit words; libsd converts)
// Written from the SPU's documented behaviour ("PlayStation Specifications" psx-spx: SPU ADPCM, pitch counter,
// 4-point Gaussian interpolation, ADSR / volume envelopes, key on / off, ENDX) with the SPU2's rate (48 kHz,
// pitch 0x1000 = 48000 Hz). Reverb is not modelled: the game's driver never enables it (MultiStream's
// SOUND_SetReverb command 0x13 is never sent by SLES_531.14).
#include <cstddef>
#include <cstdint>
#include <vector>

namespace fsw::spu2 {

inline constexpr int kSampleRate = 48000;
inline constexpr int kVoicesPerCore = 24;
inline constexpr int kChannels = 48;
inline constexpr uint32_t kRamBytes = 2u << 20;

// libsd parameter / switch / address codes (the register numbers above, shifted).
enum : uint16_t {
    SD_VP_VOLL = 0x0000, SD_VP_VOLR = 0x0100, SD_VP_PITCH = 0x0200, SD_VP_ADSR1 = 0x0300, SD_VP_ADSR2 = 0x0400,
    SD_VP_ENVX = 0x0500, SD_VP_VOLXL = 0x0600, SD_VP_VOLXR = 0x0700,
    SD_P_MMIX = 0x0880, SD_P_MVOLL = 0x0980, SD_P_MVOLR = 0x0a80, SD_P_EVOLL = 0x0b80, SD_P_EVOLR = 0x0c80,
    SD_P_AVOLL = 0x0d80, SD_P_AVOLR = 0x0e80, SD_P_BVOLL = 0x0f80, SD_P_BVOLR = 0x1080,
    SD_S_PMON = 0x1300, SD_S_NON = 0x1400, SD_S_KON = 0x1500, SD_S_KOFF = 0x1600, SD_S_ENDX = 0x1700,
    SD_S_VMIXL = 0x1800, SD_S_VMIXEL = 0x1900, SD_S_VMIXR = 0x1a00, SD_S_VMIXER = 0x1b00,
    SD_A_ESA = 0x1c00, SD_A_EEA = 0x1d00, SD_A_TSA = 0x1e00, SD_A_IRQA = 0x1f00,
    SD_VA_SSA = 0x2040, SD_VA_LSAX = 0x2140, SD_VA_NAX = 0x2240,
};
// sceSdSetCoreAttr codes ((attribute << 1) | core).
enum : uint16_t { SD_C_EFFECT_ENABLE = 2, SD_C_IRQ_ENABLE = 4, SD_C_MUTE_ENABLE = 6, SD_C_NOISE_CLK = 8, SD_C_SPDIF_MODE = 10 };

// One volume (VOLL / VOLR / MVOL): direct mode or the sweep envelope (bit 15).
struct Volume {
    uint16_t reg = 0;
    int32_t level = 0;      // current volume, -0x8000..0x7fff
    int32_t counter = 0;
    void Set(uint16_t v);
    void Tick();
};

// ADSR envelope (ADSR1 / ADSR2, ENVX).
struct Envelope {
    enum Phase : uint8_t { Off, Attack, Decay, Sustain, Release };
    uint16_t adsr1 = 0, adsr2 = 0;
    int32_t level = 0;      // ENVX, 0..0x7fff
    int32_t counter = 0;
    Phase phase = Off;
    void KeyOn() { level = 0; counter = 0; phase = Attack; }
    void KeyOff() { if (phase != Off) { phase = Release; counter = 0; } }
    void Tick();
};

struct Voice {
    Volume volL, volR;
    Envelope env;
    uint16_t pitch = 0;
    uint32_t ssa = 0, lsa = 0, nax = 0;  // word (16-bit) addresses, 20 bits
    // decoder state
    bool on = false;            // keyed on and not stopped by an end+mute block
    uint32_t counter = 0;       // pitch counter: bits 12+ = sample within the block, 4..11 = interpolation index
    int16_t block[28] = {};
    uint8_t blockFlags = 0;
    uint32_t blockAddr = 0;     // word address of the block in `block`
    int s1 = 0, s2 = 0;         // ADPCM prediction history
    int16_t hist[4] = {};       // oldest, older, old, new (interpolation)
    int out = 0;                // last output (before volumes), for VOLX / pitch modulation
};

struct Core {
    Voice voice[kVoicesPerCore];
    Volume mvolL, mvolR;
    int16_t avolL = 0, avolR = 0, bvolL = 0, bvolR = 0, evolL = 0, evolR = 0;
    uint32_t endx = 0;           // 24-bit
    uint32_t vmixL = 0, vmixR = 0, vmixEL = 0, vmixER = 0, pmon = 0, non = 0;
    uint16_t mmix = 0;
    uint16_t attr = 0;
    uint32_t tsa = 0, irqa = 0, esa = 0, eea = 0;
};

class Spu2 {
public:
    Spu2();
    // sceSdInit(0): what libsd's initialisation leaves behind (registers and the silent loop block at 0x5000).
    void Init();

    void SetParam(uint16_t param, uint16_t value);
    uint16_t GetParam(uint16_t param) const;
    void SetSwitch(uint16_t entry, uint32_t value);
    uint32_t GetSwitch(uint16_t entry) const;
    void SetAddr(uint16_t entry, uint32_t byteAddr);
    uint32_t GetAddr(uint16_t entry) const;
    void SetCoreAttr(uint16_t entry, uint16_t value);
    uint16_t GetCoreAttr(uint16_t entry) const;

    // Sound memory (sceSdVoiceTrans / sceSdBlockTrans to SPU memory): byte addresses, rounded down to 16 bits.
    void WriteRam(uint32_t byteAddr, const void* data, size_t bytes);
    void ReadRam(uint32_t byteAddr, void* data, size_t bytes) const;
    uint8_t* Ram() { return reinterpret_cast<uint8_t*>(m_ram.data()); }

    // The cores' PCM input (sceSdBlockTrans to a core: interleaved 16-bit stereo, 48 kHz), mixed with BVOL.
    void PushInput(int core, const int16_t* stereo, size_t frames);
    size_t InputQueued(int core) const { return m_input[core].size() / 2 - m_inputPos[core] / 2; }

    // Renders `frames` stereo frames of 48 kHz output (interleaved int16 L R).
    void Render(int16_t* out, size_t frames);

    const Voice& VoiceAt(int channel) const { return m_core[channel / kVoicesPerCore].voice[channel % kVoicesPerCore]; }
    const Core& CoreAt(int c) const { return m_core[c]; }

private:
    void KeyOn(int core, int v);
    void DecodeBlock(Voice& vc);
    int StepVoice(Core& c, int v, int prevOut);
    std::vector<uint16_t> m_ram;
    Core m_core[2];
    std::vector<int16_t> m_input[2];
    size_t m_inputPos[2] = {0, 0};
};

}  // namespace fsw::spu2
