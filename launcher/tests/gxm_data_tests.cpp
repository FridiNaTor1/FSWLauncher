// Exercise the same streams as the handheld launcher. With --all, check
// every level in FSW_TEST_INSTALL instead of just the first chapter.
#include "vita.h"
#include "prepare_gxm.h"
#include "assets/vfs.h"
#include "bolt/mmifile.h"
#include "import/pc/files.h"
#include "import/pc/handheld.h"
#include "import/pc/scene.h"
#include "main/pakview.h"
#include "prepared/gxm_import.h"
#include "platform/gxm_rigid.h"
#include "scene/rigid_layout.h"
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>

using namespace fsw;
using namespace fsw::prepared;

namespace {
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " #x "\n"; return false; } } while (false)

Bytes asBytes(std::string_view s) {
    return {reinterpret_cast<const uint8_t*>(s.data()), s.size()};
}

// Build the bounded upload in descriptor order. A slice starting in the
// middle must select the same slot and the same local indices as a full draw.
bool checkLayout(const std::string& name, const scene::Scene& scene) {
    scene::RigidLayout layout;
    layout.prepare(scene, 32);
    render::MeshStore store;
    size_t groups = 0, pieces = 0, vertices = 0, indices = 0;
    for (size_t i = 0; i < scene.meshes.size(); ++i) {
        const auto& mesh = scene.meshes[i];
        unsigned end = 0;
        for (const auto& group : layout.groups(i)) {
            CHECK(group.firstPrim >= end && group.count >= 2 && group.count <= 32);
            CHECK(layout.matches(scene, mesh, group) && group.bounds.ready);
            end = group.firstPrim + group.count;
            const auto id = store.createRigidBatch(layout.parts(group));
            CHECK(id);
            const auto& parts = store.get(id)->parts;
            size_t nv = 0, ni = 0;
            for (const auto& p : parts) {
                nv += p.vertices.size();
                ni += p.indices.size();
            }
            CHECK(nv <= render::shortMeshLimit);
            constexpr auto stride = gxm::RigidStream::stride;
            std::vector<uint8_t> bytes(nv * stride);
            std::vector<uint16_t> triangles(ni);
            gxm::RigidStream(bytes.data()).batch(parts, triangles.data());
            size_t vertex = 0, index = 0;
            for (size_t slot = 0; slot < group.count; ++slot) {
                const auto& p = mesh.prims[group.firstPrim + slot];
                CHECK(layout.pieces(group)[slot].firstIndex == index);
                CHECK(parts[slot].colours.data() == p.colours->rgba.data());
                for (auto ix : p.geometry->indices) CHECK(triangles[index++] == vertex + ix);
                for (auto v : p.geometry->vertices) {
                    v.flags |= uint32_t(slot) << render::meshTransformShift;
                    CHECK(!std::memcmp(bytes.data() + vertex * stride, &v, stride));
                    ++vertex;
                }
            }
            CHECK(vertex == nv && index == ni);
            ++groups;
            pieces += group.count;
            vertices += nv;
            indices += ni;
            store.destroy(id);
        }
    }
    std::cout << name << " rigid " << groups << " groups, " << pieces << " pieces, "
              << vertices << " vertices, " << indices << " indices\n";
    return true;
}

bool checkStream(const std::string& name, Source source, const PakView& pak, const std::string& textures,
                 const std::string& meshes, bool sceneData, std::stringstream& file) {
    const bool disc = !pak.Pc();
    const auto count = uint32_t(pak.TextureCount());
    CHECK(sceneData == !meshes.empty());
    // Compare the encoder's writes with a single contiguous input, then
    // decode the streamed output through both the CPU and GPU paths.
    std::ostringstream assembled;
    CHECK(writeGxm(assembled, source, asBytes(textures), asBytes(meshes)));
    CHECK(assembled.view() == file.view());
    GxmImport input;
    CHECK(input.open(file, source, pak, sceneData) && !input.complete());
    GxmLevel level;
    std::istringstream cache(textures);
    Buffer actual, expected;
    std::vector<std::streampos> offsets;
    std::vector<ImageRef> refs(count);
    auto compare = [&](size_t i, unsigned limit, bool gpu, bool bursts) {
        vita::Texture a, b;
        CHECK(vita::readTexture(cache, a, expected, limit, gpu, bursts));
        CHECK(a.index < refs.size());
        if (gpu) {
            CHECK(input.next(b, actual, limit, true, bursts, &refs[a.index]));
        } else {
            CHECK(level.texture(i, b, actual, limit, false, bursts));
        }
        CHECK(!std::memcmp(&a, &b, sizeof a) && actual == expected);
        if (!gpu) {
            CHECK(GxmLevel::reread(file, refs[a.index], a.index, b, actual, limit, bursts));
            CHECK(!std::memcmp(&a, &b, sizeof a) && actual == expected);
        }
        return true;
    };
    for (size_t i = 0; input.remaining(); ++i) {
        offsets.push_back(cache.tellg());
        CHECK(compare(i, 0, true, true));
    }
    CHECK(cache.peek() == EOF);
    if (sceneData) {
        CHECK(!input.complete());
        scene::Scene scene;
        const auto result = input.buildScene(scene, false);
        CHECK(result.ok && !scene.meshes.empty());
        CHECK(checkLayout(name, scene));
    }
    CHECK(input.complete());

    // Revisit every texture on the CPU after upload, in reverse order.
    cache.clear();
    CHECK(level.open(file, source, count, sceneData));
    for (size_t i = offsets.size(); i-- > 0;) {
        CHECK(cache.seekg(offsets[i]) && compare(i, 128, false, false));
    }
    if (sceneData) {
        vita::Texture last;
        CHECK(!offsets.empty() && level.texture(offsets.size() - 1, last, actual));
        for (size_t pos = 0; pos < meshes.size();) {
            const auto n = std::min<size_t>(8191, meshes.size() - pos);
            actual.resize(n);
            CHECK(level.geometry.read(reinterpret_cast<char*>(actual.data()), n));
            CHECK(!std::memcmp(actual.data(), meshes.data() + pos, n));
            pos += n;
        }
        CHECK(level.complete());
    }
    const char* look = disc ? "disc" : sceneData ? "converted" : "original";
    std::cout << name << " " << look << " " << offsets.size() << " images, " << textures.size()
              << " texture bytes, " << meshes.size() << " mesh bytes, "
              << file.seekg(0, std::ios::end).tellg() << " total bytes\n";
    return true;
}

bool checkLevel(const std::string& name, bool direct, Buffer data) {
    CHECK(!data.empty());
    std::ostringstream images;
    if (direct) {
        pc::Pak pak;
        PakView handheld;
        CHECK(pak.load(data));
        const auto count = pak.count(pc::Pak::Texture);
        const auto plan = vita::planPcTextures(pak);
        auto stripped = vita::stripPcPak(data, pak, plan);
        const size_t split = pc::Pak::headSize(stripped);
        CHECK(split && split <= stripped.size());
        const auto source = identify(Bytes(stripped).first(split), Bytes(stripped).subspan(split));
        CHECK(source == identify(stripped));
        CHECK(handheld.LoadPcBorrowedHead(Bytes(stripped).first(split),
                                          Buffer(stripped.begin() + split, stripped.end())));
        // Both looks use the same stripped pak. Shell has only the UI cache.
        const bool scene = pak.count(pc::Pak::Descriptor) != 0;
        std::stringstream reduced;
        {
            std::ostringstream compact;
            std::stringstream full;
            unsigned polls = 0;
            CHECK(vita::writeGxmChapter(pak, compact, full, scene ? &reduced : nullptr, [&] {
                ++polls;
                return true;
            }));
            CHECK(polls >= count && std::ranges::equal(asBytes(compact.view()), stripped));
            CHECK(vita::writePcTextures(pak, plan, images));
            CHECK(checkStream(name, source, handheld, std::move(images).str(), {}, false, full));
        }
        if (!scene) return true;
        std::ostringstream geometry, converted;
        CHECK(vita::writeHandheldScene(pak, geometry, converted));
        return checkStream(name, source, handheld, std::move(converted).str(), std::move(geometry).str(), true, reduced);
    }
    const auto source = identify(data);
    std::stringstream file;
    unsigned polls = 0;
    CHECK(vita::writeGxmDisc(data, file, [&] {
        ++polls;
        return true;
    }));
    uint32_t count;
    PakView pak;
    {
        CHECK(pak.Load(std::move(data)) && !pak.Pc());
        count = pak.TextureCount();
        scene::Scene scene;
        const auto previous = render::meshBatchLimit;
        const bool clip = render::clipRigidMeshes;
        render::meshBatchLimit = 32;  // compact disc vertices as on GXM
        render::clipRigidMeshes = true;
        const auto result = BuildScene(pak, &scene, false, false);
        render::meshBatchLimit = previous;
        render::clipRigidMeshes = clip;
        CHECK(result.ok);
        // Inspect before RigidLayout can measure any missing bounds.
        for (const auto& mesh : scene.meshes) for (const auto& prim : mesh.prims) {
            if (prim.kind != scene::PrimitiveKind::Static || !prim.geometry) continue;
            const auto& g = *prim.geometry;
            if (g.vertices.empty() || g.dynamic || g.skinned) continue;
            const auto early = g.bounds;
            CHECK(early.ready);
            g.bounds = {};
            g.measureBounds();
            CHECK(!std::memcmp(&early.centre, &g.bounds.centre, sizeof early.centre));
            CHECK(!std::memcmp(&early.half, &g.bounds.half, sizeof early.half));
        }
        CHECK(checkLayout(name, scene));
        for (uint32_t i = 0; i < count; ++i) {
            const auto t = MMI::CreatePS2Texture(pak.Texture(i), pak.TextureBlock(), pak.TextureBlockSize());
            CHECK(t.error.empty());
            auto decoded = MMI::DecodeTexture(t.tex);
            CHECK(decoded.error.empty() && !decoded.levels.empty());
            render::TextureImage img;
            img.width = decoded.levels.front().width;
            img.height = decoded.levels.front().height;
            for (auto& mip : decoded.levels) img.levels.push_back(std::move(mip.rgba));
            CHECK(vita::writeTexture(images, i, img));
        }
    }
    CHECK(polls == count);
    return checkStream(name, source, pak, std::move(images).str(), {}, false, file);
}
}  // namespace

int main(int argc, char** argv) {
    const auto* root = std::getenv("FSW_TEST_INSTALL");
    if (!root || !*root) return 77;
    MMI::SetBOLTPath(root);
    const bool direct = pc::installed();
    if (argc != 2 || std::string_view(argv[1]) != "--all") {
        const char* name = direct ? "Chapters/Chapter1_1.pak" : "Chap1_1.pak";
        return !checkLevel(name, direct, direct ? pc::readFile(name) : ReadFSWFile(name));
    }
    if (direct) {
        unsigned levels = 0;
        for (const auto& name : assets::List(std::filesystem::path(root) / "Chapters")) {
            if (!assets::NormalizePath(name).ends_with(".PAK")) continue;
            const auto path = "Chapters/" + name;
            if (!checkLevel(path, true, pc::readFile(path))) return 1;
            ++levels;
        }
        if (!levels) return 1;
        if (!pc::ps2Imported()) return 0;
    }
    unsigned levels = 0;
    for (const auto& name : ListFSWPaks()) {
        auto data = ReadFSWFile(name.c_str());
        // A mixed archive has empty slots for levels from the primary edition.
        if (direct && data.empty()) continue;
        if (!checkLevel(name, false, std::move(data))) return 1;
        ++levels;
    }
    return !levels;
}
