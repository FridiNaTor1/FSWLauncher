// Rays through the bodies of a level: made-up ones near its props, vehicles and people. Needs the installed game.
//   th_ray_tests [LEVEL]              any hit and the closest one agree, forth and back
//   th_ray_tests LEVEL --write FILE   writes the rays; tools/th/rays.py lets the original answer them
//   th_ray_tests LEVEL --edges FILE   writes rays that only just meet or miss: by the edges of the level's triangles, up to
//                                     1.5 ten thousandths of their size to either side, long and short, along an axis, with
//                                     an end on the wall, and through triangles nearly without an area
//   th_ray_tests LEVEL --time         how long a ray takes
//   th_ray_tests LEVEL FILE           compares the answers
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokMOPP.h"
#include "fswth/physics/CHavokUtils.h"
#include "level_setup.h"

using namespace fswth;

static int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
            failures++; \
        } \
    } while (0)

struct Ray {
    ZeroVector3 from, to;
    int layer;
};

static std::vector<Ray> MakeRays(const import::World &world, int count) {
    std::vector<ZeroVector3> places;
    for (auto *node = CHavokManager::Get()._kAllBodies.Minimum(); node; node = node->Next())
        if (const ZeroObject *object = node->info->_pReference)
            places.push_back(ZeroVector3(object->_WorldMtx.posit___));
    for (const import::WorldChunk &chunk : world.chunks)
        if (chunk.tag == import::WorldTag("SLDR") || chunk.tag == import::WorldTag("CIVL") || chunk.tag == import::WorldTag("PROP")) {
            const auto matrix = test::WorldRecord<ZeroMatrix>(chunk);  // all begin with their place
            places.push_back(ZeroVector3(matrix.posit___));
        }
    std::sort(places.begin(), places.end(), [](const ZeroVector3 &a, const ZeroVector3 &b) {
        return a.x != b.x ? a.x < b.x : a.z != b.z ? a.z < b.z : a.y < b.y;  // the tree is in the order of the addresses
    });
    uint32_t seed = 12345;
    const auto Random = [&seed](float low, float high) {
        seed = seed * 1664525u + 1013904223u;
        return low + (high - low) * float(seed >> 8) / 16777216.0f;
    };
    static constexpr int layers[] = {HK_LAYER_RAYCAST_STATICONLY, HK_LAYER_RAYCAST_DEFAULT, HK_LAYER_RAYCAST_BULLET, HK_LAYER_RAYCAST_CAMERA};
    std::vector<Ray> rays;
    for (int i = 0; i < count; i++) {
        const ZeroVector3 &place = places[size_t(Random(0.0f, float(places.size()))) % places.size()];
        const ZeroVector3 from(place.x + Random(-4.0f, 4.0f), place.y + Random(0.1f, 2.5f), place.z + Random(-4.0f, 4.0f));
        const float angle = Random(-3.1415927f, 3.1415927f), length = Random(0.0f, 1.0f) < 0.5f ? Random(1.0f, 8.0f) : Random(8.0f, 60.0f);
        ZeroVector3 to(from.x + Zero_sin(angle) * length, from.y + Random(-0.3f, 0.2f) * length, from.z + Zero_cos(angle) * length);
        if (i % 4 == 3)
            to = ZeroVector3(from.x, from.y - 10.0f, from.z);
        rays.push_back({from, to, layers[i / 4 % 4]});
    }
    return rays;
}

static std::vector<Ray> MakeEdgeRays(int count) {
    const hkMeshShape *mesh = CHavokManager::Get()._pStandardMOPP->GetShape()->getMesh();
    std::vector<int> all, small;
    for (int i = 0; i < mesh->m_part.m_numTriangles; i++) {
        const hkTriangleShape t = mesh->getTriangle(static_cast<unsigned int>(i));
        const hkVector4 n = (t.m_vertices[1] - t.m_vertices[0]).cross(t.m_vertices[2] - t.m_vertices[0]);
        if (n.dot3(n) > 1e-12f)
            (n.dot3(n) < 1e-7f ? small : all).push_back(i);
    }
    uint32_t seed = 54321;
    const auto Random = [&seed](float low, float high) {
        seed = seed * 1664525u + 1013904223u;
        return low + (high - low) * float(seed >> 8) / 16777216.0f;
    };
    std::vector<Ray> rays;
    for (int i = 0; i < count; i++) {
        const int kind = i % 8;
        const bool tiny = kind == 7 && !small.empty();
        const std::vector<int> &from = tiny ? small : all;
        const hkTriangleShape t =
                mesh->getTriangle(static_cast<unsigned int>(from[size_t(Random(0.0f, float(from.size()))) % from.size()]));
        // Past one edge, at each fifth place past two at once
        float weight[3];
        const int k = i / 8 % 3;
        weight[k] = tiny ? 0.333f : Random(-1.5e-4f, 1.5e-4f);
        weight[(k + 1) % 3] = tiny ? 0.333f : i / 24 % 5 == 4 ? Random(-1.5e-4f, 1.5e-4f) : Random(0.1f, 0.9f);
        weight[(k + 2) % 3] = 1.0f - weight[k] - weight[(k + 1) % 3];
        const hkVector4 at = t.m_vertices[0] * weight[0] + t.m_vertices[1] * weight[1] + t.m_vertices[2] * weight[2];
        hkVector4 way(Random(-1.0f, 1.0f), Random(-0.4f, 0.4f), Random(-1.0f, 1.0f));
        if (kind == 2 || kind == 3)
            way = i / 8 % 3 == 0 ? hkVector4(1, 0, 0) : i / 8 % 3 == 1 ? hkVector4(0, 1, 0) : hkVector4(0, 0, 1);
        way.normalize3();
        const float length = kind == 1 || kind == 3 ? 40.0f : 2.0f;
        const hkVector4 a = kind == 4 ? at : at - way * Random(0.1f * length, length);
        const hkVector4 b = kind == 5 ? at : at + way * Random(0.1f * length, length);
        rays.push_back({ZeroVector3(a.x, a.y, a.z), ZeroVector3(b.x, b.y, b.z), HK_LAYER_RAYCAST_STATICONLY});
    }
    return rays;
}

static bool Cast(const Ray &ray, CHavokUtils::CCastResult &result) {
    result = CHavokUtils::CCastResult(0xff);
    return CHavokUtils::CastRay(ray.from, ray.to, result, static_cast<HK_LAYER>(ray.layer), 0);
}

static void Agree(const std::vector<Ray> &rays) {
    int hits = 0, back = 0;
    for (const Ray &ray : rays) {
        CHavokUtils::CCastResult result;
        const bool hit = Cast(ray, result);
        CHECK(hit == CHavokUtils::CastRay(ray.from, ray.to, static_cast<HK_LAYER>(ray.layer), 0));
        if (!hit)
            continue;
        hits++;
        CHECK(result._fTime >= 0.0f && result._fTime <= 1.0f && std::fabs(result._kNormal.GetLength() - 1.0f) < 1e-3f);
        // Shorter by a finger nothing is in the way any more
        const ZeroVector3 way = ray.to - ray.from;
        const float t = result._fTime - 0.02f / way.GetLength();
        if (t > 0.0f)
            back += CHavokUtils::CastRay(ray.from, ray.from + way * t, static_cast<HK_LAYER>(ray.layer), 0);
    }
    std::printf("%zu rays, %d hits, %d in front of the closest\n", rays.size(), hits, back);
    CHECK(hits > int(rays.size()) / 3 && !back);
}

static int shown = 6;  // of each kind of difference

static const char *Word(bool b) {
    return b ? "hit" : "no";
}

// `ray FROM TO LAYER : HIT TIME POINT NORMAL MATERIAL TYPE NAME`
static void Compare(const char *path) {
    std::ifstream in(path);
    std::string line;
    int count = 0, hits = 0, wrong = 0;
    std::map<std::string, int> kinds;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string word;
        Ray ray;
        int hit = 0, material = 0, type = 0;
        float time = 0;
        ZeroVector3 point, normal;
        uint32_t name = 0;
        words >> word >> ray.from.x >> ray.from.y >> ray.from.z >> ray.to.x >> ray.to.y >> ray.to.z >> ray.layer >> word >> hit;
        if (!words || word != ":")
            continue;
        if (hit)
            words >> time >> point.x >> point.y >> point.z >> normal.x >> normal.y >> normal.z >> material >> type >> name;
        count++;
        CHavokUtils::CCastResult result;
        const bool here = Cast(ray, result);
        hits += here;
        std::string kind;
        if (here != bool(hit)) {
            kind = here ? "only here" : "only there";
        } else if (hit) {
            const uint32_t object = result._pObject ? result._pObject->id.crc : 0;
            if ((result._kPoint - point).GetLength() > 1e-3f)
                kind = "point";
            else if ((result._kNormal - normal).GetLength() > 1e-3f)
                kind = "normal";
            else if (result._eMaterial != material)
                kind = "material";
            else if (result._eType != type)
                kind = "type";
            else if (object != name)
                kind = "object";
        }
        if (kind.empty())
            continue;
        if (kinds[kind]++ < shown)
            std::printf("  %s, layer %d, from %.2f %.2f %.2f: there %s %.5f material %d type %d %08x, here %s %.5f material %d type %d %08x\n",
                    kind.c_str(), ray.layer, ray.from.x, ray.from.y, ray.from.z, Word(hit), time, material, type, name, Word(here), here ? result._fTime : 0.0f,
                    here ? result._eMaterial : 0, here ? result._eType : 0, here && result._pObject ? result._pObject->id.crc : 0);
        wrong++;
    }
    std::printf("%d rays, %d hits, %d differ\n", count, hits, wrong);
    for (const auto &[kind, n] : kinds)
        std::printf("  %s %d\n", kind.c_str(), n);
    CHECK(count && !wrong);
}

int main(int argc, char **argv) {
    const char *install = std::getenv("FSW_TEST_TH_INSTALL");
    if (!install) {
        std::puts("skipped: FSW_TEST_TH_INSTALL is not set");
        return 77;
    }
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    test::LevelSetup setup;
    std::string error;
    if (!setup.Begin(install, error) ||
            !setup.Load(std::filesystem::path(install) / "chapters" / (std::string(argc > 1 ? argv[1] : "BD_startbusdepot") + ".pak"), error)) {
        std::puts(error.c_str());
        return 1;
    }
    CHavokManager::Get().InitLoaded();
    if (argc > 3 && argv[2][0] != '-')
        shown = std::atoi(argv[3]);
    const std::string option = argc > 2 ? argv[2] : "";
    if (option == "--time") {
        const std::vector<Ray> rays = MakeRays(setup.world, 20000);
        for (int round = 0; round < 5; round++) {
            const auto start = std::chrono::steady_clock::now();
            int hits = 0;
            for (int i = 0; i < 20; i++)
                for (const Ray &ray : rays) {
                    CHavokUtils::CCastResult result;
                    hits += Cast(ray, result);
                }
            const std::chrono::duration<double, std::nano> took = std::chrono::steady_clock::now() - start;
            std::printf("%.1f ns a ray, %d hits\n", took.count() / (20.0 * double(rays.size())), hits / 20);
        }
    } else if ((option == "--write" || option == "--edges") && argc > 3) {
        std::ofstream out(argv[3]);
        out.precision(9);
        for (const Ray &ray : option == "--edges" ? MakeEdgeRays(4000) : MakeRays(setup.world, 3000))
            out << "ray " << ray.from.x << ' ' << ray.from.y << ' ' << ray.from.z << ' ' << ray.to.x << ' ' << ray.to.y << ' ' << ray.to.z << ' '
                << ray.layer << '\n';
    } else if (argc > 2) {
        Compare(argv[2]);
    } else {
        Agree(MakeRays(setup.world, 20000));
    }
    setup.Unload();
    std::printf("%d failures\n", failures);
    return failures != 0;
}
