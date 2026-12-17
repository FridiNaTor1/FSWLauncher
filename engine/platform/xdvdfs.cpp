#include "iso9660.h"

#include <array>
#include <cstring>
#include <set>

namespace fsw::iso {
namespace {
uint32_t value(const uint8_t* p) {
    return p[0] | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

struct Tree {
    const Reader& read;
    uint64_t size;
    uint32_t base;
    std::set<uint32_t> directories;
    std::set<std::string> names;
    std::vector<Entry> entries;
    uint32_t budget = 16 << 20;

    bool walk(uint32_t sector, uint32_t length, const std::string& prefix, int depth) {
        if (!length) return true;
        if (depth > 32 || length > budget || !directories.insert(sector).second) return false;
        budget -= length;
        std::vector<uint8_t> bytes(length);
        if (!read(uint64_t(sector) * kSector, bytes.data(), length)) return false;
        // Child offsets are in four-byte units from the directory start.
        std::vector<uint32_t> pending{0};
        std::set<uint32_t> seen;
        while (!pending.empty()) {
            const auto offset = pending.back();
            pending.pop_back();
            if (offset > length || length - offset < 14 || !seen.insert(offset).second) return false;
            const auto* p = bytes.data() + offset;
            for (unsigned i : {0, 2}) {
                unsigned child = p[i] | p[i+1] << 8;
                if (child) pending.push_back(child * 4);
            }
            if (!p[13] || p[13] > length - offset - 14) return false;
            std::string name(reinterpret_cast<const char*>(p + 14), p[13]);
            if (name == "." || name == ".." || name.find_first_of("/\\:;\0", 0, 5) != name.npos) return false;
            auto path = prefix + name;
            if (path.size() > 1024 || names.size() >= 65536 || !names.insert(normalizePath(path)).second) return false;
            uint64_t block = uint64_t(base) + value(p + 4);
            uint32_t count = value(p + 8);
            if (block > UINT32_MAX || block * kSector + count > size) return false;
            bool dir = (p[12] & 16) != 0;
            entries.push_back({path, dir, count, {{uint32_t(block), count}}});
            if (dir && !walk(uint32_t(block), count, path + "/", depth + 1)) return false;
        }
        return true;
    }
};
} // namespace

bool Volume::loadXbox(const Reader& read, uint64_t imageSize) {
    *this = {};
    for (uint32_t base : {0u, 0x30600u}) {
        std::array<uint8_t, kSector> d{};
        constexpr auto magic = "MICROSOFT*XBOX*MEDIA";
        if (!read(uint64_t(base + 32) * kSector, d.data(), d.size()) ||
            std::memcmp(d.data(), magic, 20) || std::memcmp(d.data() + kSector - 20, magic, 20)) continue;
        Tree tree{read, imageSize, base, {}, {}, {}};
        uint64_t root = uint64_t(base) + value(d.data() + 20);
        if (root > UINT32_MAX || !tree.walk(uint32_t(root), value(d.data() + 24), "", 0)) return false;
        m_entries = std::move(tree.entries);
        m_blocks = uint32_t(imageSize / kSector);
        m_valid = true;
        return true;
    }
    return false;
}
} // namespace fsw::iso
