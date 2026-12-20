#include "import/pc/pak.h"
#include "interface/font.h"

#include <algorithm>
#include <cstring>

namespace fsw::pc {
namespace {
uint32_t word(Bytes data, size_t offset) {
    const auto* p = data.data() + offset;
    return p[0] | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
}  // namespace

Bytes Pak::resolve(uint32_t pointer, size_t bytes) const {
    if (pointer < Base || pointer - Base > m_main.size() || bytes > m_main.size() - (pointer - Base)) return {};
    return m_main.subspan(pointer - Base, bytes);
}

// LoadLevel 0x101b9030, WldHeader::operator= 0x101baf40. No .ptr sidecar.
bool Pak::load(Bytes file) { return loadBlocks(file, {}, 0, false); }
bool Pak::load(Bytes head, Bytes textures) { return loadBlocks(head, textures, textures.size(), true); }
bool Pak::loadMain(Bytes head, size_t remaining) { return loadBlocks(head, {}, remaining, true); }

uint64_t Pak::headSize(Bytes file) {
    if (file.size() < 0x800 || word(file, 0) != 3 || (word(file, 4) != 0x1d4 && word(file, 4) != 0x1e0)) return 0;
    const size_t types = 31 - size_t(word(file, 4) == 0x1d4);
    const auto tail = file.subspan(12 + 12 * types);
    const uint64_t zoom = word(file, 8) ? word(file, 8) : 0x800;
    return zoom + word(tail, 0x54) + word(tail, 0x4);
}

bool Pak::loadBlocks(Bytes file, Bytes textures, size_t remaining, bool split) {
    *this = {};
    m_file = file;
    if (file.size() < 0x800 || word(file, 0) != 3) return false;
    m_xbox = word(file, 4) == 0x1d4;
    if (!m_xbox && word(file, 4) != 0x1e0) return false;
    // Xbox omits the extra PC skin mesh slot in all three arrays.
    const size_t types = m_tables.size() - size_t(m_xbox);
    const auto tail = file.subspan(12 + 12 * types);
    const uint64_t zoom = word(file, 8) ? word(file, 8) : 0x800;
    const uint64_t start = zoom + word(tail, 0x54);
    const uint32_t mainSize = word(tail, 0x4), texSize = word(tail, 0x0);
    const uint64_t end = start + mainSize;
    if (zoom < 0x800 || end > file.size()) return false;
    if (split) {
        if (end != file.size() || remaining < texSize) return false;
        if (!textures.empty()) m_textures = textures.first(texSize);
    } else {
        if (end + texSize > file.size()) return false;
        m_textures = file.subspan(end, texSize);
    }
    m_main = file.subspan(start, mainSize);
    m_collision = mainOffset(word(tail, 0x1c));
    std::memcpy(lighting.data(), tail.data() + 0x28, sizeof lighting);
    for (size_t i = 0; i < types; ++i) {
        auto& t = m_tables[i + (m_xbox && i >= SkinMeshPC)];
        t = {word(file, 12 + (types + i) * 4), word(file, 12 + (2 * types + i) * 4), word(file, 12 + i * 4)};
        if (t.count && (!t.stride || t.count > mainSize / t.stride ||
                        resolve(t.address, t.stride * t.count).empty())) return false;
    }
    const uint32_t nameCount = word(tail, 0x8), namePtr = word(tail, 0xc);
    if (nameCount) {
        if (resolve(namePtr, nameCount).empty()) return false;
        auto names = m_main.subspan(namePtr - Base);
        for (uint32_t i = 0; i < nameCount; ++i) {
            auto end = std::find(names.begin(), names.end(), 0);
            if (end == names.end()) return false;
            const size_t n = end - names.begin();
            m_names.emplace_back(reinterpret_cast<const char*>(names.data()), n);
            names = names.subspan(n + 1);
        }
    }
    for (size_t i = 0; i < m_files.size(); ++i) {
        const auto ptr = word(tail, 0x20 + i * 4);
        if (!ptr) continue;
        const auto header = resolve(ptr, 4);
        if (header.empty()) return false;
        const auto n = word(header, 0);
        if (n > mainSize / 12) return false;
        auto entries = resolve(ptr + 4, n * 12);
        if (n && entries.empty()) return false;
        for (uint32_t j = 0; j < n; ++j, entries = entries.subspan(12)) {
            const auto length = word(entries, 4);
            auto data = resolve(word(entries, 8), length);
            if (data.size() != length) return false;
            m_files[i].push_back({word(entries, 0), data});
        }
    }
    return true;
}

Bytes Pak::record(Type type, uint32_t index) const {
    const auto& t = m_tables[type];
    return index < t.count ? resolve(t.address + index * t.stride, t.stride) : Bytes{};
}

int Pak::indexOf(Type type, uint32_t pointer) const {
    const auto& t = m_tables[type];
    if (!t.stride || pointer < t.address || (pointer - t.address) % t.stride) return -1;
    const auto index = (pointer - t.address) / t.stride;
    return index < t.count ? int(index) : -1;
}

int Pak::surfaceTexture(uint32_t surface) const {
    auto s = record(Surface, surface);
    return s.size() >= 0x60 ? indexOf(Texture, word(s, 0x5c)) : -1;
}

int Pak::findSurface(uint32_t crc) const {
    for (uint32_t i = 0; i < count(NamedTexture); ++i) {
        auto name = record(NamedTexture, i);
        if (name.size() >= 8 && word(name, 0) == crc) return indexOf(Surface, word(name, 4));
    }
    return -1;
}

// Font::Width 0x1043eb80 indexes packed 22-byte glyphs. Feed the same
// FNT2 parser as loose fonts, inserting the two alignment bytes it expects.
bool Pak::readFont(uint32_t index, Font& out) const {
    auto rec = record(BitmapFont, index);
    if (rec.size() != 0x1790 || word(rec, 0) != Font::kMagic) return false;
    std::vector<uint8_t> fnt(Font::kFileHeader + rec[4] * Font::kGlyphSize);
    std::memcpy(fnt.data(), rec.data(), Font::kFileHeader);
    size_t pos = Font::kFileHeader;
    for (int i = 0; i < 256; ++i) {
        auto* src = rec.data() + Font::kFileHeader + i * 22;
        if (!src[0] && !src[1]) continue;
        if (src[0] != i || pos == fnt.size()) return false;
        std::memcpy(fnt.data() + pos, src, 6);
        std::memcpy(fnt.data() + pos + 8, src + 6, 16);
        pos += Font::kGlyphSize;
    }
    const char* path = reinterpret_cast<const char*>(rec.data() + 0x1640);
    return pos == fnt.size() && std::memchr(path, 0, 256) && out.Read(fnt.data(), fnt.size(), path);
}

bool Pak::readVolume(uint32_t index, Volume& out) const {
    const auto t = record(Texture, index);
    if (t.size() != 20) return false;
    const uint32_t packed = word(t, 12), offset = word(t, 4);
    if ((packed & 0xfffff) != 0x10039 || offset >= m_textures.size()) return false;
    const uint32_t w = 1u << ((packed >> 20) & 15);
    const uint32_t h = 1u << ((packed >> 24) & 15);
    const uint32_t d = 1u << (packed >> 28);
    const uint64_t size = uint64_t(w) * h * d;
    if (size > m_textures.size() - offset) return false;
    out = {w, h, d, m_textures.subspan(offset, size_t(size))};
    return true;
}

bool Pak::textureData(uint32_t index, Bytes* data, uint32_t* packed) const {
    auto t = record(Texture, index);
    if (t.size() != 20) return false;
    const uint32_t offset = word(t, 4);
    if (offset >= m_textures.size()) return false;
    *data = m_textures.subspan(offset);
    *packed = word(t, 12);
    return true;
}

bool Pak::decodeTexture(uint32_t index, render::TextureImage& out) const {
    Bytes data;
    uint32_t packed = 0;
    return textureData(index, &data, &packed) && decodeImage(data, packed, out, m_xbox);
}

bool Pak::textureSize(uint32_t index, int* width, int* height) const {
    // (the record alone: a Vita pak keeps the record of a texture whose texels moved to its GXM cache)
    auto t = record(Texture, index);
    if (t.size() != 20) return false;
    const uint32_t packed = word(t, 12);
    *width = 1 << ((packed >> 20) & 15);
    *height = 1 << ((packed >> 24) & 15);
    return true;
}
}  // namespace fsw::pc
