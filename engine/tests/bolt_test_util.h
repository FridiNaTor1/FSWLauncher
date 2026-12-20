#pragma once
// Test helpers for the BOLT reader: a compressor producing the original's token format (so tests can round-trip
// through MMI::BOLTDecompress / MMI::Decompress) and a builder for small synthetic archives. Test code only: the
// port never writes archives.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace bolttest {

inline void put16(std::vector<uint8_t>& v, size_t at, uint16_t x) {
    v[at] = uint8_t(x);
    v[at + 1] = uint8_t(x >> 8);
}
inline void put32(std::vector<uint8_t>& v, size_t at, uint32_t x) {
    for (int i = 0; i < 4; ++i) v[at + i] = uint8_t(x >> (8 * i));
}

// Base-`base` digits of x, most significant first (none for 0): prefix bytes accumulate as v = v * base + digit.
inline std::vector<uint32_t> digits(uint32_t x, uint32_t base) {
    std::vector<uint32_t> d;
    for (; x; x /= base) d.insert(d.begin(), x % base);
    return d;
}

// Emits one copy token (distance >= 1, length >= 2) with its prefixes; false if no prefix layout encodes exactly
// this length (the caller then tries a shorter one).
inline bool emitCopy(std::vector<uint8_t>& out, uint32_t dist, uint32_t len, bool preferShortPrefix) {
    const uint32_t d = dist - 1;
    const uint32_t lo = d & 0x0f, b = d >> 4;
    // One-byte prefix 0x90 | B << 2 | A when A and B are below 4.
    if (preferShortPrefix && b < 4 && len >= 3) {
        const uint32_t r = len - 2 - 1, a = r >> 3;
        if (a < 4 && (a || b)) {
            out.push_back(uint8_t(0x90 | b << 2 | a));
            out.push_back(uint8_t((r & 7) << 4 | lo));
            return true;
        }
    }
    const std::vector<uint32_t> bd = digits(b, 64);
    for (uint32_t ka = 0; ka < 5; ++ka) {
        const uint32_t n = uint32_t(bd.size()) + ka;
        if (len < n + 2) return false;
        const uint32_t r = len - 2 - n, a = r >> 3;
        const std::vector<uint32_t> ad = digits(a, 32);
        if (ad.size() != ka) continue;
        for (uint32_t x : bd) out.push_back(uint8_t(0xc0 | x));
        for (uint32_t x : ad) out.push_back(uint8_t(0xa0 | x));
        out.push_back(uint8_t((r & 7) << 4 | lo));
        return true;
    }
    return false;
}

inline void emitLiterals(std::vector<uint8_t>& out, const uint8_t* p, size_t n) {
    while (n) {
        const size_t k = std::min<size_t>(n, 16 * 32);  // one 0xa0 prefix covers runs up to 512
        const uint32_t m = uint32_t(k - 1);
        if (m >> 4) out.push_back(uint8_t(0xa0 | (m >> 4)));
        out.push_back(uint8_t(0x80 | (m & 0x0f)));
        out.insert(out.end(), p, p + k);
        p += k;
        n -= k;
    }
}

// Greedy LZ in the BOLT format. `chunk` > 0 compresses each `chunk` bytes on their own (as the archives store
// StreamFile members); window up to `maxDist`.
inline std::vector<uint8_t> compress(const std::vector<uint8_t>& in, size_t chunk = 0, uint32_t maxDist = 4096,
                                     uint32_t maxLen = 600) {
    std::vector<uint8_t> out;
    const size_t step = chunk ? chunk : std::max<size_t>(in.size(), 1);
    bool alt = false;
    for (size_t base = 0; base < in.size(); base += step) {
        const size_t end = std::min(in.size(), base + step);
        size_t i = base, litStart = base;
        while (i < end) {
            uint32_t bestLen = 0, bestDist = 0;
            const size_t lo = i - base > maxDist ? i - maxDist : base;
            for (size_t j = i; j-- > lo;) {
                uint32_t l = 0;
                while (i + l < end && l < maxLen && in[j + l] == in[i + l]) ++l;
                if (l > bestLen) bestLen = l, bestDist = uint32_t(i - j);
                if (bestLen >= maxLen) break;
            }
            if (bestLen >= 3) {
                std::vector<uint8_t> tok;
                uint32_t len = bestLen;
                alt = !alt;
                while (len >= 3 && !emitCopy(tok, bestDist, len, alt)) --len;
                if (len >= 3) {
                    emitLiterals(out, &in[litStart], i - litStart);
                    out.insert(out.end(), tok.begin(), tok.end());
                    i += len;
                    litStart = i;
                    continue;
                }
            }
            ++i;
        }
        emitLiterals(out, &in[litStart], end - litStart);
    }
    return out;
}

struct Member {
    uint8_t flags = 0;
    uint8_t type = 10;  // LoadFile
    std::vector<uint8_t> data;
    size_t chunk = 0;  // compression chunk (StreamFile members: 0x8000)
};

// Header, group directory, then per group its member directory followed by the members' data (4-byte aligned).
inline std::vector<uint8_t> buildArchive(const std::vector<std::vector<Member>>& groups, uint8_t version = 7) {
    std::vector<uint8_t> f(16 + 16 * groups.size(), 0);
    std::copy_n("BOLT", 4, f.begin());
    f[4] = version;
    f[5] = 1;
    f[7] = 3, f[8] = 22, f[9] = 5;
    put16(f, 0x0a, uint16_t(groups.size()));
    for (size_t g = 0; g < groups.size(); ++g) {
        const size_t dir = f.size();
        f.resize(dir + 16 * groups[g].size(), 0);
        for (size_t m = 0; m < groups[g].size(); ++m) {
            const Member& mb = groups[g][m];
            f.resize((f.size() + 3) & ~size_t(3), 0);
            const size_t at = f.size();
            const std::vector<uint8_t> stored = (mb.flags & 0x08) ? mb.data : compress(mb.data, mb.chunk);
            f.insert(f.end(), stored.begin(), stored.end());
            const size_t e = dir + 16 * m;
            f[e] = mb.flags;
            f[e + 3] = mb.type;
            put32(f, e + 4, uint32_t(mb.data.size()));
            put32(f, e + 8, uint32_t(at));
            put32(f, e + 12, 0x12345678u);
        }
        const size_t ge = 16 + 16 * g;
        f[ge] = 0x08;
        put16(f, ge + 2, uint16_t(groups[g].size()));
        put32(f, ge + 4, uint32_t(f.size() - dir));
        put32(f, ge + 8, uint32_t(dir));
    }
    f.resize((f.size() + 0x7ff) & ~size_t(0x7ff), 0);
    put32(f, 0x0c, uint32_t(f.size()));
    return f;
}

inline bool writeFile(const std::filesystem::path& p, const std::vector<uint8_t>& data) {
    std::filesystem::create_directories(p.parent_path());
    std::FILE* f = std::fopen(p.string().c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    return std::fclose(f) == 0 && ok;
}

// Bytes with repeats at many distances and lengths, deterministic.
inline std::vector<uint8_t> sampleData(size_t n, uint32_t seed) {
    std::vector<uint8_t> v(n);
    uint32_t x = seed;
    for (size_t i = 0; i < n; ++i) {
        x = x * 1103515245u + 12345u;
        const uint32_t r = x >> 16;
        if (i > 40 && (r & 3) == 0) {
            const size_t back = 1 + (r >> 2) % std::min<size_t>(i, 5000);
            v[i] = v[i - back];
        } else if ((r & 7) == 1) {
            v[i] = 0;
        } else {
            v[i] = uint8_t(r >> 3);
        }
    }
    return v;
}

}  // namespace bolttest
