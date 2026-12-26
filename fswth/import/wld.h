#pragma once
// A chapter / shell .pak of Ten Hammers: the "WLD" block file LoadLevel 0x69d560 (fsw/main/loadpak.cpp) maps.
//
//   +0      WldHeader (0x22c bytes, version 12), padded to 0x800
//   0x800   system block (sysZipSize != 0: one zlib stream, ReadCompressedPAK 0x69c7a0; else sysSize raw bytes)
//   then    physical block at the next 0x800 boundary (physZipSize / physSize the same way)
//
// The system block is an image of the exporter's objects: 33 tables of fixed-size records (TObjType), strings, files
// and tables. Its pointers are offsets from the block's start; `sysFixups` lists every dword that is one. The physical
// block holds texels and vertices; textures whose D3DResource word has bit 0 set carry only {size, CRC} there and get
// their texels from main.tex (LoadTextures 0x69c960, MainTex below).
#include <array>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "import/xbox/bytes.h"
#include "import/xbox/texture.h"

namespace fswth::import {
using fsw::import::xbox::Bytes;
struct Geometry;  // mesh.h

enum TObjType : int {  // the original's, without its OBJ_ prefixes
    RAW_DATA, TEXTURE, VERTEX_BUFFER, INDEX_BUFFER, ZERO_MESH, ZERO_SKIN_MESH, ZERO_SKIN_MESH_PC, ZERO_PALETTE_MESH,
    ZERO_PALETTE_MESH_EXTENTS, ZERO_RENDER_DESCRIPTOR, RENDER_COOKIE, SURFACE, MATERIAL, SCROLLING_MATERIAL,
    ZERO_OBJECT, CGAME_OBJECT, CLOD_OBJECT, CVOXEL_OBJECT, CWINDOWS, HK_RB_DESCRIPTOR, HK_PR_DESCRIPTOR,
    HK_CS_DESCRIPTOR, LIGHT_DESCRIPTOR, PSE_STATE, PSE_DESCRIPTOR, ANIMATION_SET, SOUND_BANK, WAVE_BANK, FONT,
    NAMED_MESH, NAMED_TEXTURE, DYNAMIC_CELL_DESCRIPTOR, STATIC_PROP_DESCRIPTOR, OBJ_TYPE_COUNT
};
const char* TypeName(TObjType type);

// The textures all levels share (main.tex, LoadTextures 0x69c960): u32 2, entry count, CRC of the count, CRC of the
// table, then {u32 size, CRC, offset, packed size, packed CRC} per texture; each one a zlib stream.
class MainTex {
public:
    struct Entry { uint32_t size, crc, offset, zipSize, zipCrc; };
    // Checks the header and the table; `file` must outlive the object.
    bool load(Bytes file, std::string* error = nullptr);
    const std::vector<Entry>& entries() const { return m_entries; }
    const Entry* find(uint32_t size, uint32_t crc) const;
    // Unpacks one texture into `out` (exactly entry.size bytes); false when its CRC or its stream is wrong.
    bool read(const Entry& entry, std::span<uint8_t> out) const;
private:
    Bytes m_file;
    std::vector<Entry> m_entries;  // sorted by (crc, size)
};

struct WldLight {  // ZeroColorValue (r, g, b, a), ZeroVector3
    std::array<float, 4> ambientColor, sunColor;
    std::array<float, 3> sunDirection;
    std::array<float, 4> fillerColor;
    std::array<float, 3> fillerDirection;
};

struct PaletteTexture {
    int width = 0, height = 0;
    std::vector<std::vector<uint8_t>> levels;  // row by row
    std::vector<uint32_t> palette;
};

struct MaterialDesc;

class WldPak {
public:
    static constexpr uint32_t kVersion = 12, kHeaderSize = 0x22c, kPs2HeaderSize = 0x240, kSector = 0x800;
    // Unpacks both blocks. Every table, string, file and fixup is range checked here, so the views below are valid.
    // `error` says what is wrong with a damaged file. The paks of the PC and the PS2 (ps2wld.cpp) come out in the Xbox's
    // shape: the same tables, records and texture formats.
    bool load(Bytes file, std::string* error = nullptr);
    // The same without what makes the copies equal (canonical.h): for the tools that compare them
    bool read(Bytes file, std::string* error = nullptr);
    // The pak leaves textures to main.tex. The PS2's have all of theirs.
    bool needsMainTex() const;
    // Fills in the textures the pak leaves to main.tex. False when one is missing or damaged.
    bool loadTextures(const MainTex& shared, std::string* error = nullptr);

    // A pak of the PC version: its vertices are unpacked, and its index buffers name
    // places in the physical block (mesh.cpp). Its textures are in rows, never in the Xbox's order.
    bool pc() const { return m_pc; }
    bool ps2() const { return m_ps2; }
    // Leaves out what a prepared level has elsewhere (texels, vertices, indices) and unpacks the clips: everything that
    // is left is read in place (compact.cpp). Nothing the simulation reads changes. `trees` (triangle_tree.h) take the place
    // of the original's in "level.mopp"; none: the game builds them.
    bool compact(std::string* error = nullptr, Bytes trees = {});
    bool compacted() const { return m_compact; }
    // A compact pak's tables and views; its blocks are sys() and tail().
    bool save(std::vector<uint8_t>& head) const;
    bool restore(Bytes head, std::vector<uint8_t> sys, std::vector<uint8_t> tail, std::string* error = nullptr);
    Bytes tail() const { return m_tail; }  // the temporary files
    bool shell() const { return !count(ZERO_OBJECT) && !count(ZERO_RENDER_DESCRIPTOR); }
    Bytes sys() const { return m_sys; }
    Bytes phys() const { return m_phys; }
    uint32_t count(TObjType type) const { return m_tables[type].count; }
    uint32_t stride(TObjType type) const { return m_tables[type].size; }
    uint32_t table(TObjType type) const { return m_tables[type].offset; }
    Bytes record(TObjType type, uint32_t index) const;
    // The index of the record at system offset `offset`, or -1.
    int indexOf(TObjType type, uint32_t offset) const;
    // The render descriptor level.ltr means by an offset: it knows the table where the file had it.
    int lightDescriptor(uint32_t offset) const {
        return indexOf(ZERO_RENDER_DESCRIPTOR, m_compact ? offset - m_lightTable + m_tables[ZERO_RENDER_DESCRIPTOR].offset : offset);
    }
    // The dword at a system offset is a pointer (the fixup table lists it; a null pointer is not listed).
    bool isPointer(uint32_t at) const { return at < m_pointer.size() && m_pointer[at]; }
    // Bytes at an offset a pointer gave; empty when they do not fit.
    Bytes at(uint32_t offset, size_t size) const { return fsw::import::xbox::Sub(m_sys, offset, size); }

    // MemFileSystem: the files packed into the level, by the lower-case CRC of their names. The temp files go once the
    // level is set up (FreeTMP), the mem files stay. Languages: "English.ui" / ".vo" / ".mov"; the world: the level's name.
    struct File { uint32_t crc; Bytes data; };
    const std::vector<File>& tempFiles() const { return m_temp; }
    const std::vector<File>& memFiles() const { return m_mem; }
    const File* findFile(std::string_view name) const;
    const File* findFile(uint32_t crc) const;
    // Another content for one of them
    void setFile(uint32_t crc, std::vector<uint8_t> data);
    // Edits of the system block (level_corrections.cpp). What is added lies behind it, with the views following.
    uint32_t append(Bytes data);                 // where it went, on a multiple of 16
    void write(uint32_t at, uint32_t value, bool pointer = false);
    void write(uint32_t at, Bytes data);         // no pointers
    void drop(uint32_t at, uint32_t size);       // nobody reads this part any more
    void growTable(TObjType type, uint32_t extra);  // by empty records; what pointed to the old ones follows
    // A table of new records that nobody points to; the pointers in them are at the places `pointers` of a record.
    void newTable(TObjType type, uint32_t size, Bytes records, std::initializer_list<uint32_t> pointers = {});
    void setCollision(Bytes havokData);          // without the exporter's trees
    // The objects that every copy has, in one order (simulation.h, CommonObjects), by their number in ObjectTree
    void setCommonObjects(std::vector<uint32_t> objects) { m_common = std::move(objects); }
    const std::vector<uint32_t>& commonObjects() const { return m_common; }
    void setTexts(uint32_t voTable, uint32_t uiTable) { m_vo = voTable, m_ui = uiTable; }
    // The collision comes with the exporter's trees over it; without, the game uses its own only.
    bool trees() const { return !m_compact && !m_noTrees; }
    // The exporter's name list (lower case): inverse names for the CRCs in the records.
    const std::vector<std::string_view>& names() const { return m_names; }

    uint32_t voTable() const { return m_vo; }        // CVOTable, CMovieTable (0: none), CUITable
    uint32_t movieTable() const { return m_movie; }
    uint32_t uiTable() const { return m_ui; }
    Bytes havokData() const { return m_havok; }
    Bytes dspImage() const { return m_dsp; }
    const WldLight& light() const { return m_light; }
    uint32_t headerCrc() const { return m_crc; }

    // NAMED_TEXTURE: the SURFACE index with this name, or -1; SURFACE -> TEXTURE index, or -1.
    int findSurface(uint32_t nameCrc) const;
    static constexpr const char* kStandIn = "default";  // the picture the makers' tools put where one is missing; no material has it
    int surfaceTexture(uint32_t surface) const;
    // TEXTURE: {D3DResource Common, Data, Lock, format word, size word}.
    bool textureInfo(uint32_t index, uint32_t* packed, Bytes* data) const;
    bool decodeTexture(uint32_t index, fsw::render::TextureImage& out) const;
    bool decodeVolume(uint32_t index, fsw::import::xbox::Volume& out) const;
    // The same with a palette (sorted colours 0xAABBGGRR, alpha 0x80 is opaque), for packages and the Vita. Every picture
    // of the PS2 has one: at most 256 colours in all levels. False when a picture has more.
    bool paletteTexture(uint32_t index, PaletteTexture& out) const;
    // What a render descriptor of a PS2 pak draws; null for the other platforms, whose cookies ReadGeometry reads.
    const Geometry* geometry(uint32_t descriptor) const;

private:
    struct Table { uint32_t size, offset, count; };
    std::array<Table, OBJ_TYPE_COUNT> m_tables{};
    std::vector<uint8_t> m_sys, m_phys, m_tail;
    std::vector<bool> m_pointer;
    std::vector<std::pair<uint32_t, uint32_t>> m_unused;  // parts of the system block (place, size) without a reader
    std::vector<File> m_temp, m_mem;
    std::vector<uint32_t> m_common;
    std::vector<std::vector<uint8_t>> m_made;  // what setFile was given
    std::vector<std::string_view> m_names;
    Bytes m_havok, m_dsp;
    WldLight m_light{};
    uint32_t m_vo = 0, m_movie = 0, m_ui = 0, m_crc = 0;
    uint32_t m_tempAt = 0, m_lightTable = 0;
    bool m_pc = false, m_ps2 = false, m_compact = false, m_noTrees = false;
    std::shared_ptr<const std::vector<Geometry>> m_geometry;
    void grow(size_t size);
    bool files(uint32_t at, std::vector<File>& out) const;
    bool names(uint32_t count, size_t at);
    static constexpr uint32_t kNoData = ~0u;
    bool loadPs2(Bytes file, std::string* error);
    void ps2Materials();
    uint8_t* materialRecord(uint32_t material);  // a scrolling one after the others
    void dropPicture(uint32_t material, MaterialDesc& m, int stage, uint32_t attributes);
    void dropStandIns();
    bool ps2Meshes(Bytes sys, Bytes phys, uint32_t descriptors, uint32_t buffers, uint32_t bufferCount, std::string* error);
};

// Unpacks a zlib stream that must give exactly out.size() bytes; `used` = the packed bytes it took.
bool Inflate(Bytes packed, std::span<uint8_t> out, size_t* used = nullptr);
}  // namespace fswth::import
