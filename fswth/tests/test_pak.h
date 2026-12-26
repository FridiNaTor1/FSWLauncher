#pragma once
// Made-up level paks for the reader tests.
#include <bit>
#include <cstring>
#include <iostream>
#include <map>
#include <random>
#include <string_view>
#include <vector>

#include <zlib.h>

#include "import/wld.h"
#include "interface/crc.h"

namespace fswth::test {
using namespace fswth::import;
using namespace fsw::import::xbox;

inline int failures = 0;
#define CHECK(expr) do { if (!(expr)) { std::cerr << __FILE__ << ":" << __LINE__ << ": " #expr "\n"; ++failures; } } while (false)

using Buffer = std::vector<uint8_t>;
inline void Put(Buffer& b, size_t at, uint32_t v) {
    while (b.size() < at + 4) b.push_back(0);
    for (int i = 0; i < 4; ++i) b[at + i] = uint8_t(v >> (8 * i));
}
inline uint32_t Crc(const Buffer& b) { return CalcCRC(b.data(), b.size()); }
inline Buffer Zip(const Buffer& in) {
    uLongf n = compressBound(uLong(in.size()));
    Buffer out(n);
    compress(out.data(), &n, in.data(), uLong(in.size()));
    out.resize(n);
    return out;
}

// Writes a file front to back.
struct Writer {
    Buffer b;
    Writer& u8(unsigned v) { return b.push_back(uint8_t(v)), *this; }
    Writer& u16(unsigned v) { return u8(v).u8(v >> 8); }
    Writer& u32(uint32_t v) { return u16(v).u16(v >> 16); }
    Writer& f32(float v) { return u32(std::bit_cast<uint32_t>(v)); }
    Writer& floats(std::initializer_list<float> list) { for (float v : list) f32(v); return *this; }
    Writer& words(std::initializer_list<uint32_t> list) { for (uint32_t v : list) u32(v); return *this; }
    Writer& bytes(std::span<const uint8_t> v) { return b.insert(b.end(), v.begin(), v.end()), *this; }
    Writer& chars(std::string_view v) { return b.insert(b.end(), v.begin(), v.end()), *this; }
    template <class T> Writer& record(const T& v) { return bytes({reinterpret_cast<const uint8_t*>(&v), sizeof v}); }
    Writer& align(size_t n) { while (b.size() % n) u8(0); return *this; }
};
// Every shorter file is refused, and no damage crashes the reader.
template <class Read> void Damage(const Buffer& good, const Read& read, int rounds = 20000, bool allShorter = true) {
    for (size_t n = 0; allShorter && n < good.size(); ++n)
        if (read(Bytes(good).first(n))) { std::cerr << "a file cut at " << n << " of " << good.size() << " bytes was read\n"; ++failures; break; }
    std::mt19937 random(11);
    for (int round = 0; round < rounds; ++round) {
        Buffer bad = good;
        for (int k = 0; k < 1 + round % 3; ++k) bad[random() % bad.size()] = uint8_t(random());
        (void)read(bad);
    }
}

// main.tex with one entry
inline Buffer SharedTextures(const Buffer& texels) {
    const Buffer z = Zip(texels);
    Buffer f;
    Put(f, 0, 2), Put(f, 4, 1), Put(f, 8, CalcCRC(f.data() + 4, 4));
    Put(f, 16, uint32_t(texels.size())), Put(f, 20, Crc(texels)), Put(f, 24, 64), Put(f, 28, uint32_t(z.size())), Put(f, 32, Crc(z));
    Put(f, 12, CalcCRC(f.data() + 16, 20));
    f.resize(64);
    f.insert(f.end(), z.begin(), z.end());
    return f;
}

// A pak with one inline and one main.tex texture, a surface and a name, one text file, one name and one fixup.
struct TestPak {
    Buffer sys, phys, texels;
    std::map<size_t, uint32_t> header;
    void table(TObjType t, uint32_t size, uint32_t at, uint32_t count) {
        header[0xc + 4 * t] = size;
        header[0x90 + 4 * t] = at;
        header[0x114 + 4 * t] = count;
    }
    TestPak() {
        sys.resize(0x400);
        table(TEXTURE, 0x14, 0x20, 2);
        const uint32_t word = 0x29 | kFormatA8R8G8B8 << 8 | 1 << 16 | 2 << 20 | 1 << 24;  // 4 x 2
        const uint32_t textures[] = {0x42710, 0, 0, word, 0, 0x42711, 0x20, 0, word, 0};
        for (int i = 0; i < 10; ++i) Put(sys, 0x20 + 4 * i, textures[i]);
        table(SURFACE, 0xc4, 0x60, 1);
        Put(sys, 0x60 + 0x5c, 0x34);  // the second texture
        table(NAMED_TEXTURE, 8, 0x130, 1);
        Put(sys, 0x130, CalcLowerCRC("a_name"));
        Put(sys, 0x134, 0x60);
        std::memcpy(&sys[0x140], "a_name", 7);
        header[0x1ac] = 1, header[0x1b0] = 0x140;
        // the UI table and its text file
        Put(sys, 0x150, 2);
        Put(sys, 0x158, CalcLowerCRC("ui.one"));
        Put(sys, 0x160, CalcLowerCRC("ui.two"));
        header[0x21c] = 0x150;
        Put(sys, 0x180, 1);
        Put(sys, 0x184, CalcLowerCRC("English.ui"));
        Put(sys, 0x188, 14);
        Put(sys, 0x18c, 0x190);
        const char16_t text[] = u"ab\0c\0";
        std::memcpy(&sys[0x190], text, 12);
        sys[0x192] = 0xe9;
        header[0x1c4] = 0x180;
        header[0x1c8] = 0x1c0;  // no mem files
        header[0x220] = 1, header[0x224] = 0x1d0;
        Put(sys, 0x1d0, 0x60 + 0x5c);

        for (int i = 0; i < 32; ++i) phys.push_back(uint8_t(i));
        for (int i = 0; i < 32; ++i) texels.push_back(uint8_t(255 - i));
        phys.resize(64);
        Put(phys, 0x20, 32);
        Put(phys, 0x24, Crc(texels));
    }
    Buffer file(bool zipped) const {
        Buffer f(0x800);
        Put(f, 0, 12);
        Put(f, 4, 0x22c);
        for (auto [at, v] : header) Put(f, at, v);
        const Buffer a = zipped ? Zip(sys) : sys, b = zipped ? Zip(phys) : phys;
        Put(f, 0x1a4, uint32_t(sys.size()));
        Put(f, 0x198, uint32_t(phys.size()));
        if (zipped) Put(f, 0x1a8, uint32_t(a.size())), Put(f, 0x19c, uint32_t(b.size()));
        Put(f, 0x228, CalcCRC(f.data(), 0x228));
        f.insert(f.end(), a.begin(), a.end());
        f.resize((f.size() + 0x7ff) & ~size_t(0x7ff));
        f.insert(f.end(), b.begin(), b.end());
        return f;
    }
};
}  // namespace fswth::test
