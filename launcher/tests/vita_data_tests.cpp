// Optional end-to-end checks on a prepared export, including the handheld's
// file-backed audio path. FSW_TEST_VITA_PACK points at the prepared data/FSW.
#include "bolt/mmifile.h"
#include "vita.h"
#include "import/pc/audio.h"
#include "import/pc/files.h"
#include "import/pc/handheld.h"
#include "game/level_data.h"
#include "import/pc/scene.h"
#include "interface/crc.h"
#include "platform/vita_formats.h"
#include "prepared/gxm_cache.h"
#include "platform/gxm_texture.h"
#include "platform/vita_panels.h"
#include "platform/vita_pcm.h"
#include "video/video_table.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iterator>
#include <set>
#include <sstream>
#include <cstdio>
#include <map>
#include <cstdlib>

#define CHECK(test) do { if (!(test)) { std::fprintf(stderr, "failure on line %d: %s\n", __LINE__, #test); return 1; } } while (false)

namespace fs = std::filesystem;
using namespace fsw;

static int audioBanks(const fs::path& root, const char* name) {
    const auto path = root / "Chapters" / name;
    auto bytes = pc::readFile("Chapters/" + std::string(name));
    pc::Pak pak;
    pc::Audio banks;
    CHECK(pak.load(bytes) && banks.load(pak, path));
    // Compare the first access and subsequent reads
    // against the raw in-pak banks for both imported editions.
    pc::Audio resident;
    CHECK(resident.load(pak) && resident.waveCount() == banks.waveCount());
    unsigned internal = 0;
    for (size_t i = 0; i < resident.waveCount(); ++i) {
        if (resident.inFolder(i)) continue;
        ++internal;
        std::vector<uint8_t> raw;
        uint32_t format;
        CHECK(resident.encoded(i, raw, format));
        for (int j = 0; j < 3; ++j) {
            std::vector<uint8_t> fromFile;
            uint32_t other;
            CHECK(banks.encoded(i, fromFile, other) && fromFile == raw && other == format);
        }
        if (internal % 16) continue;
        const auto id = pc::Audio::First + uint32_t(i);
        const auto a = resident.wave(id, 0), b = banks.wave(id, 0);
        CHECK(a && b && a->rate == b->rate && a->channels.size() == b->channels.size());
        for (size_t j = 0; j < a->channels.size(); ++j) CHECK(a->channels[j].pcm == b->channels[j].pcm);
    }
    // Revisit earlier clips after later entries have occupied the cache.
    for (size_t i = resident.waveCount(); i-- > 0;) {
        if (resident.inFolder(i)) continue;
        std::vector<uint8_t> expected, actual;
        uint32_t a, b;
        CHECK(resident.encoded(i, expected, a) && banks.encoded(i, actual, b));
        CHECK(a == b && expected == actual);
    }
    std::printf("%s: %u in-pak waves matched on repeated reads\n", name, internal);
    unsigned streams = 0, mono = 0, stereo = 0;
    // Cover short voices, effects and ambience too. Decode a nonempty
    // sample from each named bank, including banks stored inside the pak.
    for (const auto& [bank, ids] : banks.waveBanks()) {
        if (ids.empty()) continue;
        const auto index = ids.front();
        std::vector<uint8_t> encoded;
        uint32_t format;
        CHECK(banks.encoded(index, encoded, format) && !encoded.empty());
        const auto sample = banks.wave(pc::Audio::First + index, 0);
        CHECK(sample && sample->rate == int((format >> 5) & 0x3ffffff));
        CHECK(sample->channels.size() == ((format >> 2) & 7));
        for (const auto& ch : sample->channels) CHECK(ch.mainFrames());
        std::printf("%s sample: %s, %u Hz, %zu channels\n", bank.c_str(),
                    (format & 3) == 1 ? "Xbox ADPCM" : "PCM", unsigned(sample->rate), sample->channels.size());
    }
    std::map<int, size_t> rates;
    std::array<int16_t, 2 * 1601> chunk;
    for (size_t i = 0; i < banks.waveCount(); ++i) {
        const auto id = pc::Audio::First + uint32_t(i);
        ++rates[banks.waveRate(id)];
        const int channels = banks.waveChannels(id);
        CHECK(channels == 1 || channels == 2);
        channels == 1 ? ++mono : ++stereo;
        if (!banks.streamed(id)) continue;
        ++streams;
        auto stream = banks.stream(id, 0);
        const auto wave = banks.wave(id, 0);
        CHECK(stream && stream->Channels() == channels && wave && wave->rate == banks.waveRate(id));
        CHECK(int(wave->channels.size()) == channels);
        // Cross both ADPCM block and 32-block read boundaries.
        size_t at = 0;
        while (const auto n = stream->Read(chunk.data(), 1601)) {
            CHECK(at + n <= wave->channels[0].pcm.size());
            for (int ch = 0; ch < channels; ++ch)
                for (size_t j = 0; j < n; ++j)
                    CHECK(chunk[j * channels + ch] == wave->channels[ch].pcm[at + j]);
            at += n;
        }
        CHECK(at && at == wave->channels[0].pcm.size());
    }
    std::printf("%s: %u mono, %u stereo, %u streamed waves matched decoded PCM\n", name, mono, stereo, streams);
    for (auto [rate, count] : rates) std::printf("%d Hz: %zu waves\n", rate, count);
    CHECK(mono && stereo && streams && rates.contains(44100));
    return 0;
}

static auto weights(const uint8_t* bones, const float* blend, unsigned count) {
    std::array<std::pair<int, int>, 3> result{};
    const int x = int(std::lround(blend[0] * 255)), y = int(std::lround(blend[1] * 255));
    const int w[] = {x, y, 255 - x - y};
    unsigned next = 0;
    for (unsigned i = 0; i < count; ++i)
        if (w[i]) result[next++] = {bones[i], w[i]};
    return result;
}

static int checkShadow(scene::ShadowVolumeGeometry a, const scene::ShadowVolumeGeometry& b) {
    pc::compactShadow(a);
    CHECK(a.vertices.size() == b.vertices.size() && a.triangles.size() == b.triangles.size());
    CHECK(a.faces.size() == 3 * b.faces.size());
    for (size_t i = 0; i < a.vertices.size(); ++i) {
        const auto& x = a.vertices[i];
        const auto& y = b.vertices[i];
        CHECK(!std::memcmp(x.pos, y.pos, sizeof x.pos));
        CHECK(weights(x.bones, x.weights, x.count) == weights(y.bones, y.weights, y.count));
    }
    for (size_t i = 0; i < a.triangles.size(); ++i) {
        const auto& x = a.triangles[i];
        const auto& y = b.triangles[i];
        for (int k = 0; k < 3; ++k) {
            CHECK(x.v[k] == y.v[k] && y.face[k] < b.faces.size());
            const auto f = a.faces[x.face[k]], g = b.faces[y.face[k]];
            CHECK((f.p == g.p && f.q == g.q && f.r == g.r) ||
                  (f.p == g.q && f.q == g.r && f.r == g.p) ||
                  (f.p == g.r && f.q == g.p && f.r == g.q));
        }
    }
    return 0;
}

static int checkTextureCache(const fs::path& path) {
    using namespace fsw::prepared;
    const bool disc = path.parent_path().filename() == "textures";
    const bool converted = path.parent_path().filename() == "ps2look";
    const auto name = path.stem().string() + ".pak";
    auto bytes = disc ? ReadFSWFile(name.c_str()) : pc::readFile("Chapters/" + name);
    const auto source = identify(bytes);
    PakView pak;
    CHECK(pak.Load(std::move(bytes)) && bool(pak.Pc()) != disc);
    const auto format = path.extension() == ".fswl" ? GxmFormat::Level : GxmFormat::Separate;
    GxmCache raw;
    std::ifstream cpu(path, std::ios::binary);
    CHECK(raw.open(path, format, source, pak, converted) && cpu);
    unsigned images = 0, native = 0;
    while (raw.more()) {
        vita::Texture t, u;
        std::vector<uint8_t> payload;
        render::PreparedTexture rows;
        ImageRef ref;
        CHECK(raw.next(t, payload, 0, true, false, &ref));
        CHECK(GxmCache::reread(cpu, format, ref, t.index, u, rows.bytes, 0, false));
        CHECK(t.index == u.index && !u.swizzled);
        ++images;
        if (!t.swizzled) {
            CHECK(rows.bytes == payload);
            continue;
        }
        ++native;
        rows.offset = unsigned(u.paletteBytes());
        rows.bits = u.bits;
        CHECK(rows.bytes.size() == u.bytes());
        CHECK(t.minAlpha == gxm::MinAlpha(rows, u.width, u.height, u.levels) + 1);
        std::vector<uint8_t> expected(rows.offset + gxm::SwizzledBytes(u.width, u.height, u.levels, u.bits));
        std::copy_n(rows.bytes.begin(), rows.offset, expected.begin());
        gxm::Swizzle(rows.bytes.data() + rows.offset, expected.data() + rows.offset,
                     u.width, u.height, u.levels, u.bits);
        CHECK(payload == expected);
    }
    if (converted && format == GxmFormat::Level) {
        scene::Scene scene;
        CHECK(raw.buildScene(scene, false, nullptr).ok);
    }
    CHECK(raw.complete() && !cpu.bad());
    std::printf("%s: %u records including %u native texel arrays\n", path.filename().string().c_str(), images, native);
    return 0;
}

static int handheldScene(const fs::path& root, const fs::path& level, bool checked) {
    const auto bytes = pc::readFile("Chapters/" + level.filename().string());
    pc::Pak pak;
    CHECK(pak.load(bytes));
    if (!pak.count(pc::Pak::Descriptor)) return 0;
    std::printf("Checking %s\n", level.filename().string().c_str());
    const auto cache = root / pc::handheld::folder / level.stem();
    // The comparison below rewinds the dictionary to check the encoder
    // and both shadow fallbacks. Recover the two original streams from
    // checked records on the test host only.
    std::stringstream file, textures;
    if (checked) {
        std::ifstream input(fs::path(cache).replace_extension(".fswl"), std::ios::binary);
        prepared::Reader reader;
        CHECK(reader.open(input, prepared::identify(bytes)));
        prepared::Buffer payload;
        for (const auto& entry : reader.directory()) {
            CHECK(reader.next(entry.section, entry.key, payload));
            auto& stream = entry.section == prepared::Section::GxmTexture ? textures : file;
            CHECK(stream.write(reinterpret_cast<const char*>(payload.data()), payload.size()));
        }
        CHECK(reader.complete());
    } else {
        std::ifstream mesh(fs::path(cache).replace_extension(".mesh"), std::ios::binary);
        std::ifstream images(fs::path(cache).replace_extension(".gxm"), std::ios::binary);
        CHECK((file << mesh.rdbuf()) && (textures << images.rdbuf()));
    }
    pc::handheld::Reader prepared(file);
    scene::Scene original, converted;
    const auto ref = pc::buildScene(pak, original, false, false);
    std::vector<game::LevelOccluder> boxes;
    pc::handheld::gpuExtrusion = true;
    const auto got = pc::buildScene(pak, converted, false, false, &prepared, &boxes);
    pc::handheld::gpuExtrusion = false;
    // The stripped pak contains no cached texels. It must still
    // produce the complete mesh stream on its own, byte for byte.
    {
        scene::Scene source;
        std::stringstream geometry;
        CHECK(pc::buildScene(pak, source, false, false).ok);
        CHECK(vita::writeHandheldGeometry(pak, source, geometry));
        file.clear();
        file.seekg(0);
        CHECK(file && std::equal(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>(),
                                 std::istreambuf_iterator<char>(geometry), std::istreambuf_iterator<char>()));
    }
    CHECK(!boxes.empty() == pak.xbox());
    CHECK(boxes.size() == prepared.boxes.size());
    for (size_t i = 0; i < boxes.size(); ++i) {
        const auto& source = prepared.boxes[i];
        const auto& box = boxes[i];
        const auto centre = box.transform.Translation();
        CHECK(centre.x == source.x && centre.z == source.z && centre.y == source.top * .5f);
        CHECK(box.halfExtent.y == centre.y && box.halfExtent.x == source.halfX && box.halfExtent.z == source.halfZ);
    }
    if (pak.xbox()) std::printf("%zu draw boxes\n", boxes.size());
    if (!got.ok) std::fprintf(stderr, "%s\n", got.error.c_str());
    CHECK(ref.ok && got.ok && ref.descriptors == got.descriptors && ref.nodeOffset == got.nodeOffset);
    CHECK(ref.shadowVolumes == got.shadowVolumes && original.nodes.size() == converted.nodes.size());
    CHECK(original.meshes.size() == converted.meshes.size() && original.materials.size() == converted.materials.size());
    unsigned bodies = 0, draws = 0, masks = 0, reduced = 0;
    for (size_t i = 0; i < original.nodes.size(); ++i) {
        const auto& a = original.nodes[i];
        const auto& b = converted.nodes[i];
        CHECK(a.nameCrc == b.nameCrc && a.flags == b.flags && a.parent == b.parent && a.radius == b.radius);
        if (a.mesh == b.mesh) { CHECK(a.bones == b.bones); continue; }
        CHECK(a.nameCrc == CalcLowerCRC("us01_body_lod1"));
        CHECK(std::any_of(original.nodes.begin(), original.nodes.end(), [&](const auto& n) {
            return n.parent == a.parent && n.nameCrc == CalcLowerCRC("us01_body_lod2") &&
                   b.mesh == n.mesh && b.bones == n.bones;
        }));
        ++bodies;
    }
    std::set<int> lightmaps;
    for (size_t i = 0; i < original.materials.size(); ++i) {
        const auto& a = original.materials[i];
        const auto& b = converted.materials[i];
        CHECK(b.combine == render::TextureCombine::Standard && b.envSurface < 0);
        if (a.combine != render::TextureCombine::Lightmap) continue;
        CHECK(b.m.lightingMode() == 3 && b.surfaceCount >= 2);
        lightmaps.insert(pak.surfaceTexture(b.surfaces[b.surfaceCount - 1]));
    }
    while (textures.peek() != EOF) {
        vita::Texture t;
        std::vector<uint8_t> data;
        const auto start = textures.tellg();
        CHECK(vita::readTexture(textures, t, data));
        if (t.particleMip) {
            const auto end = textures.tellg();
            vita::Texture burst;
            std::vector<uint8_t> bytes;
            CHECK(!lightmaps.contains(t.index) && textures.seekg(start));
            CHECK(vita::readTexture(textures, burst, bytes, 0, true, true) && textures.tellg() == end);
            CHECK(burst.width * 2 == t.width && burst.height * 2 == t.height && burst.levels == 1);
            CHECK(burst.index == t.index && burst.format == t.format && burst.dropped == 1);
            const size_t off = vita::Texture::blockBytes(t.format, t.width, t.height, 0);
            CHECK(bytes.size() == vita::Texture::blockBytes(t.format, t.width, t.height, 1));
            CHECK(off + bytes.size() <= data.size() && std::equal(bytes.begin(), bytes.end(), data.begin() + off));
        }
        if (!lightmaps.contains(t.index)) continue;
        CHECK(t.width <= 512 && t.height <= 512 && t.levels == 1);
        ++masks;
    }
    CHECK(masks == lightmaps.size());
    // Force both shadow fallbacks through the real scene reader before
    // selecting the alternate geometry in the comparison scene.
    file.clear();
    CHECK(file.seekg(0));
    pc::handheld::Reader fallback(file);
    scene::Scene off;
    pc::handheld::bodyMaterials = false;
    pc::handheld::preparedShadows = false;
    pc::handheld::xboxOcclusion = false;
    boxes.clear();
    const auto normal = pc::buildScene(pak, off, false, false, &fallback, &boxes);
    pc::handheld::xboxOcclusion = true;
    CHECK(boxes.empty());
    pc::handheld::preparedShadows = true;
    pc::handheld::bodyMaterials = true;
    CHECK(normal.ok && normal.shadowVolumes == ref.shadowVolumes && off.meshes.size() == original.meshes.size());
    CHECK(fallback.known.size() == prepared.known.size());
    unsigned omitted = 0, reordered = 0;
    std::set<int> replaced;
    for (const auto& slot : pc::bodySlots(original, {}, true)) {
        const auto& near = original.nodes[slot.nearNode];
        const auto& middle = original.nodes[slot.middleNode];
        const auto& result = converted.nodes[slot.nearNode];
        CHECK(result.mesh == middle.mesh && result.bones == middle.bones);
        const auto& before = off.nodes[slot.nearNode];
        if (prepared.omitted[near.mesh]) {
            CHECK(before.mesh == result.mesh && prepared.omitted[near.mesh] == slot.indices);
            CHECK(std::count_if(original.nodes.begin(), original.nodes.end(),
                              [&](const auto& n) { return n.mesh == near.mesh; }) == 1);
            replaced.insert(near.mesh);
        } else if (before.mesh == near.mesh) {
            ++reordered;
        }
    }
    for (size_t i = 0; i < prepared.omitted.size(); ++i) {
        if (!prepared.omitted[i]) continue;
        ++omitted;
        CHECK(replaced.contains(int(i)));
        CHECK(std::none_of(converted.nodes.begin(), converted.nodes.end(), [&](const auto& n) { return n.mesh == int(i); }));
    }
    if (level.stem() == "Chapter1_1") CHECK(omitted && !reordered);
    if (level.stem() == "Training1") CHECK(omitted && reordered);
    std::printf("%u omitted skins, %u reordered materials\n", omitted, reordered);
    const auto changed = vita::selectShadowLods(original);
    unsigned heads = 0;
    for (const auto& n : original.nodes) {
        if (n.mesh < 0 || !changed[n.mesh]) continue;
        CHECK(n.nameCrc == CalcLowerCRC("lod1_head_shadow"));
        const auto& a = converted.meshes[n.mesh].prims.front();
        const auto& b = off.meshes[n.mesh].prims.front();
        CHECK(a.geometry && b.geometry && a.geometry->indices.size() < b.geometry->indices.size());
        CHECK(std::any_of(original.nodes.begin(), original.nodes.end(), [&](const auto& o) {
            return o.parent == n.parent && o.nameCrc == CalcLowerCRC("lod2_head_shadow") && o.mesh >= 0 &&
                   !converted.meshes[o.mesh].prims.empty() && converted.meshes[o.mesh].prims.front().geometry == a.geometry;
        }));
        ++heads;
    }
    if (level.stem() == "Chapter1_1") CHECK(heads);
    unsigned volumes = 0;
    for (size_t i = 0; i < original.meshes.size(); ++i) {
        const auto& a = original.meshes[i];
        const auto& b = converted.meshes[i];
        CHECK(a.prims.size() == b.prims.size() && a.boneIndex == b.boneIndex && a.palette == b.palette);
        for (size_t j = 0; j < a.prims.size(); ++j) {
            const auto& p = a.prims[j];
            const auto& q = b.prims[j];
            if (prepared.omitted[i]) {
                CHECK(p.kind == scene::PrimitiveKind::Skinned && p.material == q.material);
                CHECK(q.kind == scene::PrimitiveKind::None && !q.geometry && !q.colours && !q.shadow);
                continue;
            }
            CHECK(p.kind == q.kind && p.material == q.material && bool(p.geometry) == bool(q.geometry));
            if (p.shadow) {
                CHECK(q.shadow && !checkShadow(*p.shadow, *q.shadow));
                const auto& stream = q.shadow->stream;
                CHECK(stream.indices.empty() == pak.xbox());
                if (!pak.xbox()) {
                    CHECK(stream.indices.size() == 3 * q.shadow->triangles.size());
                    for (size_t k = 0; k < stream.indices.size(); ++k) {
                        const auto& t = q.shadow->triangles[k / 3];
                        const auto& f = q.shadow->faces[t.face[k % 3]];
                        const auto& v = stream.corners.at(stream.indices[k]);
                        CHECK(v[0] == 9 + t.v[k % 3] && v[1] == 9 + f.p && v[2] == 9 + f.q && v[3] == 9 + f.r);
                    }
                }
                if (level.stem() == "Chapter1_1")
                    CHECK(q.shadow->vertices.size() == 125 && q.shadow->faces.size() == 246 &&
                          q.shadow->triangles.size() == 984);
                ++volumes;
            }
            if (!p.geometry || p.geometry->indices.empty()) continue;
            ++draws;
            const auto& g = *p.geometry;
            const auto& h = *q.geometry;
            CHECK(g.indices.size() == h.indices.size() && g.vertices.size() >= h.vertices.size());
            CHECK(q.colours->rgba.size() == h.vertices.size());
            const bool baked = p.material >= 0 && original.materials[p.material].m.lightingMode() == 2;
            for (size_t k = 0; k < g.indices.size(); ++k) {
                const auto u = g.indices[k], v = h.indices[k];
                const auto& x = g.vertices[u];
                const auto& y = h.vertices[v];
                CHECK(!std::memcmp(x.pos, y.pos, sizeof x.pos) && !std::memcmp(x.normal, y.normal, sizeof x.normal));
                CHECK(!std::memcmp(x.uv, y.uv, sizeof x.uv) &&
                      !std::memcmp(x.uvLightmap, y.uvLightmap, sizeof x.uvLightmap));
                CHECK(weights(x.bones, x.weights, (x.flags >> 8) & 3) ==
                      weights(y.bones, y.weights, (y.flags >> 8) & 3));
                reduced += ((x.flags >> 8) & 3) > ((y.flags >> 8) & 3);
                const auto c = p.colours->rgba[u];
                auto expected = c & 0xff000000;
                for (unsigned shift : {0, 8, 16}) {
                    const auto value = (c >> shift) & 255;
                    expected |= (baked ? (value + 1) / 2 : value) << shift;
                }
                CHECK(q.colours->rgba[v] == expected);
            }
        }
    }
    unsigned rigidCount = 0, points = 0;
    for (const auto& g : prepared.known) {
        const auto encoded = g->bounds;
        CHECK(encoded.ready == (!g->skinned && g->vertices.size() >= 16));
        if (!encoded.ready) continue;
        ++rigidCount;
        points += unsigned(g->vertices.size());
        g->bounds = {};
        g->measureBounds();
        CHECK(g->bounds.ready);
        CHECK(!std::memcmp(&g->bounds.centre, &encoded.centre, sizeof encoded.centre));
        CHECK(!std::memcmp(&g->bounds.half, &encoded.half, sizeof encoded.half));
    }
    std::printf("%u rigid boxes, %u vertices covered\n", rigidCount, points);
    CHECK(draws && prepared.known.size() <= draws && int(volumes) == ref.shadowVolumes);
    if (level.stem() == "Chapter1_1") CHECK(volumes && bodies && masks && reduced && prepared.known.size() < draws);
    std::printf("%u head pairs, %u shadows, %u draws, %zu unique, %u body skins, %u sun masks, %u reduced blends\n",
                heads, volumes, draws, prepared.known.size(), bodies, masks, reduced);
    return 0;
}

int main() {
    const auto* pack = std::getenv("FSW_TEST_VITA_PACK");
    if (!pack || !*pack) return 77;
    const fs::path root = pack;
    MMI::SetBOLTPath(root);
    std::ifstream inventory(root / vita::inventory, std::ios::binary);
    std::vector<fs::path> caches;
    CHECK(vita::verify(inventory, [&](const std::string& name, const std::string&) {
        if (name.ends_with(".gxm") || name.ends_with(".fswl")) caches.push_back(root / name);
        return fs::is_regular_file(root / name);
    }, vita::PackUse::Playback));
    CHECK(!caches.empty());
    const bool checked = caches.front().extension() == ".fswl";
    for (const auto& path : caches) {
        CHECK((path.extension() == ".fswl") == checked);
        CHECK(!checkTextureCache(path));
    }
    using namespace vita;
    Movie info;
    if (!pc::installed()) {
        // US and European archives must both produce the reel and all
        // in-game movies. The original IPU sound stays inside the archive.
        CHECK(std::ranges::any_of(std::array{"US", "EF", "JP", "KR"}, [&](const char* region) {
            return fs::exists(root / "BOLT" / ("MMIVID" + std::string(region) + ".BLT"));
        }));
        CHECK(fs::file_size(root / panelPath) > 0);
        for (const auto* v : ipuMovieEntries()) {
            const auto base = (root / ipuMoviePath(v->name)).string();
            std::ifstream index(base + ".avc", std::ios::binary);
            CHECK(index.read(reinterpret_cast<char*>(&info), sizeof info) && info.valid());
            CHECK(fs::file_size(base + ".h264") > 0);
        }
        return 0;
    }
    CHECK(std::ifstream(root / panelInfo, std::ios::binary).read(reinterpret_cast<char*>(&info), sizeof info));
    CHECK(info.valid() && info.width == 180 && info.height == 6 * 130);
    PanelReel reel;
    CHECK(reel.open(root / panelPath, info.width, info.height, info.frames));
    std::vector<uint8_t> pixels(info.width * info.height * 4);
    CHECK(reel.decode(0, pixels.data()) && reel.decode(int(info.frames - 1), pixels.data()));
    CHECK(reel.decode(0, pixels.data()));
    const bool xbox = !fs::exists(root / "Chapters/DL1.PAK");
    for (const auto& video : kVideoTable) {
        if (video.panelReel() || (video.type == 1 && video.member < 0)) continue;
        const auto stem = SeparateMovieName(video);
        if (stem == "MMI" || (!xbox && (stem.starts_with("ATTRACT") || stem.starts_with("TRAINING")))) continue;
        const auto base = (root / ipuMoviePath(video.name)).string();
        std::ifstream index(base + ".avc", std::ios::binary), data(base + ".h264", std::ios::binary);
        CHECK(index.read(reinterpret_cast<char*>(&info), sizeof info) && info.valid());
        CHECK(info.width == 640 && info.height == 480 && double(info.rate) / info.scale <= 30.0);
        std::vector<uint8_t> unit;
        for (uint32_t i = 0; i < info.frames; ++i) CHECK(readAccessUnit(index, data, unit));
        CHECK(index.peek() == EOF && data.peek() == EOF);
        MoviePcm sound(base + ".pcm");
        std::array<int16_t, 3200> samples;
        CHECK(sound.valid() && sound.Read(samples.data(), 1600) == 1600);
        std::printf("%s: %u pictures\n", video.name, unsigned(info.frames));
    }
    for (const auto& file : fs::directory_iterator(root / "Chapters"))
        if (file.path().extension() == ".PAK") CHECK(!handheldScene(root, file.path(), checked));
    CHECK(!audioBanks(root, "Shell.pak"));
    CHECK(!audioBanks(root, "Training1.PAK"));
    return 0;
}
