#include "prepared/container.h"

#include <algorithm>
#include <bit>
#include <limits>
#ifdef __vita__
#include "prepared/crc.h"
#else
#include <zlib.h>
#endif

namespace fsw::prepared {
namespace {
constexpr uint32_t magic = 0x4c575346;  // FSWL
constexpr size_t maxRecords = 65536;
struct Header {
    uint32_t signature, revision;
    Source source;
    uint32_t count, directoryCrc;
};
static_assert(std::endian::native == std::endian::little);
static_assert(sizeof(Header) == 24 && sizeof(Entry) == 16);

uint32_t crc(const void* data, size_t size, uint32_t seed = 0) {
    if (!size) return seed;
#ifdef __vita__
    return portableCrc({static_cast<const uint8_t*>(data), size}, seed);
#else
    return uint32_t(crc32(seed, static_cast<const Bytef*>(data), uInt(size)));
#endif
}
}  // namespace

Source identify(Bytes data, Bytes tail) {
    if (data.size() > UINT32_MAX || tail.size() > UINT32_MAX - data.size()) return {};
    return {uint32_t(data.size() + tail.size()), crc(tail.data(), tail.size(), crc(data.data(), data.size()))};
}

Source sourceKey(Bytes data, Bytes tail) {
    if (checkBytes) return identify(data, tail);
    if (data.size() > UINT32_MAX || tail.size() > UINT32_MAX - data.size()) return {};
    return {uint32_t(data.size() + tail.size()), 0};
}

bool ImageRef::seek(std::istream& stream) const {
    return image.size && image.size <= Record::maxSize &&
           offset <= uint64_t(std::numeric_limits<std::streamoff>::max()) - image.size &&
           stream.seekg(std::streamoff(offset));
}

Writer::Writer(std::ostream& stream, Source src) : out(stream), source(src) {
    const Header blank{};
    out.write(reinterpret_cast<const char*>(&blank), sizeof blank);
}

bool Writer::append(Section section, uint32_t key, Bytes bytes) {
    return begin(section, key, bytes.size()) && write(bytes);
}

bool Writer::begin(Section section, uint32_t key, size_t size) {
    if (failed || remaining || entries.size() >= maxRecords || !size || size > Record::maxSize ||
        section < Section::Image || section > Section::Last) {
        failed = true;
        return false;
    }
    entries.push_back({section, key, uint32_t(size), 0});
    remaining = size;
    return true;
}

bool Writer::write(Bytes bytes) {
    if (failed || !remaining || bytes.size() > remaining ||
        !out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size())) {
        failed = true;
        return false;
    }
    auto& checksum = entries.back().checksum;
    checksum = crc(bytes.data(), bytes.size(), checksum);
    remaining -= bytes.size();
    return true;
}

bool Writer::finish() {
    if (failed || remaining || !source.size || entries.empty()) return false;
    failed = true;
    const size_t length = entries.size() * sizeof(Entry);
    const Header h{magic, version, source, uint32_t(entries.size()), crc(entries.data(), length)};
    return bool(out.write(reinterpret_cast<const char*>(entries.data()), length).seekp(0)
                   .write(reinterpret_cast<const char*>(&h), sizeof h).flush());
}

bool Reader::open(std::istream& stream, const Source* expected) {
    *this = {};
    Header h{};
    if (!stream.seekg(0).read(reinterpret_cast<char*>(&h), sizeof h) ||
        h.signature != magic || h.revision != version ||
        (expected && (h.source.size != expected->size || (checkBytes && h.source.checksum != expected->checksum))) ||
        !h.count || h.count > maxRecords) return false;
    const auto length = h.count * sizeof(Entry);
    entries.resize(h.count);
    if (!stream.seekg(-std::streamoff(length), std::ios::end)) return false;
    const std::streamoff table = stream.tellg();
    if (table < std::streamoff(sizeof h) ||
        !stream.read(reinterpret_cast<char*>(entries.data()), length) ||
        crc(entries.data(), length) != h.directoryCrc) return false;
    uint64_t total = sizeof h;
    for (const auto& e : entries) {
        if (e.section < Section::Image || e.section > Section::Last || !e.size || e.size > Record::maxSize)
            return false;
        total += e.size;
    }
    if (total != uint64_t(table) || !stream.seekg(sizeof h)) return false;
    in = &stream;
    offset = sizeof h;
    return true;
}

bool Record::read(void* data, size_t size) {
    if (size > left || !input.read(static_cast<char*>(data), size)) return false;
    if (checkBytes) checksum = crc(data, size, checksum);
    left -= size;
    return true;
}

bool Reader::seek(size_t index) {
    if (!in || index >= entries.size()) return false;
    if (index == cursor) return true;
    uint64_t position = sizeof(Header);
    for (size_t i = 0; i < index; ++i) position += entries[i].size;
    if (!in->seekg(std::streamoff(position))) return false;
    offset = position;
    cursor = index;
    return true;
}

bool Reader::next(Section section, uint32_t key, Buffer& bytes) {
    return consume(section, key, [&](Record& record) {
        bytes.resize(record.remaining());
        return record.read(bytes.data(), bytes.size());
    });
}

bool Record::drain(Buffer& scratch, const VerifyProgress& progress) {
    constexpr size_t chunk = 256 * 1024;
    while (left) {
        const size_t n = std::min(chunk, left);
        if (scratch.size() < n) scratch.resize(n);
        if (!read(scratch.data(), n) || (progress && !progress(n))) return false;
    }
    return true;
}

bool Reader::verify(const VerifyProgress& progress) {
    Buffer scratch;
    while (in && !complete()) {
        const auto& e = entries[cursor];
        if (!consume(e.section, e.key, [&](Record& record) { return record.drain(scratch, progress); }))
            return false;
    }
    return complete();
}
}  // namespace fsw::prepared
