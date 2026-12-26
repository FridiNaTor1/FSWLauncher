#include "import/wld.h"

#include <algorithm>
#include <cstring>
#include <functional>

#ifndef __vita__  // (the launcher has unpacked everything)
#include <zlib.h>
#endif

#include "import/canonical.h"
#include "import/level.h"
#include "interface/crc.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
bool Fail(std::string* error, std::string what) {
    if (error) *error = std::move(what);
    return false;
}
std::string Hex(uint32_t v) {
    char text[16];
    std::snprintf(text, sizeof text, "0x%08x", v);
    return text;
}
constexpr uint64_t kMaxBlock = 256u << 20;  // far over the 28 MB of the biggest level; a damaged header stops here
constexpr const char* kTypeNames[OBJ_TYPE_COUNT] = {
    "RAW_DATA", "TEXTURE", "VERTEX_BUFFER", "INDEX_BUFFER", "ZERO_MESH", "ZERO_SKIN_MESH", "ZERO_SKIN_MESH_PC",
    "ZERO_PALETTE_MESH", "ZERO_PALETTE_MESH_EXTENTS", "ZERO_RENDER_DESCRIPTOR", "RENDER_COOKIE", "SURFACE", "MATERIAL",
    "SCROLLING_MATERIAL", "ZERO_OBJECT", "CGAME_OBJECT", "CLOD_OBJECT", "CVOXEL_OBJECT", "CWINDOWS", "HK_RB_DESCRIPTOR",
    "HK_PR_DESCRIPTOR", "HK_CS_DESCRIPTOR", "LIGHT_DESCRIPTOR", "PSE_STATE", "PSE_DESCRIPTOR", "ANIMATION_SET",
    "SOUND_BANK", "WAVE_BANK", "FONT", "NAMED_MESH", "NAMED_TEXTURE", "DYNAMIC_CELL_DESCRIPTOR",
    "STATIC_PROP_DESCRIPTOR"};
// The sizes of the original's classes in the file (0: the table is empty in every pak). The PC version's
// skins are ZeroSkinMesh with two more dwords.
constexpr uint32_t kTypeSizes[OBJ_TYPE_COUNT] = {
    0, 0x14, 0x30, 0xc, 0x40, 0x50, 0x58, 0x74, 0x1c, 0x2c, 0x4c, 0xc4, 0x11c, 0x128, 0xd0, 0xf0, 0x100,
    0xf0, 0x100, 0x60, 0x70, 0x98, 0x24, 0x74, 0xb4, 0x18, 0xc, 0, 4, 8, 8, 0xc, 0x2c};
uint32_t Align(uint64_t v) { return uint32_t((v + WldPak::kSector - 1) & ~uint64_t(WldPak::kSector - 1)); }
}  // namespace

const char* TypeName(TObjType type) { return type >= 0 && type < OBJ_TYPE_COUNT ? kTypeNames[type] : "?"; }

#ifdef __vita__
bool Inflate(Bytes, std::span<uint8_t>, size_t*) { return false; }
#else
bool Inflate(Bytes packed, std::span<uint8_t> out, size_t* used) {
    z_stream z{};
    if (inflateInit(&z) != Z_OK) return false;
    z.next_in = const_cast<Bytef*>(packed.data());
    z.avail_in = uInt(packed.size());
    z.next_out = out.data();
    z.avail_out = uInt(out.size());
    const int result = inflate(&z, Z_FINISH);
    const bool ok = result == Z_STREAM_END && z.total_out == out.size();
    if (used) *used = z.total_in;
    inflateEnd(&z);
    return ok;
}
#endif

bool MainTex::load(Bytes file, std::string* error) {
    m_entries.clear();
    m_file = file;
    if (file.size() < 16 || U32(file, 0) != 2) return Fail(error, "main.tex: not a version 2 texture file");
    if (CalcCRC(file.data() + 4, 4) != U32(file, 8)) return Fail(error, "main.tex: the entry count is damaged");
    const uint64_t count = U32(file, 4);
    if (!Fits(file, 16, count * 20)) return Fail(error, "main.tex: the table is cut off");
    if (CalcCRC(file.data() + 16, size_t(count) * 20) != U32(file, 12)) return Fail(error, "main.tex: the table is damaged");
    m_entries.reserve(size_t(count));
    for (uint32_t i = 0; i < count; ++i) {
        const size_t e = 16 + size_t(i) * 20;
        const Entry entry{U32(file, e), U32(file, e + 4), U32(file, e + 8), U32(file, e + 12), U32(file, e + 16)};
        if (!Fits(file, entry.offset, entry.zipSize) || entry.size > kMaxBlock) {
            m_entries.clear();
            return Fail(error, "main.tex: entry " + std::to_string(i) + " lies outside the file");
        }
        m_entries.push_back(entry);
    }
    std::sort(m_entries.begin(), m_entries.end(), [](const Entry& a, const Entry& b) {
        return a.crc != b.crc ? a.crc < b.crc : a.size < b.size;
    });
    return true;
}

const MainTex::Entry* MainTex::find(uint32_t size, uint32_t crc) const {
    auto it = std::lower_bound(m_entries.begin(), m_entries.end(), Entry{size, crc, 0, 0, 0},
        [](const Entry& a, const Entry& b) { return a.crc != b.crc ? a.crc < b.crc : a.size < b.size; });
    return it != m_entries.end() && it->crc == crc && it->size == size ? &*it : nullptr;
}

bool MainTex::read(const Entry& e, std::span<uint8_t> out) const {
    const Bytes packed = Sub(m_file, e.offset, e.zipSize);
    return packed.size() == e.zipSize && out.size() == e.size && CalcCRC(packed.data(), packed.size()) == e.zipCrc &&
           Inflate(packed, out);
}

bool WldPak::files(uint32_t at, std::vector<File>& out) const {
    if (!Fits(m_sys, at, 4)) return false;
    const uint32_t n = U32(m_sys, at);
    if (n > 65536 || !Fits(m_sys, uint64_t(at) + 4, uint64_t(n) * 12)) return false;
    for (uint32_t i = 0; i < n; ++i) {
        const size_t e = at + 4 + size_t(i) * 12;  // FileEntry {CRC name, int size, char* data}
        const uint32_t size = U32(m_sys, e + 4), data = U32(m_sys, e + 8);
        if (!Fits(m_sys, data, size)) return false;
        out.push_back({U32(m_sys, e), Bytes(m_sys).subspan(data, size)});
    }
    return true;
}

bool WldPak::names(uint32_t count, size_t at) {
    for (uint32_t i = 0; i < count; ++i) {
        const auto* end = at < m_sys.size() ? std::memchr(m_sys.data() + at, 0, m_sys.size() - at) : nullptr;
        if (!end) return false;
        const auto* begin = reinterpret_cast<const char*>(m_sys.data() + at);
        m_names.emplace_back(begin, static_cast<const char*>(end) - begin);
        at += m_names.back().size() + 1;
    }
    return true;
}

bool WldPak::load(Bytes file, std::string* error) {
    if (!read(file, error)) return false;
    MakeCanonical(*this);
    return true;
}

bool WldPak::read(Bytes file, std::string* error) {
    *this = {};
    auto fail = [&](std::string what) {
        *this = {};
        return Fail(error, std::move(what));
    };
    if (file.size() >= kSector && U32(file, 0) == kVersion && U32(file, 4) == kPs2HeaderSize) return loadPs2(file, error);
    if (file.size() < kSector || U32(file, 0) != kVersion || U32(file, 4) != kHeaderSize)
        return fail("not a version 12 Ten Hammers level pak");
    if (CalcCRC(file.data(), 0x228) != U32(file, 0x228)) return fail("the header is damaged");
    m_crc = U32(file, 0x228);
    const uint32_t physSize = U32(file, 0x198), physZip = U32(file, 0x19c), sysSize = U32(file, 0x1a4), sysZip = U32(file, 0x1a8);
    // The PC version's vertices for software skinning: the first bytes of the physical block, 0 on Xbox.
    if (U32(file, 8) || U32(file, 0x1a0) > physSize) return fail("a data offset or an impossible skin block");
    if (sysSize > kMaxBlock || physSize > kMaxBlock || sysSize < 4) return fail("impossible block sizes");

    m_sys.resize(sysSize);
    m_phys.resize(physSize);
    auto block = [&](uint64_t at, uint32_t zip, std::vector<uint8_t>& out) {
        const Bytes in = Sub(file, at, sysZip ? zip : out.size());
        if (in.size() != (sysZip ? zip : out.size())) return false;
        if (sysZip) return Inflate(in, out);
        std::copy(in.begin(), in.end(), out.begin());
        return true;
    };
    if (!block(kSector, sysZip, m_sys)) return fail("the system block is cut off or damaged");
    if (!block(uint64_t(kSector) + Align(sysZip ? sysZip : sysSize), physZip, m_phys))
        return fail("the physical block is cut off or damaged");

    for (int i = 0; i < OBJ_TYPE_COUNT; ++i) {
        auto& t = m_tables[i];
        t = {U32(file, 0xc + 4 * i), U32(file, 0x90 + 4 * i), U32(file, 0x114 + 4 * i)};
        if (!t.count) continue;
        if (t.size != kTypeSizes[i]) return fail(std::string(kTypeNames[i]) + " records of an unknown size " + std::to_string(t.size));
        if (!Fits(m_sys, t.offset, uint64_t(t.count) * t.size)) return fail(std::string(kTypeNames[i]) + " table outside the system block");
    }

    // A PC pak in the Xbox shape: its skins in the skin table, its vertices' place (+0x28 there) where Xbox has it.
    if (auto &skins = m_tables[ZERO_SKIN_MESH], &pc = m_tables[ZERO_SKIN_MESH_PC]; pc.count) {
        if (skins.count) return fail("skins of two platforms in one pak");
        std::swap(skins, pc);
        m_pc = true;
        for (uint32_t i = 0; i < count(VERTEX_BUFFER); ++i) {
            uint8_t* vb = m_sys.data() + m_tables[VERTEX_BUFFER].offset + size_t(i) * m_tables[VERTEX_BUFFER].size;
            std::memcpy(vb + 0x20, vb + 0x28, 4);
        }
    }

    m_pointer.assign(m_sys.size(), false);
    const uint32_t fixups = U32(file, 0x220), fixupAt = U32(file, 0x224);
    if (!Fits(m_sys, fixupAt, uint64_t(fixups) * 4)) return fail("the fixup table lies outside the system block");
    for (uint32_t i = 0; i < fixups; ++i) {
        const uint32_t at = U32(m_sys, fixupAt + size_t(i) * 4);
        if (!Fits(m_sys, at, 4) || U32(m_sys, at) >= m_sys.size()) return fail("fixup " + std::to_string(i) + " is out of range");
        m_pointer[at] = true;
    }

    if (!names(U32(file, 0x1ac), U32(file, 0x1b0))) return fail("the name list runs out of the system block");
    m_dsp = this->at(U32(file, 0x1b8), U32(file, 0x1b4));
    m_havok = this->at(U32(file, 0x1c0), U32(file, 0x1bc));
    if (m_dsp.size() != U32(file, 0x1b4) || m_havok.size() != U32(file, 0x1bc)) return fail("the Havok or DSP data lies outside the system block");
    m_tempAt = U32(file, 0x1c4);
    if (!files(m_tempAt, m_temp) || !files(U32(file, 0x1c8), m_mem)) return fail("a packed file lies outside the system block");
    std::memcpy(&m_light, file.data() + 0x1cc, sizeof m_light);
    static_assert(sizeof(WldLight) == 0x214 - 0x1cc);
    m_vo = U32(file, 0x214);
    m_movie = U32(file, 0x218);
    m_ui = U32(file, 0x21c);
    if (m_vo >= m_sys.size() || m_movie >= m_sys.size() || m_ui >= m_sys.size()) return fail("a text table lies outside the system block");
    dropStandIns();
    return true;
}

uint8_t* WldPak::materialRecord(uint32_t material) {
    const TObjType type = material < count(MATERIAL) ? MATERIAL : SCROLLING_MATERIAL;
    return &m_sys[m_tables[type].offset + size_t(type == MATERIAL ? material : material - count(MATERIAL)) * m_tables[type].size];
}

// A material without the picture of stage k, and without the attributes that ask for it
void WldPak::dropPicture(uint32_t material, MaterialDesc& m, int k, uint32_t attributes) {
    uint8_t* at = materialRecord(material);
    m.attribFlags &= ~attributes;
    --m.textureCount;
    for (int n = k; n < m.textureCount; ++n) {
        m.textures[size_t(n)] = m.textures[size_t(n) + 1];
        std::memcpy(at + 0x50 + 4 * n, at + 0x54 + 4 * n, 4);
    }
    std::memcpy(at + 0x9c, &m.attribFlags, 4);
    std::memcpy(at + 0xa4, &m.textureCount, 4);
}

// Where a picture was missing, the makers' tools put one of red question marks. No material has it: such a stage is
// left out, and water has its waves there.
void WldPak::dropStandIns() {
    const uint32_t name = CalcLowerCRC(kStandIn);
    const auto missing = [&](int surface) { return surface >= 0 && U32(record(SURFACE, uint32_t(surface)), 0xc) == name; };
    bool any = false;
    for (uint32_t i = 0; i < count(SURFACE); ++i) any = any || missing(int(i));
    std::vector<MaterialDesc> materials;
    if (!any || !ReadMaterials(*this, materials)) return;
    for (uint32_t i = 0; i < materials.size(); ++i) {
        MaterialDesc& m = materials[i];
        for (int k = m.textureCount - 1; k >= 0; --k) {
            if (!missing(m.textures[size_t(k)])) continue;
            if (m.isWater() && i < count(MATERIAL)) {
                const int waves = m.normalMap();
                if (waves < 0 || missing(m.textures[size_t(waves)])) continue;
                const uint32_t surface = m_tables[SURFACE].offset + uint32_t(m.textures[size_t(waves)]) * m_tables[SURFACE].size;
                std::memcpy(&m_sys[m_tables[MATERIAL].offset + size_t(i) * m_tables[MATERIAL].size + 0x50 + 4 * size_t(k)], &surface, 4);
            } else if (k == m.normalMap()) dropPicture(i, m, k, 0x80);
            else if (k == 1 && m.attribFlags & 0x20) dropPicture(i, m, k, 0x20);
        }
    }
}

bool WldPak::needsMainTex() const {
    for (uint32_t i = 0; i < count(TEXTURE); ++i)
        if (U32(record(TEXTURE, i), 0) & 1) return true;
    return false;
}

bool WldPak::loadTextures(const MainTex& shared, std::string* error) {
    // LoadTextures 0x69c960 walks main.tex once and fills every texture whose first eight bytes name the entry.
    for (uint32_t i = 0; i < count(TEXTURE); ++i) {
        const Bytes t = record(TEXTURE, i);
        if (!(U32(t, 0) & 1)) continue;
        const uint32_t at = U32(t, 4);
        if (!Fits(m_phys, at, 8)) return Fail(error, "texture " + std::to_string(i) + " lies outside the physical block");
        const uint32_t size = U32(m_phys, at), crc = U32(m_phys, at + 4);
        const auto* e = shared.find(size, crc);
        if (!e) return Fail(error, "texture " + std::to_string(i) + " (" + Hex(crc) + ") is not in main.tex");
        if (!Fits(m_phys, at, size) || !shared.read(*e, std::span(m_phys).subspan(at, size)))
            return Fail(error, "texture " + std::to_string(i) + " (" + Hex(crc) + ") is damaged in main.tex");
        // the record now says its texels are here (the original clears the bit the same way)
        m_sys[m_tables[TEXTURE].offset + size_t(i) * 0x14] &= 0xfe;
    }
    return true;
}

Bytes WldPak::record(TObjType type, uint32_t index) const {
    const auto& t = m_tables[type];
    return index < t.count ? Bytes(m_sys).subspan(t.offset + size_t(index) * t.size, t.size) : Bytes{};
}

int WldPak::indexOf(TObjType type, uint32_t offset) const {
    const auto& t = m_tables[type];
    if (!t.count || offset < t.offset || (offset - t.offset) % t.size) return -1;
    const uint32_t index = (offset - t.offset) / t.size;
    return index < t.count ? int(index) : -1;
}

const WldPak::File* WldPak::findFile(uint32_t crc) const {
    for (const auto* list : {&m_mem, &m_temp})
        for (const auto& f : *list)
            if (f.crc == crc) return &f;
    return nullptr;
}
void WldPak::setFile(uint32_t crc, std::vector<uint8_t> data) {
    const Bytes made = m_made.emplace_back(std::move(data));
    for (auto* list : {&m_mem, &m_temp})
        for (auto& f : *list)
            if (f.crc == crc) f.data = made;
}

void WldPak::grow(size_t size) {
    const uint8_t* from = m_sys.data();
    const size_t before = m_sys.size();
    m_sys.reserve(std::max(size, size > m_sys.capacity() ? size + size / 8 : 0));
    const uint8_t* to = m_sys.data();
    const auto move = [&](Bytes& b) {
        if (!b.empty() && !std::less<>()(b.data(), from) && std::less<>()(b.data(), from + before)) b = {to + (b.data() - from), b.size()};
    };
    if (to != from) {
        for (auto* list : {&m_temp, &m_mem})
            for (File& f : *list) move(f.data);
        for (auto& n : m_names) n = {reinterpret_cast<const char*>(to) + (reinterpret_cast<const uint8_t*>(n.data()) - from), n.size()};
        move(m_havok), move(m_dsp);
    }
    m_sys.resize(size);
    m_pointer.resize(size);
}
uint32_t WldPak::append(Bytes data) {
    const size_t at = (m_sys.size() + 15) & ~size_t(15);
    grow(at + data.size());
    if (!data.empty()) std::memcpy(&m_sys[at], data.data(), data.size());
    return uint32_t(at);
}
void WldPak::write(uint32_t at, uint32_t value, bool pointer) {
    std::memcpy(&m_sys[at], &value, 4);
    m_pointer[at] = pointer;
}
void WldPak::write(uint32_t at, Bytes data) {
    std::copy(data.begin(), data.end(), m_sys.begin() + at);
    std::fill_n(m_pointer.begin() + at, data.size(), false);
}
void WldPak::drop(uint32_t at, uint32_t size) {
    m_unused.push_back({at, size});
    std::fill_n(m_pointer.begin() + at, size, false);
}
void WldPak::growTable(TObjType type, uint32_t extra) {
    if (!extra) return;
    Table& t = m_tables[type];
    if (!t.size) t.size = kTypeSizes[type];
    const uint32_t size = t.count * t.size, from = t.offset, to = append({});
    grow(to + size + size_t(extra) * t.size);
    std::copy_n(m_sys.begin() + from, size, m_sys.begin() + to);
    std::copy_n(m_pointer.begin() + from, size, m_pointer.begin() + to);
    drop(from, size);
    for (uint32_t at = 0; at + 4 <= m_sys.size(); ++at)
        if (m_pointer[at])
            if (const uint32_t v = U32(m_sys, at); v - from < size) write(at, v - from + to, true);
    t.offset = to, t.count += extra;
}
void WldPak::newTable(TObjType type, uint32_t size, Bytes records, std::initializer_list<uint32_t> pointers) {
    Table& t = m_tables[type];
    drop(t.offset, t.count * t.size);
    t = {size, append(records), uint32_t(records.size() / size)};
    for (uint32_t i = 0; i < t.count; ++i)
        for (const uint32_t p : pointers) m_pointer[t.offset + i * size + p] = U32(m_sys, t.offset + i * size + p) != 0;
}
void WldPak::setCollision(Bytes havokData) {
    if (!m_havok.empty()) drop(uint32_t(m_havok.data() - m_sys.data()), uint32_t(m_havok.size()));
    const uint32_t at = append(havokData);
    m_havok = Bytes(m_sys).subspan(at, havokData.size());
    m_noTrees = true;
}
const WldPak::File* WldPak::findFile(std::string_view name) const { return findFile(CalcLowerCRC(static_cast<const void*>(name.data()), name.size())); }

int WldPak::findSurface(uint32_t nameCrc) const {
    for (uint32_t i = 0; i < count(NAMED_TEXTURE); ++i) {
        const Bytes n = record(NAMED_TEXTURE, i);
        if (U32(n, 0) == nameCrc) return indexOf(SURFACE, U32(n, 4));
    }
    return -1;
}

int WldPak::surfaceTexture(uint32_t surface) const {
    const Bytes s = record(SURFACE, surface);  // XBSurface +0x5c _pTexture[2]
    return s.empty() ? -1 : indexOf(TEXTURE, U32(s, 0x5c));
}

bool WldPak::textureInfo(uint32_t index, uint32_t* packed, Bytes* data) const {
    const Bytes t = record(TEXTURE, index);
    if (t.empty() || (U32(t, 0) & 1) || U32(t, 4) >= m_phys.size()) return false;
    *packed = U32(t, 12);
    *data = Bytes(m_phys).subspan(U32(t, 4));
    return true;
}

bool WldPak::decodeTexture(uint32_t index, fsw::render::TextureImage& out) const {
    uint32_t packed = 0;
    Bytes data;
    return textureInfo(index, &packed, &data) && DecodeImage(data, packed, out, !m_pc);
}

bool WldPak::paletteTexture(uint32_t index, PaletteTexture& out) const {
    fsw::render::TextureImage image;
    if (!decodeTexture(index, image)) return false;
    out = {int(image.width), int(image.height), {}, {}};
    for (const auto& level : image.levels)
        for (uint32_t texel : level) {
            const auto at = std::lower_bound(out.palette.begin(), out.palette.end(), texel);
            if (at != out.palette.end() && *at == texel) continue;
            if (out.palette.size() == 256) return false;
            out.palette.insert(at, texel);
        }
    for (const auto& level : image.levels) {
        auto& to = out.levels.emplace_back(level.size());
        for (size_t i = 0; i < level.size(); ++i)
            to[i] = uint8_t(std::lower_bound(out.palette.begin(), out.palette.end(), level[i]) - out.palette.begin());
    }
    return true;
}

bool WldPak::decodeVolume(uint32_t index, Volume& out) const {
    uint32_t packed = 0;
    Bytes data;
    return textureInfo(index, &packed, &data) && DecodeVolume(data, packed, out, !m_pc);
}
}  // namespace fswth::import
