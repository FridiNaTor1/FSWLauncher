// Name CRCs and the inverse table. See crc.h.
#include "interface/crc.h"

#include <algorithm>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace {

// constexpr: the table is constant-initialised, so CalcStrCRC gives the right value during static initialisation too
// (namespace-scope CRC constants in other translation units, e.g. the UI's property names)
struct CrcTable {
    uint32_t t[256] = {};
    constexpr CrcTable() {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i << 24;
            for (int k = 0; k < 8; ++k) c = (c & 0x80000000u) ? (c << 1) ^ 0x04C11DB7u : c << 1;
            t[i] = c;
        }
    }
};
constexpr CrcTable kCrc;

inline uint8_t Lower(uint8_t c) { return (c >= 'A' && c <= 'Z') ? uint8_t(c + 32) : c; }
inline uint32_t Step(uint32_t crc, uint8_t b) { return crc << 8 ^ kCrc.t[(crc >> 24) ^ b]; }

// InternalCRC::CRCInverse::crcInverseDatabase: CRC -> name, sorted by CRC.
struct InverseDb {
    std::mutex lock;
    std::vector<std::pair<uint32_t, const char*>> entries;
    std::deque<std::string> names;  // stable storage for the copied names
};
InverseDb& Db() {
    static InverseDb db;
    return db;
}

const char* const kPrefixes[] = {"Speech::",  "Ambient::",  "Menu::",      "Effects::",          "Animation::", "Music::",
                                 "Weapons::", "Vehicles::", "Materials::", "Complex_ambient::", "CinemaFX::"};

}  // namespace

uint32_t CalcCRC(const void* data, size_t size, uint32_t seed) {
    uint32_t c = ~seed;
    if (data) {
        const uint8_t* p = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < size; ++i) c = Step(c, p[i]);
    }
    return ~c;
}

uint32_t CalcLowerCRC(const void* data, size_t size, uint32_t seed) {
    uint32_t c = ~seed;
    if (data) {
        const uint8_t* p = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < size; ++i) c = Step(c, Lower(p[i]));
    }
    return ~c;
}

uint32_t CalcLowerCRC(const char* str, uint32_t seed) {
    if (!str) return seed;
    if (*str == 0) return seed;  // the original returns the seed itself for an empty string
    uint32_t c = ~seed;
    for (const uint8_t* p = reinterpret_cast<const uint8_t*>(str); *p; ++p) c = Step(c, Lower(*p));
    return ~c;
}

uint32_t CalcStrCRC(const char* str, uint32_t seed) {
    uint32_t c = ~seed;
    if (!str) return ~c;
    for (const uint8_t* p = reinterpret_cast<const uint8_t*>(str); *p; ++p) c = Step(c, Lower(*p));
    const uint32_t crc = ~c;
    const char* name = str;
    for (const char* pre : kPrefixes)
        if (std::strncmp(str, pre, std::strlen(pre)) == 0) {
            name = pre;
            break;
        }
    RecordCRCName(crc, name);
    return crc;
}

void RecordCRCName(uint32_t crc, const char* name) {
    InverseDb& db = Db();
    std::lock_guard<std::mutex> g(db.lock);
    auto it = std::lower_bound(db.entries.begin(), db.entries.end(), crc,
                               [](const auto& e, uint32_t v) { return e.first < v; });
    if (it == db.entries.end() || it->first != crc) {
        db.names.emplace_back(name);
        db.entries.insert(it, {crc, db.names.back().c_str()});
    }
}

const char* InvertCRC(uint32_t crc) {
    InverseDb& db = Db();
    std::lock_guard<std::mutex> g(db.lock);
    auto it = std::lower_bound(db.entries.begin(), db.entries.end(), crc,
                               [](const auto& e, uint32_t v) { return e.first < v; });
    if (it == db.entries.end() || it->first != crc) return nullptr;
    return it->second;
}
