#include "ui/map_zoom.h"

#include <charconv>
#include "import/pc/pak.h"
#include "import/ps2/texture.h"

namespace fsw {

// MapZoom::Init (0x16f920). Each image has a byte count and a separate
// sector-padded extent. The coordinates describe a 128-pixel square.
bool DecodeMapZoom(std::span<const uint8_t> block, MapZoomData& out) {
    if (block.size() < 0x800) return false;
    auto word = [block](size_t at) {
        const auto* p = block.data() + at;
        return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    };
    if (word(0) != 0x4d41505a || word(4) != 1) return false;
    MapZoomData data;
    auto p = reinterpret_cast<const char*>(block.data() + 0x200);
    const auto end = p + 0x600;
    for (auto& target : data.targets) {
        for (auto coord : {&target.x, &target.y}) {
            while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p;
            unsigned v = 0;
            const auto result = std::from_chars(p, end, v);
            if (result.ec != std::errc{} || v > 384) return false;
            *coord = float(v + 64) / 512;
            p = result.ptr;
        }
    }
    size_t pos = 0x800;
    for (size_t i = 0; i < data.images.size(); ++i) {
        const size_t off = i * 4;
        const uint32_t size = word(8 + off), padded = word(0x20 + off), type = word(0x38 + off);
        const uint32_t w = word(0x50 + off), h = word(0x68 + off);
        const uint32_t lw = word(0xb0 + off), lh = word(0xc8 + off);
        if (lw > 10 || lh > 10 || lw < 4 || lh < 4 || w != (1u << lw) || h != (1u << lh) ||
            padded > block.size() - pos || size > padded) return false;
        auto& image = data.images[i];
        const auto bytes = block.subspan(pos, size);
        pos += padded;
        if (type == MMI::TT_T8 || (type == MMI::TT_T4 && word(0x80 + off) == 4)) {
            const uint32_t pixels = type == MMI::TT_T8 ? w * h : w * h / 2;
            if (size != pixels + (type == MMI::TT_T8 ? 1024 : 128)) return false;
            MMI::PakTexture rec;
            rec.packed = type << 8 | 1 << 16 | lw << 20 | lh << 24;
            rec.preswizzled = 1;
            rec.sizes[0] = uint16_t(pixels / 256);
            auto texture = MMI::CreatePS2Texture(rec, bytes.data(), bytes.size());
            if (!texture.error.empty()) return false;
            auto decoded = MMI::DecodeTexture(texture.tex);
            if (!decoded.error.empty() || decoded.levels.empty()) return false;
            image.width = decoded.levels.front().width;  // an asset override's own size
            image.height = decoded.levels.front().height;
            image.levels.push_back(std::move(decoded.levels.front().rgba));
        } else {
            if (type != 12 && type != 15 && type != 6 && type != 4) return false;
            const auto packed = 0x10029u | type << 8 | lw << 20 | lh << 24;
            if (!pc::decodeImage(bytes, packed, image, type < 12)) return false;
        }
    }
    out = std::move(data);
    return true;
}
}  // namespace fsw
