#include "main/pakview.h"

#include <cstring>

#include "main/fswfile.h"
#include "interface/crc.h"
#include "assets/overrides.h"
#include "assets/trace.h"

namespace fsw {
namespace {
uint32_t rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
constexpr size_t kHeaderSize = 0x800;
constexpr size_t kTextureSize = 0x20, kSurfaceSize = 0xc0, kFontSize = 0x1990;
}  // namespace

bool PakView::Load(std::vector<uint8_t> pak) {
    m_surfaceNames.clear();
    m_pc.reset();
    m_pak = std::move(pak);
    std::vector<uint8_t>().swap(m_texBlock);
    m_main = m_tex = nullptr;
    m_mainSize = m_texSize = 0;
    if (m_pak.size() < kHeaderSize) {
        m_error = "shorter than the header";
        return false;
    }
    if (Header(0) == 3 && (Header(4) == 0x1e0 || (Header(4) == 0x1d4 && Header(0x10) == 20))) {
        if (!m_pc.emplace().load(m_pak)) {
            m_pc.reset();
            m_error = "invalid PC WldHeader or tables";
            return false;
        }
        m_main = m_pc->main().data();
        m_mainSize = m_pc->main().size();
        m_tex = m_pc->textures().data();
        m_texSize = m_pc->textures().size();
        m_error.clear();
        return true;
    }
    const uint64_t base = Header(0x8) ? Header(0x8) : kHeaderSize;
    const uint64_t mainOff = base + Header(0x1c8), mainSize = Header(0x178), texSize = Header(0x174);
    if (mainOff + mainSize + texSize > m_pak.size()) {
        m_error = "blocks outside the file";
        return false;
    }
    m_main = m_pak.data() + mainOff;
    m_mainSize = size_t(mainSize);
    m_tex = m_main + mainSize;
    m_texSize = size_t(texSize);
    m_error.clear();
    return true;
}

bool PakView::LoadPcBorrowedHead(std::span<const uint8_t> head, std::vector<uint8_t> textures) {
    m_surfaceNames.clear();
    m_pc.reset();
    std::vector<uint8_t>().swap(m_pak);
    m_texBlock = std::move(textures);
    m_main = m_tex = nullptr;
    m_mainSize = m_texSize = 0;
    if (!m_pc.emplace().load(head, m_texBlock)) {
        m_pc.reset();
        m_error = "invalid PC WldHeader or tables";
        return false;
    }
    m_main = m_pc->main().data();
    m_mainSize = m_pc->main().size();
    m_tex = m_pc->textures().data();
    m_texSize = m_pc->textures().size();
    m_error.clear();
    return true;
}

bool PakView::LoadPcMain(std::span<const uint8_t> head, size_t remaining) {
    *this = {};
    if (!m_pc.emplace().loadMain(head, remaining)) {
        m_pc.reset();
        m_error = "invalid PC WldHeader or tables";
        return false;
    }
    m_main = m_pc->main().data();
    m_mainSize = m_pc->main().size();
    return true;
}

void PakView::ReleaseTextureBlock() {
    if (!m_pc || m_texBlock.empty()) return;  // (a pak read whole keeps its texture block until KeepSurfaceNames)
    m_pc->releaseTextures();
    m_tex = nullptr;
    m_texSize = 0;
    std::vector<uint8_t>().swap(m_texBlock);
}

uint32_t PakView::Header(int offset) const {
    if (m_pc) return 0;  // PS2 header fields have no meaning in the PC view
    return (offset >= 0 && size_t(offset) + 4 <= m_pak.size() && size_t(offset) + 4 <= kHeaderSize) ? rd32(m_pak.data() + offset) : 0;
}

const uint8_t* PakView::MainAt(uint32_t off, size_t bytes) const {
    return (m_main && uint64_t(off) + bytes <= m_mainSize) ? m_main + off : nullptr;
}

int PakView::TextureCount() const {
    if (m_pc) return int(m_pc->count(pc::Pak::Texture));
    return MainAt(Header(0x88), size_t(Header(0x100)) * kTextureSize) ? int(Header(0x100)) : 0; }

MMI::PakTexture PakView::Texture(int i) const {
    const uint8_t* p = MainAt(Header(0x88) + uint32_t(i) * kTextureSize, kTextureSize);
    return p ? MMI::PakTexture::Read(p) : MMI::PakTexture{};
}

int PakView::SurfaceCount() const {
    if (m_pc) return int(m_pc->count(pc::Pak::Surface));
    return MainAt(Header(0xa4), size_t(Header(0x11c)) * kSurfaceSize) ? int(Header(0x11c)) : 0; }

int PakView::SurfaceTexture(int surface) const {
    if (m_pc) return m_pc->surfaceTexture(surface);
    if (surface < 0 || surface >= SurfaceCount()) return -1;
    const uint32_t tex = rd32(m_main + Header(0xa4) + uint32_t(surface) * kSurfaceSize + 0x58);
    if (tex < Header(0x88)) return -1;
    const uint32_t idx = (tex - Header(0x88)) / kTextureSize;
    return ((tex - Header(0x88)) % kTextureSize == 0 && int(idx) < TextureCount()) ? int(idx) : -1;
}

void PakView::KeepSurfaceNames() {
    if (!m_pc && m_pak.empty()) return;
    // Preserve the original first-match order, including duplicate names.
    if (m_pc) {
        for (uint32_t i = 0; i < m_pc->count(pc::Pak::NamedTexture); ++i) {
            auto entry = m_pc->record(pc::Pak::NamedTexture, i);
            if (entry.size() >= 8)
                m_surfaceNames.emplace_back(rd32(entry.data()), m_pc->indexOf(pc::Pak::Surface, rd32(entry.data() + 4)));
        }
    } else {
        const uint32_t n = Header(0x168), base = Header(0xa4);
        const uint8_t* names = MainAt(Header(0xf0), size_t(n) * 8);
        for (uint32_t i = 0; names && i < n; ++i) {
            const auto offset = rd32(names + i * 8 + 4);
            const auto index = (offset - base) / kSurfaceSize;
            const bool valid = offset >= base && (offset - base) % kSurfaceSize == 0 && index < size_t(SurfaceCount());
            m_surfaceNames.emplace_back(rd32(names + i * 8), valid ? int(index) : -1);
        }
    }
    m_pc.reset();
    m_main = m_tex = nullptr;
    m_mainSize = m_texSize = 0;
    std::vector<uint8_t>().swap(m_pak);
    std::vector<uint8_t>().swap(m_texBlock);
}

int PakView::FindSurfaceById(uint32_t id) const {
    for (auto [name, surface] : m_surfaceNames)
        if (name == id) return surface;
    if (m_pc) return m_pc->findSurface(id);
    const uint32_t n = Header(0x168);
    const uint8_t* t = MainAt(Header(0xf0), size_t(n) * 8);
    if (!t) return -1;
    for (uint32_t i = 0; i < n; ++i) {
        if (rd32(t + i * 8) != id) continue;
        const uint32_t s = rd32(t + i * 8 + 4);
        if (s < Header(0xa4) || (s - Header(0xa4)) % kSurfaceSize) return -1;
        const int idx = int((s - Header(0xa4)) / kSurfaceSize);
        return idx < SurfaceCount() ? idx : -1;
    }
    return -1;
}

int PakView::FindSurface(const char* name) const {
    if (!name) return -1;
    char buf[128];
    std::strncpy(buf, name, sizeof buf - 5);
    buf[sizeof buf - 5] = 0;
    if (char* dot = std::strrchr(buf, '.')) *dot = 0;
    int s = FindSurfaceById(CalcStrCRC(buf));
    if (s < 0) {
        std::strcat(buf, ".dds");
        s = FindSurfaceById(CalcStrCRC(buf));
    }
    if (s < 0) s = FindSurfaceById(CalcStrCRC(name));
    FSW_ASSET_TRACE("surfacename", CalcStrCRC(name), uint32_t(s), name);
    return s;
}

int PakView::FontCount() const {
    if (m_pc) return int(m_pc->count(pc::Pak::BitmapFont));
    return MainAt(Header(0xe8), size_t(Header(0x160)) * kFontSize) ? int(Header(0x160)) : 0; }

const uint8_t* PakView::Font(int i) const {
    return (!m_pc && i >= 0 && i < FontCount()) ? m_main + Header(0xe8) + size_t(i) * kFontSize : nullptr;
}

bool PakView::FindMemFile(const char* name, const uint8_t** data, size_t* size) const {
    const uint32_t crc = CalcStrCRC(name);
    if (m_pc) {
        for (const auto& files : m_pc->fileSystems()) {
            for (const auto& file : files) {
                if (file.crc != crc) continue;
                *data = file.data.data();
                *size = file.data.size();
                fsw::assets::ReplaceMemFile(crc, data, size);  // notes/ASSETS.md section 3
                return true;
            }
        }
        return false;
    }
    for (int h : {0x194, 0x198}) {
        const uint8_t* fs = MainAt(Header(h), 4);
        if (!fs) continue;
        const uint32_t n = rd32(fs);
        const uint8_t* e = MainAt(Header(h) + 4, size_t(n) * 12);
        if (!e) continue;
        for (uint32_t i = 0; i < n; ++i, e += 12) {
            if (rd32(e) != crc) continue;
            const uint8_t* p = MainAt(rd32(e + 8), rd32(e + 4));
            if (!p) return false;
            *data = p;
            *size = rd32(e + 4);
            fsw::assets::ReplaceMemFile(crc, data, size);  // notes/ASSETS.md section 3
            return true;
        }
    }
    return false;
}

std::vector<uint8_t> ReadFSWFile(const char* path) {
    std::vector<uint8_t> out;
    FSWFILE f;
    if (!f.Open(path, "rb")) return out;
    const int size = f.GetFileSize();
    if (size <= 0) return out;
    out.resize(size_t(size));
    if (f.Read(out.data(), size) != size || f.Failed()) out.clear();
    return out;
}

std::vector<std::string> ListFSWPaks() {
    std::vector<std::string> out;
    FindFSWFile("Shell.pak");  // opens FSW.BLT and its name list
    if (!MMI::FSW_Ptr) return out;
    const auto* names = static_cast<const MMI::BOLTVarStrings*>(MMI::GetBOLTMember(MMI::FSW_Ptr, 0));
    if (!names) return out;
    for (int i = 0; i < names->count; ++i) {
        const std::string n = names->str[i];
        if (n.size() > 4 && (n.compare(n.size() - 4, 4, ".pak") == 0 || n.compare(n.size() - 4, 4, ".PAK") == 0)) out.push_back(n);
    }
    return out;
}

}  // namespace fsw
