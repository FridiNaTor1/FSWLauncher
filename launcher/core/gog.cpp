#include "gog.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace fsw::install {
namespace {
constexpr uint64_t kVolumeHeader = 12;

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
// each 4 KiB packet's CRC. A compressed payload starts with five LZMA properties.
bool header(iso::ImageFile& file, uint64_t& pos, std::vector<uint8_t>& out) {
    uint8_t prefix[9];
    if (!file.read(pos, prefix, sizeof prefix) || prefix[8] > 1 ||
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
    if (!prefix[8]) {
        data.resize(used);
        out = std::move(data);
        return true;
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
    volumes.clear();
    chunks.clear();
    auto opened = std::make_unique<iso::ImageFile>();
    iso::ImageFile& file = *opened;
    // Loader offset table resource, at the same place in both builds. No PE code runs.
    uint8_t table[44], version[64];
    if (!file.open(path) || !file.read(202704, table, sizeof table) ||
        std::memcmp(table, "rDlPtS\xcd\xe6\xd7\x7b\x0b\x2a", 12) ||
        word(table + 40) != lzma_crc32(table, 40, 0)) return false;
    uint64_t pos = word(table + 32);
    const uint64_t embedded = word(table + 36);  // 0: the files are in volumes
    const uint64_t end = pos;
    constexpr char signature[] = "Inno Setup Setup Data (5.5.0) (u)";
    if (!file.read(pos, version, sizeof version) || std::memcmp(version, signature, sizeof signature)) return false;
    pos += sizeof version;
    std::vector<uint8_t> setup, locations;
    constexpr size_t stride = 74;
    if (!header(file, pos, setup) || !header(file, pos, locations) || locations.size() % stride) return false;
    if (embedded) {
        if (pos != word(table + 20)) return false;
        volumes.push_back({std::move(opened), embedded, end});
    }
    // Volume number `index`, opened when the first file asks for it.
    const auto volume = [&](size_t index) {
        while (!embedded && volumes.size() <= index) {
            const size_t number = volumes.size() + 1;
            if (number > 16) return false;
            std::filesystem::path name = path;
            name.replace_extension();
            name += "-" + std::to_string(number) + ".bin";
            auto bin = std::make_unique<iso::ImageFile>();
            uint8_t head[12];  // the mark, the volume's length
            if (!bin->open(name) || !bin->read(0, head, sizeof head) || std::memcmp(head, "idska32\x1a", 8) ||
                word(head + 8) != bin->size()) return false;
            const uint64_t size = bin->size();
            volumes.push_back({std::move(bin), 0, size});
        }
        return index < volumes.size();
    };
    for (const auto& f : files) {
        uint32_t index;
        if (!location(setup, f.path, index) || index >= locations.size() / stride) return false;
        const auto* p = locations.data() + stride * index;
        const size_t first = word(p), last = word(p + 4);
        if (last < first || !volume(last)) return false;
        const uint64_t start = volumes[first].begin + word(p + 8);
        const uint64_t packed = wide(p + 28);
        uint64_t room = volumes[first].end;
        for (size_t i = first + 1; i <= last; ++i) room += volumes[i].end - kVolumeHeader;
        // No solid groups, encryption or executable transforms.
        if (wide(p + 12) || wide(p + 20) != f.size || p[72] != 128 || p[73] || start + 4 > volumes[first].end ||
            packed < 2 || packed > room - start - 4) return false;
        chunks.push_back({first, start, packed, f.size});
    }
    return true;
}

bool GogArchive::next(void* data, size_t size) {
    auto* out = static_cast<uint8_t*>(data);
    while (size) {
        if (current.volume >= volumes.size()) return false;
        const Volume& v = volumes[current.volume];
        const size_t n = size_t(std::min<uint64_t>(size, v.end - current.start));
        if (n && !v.file->read(current.start, out, n)) return false;
        out += n;
        size -= n;
        current.start += n;
        if (size) {
            ++current.volume;
            current.start = kVolumeHeader;
        }
    }
    return true;
}

bool GogArchive::begin(size_t index) {
    lzma_end(&stream);
    stream = LZMA_STREAM_INIT;
    if (index >= chunks.size()) return false;
    current = chunks[index];
    uint8_t prefix[5];
    if (!next(prefix, sizeof prefix) || std::memcmp(prefix, "zlb\x1a", 4)) return false;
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
            if (!next(input.data(), n)) return false;
            stream.next_in = input.data();
            stream.avail_in = n;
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
