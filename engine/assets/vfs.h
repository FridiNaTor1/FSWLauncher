#pragma once
// Reading the native asset packages (notes/ASSETS.md, format in assets/format.h): a Library is one index with its
// chunk stores; the mounted libraries (the install's index, then its overrides on top) answer the file questions
// the importers ask (`fsw::iso::ImageFile::open` reads a logical file through them, `IsFile` / `FileSize` / `List`
// replace the file-system checks) and the asset-override lookups (textures, sounds).
// Plain installs (no assets/index.fswi) mount nothing and every query falls through to the file system.
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <map>
#include <vector>

#include "assets/format.h"

namespace fsw::assets {
namespace fs = std::filesystem;

// Normalised logical path for lookups: '/' separators, no leading '/', upper case ASCII.
std::string NormalizePath(std::string_view path);

class Library;

// An open logical file. One instance per thread (it keeps its own package handles and a decompressed chunk).
class File {
public:
    ~File();
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    uint64_t size() const { return m_size; }
    bool read(uint64_t offset, void* data, size_t size);
    const std::string& path() const;

private:
    friend class Library;
    File(std::shared_ptr<const Library> lib, uint32_t index);
    std::FILE* package(uint16_t index);
    const uint8_t* chunk(uint32_t ref);  // decompressed chunk of ref (cached), null on error
    std::shared_ptr<const Library> m_lib;
    uint32_t m_index;
    uint64_t m_size;
    std::vector<uint64_t> m_starts;  // logical offset of each ref, plus the size
    std::vector<std::FILE*> m_packages;
    uint32_t m_cachedRef = UINT32_MAX;
    std::vector<uint8_t> m_cache, m_scratch;
};

struct FileInfo {
    std::string path;  // as stored (original case)
    uint64_t size = 0;
    uint32_t flags = 0;
    uint8_t sha256[32] = {};
};

class Library : public std::enable_shared_from_this<Library> {
public:
    // Loads `dir/indexName` and the chunk tables of its packages (`dir/<name>.fswp`). Null with `error` on a missing
    // or malformed file, another format version, or a reference outside a package.
    static std::shared_ptr<Library> Load(const fs::path& dir, const std::string& indexName, std::string* error = nullptr);

    const fs::path& dir() const { return m_dir; }
    size_t fileCount() const { return m_files.size(); }
    const FileInfo& info(uint32_t index) const { return m_files[index].info; }
    std::optional<uint32_t> find(std::string_view logicalPath) const;  // case-insensitive
    std::unique_ptr<File> open(uint32_t index) const;
    // The names of the files directly inside `dir` (logical, case-insensitive; "" = top level), original case.
    std::vector<std::string> list(std::string_view dir) const;
    // An asset override's payload file, by kind and the SHA-256 of the original asset.
    std::optional<uint32_t> findAsset(uint32_t kind, const uint8_t key[32]) const;
    size_t assetCount(uint32_t kind) const;
    // Every asset override entry (kind, payload file, key), for tools that re-write an override build.
    struct AssetEntry {
        uint32_t kind = 0, file = 0;
        uint8_t key[32] = {};
    };
    std::vector<AssetEntry> assetEntries() const;
    // Chunks stored with a codec other than "stored" (a target without zlib, the Vita, reads only stored chunks).
    size_t compressedChunks() const;
    uint64_t packageBytes() const;  // the size of the index and its packages on disk

private:
    friend class File;
    struct Package {
        fs::path path;
        std::vector<ChunkRecord> chunks;
    };
    struct Entry {
        FileInfo info;
        uint32_t firstRef = 0, refCount = 0;
    };
    fs::path m_dir, m_indexPath;
    std::vector<Package> m_packages;
    std::vector<Entry> m_files;
    std::vector<IndexRef> m_refs;
    std::unordered_map<std::string, uint32_t> m_byPath;  // NormalizePath -> file
    std::map<std::string, std::vector<std::string>> m_dirs;  // NormalizePath(dir) -> names
    std::map<std::string, uint32_t> m_assets;  // kind (4 bytes) + key (32) -> file
};

// ---------------------------------------------------------------- the mounted install
// Mounts `root/assets/index.fswi` (and `overrides.fswi` over it when present). False when there is no index (a
// plain install: nothing mounted) or it cannot be read (`error` set; nothing mounted). Replaces an earlier mount.
bool Mount(const fs::path& root, std::string* error = nullptr);
// Whether later mounts layer the overrides (default true). The asset extractor turns them off so it reads the
// original's assets.
void SetOverridesEnabled(bool enabled);
void Unmount();
bool Mounted();
// The logical path of `path` when it lies under the mounted root ("FSW.BLT", "Chapters/Shell.pak"); nullopt else.
std::optional<std::string> Relative(const fs::path& path);
// Opens `path` (absolute under the root, or logical) from the mounted libraries (overrides first). Null when nothing
// is mounted or the file is not a logical file.
std::unique_ptr<File> Open(const fs::path& path);
// Whether `path` is a regular file: a logical file of the mounted libraries, else the file system.
bool IsFile(const fs::path& path);
// Its size: logical file, else the file system; nullopt when it does not exist.
std::optional<uint64_t> FileSize(const fs::path& path);
// The entries of a directory under the root: the logical files and folders directly in it (when mounted) plus
// what the file system has there (loose files), without duplicates. Names only.
std::vector<std::string> List(const fs::path& dir);
// An asset override payload, read whole. Empty when nothing is mounted or there is no override for `key`.
std::vector<uint8_t> FindAsset(uint32_t kind, const uint8_t key[32]);
// Whether any asset override of `kind` is mounted (importers skip hashing their assets otherwise).
bool HasAssets(uint32_t kind);

}  // namespace fsw::assets
