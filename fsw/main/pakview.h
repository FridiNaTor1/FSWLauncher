#pragma once
// A read-only view of a level .pak (C:/FSW/FSW/Main/LoadPAK.cpp, SLES_531.14) for the renderer: its texture,
// surface, font and memory-file tables. The level loader proper (LoadLevel 0x16bbe0 / LoadWLD 0x16c510: relocating
// the .ptr list, constructing every object table, FUN_0016b0f0) is the level task's; this reads the same tables
// without relocating, so every pointer field is an offset into the main block.
//
// Layout (LoadWLD): a 0x800-byte header (WldHeader, copied to 0x7150b0); the data starts at header+0x08 (the map
// zoom part; 0 = right after the header); the main block at that + header+0x1c8, header+0x178 bytes long, and the
// texture block right after it, header+0x174 bytes (FUN_0016b078 hands it to CreatePS2Texture).
//   header+0x88 _Texture table (0x20 each), count +0x100        header+0xa4 XBSurface table (0xc0), count +0x11c
//   header+0xe8 Font table (0x1990 each, Font::Init),  count +0x160
//   header+0xf0 surface name table {CalcStrID(name without extension), XBSurface*}, count +0x168 (XBVideo::AddSurface)
//   header+0x194, +0x198 MemFileSystem {int count; {CalcStrCRC(name), size, data*}[count]} (ZeroFile::AddMemFiles)
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "import/ps2/texture.h"
#include "import/pc/pak.h"
#include <optional>

namespace fsw {

class PakView {
public:
    // Takes the whole .pak file. False (and Error()) when the header's blocks do not fit.
    bool Load(std::vector<uint8_t> pak);
    // The level owns the PC / Xbox header and main block until FreeLevel.
    // The view owns the shorter-lived texture block until ReleaseTextureBlock.
    bool LoadPcBorrowedHead(std::span<const uint8_t> head, std::vector<uint8_t> textures);
    // Borrow just the header and main block, with the remaining file length for validation.
    bool LoadPcMain(std::span<const uint8_t> head, size_t remaining);
    void ReleaseTextureBlock();
    // After mission import only the UI surface lookup remains available.
    // Invalidates all borrowed file, texture, main-block and platform views.
    void KeepSurfaceNames();
    const std::string& Error() const { return m_error; }

    uint32_t Header(int offset) const;  // WldHeader word
    const uint8_t* Main() const { return m_main; }
    size_t MainSize() const { return m_mainSize; }
    const uint8_t* TextureBlock() const { return m_tex; }
    size_t TextureBlockSize() const { return m_texSize; }

    std::span<const uint8_t> MapZoomBlock() const {
        const auto bytes = m_pc ? m_pc->file() : std::span(m_pak);
        return bytes.size() < 0x800 ? std::span<const uint8_t>{} : bytes.subspan(0x800);
    }
    const pc::Pak* Pc() const { return m_pc ? &*m_pc : nullptr; }
    int TextureCount() const;
    MMI::PakTexture Texture(int i) const;
    // Index of the _Texture an XBSurface uses (XBSurface+0x58), -1 if none
    int SurfaceTexture(int surface) const;
    int SurfaceCount() const;
    // XBVideo::UseSurface 0x403770 by name: the name without its extension, then with ".dds", then as given.
    // Returns the surface index (into the XBSurface table) or -1. (The original's last resort, the default surface
    // XBVideo+0x67cc, is the caller's.)
    int FindSurface(const char* name) const;
    int FindSurfaceById(uint32_t id) const;  // XBVideo::UseSurface(unsigned) / the name table

    int FontCount() const;
    const uint8_t* Font(int i) const;  // the 0x1990-byte Font record

    // MemFileSystem::Find 0x420c18 over both memory-file systems of the pak, by CalcStrCRC(name)
    bool FindMemFile(const char* name, const uint8_t** data, size_t* size) const;

private:
    const uint8_t* MainAt(uint32_t off, size_t bytes) const;
    std::vector<std::pair<uint32_t, int>> m_surfaceNames;
    std::vector<uint8_t> m_pak, m_texBlock;
    std::optional<pc::Pak> m_pc;
    const uint8_t* m_main = nullptr;
    size_t m_mainSize = 0;
    const uint8_t* m_tex = nullptr;
    size_t m_texSize = 0;
    std::string m_error;
};

// Reads a whole game file through FSWFILE (FSW.BLT member or plain file). Empty if missing.
std::vector<uint8_t> ReadFSWFile(const char* path);
// The names of every .pak in FSW.BLT's name list (member 0), in archive order (Shell.pak first).
std::vector<std::string> ListFSWPaks();

}  // namespace fsw
