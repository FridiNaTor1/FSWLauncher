#pragma once
#include <cstdint>
#include <string_view>
#include <vector>

namespace fsw::sound {
// Gameplay inputs only. Recording IDs and subtitle indices belong to the local bank.
struct SampleTiming {
    unsigned ticks, track, loops, delay;
    float seconds() const { return float(ticks) / 4096; }
};
struct VariantTiming {
    uint32_t flags;
    int attenuation;
    std::vector<SampleTiming> samples;
};
struct CueTiming {
    unsigned bank;
    std::vector<VariantTiming> variants;
};
const CueTiming* Timing(uint32_t crc);
std::string_view TimingRecords();
}
