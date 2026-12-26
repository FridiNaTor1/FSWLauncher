#pragma once
// The named sections of an Xbox program (.xbe): Ten Hammers keeps its legal picture in one of them.
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

namespace fsw::install {

// The bytes of the section, empty when the program has none of that name (or is no program)
inline std::string_view xbeSection(std::string_view program, std::string_view name) {
    const auto word = [&](uint64_t at) -> uint64_t {
        if (at + 4 > program.size()) return UINT64_MAX;
        const auto* b = reinterpret_cast<const unsigned char*>(program.data() + at);
        return b[0] | b[1] << 8 | b[2] << 16 | static_cast<uint64_t>(b[3]) << 24;
    };
    if (program.substr(0, 4) != "XBEH") return {};
    const uint64_t base = word(0x104), count = word(0x11c), table = word(0x120);
    if (base == UINT64_MAX || table == UINT64_MAX || count > 1024 || table < base) return {};
    for (uint64_t i = 0; i < count; ++i) {
        const uint64_t header = table - base + i * 56;
        const uint64_t start = word(header + 12), size = word(header + 16), text = word(header + 20);
        if (start == UINT64_MAX || size == UINT64_MAX || text == UINT64_MAX || text < base) return {};
        const uint64_t at = text - base;
        if (at + name.size() >= program.size() || program.substr(at, name.size()) != name || program[at + name.size()]) continue;
        return start + size <= program.size() ? program.substr(start, size) : std::string_view();
    }
    return {};
}

}  // namespace fsw::install
