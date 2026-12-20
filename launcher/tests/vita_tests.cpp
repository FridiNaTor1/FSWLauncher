#include "platform/vita_panels.h"
#include "platform/vita_pcm.h"
#include "media/ipustream.h"
#include "platform/gxm_texture.h"
#include "settings.h"
#include "languages.h"
#include <random>
#include "vita.h"
#include "vita_encoder.h"
#include "media/bink.h"
#include "media/mpeg2video.h"
#include "video/video_table.h"
#include "platform/vita_pack.h"
#include "assets/vfs.h"
#include "assets/writer.h"
#include <cstdio>
#include <cstring>
#include "import/pc/handheld.h"
#include "import/pc/mesh.h"
#include "import/pc/pak.h"
#include "import/ps2/scene_pak.h"
#include "main/pakview.h"

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr,"failure on line %d\n",__LINE__); return 1; } } while (false)
// PC and Xbox bake the colour of the sun into the map. The handheld
// path uses a scalar, in the native 0..128 range, at PS2 resolution.
static int handheldCache() {
    using namespace fsw;
    using namespace pc::handheld;
    render::TextureImage image;
    image.width = 1024;
    image.height = 1;
    image.levels.assign(2, std::vector<uint32_t>(1024));
    auto& src = image.levels.front();
    src[0] = 0x80ff00ff;
    src[1] = 0x000000ff;
    src[2] = 0x80ffffff;
    src[3] = 0x8000ff00;
    src[4] = src[5] = 0x80ffff00;
    const float sun[] = {1, 0, 0};
    CHECK(vita::sunMask(image, sun));
    CHECK(image.width == 512 && image.height == 1 && image.levels.size() == 1);
    CHECK(image.levels[0].size() == 512 && image.levels[0][0] == 0x80ffffff);
    CHECK(image.levels[0][1] == 0x40ffffff && image.levels[0][2] == 0xffffff);
    const float dark[] = {0, 0, 0};
    CHECK(vita::sunMask(image, dark) && image.levels[0][0] == 0xffffff);
    image.width = 513;
    image.levels[0].resize(513);
    CHECK(!vita::sunMask(image, sun));

    // Single-influence geometry with a per-instance colour. The
    // reference keeps the geometry alive and supplies a new colour.
    std::stringstream file;
    auto put = [&](const auto& v) { file.write(reinterpret_cast<const char*>(&v), sizeof v); };
    const unsigned flags = DrawHeader::Skin | DrawHeader::OneColour | DrawHeader::MapUv;
    put(DrawHeader{0, 3, 3, flags});
    for (unsigned i = 0; i < 3; ++i) {
        put(Vertex{{float(i), 0, 0}, {1, 0}, {255, 0, 128}, 1});
        put(0.25f);
        put(0.5f);
        put(Skin{{2, 0, 0}, 1, {255, 0}});
    }
    for (uint16_t i = 0; i < 3; ++i) put(i);
    put(0x80504080u);
    const auto one = file.str();
    put(DrawHeader{0, 3, 0, flags});
    put(0x80402010u);
    Reader reader(file);
    std::shared_ptr<const scene::MeshGeometry> a, b;
    std::shared_ptr<const scene::MeshColours> ca, cb;
    CHECK(reader.next(true, 3, a, ca) && a && ca && a->requiredBones == 3);
    CHECK(a->vertices.size() == 3 && a->vertices[2].pos[0] == 2 && a->vertices[1].normal[1] == -1);
    CHECK(a->vertices[1].uvLightmap[0] == 0.25f && a->vertices[0].bones[0] == 2);
    CHECK(reader.next(true, 3, b, cb) && a == b && ca != cb);
    CHECK(ca->rgba[2] == 0x80504080u && cb->rgba[2] == 0x80402010u && reader.known.size() == 1);
    CHECK(!reader.next(true, 3, b, cb));
    auto rejects = [&](std::string bytes, unsigned bones = 3) {
        std::istringstream input(bytes);
        return !Reader(input).next(true, bones, b, cb);
    };
    CHECK(rejects(one, 2));
    for (size_t n = 0; n < one.size(); ++n) CHECK(rejects(one.substr(0, n)));
    auto bad = one;
    bad[0] = 1;  // forward reference
    CHECK(rejects(bad));
    bad = one;
    bad[bad.size() - 6] = 3;  // last index outside the draw
    CHECK(rejects(bad));
    return 0;
}

// PC / Xbox level caches (vita_pc.cpp): block order, the CPU decode of a record, and with FSW_TEST_PC_INSTALL a real
// pak's cache and stripped pak against the desktop decode.
static int pcCache() {
    using namespace fsw::vita;
    std::mt19937 random(7);
    {
        // 32 x 8 DXT5, 2 levels: swizzled and back
        std::vector<uint8_t> linear(Texture::blockBytes(Texture::Ubc3, 32, 8, 0) + Texture::blockBytes(Texture::Ubc3, 32, 8, 1));
        for (auto& b : linear) b = uint8_t(random());
        std::vector<uint8_t> swizzled(linear.size()), back(linear.size());
        size_t at = 0;
        for (unsigned l = 0; l < 2; ++l) {
            SwizzleBlocks(linear.data() + at, swizzled.data() + at, 32 >> l, 8 >> l, 16, true);
            SwizzleBlocks(swizzled.data() + at, back.data() + at, 32 >> l, 8 >> l, 16, false);
            at += Texture::blockBytes(Texture::Ubc3, 32, 8, l);
        }
        CHECK(back == linear && swizzled != linear);
        // block (1, 0) of the 8 x 2 grid: Morton x in the odd bits -> swizzled block 2; block (0, 1) -> 1;
        // block (2, 0) -> 4 (the wider side's extra bit above the 2 x 2 square)
        CHECK(std::memcmp(swizzled.data() + 2 * 16, linear.data() + 1 * 16, 16) == 0);
        CHECK(std::memcmp(swizzled.data() + 1 * 16, linear.data() + 8 * 16, 16) == 0);
        CHECK(std::memcmp(swizzled.data() + 4 * 16, linear.data() + 2 * 16, 16) == 0);
        fsw::render::TextureImage a, b;
        const uint32_t packed = 0x29 | 15u << 8 | 2u << 16 | 5u << 20 | 3u << 24;
        CHECK(fsw::pc::decodeImage(linear, packed, a, false));
        CHECK(fsw::pc::decodePrepared({Texture::Ubc3, 8, 0, 32, 8, 2, swizzled}, b));
        CHECK(a.levels == b.levels && b.width == 32 && b.height == 8);
    }
    // Exercise the memory limit and the remapped interleaved rotation keys even without a PC install.
    for (unsigned types : {30u, 31u}) {
        using fsw::pc::Pak;
        constexpr unsigned top = 512 * 8 / 2, second = 256 * 4 / 2, keys = top + second;
        constexpr unsigned main = 0x800, tex = main + 0x100;
        std::vector<uint8_t> file(tex + keys + 32);
        auto put = [&](unsigned off, uint32_t value) { std::memcpy(&file[off], &value, 4); };
        put(0, 3);
        put(4, types == 30 ? 0x1d4 : 0x1e0);
        auto table = [&](unsigned i, unsigned offset, unsigned stride, unsigned count) {
            put(12 + i * 4, stride);
            put(12 + (types + i) * 4, Pak::Base + offset);
            put(12 + (2 * types + i) * 4, count);
        };
        table(Pak::Texture, 0, 20, 2);
        table(Pak::Animation - unsigned(types == 30), 0x30, 0x18, 1);
        put(12 + 12 * types, keys + 32);
        put(16 + 12 * types, tex - main);
        put(main + 12, 0x03920c29);  // DXT1, 512 x 8 and 256 x 4
        put(main + 20 + 4, keys);
        put(main + 20 + 12, 0x02310f29);  // DXT5, 8 x 4, also holds animation keys
        put(main + 0x30, Pak::Base + 0x50);
        put(main + 0x34, 1);
        put(main + 0x54, Pak::Base + 0x80);
        put(main + 0x58, 1);
        put(main + 0x80, keys);
        put(main + 0x84, 4);
        put(main + 0x90, 0xbf800000);  // scale -1
        for (size_t i = tex; i < file.size(); ++i) file[i] = uint8_t(random());
        Pak pak;
        CHECK(pak.load(file));
        const auto plan = planPcTextures(pak, second + 32);
        CHECK(plan.full == keys + 32 && plan.total == second + 32 && plan.droppedLevels == 1);
        std::stringstream cache;
        CHECK(writePcTextures(pak, plan, cache));
        Texture info;
        std::vector<uint8_t> bytes;
        CHECK(readTexture(cache, info, bytes) && info.dropped == 1 && info.width == 256 && info.height == 4);
        fsw::render::TextureImage cached, desktop;
        CHECK(fsw::pc::decodePrepared({info.format, info.bits, 0, info.width, info.height, info.levels, bytes}, cached));
        CHECK(pak.decodeTexture(0, desktop) && cached.levels.size() == 1 && cached.levels[0] == desktop.levels[1]);
        // A runtime cap selects the exact same lower level, skips the stored
        // padding once and leaves the next (single-level) texture intact.
        std::stringstream full;
        CHECK(writePcTextures(pak, planPcTextures(pak), full));
        Texture capped;
        std::vector<uint8_t> reduced;
        CHECK(readTexture(full, capped, reduced, 256) && reduced == bytes);
        CHECK(capped.packed == info.packed && capped.dropped == 1 && capped.width == 256 && capped.height == 4);
        CHECK(readTexture(full, capped, reduced, 256) && capped.index == 1 && !capped.dropped);
        CHECK(full.peek() == EOF);
        full.clear();
        full.seekg(0);
        CHECK(readTexture(full, capped, reduced, 512) && capped.width == 512 && capped.levels == 2 && !capped.dropped);
        const auto stripped = stripPcPak(file, pak, plan);
        Pak small;
        // The Vita keeps memory files in the level's original main block.
        // The importer can still drop textures, then retire its view.
        fsw::PakView view;
        const auto head = std::span(stripped).first(tex);
        CHECK(!view.LoadPcMain(head, stripped.size() - tex - 1));
        CHECK(view.LoadPcMain(head, stripped.size() - tex));
        CHECK(view.Main() == stripped.data() + main && !view.TextureBlock() && view.Pc()->textures().empty());
        CHECK(view.LoadPcBorrowedHead(head, {stripped.begin() + tex, stripped.end()}));
        CHECK(view.Main() == stripped.data() + main && view.MapZoomBlock().data() == stripped.data() + 0x800);
        view.ReleaseTextureBlock();
        CHECK(!view.TextureBlock() && view.Pc()->file().data() == stripped.data());
        view.KeepSurfaceNames();
        CHECK(!view.Main() && !view.Pc() && view.MapZoomBlock().empty());
        CHECK(small.load(stripped) && small.textures().size() == 32);
        CHECK(std::memcmp(small.textures().data(), file.data() + tex + keys, 32) == 0);
        CHECK(std::memcmp(small.main().data() + 0x80, "\0\0\0\0", 4) == 0);
        CHECK(!small.decodeTexture(0, cached) && small.decodeTexture(1, cached));
        CHECK(pak.decodeTexture(1, desktop) && cached.levels == desktop.levels);
    }
    const char* root = std::getenv("FSW_TEST_PC_INSTALL");
    if (!root || !*root) return 0;
    namespace fs = std::filesystem;
    for (const char* name : {"Shell.pak", "Training1.PAK"}) {
        const auto path = fs::path(root) / "Chapters" / name;
        if (!fs::is_regular_file(path)) continue;
        std::vector<uint8_t> file(fs::file_size(path));
        std::ifstream(path, std::ios::binary).read(reinterpret_cast<char*>(file.data()), std::streamsize(file.size()));
        fsw::pc::Pak pak;
        CHECK(pak.load(file));
        const auto plan = planPcTextures(pak);
        CHECK(plan.total <= kPcTextureBudget || !plan.droppedLevels);
        std::stringstream cache;
        CHECK(writePcTextures(pak, plan, cache));
        unsigned blocks = 0, records = 0;
        while (cache.peek() != EOF) {
            Texture info;
            std::vector<uint8_t> bytes;
            CHECK(readTexture(cache, info, bytes));
            CHECK(info.index < plan.entries.size() && plan.entries[info.index].kind != PcTexturePlan::None);
            fsw::render::TextureImage cached, desktop;
            CHECK(fsw::pc::decodePrepared({info.format, info.bits, unsigned(info.paletteBytes()), info.width,
                                           info.height, info.levels, bytes}, cached));
            CHECK(pak.decodeTexture(info.index, desktop));
            // the desktop's levels from the first one the cache keeps
            CHECK(desktop.levels.size() == cached.levels.size() + info.dropped);
            for (size_t l = 0; l < cached.levels.size(); ++l) CHECK(cached.levels[l] == desktop.levels[l + info.dropped]);
            blocks += info.format != Texture::Linear;
            ++records;
        }
        CHECK(blocks > 0 && records > blocks);
        const auto stripped = stripPcPak(file, pak, plan);
        CHECK(!stripped.empty() && stripped.size() < file.size());
        fsw::pc::Pak small;
        CHECK(small.load(stripped));
        CHECK(small.count(fsw::pc::Pak::Descriptor) == pak.count(fsw::pc::Pak::Descriptor));
        size_t meshBytes[6]{}, compacted = 0;
        for (uint32_t d = 0; d < pak.count(fsw::pc::Pak::Descriptor); ++d) {
            fsw::pc::Draw a, b;
            const bool ok = fsw::pc::decodeDraw(pak, d, a);
            CHECK(ok == fsw::pc::decodeDraw(small, d, b));
            if (!ok) continue;
            // the Vita's compacted copy draws the same triangles and lines with the same vertices
            fsw::pc::Draw c;
            CHECK(fsw::pc::decodeDraw(pak, d, c));
            fsw::pc::compactDraw(c);
            CHECK(c.geometry.indices.size() == a.geometry.indices.size() && c.lines.size() == a.lines.size());
            CHECK(c.geometry.vertices.size() <= a.geometry.vertices.size() && c.colours.rgba.size() == c.geometry.vertices.size());
            for (size_t k = 0; k < a.geometry.indices.size() + a.lines.size(); ++k) {
                const bool tri = k < a.geometry.indices.size();
                const uint32_t va = tri ? a.geometry.indices[k] : a.lines[k - a.geometry.indices.size()];
                const uint32_t vc = tri ? c.geometry.indices[k] : c.lines[k - a.geometry.indices.size()];
                CHECK(std::memcmp(&a.geometry.vertices[va], &c.geometry.vertices[vc], 64) == 0 &&
                      a.colours.rgba[va] == c.colours.rgba[vc]);
            }
            compacted += c.geometry.vertices.size();
            meshBytes[0] += a.geometry.vertices.size() * 64;
            meshBytes[1] += a.geometry.indices.size() * 4;
            meshBytes[2] += a.colours.rgba.size() * 4;
            meshBytes[3] += a.secondary.size() * 4;
            meshBytes[4] += a.adjacent.size() * 128;
            meshBytes[5] += a.lines.size() * 4;
            CHECK(a.geometry.indices == b.geometry.indices && a.lines == b.lines && a.colours.rgba == b.colours.rgba);
            CHECK(a.geometry.vertices.size() == b.geometry.vertices.size() &&
                  std::memcmp(a.geometry.vertices.data(), b.geometry.vertices.data(),
                              a.geometry.vertices.size() * sizeof a.geometry.vertices[0]) == 0);
        }
        std::printf("%s: compacted vertices %.1f MiB\n", name, compacted * 64 / 1048576.0);
        std::printf("%s: decoded draws: vertices %.1f MiB, indices %.1f, colours %.1f, secondary %.1f, adjacent %.1f, lines %.1f\n",
                    name, meshBytes[0] / 1048576.0, meshBytes[1] / 1048576.0, meshBytes[2] / 1048576.0,
                    meshBytes[3] / 1048576.0, meshBytes[4] / 1048576.0, meshBytes[5] / 1048576.0);
        for (uint32_t t = 0; t < pak.count(fsw::pc::Pak::Texture); ++t) {
            int w0, h0, w1, h1;
            CHECK(pak.textureSize(t, &w0, &h0) == small.textureSize(t, &w1, &h1) && w0 == w1 && h0 == h1);
            fsw::pc::Pak::Volume v0, v1;
            const bool volume = pak.readVolume(t, v0);
            CHECK(volume == small.readVolume(t, v1));
            if (volume) CHECK(v0.texels.size() == v1.texels.size() &&
                              std::equal(v0.texels.begin(), v0.texels.end(), v1.texels.begin()));
        }
        // the animation keys some DXT5 blocks carry (CAnimation::PostPostLoad) read the same from the stripped pak
        // (the stripped pak read as the Vita reads it: the texture block apart, fsw/main/level.cpp LoadLevel)
        fsw::PakView before, after, whole;
        std::vector<fsw::scene::AnimationSet> a, b;
        const uint64_t split = fsw::pc::Pak::headSize(stripped);
        CHECK(split > 0x800 && split <= stripped.size());
        CHECK(before.Load(file) && whole.Load(stripped) &&
              after.LoadPcBorrowedHead(std::span(stripped).first(size_t(split)),
                                       {stripped.begin() + std::ptrdiff_t(split), stripped.end()}));
        CHECK(after.MainSize() == whole.MainSize() && std::equal(after.Main(), after.Main() + after.MainSize(), whole.Main()));
        CHECK(after.TextureBlockSize() == whole.TextureBlockSize() &&
              std::equal(after.TextureBlock(), after.TextureBlock() + after.TextureBlockSize(), whole.TextureBlock()));
        CHECK(fsw::LoadAnimationSets(before, &a, nullptr) && fsw::LoadAnimationSets(after, &b, nullptr));
        CHECK(a.size() == b.size());
        size_t tracks = 0;
        for (size_t i = 0; i < a.size(); ++i) {
            CHECK(a[i].anims.size() == b[i].anims.size());
            for (size_t j = 0; j < a[i].anims.size(); ++j) {
                CHECK(a[i].anims[j].tracks.size() == b[i].anims[j].tracks.size());
                for (size_t k = 0; k < a[i].anims[j].tracks.size(); ++k, ++tracks)
                    CHECK(a[i].anims[j].tracks[k].rot == b[i].anims[j].tracks[k].rot &&
                          a[i].anims[j].tracks[k].pos == b[i].anims[j].tracks[k].pos);
            }
        }
        after.ReleaseTextureBlock();
        CHECK(!after.TextureBlock() && !after.TextureBlockSize() && after.Pc()->textures().empty() &&
              after.MainSize() == whole.MainSize());
        std::printf("%s: %zu animation tracks identical\n", name, tracks);
        std::printf("%s: %u records (%u UBC), %.1f MiB cache, pak %.1f -> %.1f MiB\n", name, records, blocks,
                    plan.total / 1048576.0, file.size() / 1048576.0, stripped.size() / 1048576.0);
    }
    return 0;
}

int main() {
    using namespace fsw::vita;
    auto hash = [](const std::string& name) { return fsw::sha256Hex(name.data(), name.size()); };
    auto check = [&](std::string data) {
        std::istringstream stream(data);
        return verify(stream, hash);
    };
    auto row = hash("file") + " file\n";
    auto data = manifest(row);
    CHECK(check(data));
    auto discPack = [&](std::string rows) {
        return manifest(rows).replace(0, sizeof(version) - 1, discVersion);
    };
    auto disc = hash("FSW.BLT") + " FSW.BLT\n";
    CHECK(check(discPack(disc)));
    CHECK(!check(discPack(row)));
    CHECK(!check(discPack(hash("Chapters/Shell.pak") + " Chapters/Shell.pak\n" + disc)));
    CHECK(!check(discPack(disc + hash("vita/pc/Shell.gxm") + " vita/pc/Shell.gxm\n")));
    CHECK(!check(discPack(disc).replace(11, 2, "ZZ")));
    CHECK(!check(data.substr(0, data.size()-1)));
    data[0] = 'X';
    CHECK(!check(data));
    CHECK(!check(manifest(row+row)));
    CHECK(!check(manifest(hash("file")+" other\n")));
    CHECK(!check(manifest(hash("../file")+" ../file\n")));
    if (int failed = handheldCache()) return failed;
    if (int failed = pcCache()) return failed;
    // The bundled FFmpeg 7.1 demuxer reports EIO at the last XMV packet.
    // Opening the first attract loop must drain its complete stereo track.
    if (const char* xbox = std::getenv("FSW_TEST_XBOX_INSTALL"); xbox && *xbox && fsw::media::Bink::available()) {
        fsw::media::Bink input;
        CHECK(input.open(std::filesystem::path(xbox) / "Attract/Attract1.stream"));
        CHECK(input.next() && input.pcm.size() > 60 * 48000 * 2);
        CHECK(input.open(std::filesystem::path(xbox) / "Attract/Attract1.stream", {}, 30));
        CHECK(input.fps == 30 && input.frames == 1830);
        MMI::YuvFrame frame;
        for (int i = 0; i < input.frames; ++i) {
            CHECK(input.nextYuv(frame) && input.frame == i);
            CHECK(frame.width == 640 && frame.height == 480 && frame.y && frame.cb && frame.cr);
        }
        CHECK(!input.nextYuv(frame) && input.rewind() && input.nextYuv(frame) && input.frame == 0);
    }
    {
        std::istringstream index(std::string("\3\0\0\0\2\0\0\0", 8)), video("abcd");
        std::vector<uint8_t> unit;
        CHECK(readAccessUnit(index, video, unit) && unit.size() == 3 && unit[2] == 'c');
        CHECK(!readAccessUnit(index, video, unit));
        CHECK(!readAccessUnit(index, video, unit));
        std::istringstream invalid(std::string(4, char(0xff)));
        CHECK(!readAccessUnit(invalid, video, unit) && unit.size() == 2);
    }
    {
        // the in-game movies' AVC: where they go, which videos they are, and the IDR test the Vita seeks with
        CHECK(ipuMoviePath("FSWINTRO.STREAM") == "vita/video/FSWINTRO");
        std::vector<std::string> names;
        for (const auto* v : ipuMovieEntries()) names.push_back(v->name);
        CHECK((names == std::vector<std::string>{"FSWCONCEPT.STREAM", "TRAINING1.STREAM", "TRAINING2.STREAM",
                                                 "TRAINING3.STREAM", "TRAINING4.STREAM", "TRAINING5.STREAM",
                                                 "FSWINTRO.STREAM", "FSWOUTRO.STREAM"}));
        const uint8_t sps[] = {0, 0, 0, 1, 0x67, 0x42}, idr[] = {0, 0, 1, 0x65}, p[] = {0, 0, 0, 1, 0x41, 0};
        CHECK(firstNalType(sps, sizeof sps) == 7 && firstNalType(idr, sizeof idr) == 5 && firstNalType(p, sizeof p) == 1);
        CHECK(firstNalType(sps, 3) == -1);
    }
    {
        // Mixed start codes, SEI with an escaped start code, an SPS straddling the read buffer.
        const std::string idr("\0\0\0\1\x67\0\0\1\x68\0\0\1\x06\0\0\3\1\0\0\1\x65", 21);
        const std::string p("\0\0\0\1\x41", 5);
        const auto inter = p + std::string(65534 - idr.size() - p.size(), 'x');
        auto test = [&](const std::string& data, unsigned frames) {
            std::istringstream input(data);
            std::ostringstream output;
            Movie info;
            info.width = info.height = 32;
            info.rate = 30;
            info.scale = 1;
            info.frames = frames;
            return indexMovie(input, output, info) ? output.str() : std::string();
        };
        std::istringstream index(test(idr + inter + idr, 3));
        Movie header;
        uint32_t sizes[3];
        CHECK(index.read(reinterpret_cast<char*>(&header), sizeof header) && header.frames == 3);
        CHECK(index.read(reinterpret_cast<char*>(sizes), sizeof sizes));
        CHECK(sizes[0] == idr.size() && sizes[1] == inter.size() && sizes[2] == idr.size());
        CHECK(test(idr + p, 1).empty() && test(idr, 2).empty() && test(p, 1).empty());
        CHECK(test(idr + idr.substr(0, 9), 1).empty() && test(idr + p.substr(0, 4), 1).empty());
    }
    for (auto count : {16u, 256u, 257u}) {
        fsw::render::TextureImage src;
        src.width = 32;
        src.height = 16;
        src.levels = {std::vector<uint32_t>(512), std::vector<uint32_t>(128, 0x80800000)};
        for (unsigned i = 0; i < 512; ++i) src.levels[0][i] = 0x80800000 + i % count;
        std::stringstream stream;
        CHECK(writeTexture(stream, 17, src));
        Texture dst;
        std::vector<uint8_t> raw;
        CHECK(readTexture(stream, dst, raw));
        CHECK(dst.index == 17 && dst.levels == 2);
        CHECK(dst.bits == (count == 16 ? 4u : count == 256 ? 8u : 32u));
        fsw::gxm::LinearTexture expected;
        CHECK(expected.pack(src) && raw == expected.bytes && dst.paletteBytes() == expected.offset);
        std::istringstream truncated(stream.str().substr(0, 65));
        CHECK(!readTexture(truncated, dst, raw));
    }
    {
        // The smaller mip introduces the seventeenth colour. Both levels
        // must use P8 and address a single palette before either image.
        fsw::render::TextureImage image;
        image.width = 32;
        image.height = 8;
        image.levels = {std::vector<uint32_t>(256), std::vector<uint32_t>(64, 17)};
        for (unsigned i = 0; i < 256; ++i) image.levels[0][i] = 1 + i % 16;
        std::stringstream cache;
        CHECK(writeTexture(cache, 0, image));
        CHECK(writeTexture(cache, 1, image));
        for (unsigned i = 0; i < 2; ++i) {
            Texture record;
            fsw::render::PreparedTexture data;
            CHECK(readTexture(cache, record, data.bytes));
            CHECK(record.index == i && record.bits == 8 && record.paletteBytes() == 1024);
            CHECK(data.bytes.size() == 1024 + 256 + 64 && data.bytes[64] == 17);
            CHECK(data.bytes[1024 + 15] == 15 && data.bytes[1024 + 256] == 16);
        }
    }
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / ("fsw-vpk-" + std::to_string(std::random_device{}()));
    CHECK(fs::create_directory(root));
    struct Cleanup {
        fs::path root;
        ~Cleanup() { std::error_code ec; fs::remove_all(root, ec); }
    } cleanup{root};
    {
        const auto path = root / "sample.yuv";
        const uint8_t samples[] = {16,16,16,16,128,128,235,235,235,235,128,128};
        std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(samples), sizeof samples);
        PanelReel reel;
        CHECK(!reel.open(path, 1, 4, 2));
        CHECK(!PanelReel().open(path, 2, 2, 3));
        CHECK(reel.open(path, 2, 2, 2));
        uint8_t pixels[16];
        CHECK(!reel.decode(-1, pixels) && !reel.decode(2, pixels));
        for (int i : {0, 1, 0, 0, 1, 1}) {
            CHECK(reel.decode(i, pixels));
            CHECK(pixels[0] == (i ? 255 : 0) && pixels[15] == 128);
        }
    }
    {
        // Clock and loop of a prepared reel independent of any video archive.
        MMI::IPUSTREAM stream;
        auto decoder = [](int frame, uint8_t* dst) { *dst = uint8_t(frame); return true; };
        CHECK(!stream.OpenFrames(180, 780, 0, 30, decoder));
        CHECK(!stream.OpenFrames(180, 780, 3, 0, decoder));
        CHECK(stream.OpenFrames(180, 780, 3, 30, decoder));
        CHECK(stream.IsOpen() && stream.Width() == 180 && stream.Height() == 780);
        stream.SetLoop(true);
        for (int f : {0, 1, 1, 2, 2, 0}) {
            CHECK(stream.Play(1.f/60) == f && *stream.Pixels() == f);
        }
        CHECK(stream.Close() && !stream.IsOpen());
        CHECK(stream.OpenFrames(640, 480, 3, 30, decoder));
        stream.SetLoop(false);
        for (int f : {0, 1, 1, 2, 2, 2, 3}) CHECK(stream.Play(1.f/60) == f);
        CHECK(!stream.Failed());
    }
    {
        const auto path = root / "sample.pcm";
        const int16_t pcm[] = {100, -50, 1234, -2345, 1000, 23};
        std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(pcm), sizeof pcm);
        MoviePcm source(path);
        int16_t out[8]{};
        CHECK(source.valid() && source.Channels() == 2 && source.Read(out, 2) == 2);
        CHECK(source.Read(out + 4, 2) == 1 && !std::memcmp(out, pcm, sizeof pcm));
        CHECK(source.Read(out, 1) == 0 && source.Rewind() && source.Read(out, 4) == 3);
        CHECK(!MoviePcm(root / "missing.pcm").valid());
    }
    const auto file = root / "test.vpk";
    if (auto* sample = std::getenv("FSW_TEST_VPK")) fs::copy_file(sample, file);
    else std::ofstream(file, std::ios::binary) << "PK\003\004eboot.bin sce_sys/param.sfo";
    const auto sha = fsw::install::hashFile(file);
    using fsw::install::Status;
    CHECK(vpk(root, file, "", "bad").status == Status::BadData);
    CHECK(!fs::exists(root / "FSW.vpk"));
    CHECK(vpk(root, file, "", sha, [](const auto&) { return false; }).status == Status::Cancelled);
    CHECK(!fs::exists(root / "FSW.vpk.partial"));
    CHECK(vpk(root, file, "", sha).status == Status::Ok);
    CHECK(fsw::install::hashFile(root / "FSW.vpk") == sha);
    CHECK(vpk(root, file, "", sha).status == Status::Busy);
    fsw::launcher::LauncherSettings settings;
    settings.vitaUrl = "https://github.com/acme/project/releases/latest/download/other.vpk";
    settings.vitaSha256 = sha;
    CHECK(fsw::launcher::saveLauncherSettings(settings, root / "settings.ini"));
    auto loaded = fsw::launcher::loadLauncherSettings(root / "settings.ini");
    CHECK(loaded.vitaUrl == settings.vitaUrl && loaded.vitaSha256 == sha);
    {
        // The owner's mods go to the Vita as stored chunks with the same files, bytes and asset entries.
        namespace a = fsw::assets;
        const auto install = root / "install", vitaRoot = root / "vita";
        CHECK(overrides(install, vitaRoot));  // no overrides: nothing to do
        CHECK(!fs::exists(vitaRoot / a::kFolder / a::kOverrideIndexName));
        std::vector<uint8_t> text(300000, 'x'), payload(70000);
        for (size_t i = 0; i < payload.size(); ++i) payload[i] = uint8_t(i * 7 / 5);
        std::vector<a::Source> sources{a::BytesSource(text, "LANGUAGE/TEXT_ENG.LNG", ""),
                                       a::BytesSource(payload, "#texture/0101", "")};
        sources[1].flags = a::kInternal;
        sources[1].assetKind = a::kTextureOverride;
        sources[1].assetKey[0] = 1, sources[1].assetKey[31] = 1;
        std::string error;
        CHECK(a::Write(install / a::kFolder, a::kOverrideIndexName, "override-", sources, {}, nullptr, &error));
        auto before = a::Library::Load(install / a::kFolder, a::kOverrideIndexName);
        CHECK(before && before->compressedChunks() > 0);
        CHECK(overrides(install, vitaRoot, &error));
        auto after = a::Library::Load(vitaRoot / a::kFolder, a::kOverrideIndexName, &error);
        CHECK(after && after->compressedChunks() == 0 && after->fileCount() == 2);
        for (uint32_t i = 0; i < 2; ++i) {
            const auto& info = after->info(i);
            const auto& want = info.path == "LANGUAGE/TEXT_ENG.LNG" ? text : payload;
            CHECK(info.size == want.size() && info.flags == (&want == &payload ? uint32_t(a::kInternal) : 0u));
            std::vector<uint8_t> got(want.size());
            CHECK(after->open(i)->read(0, got.data(), got.size()) && got == want);
        }
        auto entries = after->assetEntries();
        CHECK(entries.size() == 1 && entries[0].kind == a::kTextureOverride && entries[0].key[31] == 1);
        CHECK(after->info(entries[0].file).path == "#texture/0101");
    }
    {
        // The language packages go to the Vita as stored chunks (index.fswi + lang-*.fswp), their movies as plain files.
        namespace a = fsw::assets;
        const auto install = root / "lang-install", vitaRoot = root / "lang-vita";
        const auto plain = root / "plain-vita";
        std::string error;
        CHECK(languages(install, plain, &error));
        const auto base = a::Library::Load(plain / a::kFolder, a::kIndexName, &error);
        CHECK(base && base->compressedChunks() == 0 && base->find(fsw::install::kRussianTable) &&
              base->find(a::LanguageInfoPath("Russian")) && base->find(a::LanguageInfoPath("English")));
        CHECK(fs::exists(plain / a::kFolder / "lang-russian.fswp"));
        // A packed install made before the translation was available.
        std::vector<uint8_t> table(200000, 'f'), movie(100000, 'm'), level(50000, 'l');
        const std::string info = "[language]\nname = French\ncode = FRE\ntext = Languages/French/Text.lng\n";
        std::vector<a::Source> sources{a::BytesSource(table, "Languages/French/Text.lng", "lang-french"),
                                       a::BytesSource(movie, "Languages/French/Movies/ATTRACT1.PSS", "lang-french"),
                                       a::BytesSource({info.begin(), info.end()}, "Languages/French/language.ini", "lang-french"),
                                       a::BytesSource(level, "Chapters/Training1.PAK", "level-training1")};
        CHECK(a::Write(install / a::kFolder, a::kIndexName, "", sources, {}, nullptr, &error));
        std::vector<std::string> movies;
        CHECK(languages(install, vitaRoot, &error, &movies));
        // the movie: a plain file for the conversion
        CHECK(movies.size() == 1 && movies[0] == "Languages/French/Movies/ATTRACT1.PSS");
        CHECK(fs::file_size(vitaRoot / movies[0]) == movie.size());
        auto after = a::Library::Load(vitaRoot / a::kFolder, a::kIndexName, &error);
        CHECK(after && after->compressedChunks() == 0 && after->find(a::LanguageInfoPath("Russian")));
        CHECK(after && after->find("Languages/French/Text.lng") && after->find("Languages/French/language.ini") &&
              !after->find("Languages/French/Movies/ATTRACT1.PSS") && !after->find("Chapters/Training1.PAK"));
        CHECK(fs::exists(vitaRoot / a::kFolder / "lang-french.fswp"));
        CHECK(after && after->find(fsw::install::kRussianTable) && fs::exists(vitaRoot / a::kFolder / "lang-russian.fswp"));

        // --keep-plain upgrades can supply loose files alongside an older package.
        const auto loose = root / "loose-vita";
        fs::create_directories(install / "Languages/French/Movies");
        std::ofstream(install / "Languages/French/language.ini") << info;
        std::ofstream(install / "Languages/French/Text.lng") << "loose";
        std::ofstream(install / movies[0]) << "first";
        std::ofstream(install / "Languages/French/Movies/second.bik") << "second";
        movies.clear();
        CHECK(languages(install, loose, &error, &movies));
        CHECK(movies.size() == 2);
        CHECK(fs::file_size(loose / "Languages/French/Movies/ATTRACT1.PSS") == 5);
        CHECK(fs::file_size(loose / "Languages/French/Movies/second.bik") == 6);
        after = a::Library::Load(loose / a::kFolder, a::kIndexName, &error);
        CHECK(after && after->find("Languages/French/language.ini"));
        auto id = after->find("Languages/French/Text.lng");
        CHECK(id && after->info(*id).size == 5);
        // Mod movies take precedence over both copies and need one conversion.
        sources = {a::BytesSource(movie, "Languages/French/Movies/ATTRACT1.PSS", "")};
        CHECK(a::Write(install / a::kFolder, a::kOverrideIndexName, "override-", sources, {}, nullptr, &error));
        CHECK(overrides(install, loose, &error, &movies));
        CHECK(movies.size() == 2 && fs::file_size(loose / "Languages/French/Movies/ATTRACT1.PSS") == movie.size());
    }
}
