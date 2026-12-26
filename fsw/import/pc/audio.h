#pragma once
#include "audio/sound_data.h"
#include "import/pc/pak.h"
#include "import/ps2/mma.h"
#include "sound/xact.h"
#include <filesystem>
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace fsw::pc {
bool decodeWave(Bytes bytes, uint32_t format, audio::SoundData& out);
// A wave's asset override key (notes/ASSETS.md section 3): SHA-256 over "FSWXWB1\0", the wave bank entry's format
// word (little endian) and the encoded bytes.
void waveKey(Bytes encoded, uint32_t format, uint8_t key[32]);

// Indices are local to this level. The mixer owns decoded PCM while playing.
class Audio {
public:
    // source: the file the pak was read from (pc::readFile). Its wave banks are then read from that file when they
    // play, like the Audio folder's, instead of a copy in memory (the Vita's heap: notes/VITA.md "PC and Xbox levels").
    bool load(const Pak& pak, const std::filesystem::path& source = {});
    // Only the install's shared audio (the Audio folder's wave banks and the map zoom's mapZoom.xsb), for a level
    // imported from a PS2 install (import/pc/files.h): its other cues come from the PS2 banks.
    bool loadShared();
    // FreeLevel: nothing of the level stays, only whether its waves were the Xbox release's (loadShared asks).
    void release();
    const mma::Cue* find(uint32_t crc) const;
    xact::Cue* program(uint32_t crc);
    const auto& cuesByCRC() const { return cues; }
    const auto& programsByCRC() const { return programs; }
    std::shared_ptr<const audio::SoundData> wave(uint32_t member, unsigned repeats) const;
    std::shared_ptr<const audio::SoundData> sample(uint32_t member, bool loop) const;
    // The same for a mixer with a reader thread (Mixer::StartReader): the decoded wave while the level still has it,
    // otherwise the loader that reads and decodes it. Neither for a wave only wave() supplies.
    struct Request {
        std::shared_ptr<const audio::SoundData> sound;
        std::shared_ptr<audio::SoundLoader> loader;
    };
    Request request(uint32_t member, unsigned repeats) const;
    bool repeatsPart(unsigned repeats) const { return xbox && repeats; }  // wave(): the voice's loop part repeats
    // A long wave of the Audio folder (music, long speech) as a stream decoded while it plays, with the same passes
    // as wave(member, repeats); null for in-pak waves kept in memory, short ones, overridden ones and unknown members. The Vita's
    // heap holds a few blocks instead of the whole decoded wave (notes/VITA.md "PC and Xbox levels").
    static constexpr uint32_t kStreamBytes = 512 * 1024;
    bool streamed(uint32_t member) const;
    int waveRate(uint32_t member) const;
    int waveChannels(uint32_t member) const;
    std::unique_ptr<audio::StreamSource> stream(uint32_t member, unsigned repeats) const;
    bool hasSoundBank(uint32_t crc) const { return soundBanks.contains(crc); }
    size_t waveCount() const { return waves.size(); }
    // For the asset tool: a wave's encoded bytes and format (index 0 .. waveCount() - 1), whether it is in the
    // install's Audio folder (the same for every level), and the wave bank names with their waves' indices.
    bool encoded(size_t index, std::vector<uint8_t>& bytes, uint32_t& format) const;
    bool inFolder(size_t index) const { return index < waves.size() && !waves[index].path.empty(); }
    const auto& waveBanks() const { return banks; }
    size_t cueCount() const { return cues.size(); }
    static constexpr uint32_t First = 0x1000000;
private:
    struct Wave {
        std::filesystem::path path;
        std::vector<uint8_t> data;
        uint32_t offset, size, format;
        float seconds;
        size_t loopStart = 0;
    };
    std::vector<Wave> waves;
    struct BankCache;
    class Loader;
    std::shared_ptr<BankCache> cache;
    std::unordered_set<uint32_t> soundBanks;
    std::unordered_map<std::string, std::vector<uint32_t>> banks;
    std::unordered_map<uint32_t, mma::Cue> cues;
    std::unordered_map<uint32_t, xact::Cue> programs;
    bool xbox = false;
    static bool read(BankCache* cache, size_t index, const Wave& wave, std::vector<uint8_t>& bytes);
    bool loadFolder();
    bool bank(Bytes header, const std::filesystem::path& path, uint64_t length, uint64_t at = 0);
    bool soundBank(Bytes data, Bytes hashes);
};
Audio& levelAudio();
}  // namespace fsw::pc
