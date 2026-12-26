// Compare the disc and prepared importers on the same level. A lightmapped
// instance can have different UVs even when it uses the same vertex record.
#include "game/finger_skin.h"
#include "import/ps2/scene_pak.h"
#include "main/fswfile.h"
#include "main/level.h"
#include "main/settings.h"
#include "mmi/system.h"
#include "prepared/bank.h"
#include "prepared/level.h"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <random>
#include <set>
#include <sstream>

using namespace fsw;
namespace fs = std::filesystem;

namespace {
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " #x "\n"; return false; } } while (false)

bool compare(const scene::Scene& original, const scene::Scene& loaded) {
    CHECK(original.meshes.size() == loaded.meshes.size());
    std::set<const scene::MeshGeometry*> geometry;
    std::set<const scene::MeshColours*> colours;
    size_t draws = 0;
    for (size_t i = 0; i < original.meshes.size(); ++i) {
        const auto& a = original.meshes[i].prims;
        const auto& b = loaded.meshes[i].prims;
        CHECK(a.size() == b.size());
        for (size_t j = 0; j < a.size(); ++j) {
            const auto& p = a[j];
            const auto& q = b[j];
            CHECK(p.kind == q.kind && bool(p.geometry) == bool(q.geometry));
            CHECK(p.descFlags == q.descFlags && p.lighting == q.lighting && p.material == q.material);
            if (!p.geometry) continue;
            ++draws;
            geometry.insert(q.geometry.get());
            colours.insert(q.colours.get());
            const auto& x = *p.geometry;
            const auto& y = *q.geometry;
            CHECK(x.indices.size() == y.indices.size() && x.runs.size() == y.runs.size());
            for (size_t k = 0; k < x.runs.size(); ++k) {
                CHECK(x.runs[k].first == y.runs[k].first && x.runs[k].count == y.runs[k].count &&
                      x.runs[k].culled == y.runs[k].culled);
            }
            for (size_t k = 0; k < x.indices.size(); ++k) {
                const auto u = x.indices[k], v = y.indices[k];
                CHECK(p.colours->rgba[u] == q.colours->rgba[v]);
                CHECK(!std::memcmp(&x.vertices[u], &y.vertices[v], sizeof(render::MeshVertex)));
            }
        }
    }
    // Both repeated draws and distinct colour streams on shared geometry.
    CHECK(geometry.size() < colours.size() && colours.size() < draws);
    return true;
}

bool check(const fs::path& file) {
    GameState state;
    prepared::enabled = false;
    CHECK(LoadLevel(GetPakFilePath("Chapter1_1").c_str(), state));
    auto& level = *CurrentLevel();
    CHECK(!level.prepared && !level.pak.Pc());
    scene::Scene original, loaded;
    CHECK(BuildScene(level.pak, &original, false, false).ok);
    const auto bytes = ReadFSWFile("Chap1_1.pak");
    {
        std::ofstream out(file, std::ios::binary);
        std::stringstream unused;
        prepared::ImageBank bank(unused);
        CHECK(prepared::writeLevel(out, level.pak, prepared::identify(bytes), bank, {}));
        out.close();
        CHECK(out && !bank.size());
    }
    level.prepared = std::make_shared<prepared::Level>();
    CHECK(level.prepared->open(file, bytes) && InitLevel());
    CHECK(BuildScene(level.pak, &loaded, false, false).ok && level.prepared->complete());
    CHECK(compare(original, loaded));
    // A headset's player and partner have fingers in both.
    game::FingerSkins fingers, again;
    game::importFingers(original, fingers);
    game::importFingers(loaded, again);
    CHECK(!fingers.empty() && fingers.size() == again.size());
    for (const auto& [mesh, rig] : fingers)
        CHECK(again.count(mesh) && !std::memcmp(rig.joint, again.at(mesh).joint, sizeof rig.joint));
    return true;
}
}  // namespace

int main() {
    const auto* root = std::getenv("FSW_TEST_INSTALL");
    if (!root || !*root) return 77;
    MMI::SetBOLTPath(root);
    ResetFSWFileSystem();
    const auto dir = fs::temp_directory_path() / ("fsw-disc-" + std::to_string(std::random_device{}()));
    if (!fs::create_directory(dir)) return 1;
    const auto file = dir / "level.fswl";
    const bool ok = check(file);
    FreeLevel();
    fs::remove(file);
    fs::remove(dir);
    return !ok;
}
