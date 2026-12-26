#pragma once
#include "fswth/fwd.h"

namespace fswth {

// CRC-32, polynomial 0x04C11DB7, high bit first. The table and the string form are constant expressions: names in
// static data (type names, events, prototypes) then have their value before any constructor runs.
struct ZeroCRCTable {
    constexpr ZeroCRCTable() : table32() {
        for (unsigned int i = 0; i < 256; i++) {
            unsigned int c = i << 24;
            for (int bit = 0; bit < 8; bit++)
                c = c << 1 ^ (c & 0x80000000 ? 0x04C11DB7 : 0);
            table32[i] = c;
        }
    }
    unsigned int table32[256];
};
inline constexpr ZeroCRCTable zeroCRCTable;

unsigned int CalcCRC(const void *buff, unsigned int len, unsigned int crc = 0);

// A-Z count as a-z; other characters stay as they are
constexpr unsigned int CalcLowerCRC(const char *str, unsigned int crc = 0) {
    if (!str)
        return crc;
    crc = ~crc;
    for (; *str; str++) {
        const unsigned char c = static_cast<unsigned char>(*str >= 'A' && *str <= 'Z' ? *str + 32 : *str);
        crc = crc << 8 ^ zeroCRCTable.table32[c ^ crc >> 24];
    }
    return ~crc;
}

class CRC {
public:
    CRC(const void *data, int len) : crc(CalcCRC(data, len)) {}
    constexpr CRC(const char *text) : crc(CalcLowerCRC(text)) {}
    constexpr CRC(const CRC &) = default;
    constexpr CRC(int value) : crc(value) {}
    constexpr CRC() : crc(0) {}
    constexpr bool operator==(const CRC &other) const { return crc == other.crc; }
    constexpr bool operator!=(const CRC &other) const { return crc != other.crc; }
    constexpr bool operator>(const CRC &other) const { return crc > other.crc; }
    constexpr bool operator>=(const CRC &other) const { return crc >= other.crc; }
    constexpr bool operator<(const CRC &other) const { return crc < other.crc; }
    constexpr bool operator<=(const CRC &other) const { return crc <= other.crc; }
    void Append(const void *data, int len) { crc = CalcCRC(data, len, crc); }
    void Append(const char *text) { crc = CalcLowerCRC(text, crc); }
    constexpr unsigned int GetCRC() const { return crc; }
    constexpr bool NotEmpty() const { return crc != 0; }
    CRC &operator=(const CRC &) = default;

    unsigned int crc;
};

}  // namespace fswth
