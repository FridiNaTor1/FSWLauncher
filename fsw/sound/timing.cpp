#include "sound/timing.h"
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace fsw::sound {
std::string_view TimingRecords() {
    static constexpr char records[] =
#include "sound-timing.inc"
    ;
    return {records, sizeof(records) - 1};
}

const CueTiming* Timing(uint32_t crc) {
    static const auto cues = [] {
        std::unordered_map<uint32_t, CueTiming> result;
        std::istringstream input{std::string(TimingRecords())};
        uint32_t key;
        unsigned variants, samples;
        while (input >> std::ws && !input.eof()) {
            CueTiming cue;
            if (!(input >> key >> cue.bank >> variants) || cue.bank >= 11 || !variants || variants > 64)
                throw std::logic_error("Invalid sound timing cue");
            cue.variants.resize(variants);
            for (auto& v : cue.variants) {
                if (!(input >> v.flags >> v.attenuation >> samples) || samples > 10000)
                    throw std::logic_error("Invalid sound timing variant");
                v.samples.resize(samples);
                for (auto& s : v.samples)
                    if (!(input >> s.ticks >> s.track >> s.loops >> s.delay) || s.track >= 32 || s.loops > 255)
                        throw std::logic_error("Invalid sound timing track");
            }
            if (!result.emplace(key, std::move(cue)).second)
                throw std::logic_error("Duplicate sound timing cue");
        }
        return result;
    }();
    auto it = cues.find(crc);
    return it == cues.end() ? nullptr : &it->second;
}
}
