#include "gog.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace fsw::install {
namespace {
uint32_t word(const uint8_t* p) {
    return p[0] | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
uint64_t wide(const uint8_t* p) {
    return word(p) | uint64_t(word(p + 4)) << 32;
}

bool decoder(lzma_stream& stream, lzma_vli id, const uint8_t* props, size_t size) {
    lzma_filter filters[] = {{id, nullptr}, {LZMA_VLI_UNKNOWN, nullptr}};
    if (lzma_properties_decode(filters, nullptr, props, size) != LZMA_OK) return false;
    const bool ok = lzma_raw_decoder_memusage(filters) <= (128u << 20) &&
                    lzma_raw_decoder(&stream, filters) == LZMA_OK;
    // (lzma_filters_free is liblzma 5.3.5+; with no allocator the options are malloc'd)
    for (lzma_filter& f : filters) std::free(f.options);
    return ok;
}

// Header CRC covers stored length and compression flag. The length includes
// each 4 KiB packet's CRC. The joined payload starts with five LZMA properties.
bool header(iso::ImageFile& file, uint64_t& pos, std::vector<uint8_t>& out) {
    uint8_t prefix[9];
    if (!file.read(pos, prefix, sizeof prefix) || prefix[8] != 1 ||
        word(prefix) != lzma_crc32(prefix + 4, 5, 0)) return false;
    pos += sizeof prefix;
    size_t left = word(prefix + 4);
    if (left > (2u << 20)) return false;
    std::vector<uint8_t> data(left);
    size_t used = 0;
    while (left) {
        if (left <= 4) return false;
        size_t n = std::min<size_t>(4096, left - 4);
        uint8_t crc[4];
        if (!file.read(pos, crc, 4) || !file.read(pos + 4, data.data() + used, n) ||
            word(crc) != lzma_crc32(data.data() + used, n, 0)) return false;
        pos += n + 4;
        left -= n + 4;
        used += n;
    }
    lzma_stream s = LZMA_STREAM_INIT;
    out.resize(4u << 20);
    if (used <= 5 || !decoder(s, LZMA_FILTER_LZMA1, data.data(), 5)) return false;
    s.next_in = data.data() + 5;
    s.avail_in = used - 5;
    s.next_out = out.data();
    s.avail_out = out.size();
    const bool ok = lzma_code(&s, LZMA_FINISH) == LZMA_STREAM_END && !s.avail_in;
    out.resize(s.total_out);
    lzma_end(&s);
    return ok;
}

// Only match length-prefixed {app} destinations. All selected entries in
// this release have the same optional strings (Component0) and version fields.
bool location(const std::vector<uint8_t>& setup, const char* path, uint32_t& index) {
    std::vector<uint8_t> name;
    for (char c : std::string("{app}\\") + path) {
        name.push_back(c == '/' ? '\\' : c);
        name.push_back(0);
    }
    auto at = std::search(setup.begin(), setup.end(), name.begin(), name.end());
    if (at - setup.begin() < 4 || size_t(setup.end() - at) < name.size() + 76 ||
        word(&*at - 4) != name.size()) return false;
    index = word(&*at + name.size() + 72);
    return true;
}
}  // namespace

bool GogArchive::open(const std::filesystem::path& path, std::span<const ManifestFile> files) {
    // Loader offset table resource, fixed in this build. No PE code runs.
    uint8_t table[44], version[64];
    if (!file.open(path) || !file.read(202704, table, sizeof table) ||
        std::memcmp(table, "rDlPtS\xcd\xe6\xd7\x7b\x0b\x2a", 12) ||
        word(table + 40) != lzma_crc32(table, 40, 0)) return false;
    uint64_t pos = word(table + 32);
    const uint64_t base = word(table + 36);
    const uint64_t end = pos;
    constexpr char signature[] = "Inno Setup Setup Data (5.5.0) (u)";
    if (!file.read(pos, version, sizeof version) || std::memcmp(version, signature, sizeof signature)) return false;
    pos += sizeof version;
    std::vector<uint8_t> setup, locations;
    constexpr size_t stride = 74;
    if (!header(file, pos, setup) || !header(file, pos, locations) || pos != word(table + 20) ||
        locations.size() % stride) return false;
    chunks.clear();
    for (const auto& f : files) {
        uint32_t index;
        if (!location(setup, f.path, index) || index >= locations.size() / stride) return false;
        const auto* p = locations.data() + stride * index;
        const uint64_t start = base + word(p + 8);
        const uint64_t packed = wide(p + 28);
        // No spanning, solid groups, encryption or executable transforms.
        if (wide(p) || wide(p + 12) || wide(p + 20) != f.size || p[72] != 128 || p[73] ||
            start + 4 > end || packed < 2 || packed > end - start - 4) return false;
        chunks.push_back({start, packed, f.size});
    }
    return true;
}

bool GogArchive::begin(size_t index) {
    lzma_end(&stream);
    stream = LZMA_STREAM_INIT;
    if (index >= chunks.size()) return false;
    current = chunks[index];
    uint8_t prefix[5];
    if (!file.read(current.start, prefix, sizeof prefix) || std::memcmp(prefix, "zlb\x1a", 4)) return false;
    current.start += 5;
    --current.packed;
    input.resize(64 * 1024);
    return decoder(stream, LZMA_FILTER_LZMA2, prefix + 4, 1);
}

bool GogArchive::read(std::span<uint8_t> out) {
    if (out.empty() || out.size() > current.size) return false;
    const uint64_t expected = stream.total_out + current.size;
    current.size -= out.size();
    stream.next_out = out.data();
    stream.avail_out = out.size();
    uint8_t extra;
    for (;;) {
        if (!stream.avail_in && current.packed) {
            size_t n = std::min<uint64_t>(current.packed, input.size());
            if (!file.read(current.start, input.data(), n)) return false;
            stream.next_in = input.data();
            stream.avail_in = n;
            current.start += n;
            current.packed -= n;
        }
        auto status = lzma_code(&stream, LZMA_RUN);
        if (stream.total_out > expected) return false;
        if (status == LZMA_STREAM_END)
            return !current.packed && !stream.avail_in && !current.size && stream.total_out == expected;
        if (status != LZMA_OK) return false;
        if (!stream.avail_out) {
            if (current.size) return true;
            stream.next_out = &extra;
            stream.avail_out = 1;
        }
    }
}
}  // namespace fsw::install
