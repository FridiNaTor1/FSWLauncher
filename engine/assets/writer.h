#pragma once
// Writing the native asset packages (notes/ASSETS.md, format in assets/format.h): logical files are cut into
// content-defined chunks, identical chunks are stored once, chunks used by one group (a level) go to that group's
// package and chunks shared by several groups to the shared library. Desktop / tool code (the launcher's install,
// pack, rebuild); the runtime only reads (assets/vfs).
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "assets/format.h"

namespace fsw::assets {
namespace fs = std::filesystem;

// Random-access reader of a source file: `size` bytes at `offset` into `data`.
using SourceRead = std::function<bool(uint64_t offset, void* data, size_t size)>;

struct Source {
    std::string path;           // logical path ("FSW.BLT", "Chapters/Training1.PAK", "#texture/<hex>")
    std::string group;          // package group of its chunks ("" = the shared library)
    uint32_t flags = 0;         // FileFlags
    uint64_t size = 0;
    SourceRead read;
    // Offsets where chunking restarts (asset boundaries inside the file), ascending; with `segmentGroups` (same
    // length) the chunks from segment i on belong to that group instead of `group` (BOLT members of several levels).
    std::vector<uint64_t> segments;
    std::vector<std::string> segmentGroups;
    // Asset override this file is the payload of (kind 0: none).
    uint32_t assetKind = 0;
    uint8_t assetKey[32] = {};
};
Source FileSource(const fs::path& file, std::string logicalPath, std::string group);  // a file on disk
Source BytesSource(std::vector<uint8_t> bytes, std::string logicalPath, std::string group);

struct WriteOptions {
    bool compress = true;   // zlib where it saves at least 1/8
    // With `compress`: which packages to compress (by name); empty = all. Stored chunks read fastest.
    std::function<bool(const std::string& package)> compressPackage;
    int level = 6;
    unsigned threads = 0;   // 0: hardware concurrency
    // Progress (bytes processed of the two passes' total); false cancels.
    std::function<bool(uint64_t done, uint64_t total, const std::string& what)> progress;
};

struct WriteStats {
    uint64_t logicalBytes = 0;  // sum of the files' sizes
    uint64_t uniqueBytes = 0;   // after deduplication
    uint64_t storedBytes = 0;   // after compression (chunk data)
    size_t files = 0, chunks = 0, uniqueChunks = 0;
    std::map<std::string, uint64_t> packageBytes;  // package name -> bytes on disk
};

// Writes `dir/<indexName>` and its packages `dir/<package>.fswp` (package names, each prefixed with `packagePrefix`:
// "library" for shared chunks, else the group name). Existing files of the same names are replaced; everything is written
// as "*.part" first and renamed at the end. False with `error` on a read / write failure or cancel.
bool Write(const fs::path& dir, const std::string& indexName, const std::string& packagePrefix,
           const std::vector<Source>& sources, const WriteOptions& options, WriteStats* stats, std::string* error);

// The chunk boundaries of `data` (content-defined; exposed for tests): end offsets of each chunk.
std::vector<uint32_t> ChunkBoundaries(const uint8_t* data, size_t size);
inline constexpr uint32_t kMinChunk = 4096, kAvgChunk = 16384, kMaxChunk = 65536;

}  // namespace fsw::assets
