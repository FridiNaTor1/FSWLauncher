#pragma once
#include "manifest_types.h"
#include "platform/iso9660.h"
#include <lzma.h>
#include <span>

namespace fsw::install {
// The single-volume Unicode Inno Setup 5.5.0 layout shipped by GOG 2.1.0.7.
// The caller supplies every output name. Read one file at a time in sequential blocks.
class GogArchive {
public:
    GogArchive() = default;
    GogArchive(const GogArchive&) = delete;
    GogArchive& operator=(const GogArchive&) = delete;
    ~GogArchive() { lzma_end(&stream); }
    bool open(const std::filesystem::path& path, std::span<const ManifestFile> files);
    bool begin(size_t index);
    bool read(std::span<uint8_t> out);

private:
    struct Chunk { uint64_t start, packed, size; };
    iso::ImageFile file;
    std::vector<Chunk> chunks;
    Chunk current{};
    lzma_stream stream = LZMA_STREAM_INIT;
    std::vector<uint8_t> input;
};
}  // namespace fsw::install
