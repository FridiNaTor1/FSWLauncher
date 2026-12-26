#include "import/sound.h"

#include <cstring>

#include "interface/crc.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
bool Fail(std::string* error, std::string what) {
    if (error) *error = std::move(what);
    return false;
}
}  // namespace

bool ReadPakSoundBanks(const WldPak& pak, std::vector<PakSoundBank>& out, std::string* error) {
    out.clear();
    for (uint32_t i = 0; i < pak.count(SOUND_BANK); ++i) {
        const Bytes r = pak.record(SOUND_BANK, i);
        if (r.size() < 12) return Fail(error, "a sound bank record is too short");
        const uint32_t size = U32(r, 4);
        if (!size) continue;
        const Bytes data = pak.at(U32(r, 8), size);
        if (data.size() != size) return Fail(error, "sound bank " + std::to_string(i) + " does not fit");
        out.push_back({U32(r, 0), data});
    }
    return true;
}

bool ReadSoundBank(Bytes file, uint32_t crcName, const std::function<uint32_t(unsigned, unsigned)>& wave, SoundBank& out, std::string* error) {
    constexpr size_t kCues = 56, kCue = 20;
    const size_t count = U16(file, 30);
    if (!Fits(file, kCues, count * kCue)) return Fail(error, "the cues of the sound bank do not fit");
    std::vector<uint8_t> crcs(count * 4);
    if (count && !(U16(file, 24) & 1)) {
        auto put = [&](size_t i, uint32_t crc) {
            for (size_t k = 0; k < 4; ++k) crcs[4 * i + k] = uint8_t(crc >> (8 * k));
        };
        // A cue's name; empty: outside the file.
        auto name = [&](size_t i) -> std::string {
            const uint32_t at = U32(file, kCues + kCue * i + 4);
            if (at >= file.size()) return {};
            const auto* s = reinterpret_cast<const char*>(file.data() + at);
            return {s, strnlen(s, file.size() - at)};
        };
        const std::string first = name(0);
        if (first.size() == 3 && CalcLowerCRC(first.c_str()) == CalcLowerCRC("CRC")) {
            const size_t list = size_t(U32(file, kCues + 4)) + 4;
            if (!Fits(file, list, count * 4)) return Fail(error, "the cue names of the sound bank do not fit");
            std::memcpy(crcs.data(), file.data() + list, count * 4);
        } else {
            for (size_t i = 0; i < count; ++i) {
                const std::string cue = name(i);
                if (cue.empty()) return Fail(error, "cue " + std::to_string(i) + " of the sound bank has no name");
                put(i, CalcLowerCRC(cue.c_str(), CalcLowerCRC("::", crcName)));
            }
        }
    }
    SoundBankOptions options;
    options.cueCrcs = crcs;
    options.packedTypes = true;
    options.wave = wave;
    return fsw::import::xbox::ReadSoundBank(file, options, out) || Fail(error, "the sound bank is damaged");
}
}  // namespace fswth::import
