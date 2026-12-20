// Optional end-to-end checks on a prepared export, including the handheld's
// file-backed audio path. FSW_TEST_VITA_PACK points at the prepared data/FSW.
#include "bolt/mmifile.h"
#include "vita.h"
#include "import/pc/audio.h"
#include "import/pc/files.h"
#include "import/pc/handheld.h"
#include "import/pc/scene.h"
#include "interface/crc.h"
#include "platform/vita_formats.h"
#include "platform/vita_panels.h"
#include "platform/vita_pcm.h"
#include "video/video_table.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <set>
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

static bool sameSkin(const render::MeshVertex& a, const render::MeshVertex& b) {
    auto weights = [](const render::MeshVertex& v) {
        std::array<std::pair<int, int>, 3> result{};
        const int x = int(std::lround(v.weights[0] * 255)), y = int(std::lround(v.weights[1] * 255));
        const int w[] = {x, y, 255 - x - y};
        unsigned next = 0;
        for (unsigned i = 0; i < ((v.flags >> 8) & 3); ++i)
            if (w[i]) result[next++] = {v.bones[i], w[i]};
        return result;
    };
    return weights(a) == weights(b);
}

static int handheldScene(const fs::path& root, const fs::path& level) {
    const auto bytes = pc::readFile("Chapters/" + level.filename().string());
    pc::Pak pak;
    CHECK(pak.load(bytes));
    if (!pak.count(pc::Pak::Descriptor)) return 0;
    std::printf("Checking %s\n", level.filename().string().c_str());
    const auto cache = root / pc::handheld::folder / level.stem();
    std::ifstream file(fs::path(cache).replace_extension(".mesh"), std::ios::binary);
    pc::handheld::Reader prepared(file);
    scene::Scene original, converted;
    const auto ref = pc::buildScene(pak, original, false, false);
    const auto got = pc::buildScene(pak, converted, false, false, &prepared);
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
    std::ifstream textures(fs::path(cache).replace_extension(".gxm"), std::ios::binary);
    while (textures.peek() != EOF) {
        vita::Texture t;
        std::vector<uint8_t> data;
        CHECK(vita::readTexture(textures, t, data));
        if (!lightmaps.contains(t.index)) continue;
        CHECK(t.width <= 512 && t.height <= 512 && t.levels == 1);
        ++masks;
    }
    CHECK(masks == lightmaps.size());
    for (size_t i = 0; i < original.meshes.size(); ++i) {
        const auto& a = original.meshes[i];
        const auto& b = converted.meshes[i];
        CHECK(a.prims.size() == b.prims.size() && a.boneIndex == b.boneIndex && a.palette == b.palette);
        for (size_t j = 0; j < a.prims.size(); ++j) {
            const auto& p = a.prims[j];
            const auto& q = b.prims[j];
            CHECK(p.kind == q.kind && p.material == q.material && bool(p.geometry) == bool(q.geometry));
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
                CHECK(sameSkin(x, y));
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
    CHECK(draws && prepared.known.size() <= draws);
    if (level.stem() == "Chapter1_1") CHECK(bodies && masks && reduced && prepared.known.size() < draws);
    std::printf("%u draws, %zu unique, %u body skins, %u sun masks, %u reduced blends\n",
                draws, prepared.known.size(), bodies, masks, reduced);
    return 0;
}

int main() {
    const auto* pack = std::getenv("FSW_TEST_VITA_PACK");
    if (!pack || !*pack) return 77;
    const fs::path root = pack;
    MMI::SetBOLTPath(root);
    using namespace vita;
    Movie info;
    if (!pc::installed()) {
        // US and European archives must both produce the reel and all
        // in-game movies. The original IPU sound stays inside the archive.
        CHECK(fs::exists(root / "BOLT/MMIVIDUS.BLT") || fs::exists(root / "BOLT/MMIVIDEF.BLT"));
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
        if (file.path().extension() == ".PAK") CHECK(!handheldScene(root, file.path()));
    CHECK(!audioBanks(root, "Shell.pak"));
    CHECK(!audioBanks(root, "Training1.PAK"));
    return 0;
}
