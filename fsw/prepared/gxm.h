#pragma once

#include "prepared/container.h"
#include "platform/vita_formats.h"

namespace fsw::prepared {
// Supply textures to the existing GXM encoders as their output stream.
// Only the split header needs staging. The geometry dictionary comes last.
class GxmWriter : private std::streambuf {
public:
    GxmWriter(std::ostream& out, Source source) : writer(out, source) {}
    std::ostream textures{this};
    bool finish(Bytes geometry = {});

private:
    std::streamsize xsputn(const char* data, std::streamsize size) override;
    int_type overflow(int_type c) override;
    Writer writer;
    vita::Texture info;
    size_t header = 0, remaining = 0;
    uint32_t next = 0;
    bool closed = false;
};

// For callers that already have a standalone texture cache.
bool writeGxm(std::ostream& out, Source source, Bytes textures, Bytes geometry = {});

class GxmLevel : private std::streambuf {
public:
    bool open(std::istream& file, Source expected, uint32_t textureCount, bool withGeometry);
    // Directory order is import order. Volumes still in a PC pak have no
    // entry. Save the optional reference by pak index for a later CPU read.
    std::span<const Entry> textures() const { return reader.directory().first(images); }
    bool texture(size_t row, vita::Texture& info, Buffer& bytes, unsigned limit = 0,
                 bool keepSwizzled = false, bool particleMips = false, ImageRef* ref = nullptr);
    // An independent open of the same file. Check against the record
    // uploaded originally even if the file has since been replaced.
    static bool reread(std::istream& file, ImageRef ref, uint32_t index, vita::Texture& info,
                       Buffer& bytes, unsigned limit = 0, bool particleMips = false);

    // Pass to pc::handheld::Reader after the last texture. Check complete()
    // after building the scene, since a bad chunk also ends the stream.
    std::istream geometry{this};
    bool complete() const { return reader.complete() && gptr() == egptr(); }

private:
    int_type underflow() override;
    Reader reader;
    size_t images = 0;
    uint32_t chunk = 0;
    Buffer scratch;
};
}  // namespace fsw::prepared
