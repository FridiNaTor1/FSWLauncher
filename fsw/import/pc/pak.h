#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

class Font;
namespace fsw::render { struct TextureImage; }

namespace fsw::pc {
using Bytes = std::span<const uint8_t>;

// Read-only view over the caller's file buffer. Main-block references in PC
// archives are exporter addresses, texture and vertex data use byte offsets.
class Pak {
public:
    static constexpr uint32_t Base = 0x4abc0000;
    enum Type { Texture = 1, VertexBuffer, IndexBuffer, Mesh, SkinMesh, SkinMeshPC, Descriptor, Cookie,
                Surface, Material, Object, GameObject, SoldierObject, Window, CsgLocation, CsgObject, Body, Shape, Constraint,
                ParticleState = 21, ParticleDescriptor, Animation = 23, SoundBank = 24, BitmapFont = 26,
                NamedMesh, NamedTexture, CellPrototype, StaticProp };
    bool load(Bytes file);
    // The same pak with its texture block apart: `head` is the file up to the end of the main block (headSize), so
    // the texture block can go before the pak does (releaseTextures: the Vita's heap, notes/VITA.md "PC and Xbox
    // levels"). file() is then the head.
    bool load(Bytes head, Bytes textures);
    // The co-op content check only needs the main block. Validate the
    // remaining file length without reading or exposing any texture data.
    bool loadMain(Bytes head, size_t remaining);
    // The bytes before the texture block, from the file's first 0x800 bytes (0 when they are no PC / Xbox pak)
    static uint64_t headSize(Bytes header);
    // After the last texture block reader (the scene's vertex buffers, the animation sets' rotation keys)
    void releaseTextures() { m_textures = {}; }
    bool xbox() const { return m_xbox; }
    Bytes main() const { return m_main; }
    Bytes file() const { return m_file; }  // the bytes load was given
    Bytes textures() const { return m_textures; }
    Bytes resolve(uint32_t pointer, size_t bytes) const;
    Bytes record(Type type, uint32_t index) const;
    uint32_t count(Type type) const { return m_tables[type].count; }
    uint32_t tableOffset(Type type) const { return count(type) ? m_tables[type].address - Base : 0; }
    uint32_t mainOffset(uint32_t value) const { return value ? value - Base : 0; }
    uint32_t collisionOffset() const { return m_collision; }
    std::array<float, 12> lighting{};
    int indexOf(Type type, uint32_t pointer) const;
    int surfaceTexture(uint32_t surface) const;
    int findSurface(uint32_t crc) const;
    bool readFont(uint32_t index, Font& out) const;
    bool decodeTexture(uint32_t index, render::TextureImage& out) const;
    // The texture's own size (1 << log2 of the packed format word), whatever an override decodes to.
    bool textureSize(uint32_t index, int* width, int* height) const;
    // decodeTexture's bytes and format word (the asset extractor).
    bool textureData(uint32_t index, Bytes* data, uint32_t* packed) const;
    // Single-mip luminance volume. Like record(), texels borrow the file buffer.
    struct Volume { uint32_t width, height, depth; Bytes texels; };
    bool readVolume(uint32_t index, Volume& out) const;
    struct File { uint32_t crc; Bytes data; };
    const std::array<std::vector<File>, 2>& fileSystems() const { return m_files; }
    const std::vector<std::string_view>& names() const { return m_names; }

private:
    struct Table { uint32_t address, count, stride; };
    std::array<Table, 31> m_tables{};
    Bytes m_file, m_main, m_textures;
    bool loadBlocks(Bytes file, Bytes textures, size_t remaining, bool split);
    bool m_xbox = false;
    uint32_t m_collision = 0;
    std::array<std::vector<File>, 2> m_files;
    std::vector<std::string_view> m_names;
};

// A mounted texture override (notes/ASSETS.md section 3, key = textureKey) replaces the decoded levels; `out` then
// has the override's size (Pak::textureSize keeps the original's).
bool decodeImage(Bytes data, uint32_t packed, render::TextureImage& out, bool swizzled = false);
// The texels of a Vita cache record (platform/vita_formats.h, launcher/core/vita_pc.cpp) as the desktop decode gives
// them: UBC1 / UBC3 blocks through decodeImage, linear palette / 1555 / 32-bit rows as stored. Every level.
struct PreparedView { unsigned format, bits, offset, width, height, levels; Bytes bytes; };
bool decodePrepared(const PreparedView& view, render::TextureImage& out);
// The override key: SHA-256 over the packed format word, the swizzle flag and the bytes every level occupies.
bool textureKey(Bytes data, uint32_t packed, bool swizzled, uint8_t key[32]);
}  // namespace fsw::pc
