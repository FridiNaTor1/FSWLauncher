#pragma once
// ISO 9660 disc images as the PlayStation 2 writes them (2048-byte sectors, plain ISO 9660 level 1/2 names with ";1"
// versions, no Joliet or Rock Ridge needed). Reads the whole directory tree, so files below the root (BOLT/, VIDEO/...)
// can be found and read. The root-directory reader and SYSTEM.CNF parsing follow SafeHouse's platform/games.h (MIT,
// same author), extended to sub-directories and multi-extent files.
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace fsw::assets {
class File;
}

namespace fsw::iso {
inline constexpr uint32_t kSector = 2048;

// Reads `size` bytes at byte `offset` of the image; false when it cannot (past the end, I/O error).
using Reader = std::function<bool(uint64_t offset, void* data, size_t size)>;

// A disc image file opened for reading (a plain .iso), or any game file of an install. One instance per thread.
// When the install's native packages are mounted (assets/vfs.h), a path under the install that is a logical file
// of the packages reads that logical file (byte for byte what the plain install has).
class ImageFile {
public:
    ImageFile();
    ~ImageFile();
    ImageFile(const ImageFile&) = delete;
    ImageFile& operator=(const ImageFile&) = delete;
    bool open(const std::filesystem::path& path, std::string* error = nullptr);
#ifdef __vita__
    bool isOpen() const { return m_fd >= 0 || m_virtual != nullptr; }
#else
    bool isOpen() const { return m_file != nullptr || m_virtual != nullptr; }
#endif
    uint64_t size() const { return m_size; }
    // One-off reads from a freshly opened bank do not need the Vita
    // memory card's streaming read-ahead buffer.
    bool read(uint64_t offset, void* data, size_t size, bool readAhead = true);
    Reader reader() {
        return [this](uint64_t offset, void* data, size_t size) { return read(offset, data, size); };
    }

private:
    std::FILE* m_file = nullptr;
    std::unique_ptr<assets::File> m_virtual;
    uint64_t m_size = 0;
#ifdef __vita__
    // The C library reads 1 KiB per system call, and each memory card
    // call has a fixed cost: read large requests directly, small ones
    // through a block that later sequential reads reuse.
    int m_fd = -1;
    std::unique_ptr<uint8_t[]> m_block;
    uint64_t m_blockStart = 0;
    size_t m_blockSize = 0;
    void closeNative();
#endif
};

#ifdef __ANDROID__
// A file chosen with the system's picker has an address ("content://...") instead of a path; ImageFile opens it through
// `openDocument` (the launcher's: a new file descriptor, -1 when it cannot).
extern int (*openDocument)(const char* address);
bool isDocument(const std::filesystem::path& path);
#else
inline bool isDocument(const std::filesystem::path&) { return false; }
#endif

struct Extent {
    uint32_t sector = 0;  // first logical block
    uint64_t size = 0;    // bytes
};

struct Entry {
    std::string path;      // "BOLT/FSWAUDIO.BLT": names as on the disc, without the ";1" version, '/' separated
    bool directory = false;
    uint64_t size = 0;     // bytes (files: the sum of the extents)
    std::vector<Extent> extents;  // a file's data, in order (one for every file on PS2 discs)
    uint32_t firstSector() const { return extents.empty() ? 0 : extents.front().sector; }
};

// The primary volume descriptor's facts and the full file tree.
class Volume {
public:
    // Reads the volume at sector 16 and walks every directory. False with `error` set when the image is not ISO 9660
    // or a directory record is malformed.
    bool load(const Reader& read, std::string* error = nullptr);
    // Xbox game partition, either standalone or after the video partition.
    bool loadXbox(const Reader& read, uint64_t imageSize);
    bool valid() const { return m_valid; }
    uint32_t blocks() const { return m_blocks; }               // volume space size in sectors
    const std::string& systemId() const { return m_systemId; } // "PLAYSTATION"
    const std::string& volumeId() const { return m_volumeId; }
    const std::vector<Entry>& entries() const { return m_entries; }  // depth-first, directory before its contents
    // A file or directory by path, case-insensitive, '/' or '\\' separators, an optional ";1" ignored.
    const Entry* find(std::string_view path) const;
    // Reads part of a file (across its extents).
    static bool readFile(const Reader& read, const Entry& entry, uint64_t offset, void* data, size_t size);
    // The whole file into memory (for small files such as SYSTEM.CNF); false when it is larger than `limit`.
    static bool readWhole(const Reader& read, const Entry& entry, std::string& out, uint64_t limit = 1u << 20);

private:
    bool m_valid = false;
    uint32_t m_blocks = 0;
    std::string m_systemId, m_volumeId;
    std::vector<Entry> m_entries;
};

// Normalised form of a disc path for comparisons: upper case, '/' separators, no leading '/', no ";1".
std::string normalizePath(std::string_view path);

// "BOOT2 = cdrom0:\SLES_531.14;1" -> "SLES_531.14" (upper case); "" when there is no BOOT2 line.
std::string bootFileFromSystemCnf(std::string_view text);
}  // namespace fsw::iso
