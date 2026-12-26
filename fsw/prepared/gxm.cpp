#include "prepared/gxm.h"

namespace fsw::prepared {
namespace {
constexpr uint32_t chunkSize = 64 * 1024;

size_t padded(size_t size) {
    return (size + 63) & ~size_t(63);
}
}  // namespace

bool writeGxm(std::ostream& out, Source source, Bytes textures, Bytes geometry) {
    GxmWriter stream(out, source);
    stream.textures.write(reinterpret_cast<const char*>(textures.data()), std::streamsize(textures.size()));
    return stream.finish(geometry);
}

std::streamsize GxmWriter::xsputn(const char* data, std::streamsize size) {
    if (closed || size <= 0) return 0;
    Bytes bytes(reinterpret_cast<const uint8_t*>(data), size_t(size));
    while (!bytes.empty()) {
        if (!remaining) {
            auto* start = reinterpret_cast<uint8_t*>(&info);
            const size_t n = std::min(bytes.size(), sizeof info - header);
            std::memcpy(start + header, bytes.data(), n);
            header += n;
            bytes = bytes.subspan(n);
            if (header < sizeof info) break;
            remaining = padded(info.bytes());
            if (!remaining || info.index < next || info.index == UINT32_MAX ||
                !writer.begin(Section::GxmTexture, info.index, sizeof info + remaining) ||
                !writer.write({start, sizeof info})) return 0;
            next = info.index + 1;
            header = 0;
        } else {
            const size_t n = std::min(bytes.size(), remaining);
            if (!writer.write(bytes.first(n))) return 0;
            remaining -= n;
            bytes = bytes.subspan(n);
        }
    }
    return size;
}

GxmWriter::int_type GxmWriter::overflow(int_type c) {
    if (traits_type::eq_int_type(c, traits_type::eof())) return traits_type::not_eof(c);
    const char byte = traits_type::to_char_type(c);
    return xsputn(&byte, 1) == 1 ? c : traits_type::eof();
}

bool GxmWriter::finish(Bytes geometry) {
    if (closed || !textures || header || remaining) return false;
    closed = true;
    uint32_t chunk = 0;
    while (!geometry.empty()) {
        const auto bytes = geometry.first(std::min<size_t>(geometry.size(), chunkSize));
        if (!writer.append(Section::GxmGeometry, chunk++, bytes)) return false;
        geometry = geometry.subspan(bytes.size());
    }
    return writer.finish();
}

bool GxmLevel::open(std::istream& file, Source expected, uint32_t textureCount, bool withGeometry) {
    setg(nullptr, nullptr, nullptr);
    geometry.clear();
    images = chunk = 0;
    Reader input;
    reader = {};
    if (!input.open(file, expected)) return false;
    uint32_t next = 0, chunks = 0;
    size_t count = 0;
    for (const auto& e : input.directory()) {
        if (e.section == Section::GxmTexture) {
            if (chunks || e.key < next || e.key >= textureCount || e.size <= sizeof(vita::Texture) ||
                e.size % 64) return false;
            next = e.key + 1;
            ++count;
        } else if (e.section != Section::GxmGeometry || e.key != chunks++ || e.size > chunkSize) {
            return false;
        }
    }
    if (bool(chunks) != withGeometry || (textureCount && !count)) return false;
    images = count;
    reader = std::move(input);
    return true;
}

namespace {
bool readTexture(Record& record, uint32_t index, vita::Texture& info, Buffer& bytes,
                 unsigned limit, bool particleMips, Buffer& scratch) {
    if (!record.read(&info, sizeof info) || info.index != index) return false;
    const size_t size = info.bytes();
    if (!size || padded(size) != record.remaining()) return false;
    // The dropped mips still count towards the checksum. Bound the heap
    // even with a low runtime ceiling on a large chain.
    auto discard = [&](size_t n) {
        if (!n) return true;
        scratch.resize(chunkSize);
        while (n) {
            const size_t step = std::min(n, scratch.size());
            if (!record.read(scratch.data(), step)) return false;
            n -= step;
        }
        return true;
    };
    if (!discard(vita::limitTexture(info, limit, particleMips))) return false;
    bytes.resize(info.bytes());
    if (!record.read(bytes.data(), bytes.size())) return false;
    // A single authored particle mip can have a tail of unused levels.
    uint8_t padding[64];
    return record.remaining() < sizeof padding ? record.read(padding, record.remaining())
                                               : discard(record.remaining());
}
}  // namespace

bool GxmLevel::texture(size_t row, vita::Texture& info, Buffer& bytes, unsigned limit,
                       bool keepSwizzled, bool particleMips, ImageRef* ref) {
    if (ref) *ref = {};
    if (chunk || row >= images || !reader.seek(row)) return false;
    const auto index = textures()[row].key;
    if (!reader.consume(Section::GxmTexture, index, [&](Record& record) {
        return readTexture(record, index, info, bytes, limit, particleMips, scratch);
    }, ref)) return false;
    if (info.swizzled && !keepSwizzled) vita::linearize(info, bytes);
    return true;
}

bool GxmLevel::reread(std::istream& file, ImageRef ref, uint32_t index, vita::Texture& info,
                      Buffer& bytes, unsigned limit, bool particleMips) {
    Buffer scratch;
    if (!Record::readAt(file, ref, [&](Record& record) {
        return readTexture(record, index, info, bytes, limit, particleMips, scratch);
    })) return false;
    if (info.swizzled) vita::linearize(info, bytes);
    return true;
}

GxmLevel::int_type GxmLevel::underflow() {
    if (!reader.next(Section::GxmGeometry, chunk, scratch)) return traits_type::eof();
    ++chunk;
    auto* data = reinterpret_cast<char*>(scratch.data());
    setg(data, data, data + scratch.size());
    return traits_type::to_int_type(*data);
}
}  // namespace fsw::prepared
