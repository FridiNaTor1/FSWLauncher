#pragma once
// The port's native asset packages (notes/ASSETS.md): chunk stores (*.fswp) and the index of logical files
// (index.fswi). Shared by the reader (assets/vfs) and the writer (assets/writer). Little endian on every target.
#include <cstdint>
#include <cstring>

namespace fsw::assets {

inline constexpr char kPackMagic[4] = {'F', 'S', 'W', 'P'};
inline constexpr char kIndexMagic[4] = {'F', 'S', 'W', 'I'};
inline constexpr uint32_t kFormatVersion = 1;
inline constexpr const char* kFolder = "assets";            // <install>/assets/
inline constexpr const char* kIndexName = "index.fswi";       // the install's logical files
inline constexpr const char* kOverrideIndexName = "overrides.fswi";  // edits and mods (same format)
inline constexpr const char* kPackExtension = ".fswp";

enum Codec : uint32_t { kStored = 0, kZlib = 1 };

// Logical file flags.
enum FileFlags : uint32_t {
    kDerived = 1,   // not the original's bytes (e.g. FSW.BLT with raw members): checked against the index's SHA-256
    kInternal = 2,  // payload of an asset override (no path the game opens)
};

// Asset override kinds (the importers look these up by the SHA-256 of the original encoded asset).
enum AssetKind : uint32_t {
    kTextureOverride = 1,  // payload: TextureHeader + RGBA8 levels
    kSoundOverride = 2,    // payload: SoundHeader + PCM16
    kMemFileOverride = 3,  // payload: the memory file's new bytes (a level pak's MemFileSystem entry)
    kLanguageSoundOverride = 4,  // payload as kSoundOverride; key: LanguageSoundKey (speech of one language)
};

#pragma pack(push, 1)
struct PackHeader {
    char magic[4];
    uint32_t version;
    uint32_t chunkCount;
    uint32_t reserved;
    uint64_t tableOffset;
};
struct ChunkRecord {
    uint64_t offset;
    uint32_t storedSize;
    uint32_t size;
    uint32_t codec;
    uint32_t reserved;
};
struct IndexHeader {
    char magic[4];
    uint32_t version;
    uint32_t packageCount;
    uint32_t fileCount;
    uint32_t refCount;
    uint32_t assetCount;
    uint32_t stringBytes;
    uint32_t reserved;
};
struct IndexPackage {
    uint32_t name;  // string offset ("library" -> assets/library.fswp)
};
struct IndexFile {
    uint32_t path;  // string offset
    uint32_t firstRef;
    uint32_t refCount;
    uint32_t flags;
    uint64_t size;
    uint8_t sha256[32];
};
struct IndexRef {
    uint16_t package;
    uint16_t reserved;
    uint32_t chunk;
};
struct IndexAsset {
    uint32_t kind;
    uint32_t file;  // index of the payload's logical file
    uint8_t key[32];
};
// Texture override payload: header, then `levels` x {u32 width, u32 height}, then the RGBA8 pixels of each level
// (R, G, B, A bytes; A 255 = opaque, as a PNG), level 0 first.
struct TextureHeader {
    char magic[4];  // "FSWT"
    uint32_t levels;
};
// Sound override payload: header, then `frames * channels` signed 16-bit samples.
struct SoundHeader {
    char magic[4];  // "FSWS"
    uint32_t rate;
    uint32_t channels;
    uint32_t frames;
};
#pragma pack(pop)
static_assert(sizeof(PackHeader) == 24 && sizeof(ChunkRecord) == 24 && sizeof(IndexHeader) == 32);
static_assert(sizeof(IndexFile) == 56 && sizeof(IndexRef) == 8 && sizeof(IndexAsset) == 40);

}  // namespace fsw::assets
