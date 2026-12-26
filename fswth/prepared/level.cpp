#include "level.h"

#include <cmath>
#include <cstring>
#include <istream>
#include <utility>

#include "import/content_number.h"
#include "platform/vita_texture.h"
#include "prepared/crc.h"

namespace fswth::prepared {
using fsw::prepared::Reader;
using fsw::prepared::Record;
using fsw::prepared::Section;
using fsw::prepared::Source;
using fsw::prepared::Bytes;
namespace {
template <class T>
bool Table(Record& record, std::vector<T>& out) {
    if (record.remaining() % sizeof(T)) return false;
    out.resize(record.remaining() / sizeof(T));
    return record.read(out.data(), out.size() * sizeof(T));
}
struct Content {
    char what[12];
    uint32_t number;
};
bool Inside(uint64_t at, uint64_t size, size_t all) { return at <= all && size <= all - at; }

// Everything a draw reaches is there
bool Check(const import::GpuMeshes& m) {
    for (const auto& s : m.streams)
        if (s.at % 4 || !s.stride || s.stride > 255 || s.stride != import::VertexStride(s.format, s.uvMap) ||
            !Inside(s.at, uint64_t(s.stride) * s.count, m.vertices.size())) return false;
    for (const auto& p : m.places)
        for (const auto& row : p.rest)
            for (float f : row) if (!std::isfinite(f)) return false;
    for (const auto& d : m.draws) {
        if (d.place < -1 || d.place >= int64_t(m.places.size())) return false;
        if (d.stream[0] < 0 || !Inside(d.first, d.indices, m.indices.size())) return false;
        for (int32_t s : d.stream) {
            if (s < 0) continue;
            if (size_t(s) >= m.streams.size() || d.vertices > m.streams[size_t(s)].count) return false;
        }
        for (uint32_t i = 0; i < d.indices; ++i)
            if (m.indices[d.first + i] >= d.vertices) return false;
    }
    return true;
}
bool Check(const Texture& t, size_t texels) {
    if (!(t.mean[0] >= 0 && t.mean[0] <= 1 && t.mean[1] >= 0 && t.mean[1] <= 1)) return false;
    if (t.store == Texture::None) return true;
    if (!t.width || !t.height || t.width > 4096 || t.height > 4096 || t.at % Texture::kAlign || !Inside(t.at, t.size, texels)) return false;
    if (t.store == Texture::Vita) return t.vita.bytes() == t.size;
    if (t.store != Texture::Pixels || !t.gpuWidth || !t.gpuHeight || t.gpuWidth > 4096 || t.gpuHeight > 4096 || !t.levels ||
        t.levels > 13 || t.gpuFormat > uint32_t(fsw::gpu::Format::BC3)) return false;
    fsw::gpu::TextureInfo info;
    info.width = int(t.gpuWidth), info.height = int(t.gpuHeight), info.levels = int(t.levels), info.format = fsw::gpu::Format(t.gpuFormat);
    return fsw::gpu::TextureSize(info) == t.size;
}
bool Head(Reader& reader, uint32_t (&versions)[3], std::vector<uint8_t>& tables) {
    return reader.consume(Section::Head, kTables, [&](Record& r) { return r.read(versions, sizeof versions) && Table(r, tables); }) &&
           versions[0] == kRevision && versions[1] == import::kCanonicalVersion && versions[2] <= uint32_t(Target::Vita);
}
}  // namespace

std::vector<uint8_t> packContent(const import::ContentNumber& content) {
    std::vector<uint8_t> out;
    for (const auto& part : content.parts) {
        Content c{};
        part.what.copy(c.what, sizeof c.what - 1);
        c.number = part.number;
        out.insert(out.end(), reinterpret_cast<const uint8_t*>(&c), reinterpret_cast<const uint8_t*>(&c + 1));
    }
    return out;
}

bool readContent(std::istream& in, const Source* source, import::ContentNumber& out) {
    Reader reader;
    uint32_t versions[3];
    std::vector<uint8_t> tables;
    std::vector<Content> content;
    if (!reader.open(in, source) || !Head(reader, versions, tables) ||
        !reader.consume(Section::Head, kContent, [&](Record& r) { return Table(r, content); })) return false;
    for (const Content& c : content) out.parts.push_back({std::string(c.what, strnlen(c.what, sizeof c.what)), c.number});
    return !content.empty();
}

Source identify(import::Bytes start, uint64_t size, uint64_t mainTex) {
    const uint32_t makers[] = {kRevision, import::kCanonicalVersion, uint32_t(size >> 32), uint32_t(mainTex), uint32_t(mainTex >> 32)};
    const auto crc = fsw::prepared::identify(start.first(std::min(start.size(), kStart)), Bytes(reinterpret_cast<const uint8_t*>(makers), sizeof makers));
    return {uint32_t(size), crc.checksum};
}

std::filesystem::path fileName(std::string_view pak) {
    pak.remove_prefix(pak.find_last_of("/\\") + 1);
    std::string name;
    for (char c : pak) name += c >= 'A' && c <= 'Z' ? char(c + 32) : c;
    return std::filesystem::path("prepared") / (name + ".fswl");
}

Sizes Level::sizes() const {
    Sizes s;
    if (pak) s.block = uint32_t(pak->sys().size()), s.load = uint32_t(pak->tail().size());
    s.texels = uint32_t(texels.size()), s.vertices = uint32_t(meshes.vertices.size()), s.indices = uint32_t(meshes.indices.size() * 2);
    return s;
}

bool Level::texture(uint32_t surface, import::GpuTexture& out) const {
    using fsw::gpu::Format;
    out = {};
    if (surface >= textures.size() || textures[surface].store == Texture::None) return false;
    const Texture& t = textures[surface];
    const Bytes data = Bytes(texels).subspan(t.at, t.size);
    out.width = int(t.width), out.height = int(t.height), out.format = _D3DFORMAT(t.format);
    if (t.store == Texture::Pixels) {
        out.info.width = int(t.gpuWidth), out.info.height = int(t.gpuHeight), out.info.levels = int(t.levels), out.info.format = Format(t.gpuFormat);
        out.pixels.assign(data.begin(), data.end());
        return true;
    }
    out.info.width = int(t.vita.width), out.info.height = int(t.vita.height), out.info.levels = int(t.vita.levels);
#ifdef __vita__
    out.info.format = t.vita.format == fsw::vita::Texture::Ubc1 ? Format::BC1
                      : t.vita.format == fsw::vita::Texture::Ubc3 ? Format::BC3 : Format::RGBA8;
    out.native = &t.vita;
    out.pixels.assign(data.begin(), data.end());
    return true;
#endif
    // On another machine: to look at the Vita's set
    if (t.vita.format != fsw::vita::Texture::Linear) {
        out.info.format = t.vita.format == fsw::vita::Texture::Ubc1 ? Format::BC1 : Format::BC3;
        return orderBlocks(t.vita, data, out.pixels, false);
    }
    out.info.format = Format::RGBA8;
    std::vector<uint32_t> colours;
    if (!expandImage(t.vita, {data.begin(), data.end()}, colours)) return false;
    out.pixels.resize(colours.size() * 4);
    std::memcpy(out.pixels.data(), colours.data(), out.pixels.size());
    return true;
}

bool readLevel(std::istream& in, const Source* source, Level& out, std::string* error) {
    const auto fail = [&](const char* what) {
        out = {};
        if (error) *error = what;
        return false;
    };
    out = {};
    Reader reader;
    if (!reader.open(in, source)) return fail("no prepared level of this pak");
    uint32_t versions[3];
    std::vector<uint8_t> head, block, tail;
    bool good = Head(reader, versions, head);
    if (!good) return fail("a prepared level of another version");
    // What a level has none of is left out
    size_t at = 1;
    out.target = Target(versions[2]);
    const auto is = [&](Section section, uint32_t key) {
        return at < reader.directory().size() && reader.directory()[at].section == section && reader.directory()[at].key == key;
    };
    const auto bytes = [&](Section section, uint32_t key, auto& to) {
        if (good && is(section, key)) good = reader.consume(section, key, [&](Record& r) { return Table(r, to); }), ++at;
    };
    std::vector<Content> content;
    bytes(Section::Head, kContent, content);
    bytes(Section::Block, 0, block);
    bytes(Section::File, 0, tail);
    bytes(Section::Texture, 0, out.textures);
    size_t texels = 0;
    for (size_t i = at; i < reader.directory().size() && reader.directory()[i].section == Section::Texture; ++i) texels += reader.directory()[i].size;
    if (texels > (size_t(1) << 28)) return fail("a prepared level that is damaged");
    out.texels.resize(texels);
    for (size_t part = 1, to = 0; good && is(Section::Texture, uint32_t(part)); ++part, ++at)
        good = reader.consume(Section::Texture, uint32_t(part), [&](Record& r) {
            const size_t size = r.remaining();
            return r.read(out.texels.data() + std::exchange(to, to + size), size);
        });
    bytes(Section::Geometry, kStreams, out.meshes.streams);
    bytes(Section::Geometry, kDraws, out.meshes.draws);
    bytes(Section::Geometry, kVertices, out.meshes.vertices);
    bytes(Section::Geometry, kIndices, out.meshes.indices);
    bytes(Section::Geometry, kPlaces, out.meshes.places);
    if (!good || !reader.complete()) return fail("a prepared level that is damaged");
    out.pak = std::make_unique<import::WldPak>();
    if (!out.pak->restore(head, std::move(block), std::move(tail), error)) return out = {}, false;
    if (out.textures.size() != out.pak->count(import::SURFACE) || out.meshes.draws.size() != out.pak->count(import::ZERO_RENDER_DESCRIPTOR) || !Check(out.meshes))
        return fail("a prepared level whose parts do not fit together");
    for (const auto& t : out.textures)
        if (!Check(t, out.texels.size())) return fail("a prepared level with a damaged texture");
    return true;
}

bool readSizes(std::istream& in, Sizes& out) {
    Reader reader;
    out = {};
    if (!reader.open(in, nullptr)) return false;
    for (const auto& e : reader.directory()) {
        if (e.section == Section::Block) out.block = e.size;
        if (e.section == Section::File) out.load = e.size;
        if (e.section == Section::Texture && e.key) out.texels += e.size;
        if (e.section == Section::Geometry && e.key == kVertices) out.vertices = e.size;
        if (e.section == Section::Geometry && e.key == kIndices) out.indices = e.size;
    }
    return true;
}
}  // namespace fswth::prepared
