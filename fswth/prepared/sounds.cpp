#include "sounds.h"

#include <istream>
#include <ostream>

namespace fswth::prepared {
using fsw::prepared::Bytes;
using fsw::prepared::Record;
using fsw::prepared::Section;
using import::Ps2Wave;
namespace {
enum Part : uint32_t { kHead, kSpeech, kSounds, kMemoryWaves, kStreamWaves, kMemory };  // the keys of Section::File
template <class T>
Bytes View(const std::vector<T>& v) { return {reinterpret_cast<const uint8_t*>(v.data()), v.size() * sizeof(T)}; }
bool Inside(const std::vector<Ps2Wave>& waves, uint64_t all) {
    for (const Ps2Wave& w : waves)
        if (!w.rate || w.offset > all || w.size > all - w.offset) return false;
    return true;
}
}  // namespace

fsw::prepared::Source identifySounds(import::Bytes list, uint64_t archive) {
    const uint32_t made[] = {kSoundRevision, uint32_t(archive), uint32_t(archive >> 32)};
    return fsw::prepared::identify(list, View(std::vector<uint32_t>(std::begin(made), std::end(made))));
}

bool writeSounds(std::ostream& out, fsw::prepared::Source source, const import::Ps2Sounds& s) {
    fsw::prepared::Writer writer(out, source);
    const auto add = [&](Part part, Bytes bytes) { return bytes.empty() || writer.append(Section::File, part, bytes); };
    return add(kHead, Bytes(reinterpret_cast<const uint8_t*>(&kSoundRevision), 4)) && add(kSpeech, s.speech) && add(kSounds, s.sounds) &&
           add(kMemoryWaves, View(s.memoryWaves)) && add(kStreamWaves, View(s.streamWaves)) && add(kMemory, s.memory) && writer.finish();
}

bool readSounds(std::istream& in, const fsw::prepared::Source* source, uint64_t archive, import::Ps2Sounds& out) {
    out = {};
    fsw::prepared::Reader reader;
    if (!reader.open(in, source)) return false;
    size_t at = 0;
    const auto part = [&](Part key, auto& to) {
        using T = typename std::remove_reference_t<decltype(to)>::value_type;
        if (at == reader.directory().size() || reader.directory()[at].key != key) return true;  // empty
        ++at;
        return reader.consume(Section::File, key, [&](Record& r) {
            if (r.remaining() % sizeof(T)) return false;
            to.resize(r.remaining() / sizeof(T));
            return r.read(to.data(), to.size() * sizeof(T));
        });
    };
    std::vector<uint32_t> revision;
    if (part(kHead, revision) && revision == std::vector{kSoundRevision} && part(kSpeech, out.speech) && part(kSounds, out.sounds) &&
        part(kMemoryWaves, out.memoryWaves) && part(kStreamWaves, out.streamWaves) && part(kMemory, out.memory) && reader.complete() &&
        Inside(out.memoryWaves, out.memory.size()) && Inside(out.streamWaves, archive)) return true;
    out = {};
    return false;
}
}  // namespace fswth::prepared
