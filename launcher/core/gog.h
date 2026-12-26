#pragma once
#include "manifest_types.h"
#include "platform/iso9660.h"
#include <lzma.h>
#include <memory>
#include <span>

namespace fsw::install {
// The Unicode Inno Setup 5.5.0 layout GOG ships both games in: the files in the installer itself (Full Spectrum
// Warrior 2.1.0.7) or in volumes beside it, "<installer>-1.bin" and up (Ten Hammers 2.1.0.6). The caller supplies every output name. Read one file at a time in sequential blocks.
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
    struct Chunk { size_t volume; uint64_t start, packed, size; };
    struct Volume {
        std::unique_ptr<iso::ImageFile> file;
        uint64_t begin, end;  // where the packed files lie
    };
    // The next packed bytes of `current`, across the end of a volume.
    bool next(void* data, size_t size);
    std::vector<Volume> volumes;
    std::vector<Chunk> chunks;
    Chunk current{};
    lzma_stream stream = LZMA_STREAM_INIT;
    std::vector<uint8_t> input;
};
}  // namespace fsw::install
