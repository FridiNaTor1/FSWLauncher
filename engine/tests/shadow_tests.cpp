// The stencil shadow volumes: a hole in one is noticed when it is loaded, and a picture counts the faces before what is seen
// instead of those behind it only where no eye is in the volume, nor touches it with its near plane. Between two ticks the light
// comes from the same side.
#include <algorithm>
#include <array>
#include <cmath>
#include <compare>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <vector>

#include "render/display_list.h"
#include "render/stereo.h"
#include "scene/anim.h"
#include "scene/mesh_data.h"
#include "scene/scene.h"
#include "scene/shadow_volume.h"

using namespace fsw;
using namespace fsw::scene;

static int g_failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++g_failures; } } while (0)

namespace {
std::mt19937 rnd(20041);
float real(float a, float b) { return a + (b - a) * float(rnd() % 100001) * 1e-5f; }

// A closed surface
struct Solid {
    std::vector<Vec3> points;
    std::vector<std::array<uint32_t, 3>> faces;
};
// Like a man in some posture: every direction from its middle meets the surface once, at any distance
Solid Lump(const Vec3& centre, const Vec3& size) {
    Solid s{{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}},
            {{0, 2, 4}, {2, 1, 4}, {1, 3, 4}, {3, 0, 4}, {2, 0, 5}, {1, 2, 5}, {3, 1, 5}, {0, 3, 5}}};
    for (int step = 0; step < 2; ++step) {
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> middles;
        const auto middle = [&](uint32_t a, uint32_t b) {
            const auto [at, fresh] = middles.try_emplace({std::min(a, b), std::max(a, b)}, uint32_t(s.points.size()));
            if (fresh) s.points.push_back(Normalize(s.points[a] + s.points[b]));
            return at->second;
        };
        std::vector<std::array<uint32_t, 3>> finer;
        for (const auto& f : s.faces) {
            const uint32_t x = middle(f[0], f[1]), y = middle(f[1], f[2]), z = middle(f[2], f[0]);
            finer.insert(finer.end(), {{f[0], x, z}, {x, f[1], y}, {z, y, f[2]}, {x, y, z}});
        }
        s.faces = std::move(finer);
    }
    for (Vec3& p : s.points) {
        const float k = real(.4f, 1);
        p = centre + Vec3{p.x * size.x * k, p.y * size.y * k, p.z * size.z * k};
    }
    return s;
}
// The game's form of a shadow volume: each face with its own side at all corners, and for each edge between two of them
// two triangles without area until the light moves one of the sides (import/ps2/shadow_records.cpp)
template<class Emit>
void Sides(const Solid& s, Emit emit) {
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> faceOf;
    for (uint32_t f = 0; f < s.faces.size(); ++f)
        for (int k = 0; k < 3; ++k) faceOf[{s.faces[f][size_t(k)], s.faces[f][size_t(k + 1) % 3]}] = f;
    for (uint32_t f = 0; f < s.faces.size(); ++f) emit(ShadowTriangle{{s.faces[f][0], s.faces[f][1], s.faces[f][2]}, {f, f, f}});
    for (const auto& [edge, f] : faceOf) {
        const auto [a, b] = edge;
        if (a > b) continue;
        const uint32_t g = faceOf.at({b, a});
        emit(ShadowTriangle{{a, a, b}, {f, g, g}}), emit(ShadowTriangle{{b, b, a}, {g, f, f}});
    }
}
// `original`: as its records have it, where a face's corners come in another order for each neighbour
ShadowVolumeGeometry Volume(const Solid& s, bool original = false) {
    ShadowVolumeGeometry g;
    for (const Vec3& p : s.points) g.vertices.push_back({{p.x, p.y, p.z}});
    for (const auto& f : s.faces) g.faces.push_back({f[0], f[1], f[2]});
    Sides(s, [&](const ShadowTriangle& t) {
        ShadowTriangle& out = g.triangles.emplace_back(t);
        if (original && (t.face[0] != t.face[1] || t.face[1] != t.face[2])) for (uint32_t& f : out.face) {
            const auto a = g.faces[f];
            g.faces.push_back(rnd() % 2 ? ShadowFace{a.q, a.r, a.p} : ShadowFace{a.r, a.p, a.q});
            f = uint32_t(g.faces.size() - 1);
        }
    });
    g.boneCount = 1;
    return g;
}

void Holes() {
    const Solid s = Lump({}, {1, 1, 1});
    const ShadowVolumeGeometry g = Volume(s);
    const auto closed = [](ShadowVolumeGeometry volume) {
        CHECK(!volume.closed);  // (nobody has looked)
        volume.join();
        CHECK(volume.joined);
        return volume.closed;
    };
    CHECK(closed(g));
    // A triangle of a face or of a side is missing, or turned round
    for (const size_t i : {size_t(5), g.triangles.size() - 1}) {
        ShadowVolumeGeometry hole = g;
        hole.triangles.erase(hole.triangles.begin() + ptrdiff_t(i));
        CHECK(!closed(hole));
        ShadowVolumeGeometry turned = g;
        std::swap(turned.triangles[i].v[0], turned.triangles[i].v[1]), std::swap(turned.triangles[i].face[0], turned.triangles[i].face[1]);
        CHECK(!closed(turned));
    }
    // A point that is there twice is one place, unless something moves the two apart
    ShadowVolumeGeometry twice = g;
    twice.vertices.push_back(twice.vertices[0]);
    const auto again = uint32_t(twice.vertices.size() - 1);
    for (size_t i = 0; i < twice.triangles.size(); i += 2)
        for (uint32_t& v : twice.triangles[i].v)
            if (!v) v = again;
    CHECK(closed(twice));
    twice.vertices[again].weights[0] = .5f;  // (one matrix: no weight counts)
    CHECK(closed(twice));
    auto skinned = twice;
    skinned.vertices[again].count = 2;
    CHECK(!closed(skinned));
    twice.vertices[again].pos[1] += 1e-3f;
    CHECK(!closed(twice));
    // As in the original's records: each point and each face is there once afterwards, and the volume is the same one. (But
    // for a face whose normal rounds to the light's other side when its corners come in another order.)
    const ShadowVolumeGeometry records = Volume(s, true);
    ShadowVolumeGeometry once = records;
    once.join();
    CHECK(once.closed && once.vertices.size() == s.points.size() && once.faces.size() == s.faces.size());
    CHECK(records.faces.size() > 3 * once.faces.size() && once.triangles.size() == records.triangles.size());
    int same = 0, other = 0;
    for (int i = 0; i < 200; ++i) {
        const Vec3 axis = Normalize({real(-1, 1), real(-1, 1), real(-1, 1)});
        const float half = real(0, 3.1416f), sine = std::sin(half);
        const Mat4 bone = PoseMatrix({axis.x * sine, axis.y * sine, axis.z * sine, std::cos(half)}, {real(-99, 99), real(0, 9), real(-99, 99)});
        std::vector<Vec3> a, b;
        const Vec3 light = Normalize({real(-1, 1), real(.1f, 1), real(-1, 1)});
        CHECK(BuildShadowVolume(records, &bone, 1, light, &a) && BuildShadowVolume(once, &bone, 1, light, &b) && a.size() == b.size());
        for (size_t k = 0; k < std::min(a.size(), b.size()); ++k) ++(!std::memcmp(&a[k], &b[k], sizeof a[k]) ? same : other);
    }
    std::printf("joined volumes: %d corners as before, %d not\n", same, other);
    CHECK(other * 1000 < same);
    // The static mesh: corners with a place and a normal
    MeshGeometry mesh;
    Sides(s, [&](const ShadowTriangle& t) {
        for (int k = 0; k < 3; ++k) {
            const auto& f = s.faces[t.face[k]];
            const Vec3 p = s.points[t.v[k]], n = Normalize(Cross(s.points[f[1]] - s.points[f[0]], s.points[f[2]] - s.points[f[0]]));
            mesh.indices.push_back(uint32_t(mesh.vertices.size()));
            mesh.vertices.push_back({{p.x, p.y, p.z}, {n.x, n.y, n.z}});
        }
    });
    checkClosed(mesh);
    CHECK(mesh.closed);
    mesh.vertices[mesh.indices.back()].normal[0] += .01f;
    checkClosed(mesh);
    CHECK(!mesh.closed);
    mesh.vertices[mesh.indices.back()].normal[0] -= .01f, mesh.indices.resize(mesh.indices.size() - 3);
    checkClosed(mesh);
    CHECK(!mesh.closed);
}

struct D3 { double x, y, z; };
D3 To(const Vec3& a, const Vec3& b) { return {double(b.x) - a.x, double(b.y) - a.y, double(b.z) - a.z}; }
D3 Cross(const D3& a, const D3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double Dot(const D3& a, const D3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
// How often the line from `from` through `to` enters the volume less how often it leaves it: before `to`, and from there on.
// False: it passes an edge too closely to say.
bool Crossings(const std::vector<Vec3>& corners, const Vec3& from, const Vec3& to, int& before, int& behind) {
    before = behind = 0;
    const D3 d = To(from, to);
    for (size_t i = 0; i + 3 <= corners.size(); i += 3) {
        const D3 e = To(corners[i], corners[i + 1]), f = To(corners[i], corners[i + 2]), n = Cross(e, f), o = To(corners[i], from);
        const double size = Dot(n, n), slope = Dot(d, n);
        if (size < 1e-16) continue;
        if (slope * slope < 1e-14 * size * Dot(d, d)) return false;
        const double t = -Dot(o, n) / slope;
        if (t < 0) continue;
        const D3 p{o.x + d.x * t, o.y + d.y * t, o.z + d.z * t};
        const double u = Dot(Cross(p, f), n) / size, v = Dot(Cross(e, p), n) / size, w = 1 - u - v;
        const double least = std::min({u, v, w});
        if (least < -1e-7) continue;
        if (least < 1e-7 || std::fabs(t - 1) < 1e-7) return false;
        (t < 1 ? before : behind) += slope < 0 ? 1 : -1;
    }
    return true;
}
float Distance(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) {
    const auto segment = [&](const Vec3& s, const Vec3& e) {
        const Vec3 way = e - s;
        const float square = scene::Dot(way, way), t = square > 0 ? std::clamp(scene::Dot(p - s, way) / square, 0.f, 1.f) : 0;
        const Vec3 off = p - (s + way * t);
        return std::sqrt(scene::Dot(off, off));
    };
    float best = std::min({segment(a, b), segment(b, c), segment(c, a)});
    const Vec3 n = scene::Cross(b - a, c - a);
    const float size = scene::Dot(n, n);
    if (size > 0 && scene::Dot(scene::Cross(b - a, p - a), n) >= 0 && scene::Dot(scene::Cross(c - b, p - b), n) >= 0 &&
        scene::Dot(scene::Cross(a - c, p - c), n) >= 0) best = std::min(best, std::fabs(scene::Dot(p - a, n)) / std::sqrt(size));
    return best;
}

// What says that an eye is outside, against the volume itself
void Outside() {
    const Mat4 still;
    int asked = 0, away = 0, clear = 0, wrong = 0, lines = 0, uneven = 0, below = 0;
    for (int man = 0; man < 60; ++man) {
        ShadowVolumeGeometry g = Volume(Lump({real(-3, 3), real(.8f, 1.2f), real(-3, 3)}, {.4f, .95f, .4f}), true);
        g.join();
        CHECK(g.closed);
        const float turn = real(0, 6.283f), high = man % 10 ? real(.15f, 3) : man % 20 ? .01f : 1e6f;
        const Vec3 light = Normalize({std::cos(turn), high, std::sin(turn)});
        std::vector<Vec3> corners;
        std::vector<render::Vertex> ends;
        std::vector<uint16_t> index;
        Vec3 box[2];
        render::LightColumn column;
        CHECK(BuildShadowVolume(g, &still, 1, light, &corners));
        CHECK(ProjectShadowVolumeIndexed(g, &still, 1, light, still, still, ends, index, nullptr, box, &column));
        CHECK((column.slope < 0) == (high < .03f));
        if (column.slope < 0) {
            ++below;
            continue;
        }
        const render::WorldBox bounds{{box[0].x, box[0].y, box[0].z}, {box[1].x, box[1].y, box[1].z}};
        for (int i = 0; i < 150; ++i) {
            // Near the man, or beside his shadow's way to the ground
            const Vec3 middle = Vec3{0, 1, 0} + light * (i % 2 ? -real(0, 6) : 0);
            const Vec3 eye = middle + Vec3{real(-4, 4), real(-1.5f, 1.5f), real(-4, 4)};
            constexpr float kRoom = .1f;
            const bool says = column.clearOf({eye.x, eye.y, eye.z}, kRoom, bounds);
            float least = 1e9f;
            for (size_t k = 0; k + 3 <= corners.size(); k += 3) least = std::min(least, Distance(eye, corners[k], corners[k + 1], corners[k + 2]));
            int before = 0, behind = 0;
            const Vec3 up = eye + Vec3{real(-.3f, .3f), 1, real(-.3f, .3f)};
            if (!Crossings(corners, eye, up, before, behind)) continue;
            const int around = before + behind;  // (0: the eye is outside)
            ++asked;
            away += !around && least > 2 * kRoom;
            clear += says;
            wrong += says && (around || least < kRoom * .999f);
            if (!says) continue;
            for (int k = 0; k < 10; ++k) {
                const Vec3 seen = middle + Vec3{real(-2, 2), real(-2, 1), real(-2, 2)};
                if (!Crossings(corners, eye, seen, before, behind)) continue;
                ++lines;
                uneven += before != -behind;
            }
        }
    }
    std::printf("shadow volumes: %d eyes, %d well outside, %d said to be, %d of them wrong; %d lines of sight, %d uneven\n", asked, away, clear, wrong, lines, uneven);
    CHECK(below == 3 && asked > 6000 && !wrong && clear * 10 > away * 7 && lines > 30000 && !uneven);
}

// The eyes of a picture: a headset's two, and a camera between two ticks
void Pictures() {
    using namespace render;
    const Thing scene;
    const auto list = [&](float x, float low, float high) {  // a camera at `x` that looks along z, and a volume from `low` to `high`
        DisplayList l;
        float view[4][4]{}, proj[4][4]{};
        for (int k = 0; k < 3; ++k) view[k][k] = 1;
        view[3][0] = -x;
        // (the near plane 25 cm away, the picture 1 : 1 to the side and .7 : 1 up)
        proj[0][0] = 320, proj[1][1] = -320, proj[2][0] = 2048, proj[2][1] = 2048, proj[2][3] = 1;
        proj[2][2] = 8000, proj[3][2] = .25f * (16777216.f - 8000);
        LightColumn column;
        CHECK(column.from(0, 1, 0));
        const WorldBox box{{low, -9, -9}, {high, 9, 9}};
        column.add(box);
        const BoxedObject in{0, l.useCamera(scene, view, proj, 0)};
        CHECK(l.addBoxed(in, box, &column) == 1 && l.addBoxed(in, box) == 2 && l.addBoxed({0, 0}, box, &column) == 3);
        return l;
    };
    const float corner = .25f * std::sqrt(1 + 1 + .7f * .7f) + .02f;
    const auto place = [](const DisplayList& l, const DisplayList* before, float fraction) {
        std::vector<Vertex> none(1);
        l.writePose(nullptr, nullptr, before, fraction, none.data());
    };
    for (const bool written : {false, true}) {
        const auto near = list(0, corner - .01f, 9), far = list(0, corner + .01f, 9);
        if (written) place(near, nullptr, 1), place(far, nullptr, 1);
        CHECK(!near.outside(1) && far.outside(1));
        CHECK(!far.outside(0) && !far.outside(2) && !far.outside(3) && !far.outside(4));  // (no volume, no camera, nothing)
    }
    // Two metres from one tick to the next, past a volume in the middle
    const auto then = list(0, .9f, 1.1f), now = list(2, .9f, 1.1f);
    for (const auto& [fraction, out] : {std::pair{0.f, true}, {.1f, true}, {.5f, false}, {.9f, true}, {1.f, true}}) {
        place(now, &then, fraction);
        CHECK(now.outside(1) == out);
    }
    // A headset: 4 cm to the near plane, and both eyes count
    stereo::anchor.scene = scene;
    stereo::Eye eyes[2];
    for (int e = 0; e < 2; ++e) {
        eyes[e].view = {};
        eyes[e].view.m[3][0] = e ? -.032f : .032f;
        eyes[e].left = e ? -.84f : -1.38f, eyes[e].right = e ? 1.38f : .84f, eyes[e].up = .97f, eyes[e].down = -1.43f;
    }
    const float reach = .04f * std::sqrt(1 + 1.38f * 1.38f + 1.43f * 1.43f) + .02f;
    const auto beside = list(0, .032f + reach - .01f, 9), clear = list(0, .032f + reach + .01f, 9);
    stereo::current = &eyes[0];
    for (const bool both : {false, true}) {
        stereo::second = both ? &eyes[1] : nullptr;
        place(beside, nullptr, 1), place(clear, nullptr, 1);
        CHECK(beside.outside(1) == !both && clear.outside(1));
    }
    stereo::current = stereo::second = nullptr;
    stereo::anchor = {};
}

// A weapon that falls turns a good way between two ticks: in every picture on that way the light has to come from the same side
void Turning() {
    using namespace render;
    const Thing scene;
    const Vec3 light = Normalize({-.84f, .54f, .1f});
    const auto list = [&](float turn) {
        const float s = std::sin(turn / 2);
        const Mat4 at = PoseMatrix({.6f * s, 0, .8f * s, std::cos(turn / 2)}, {3, 5, 20});
        Mat4 back;
        CHECK(Inverse(at, &back));
        const Vec3 seen = TransformVector(light, back);
        DisplayList l;
        MeshUniforms u{};
        u.mode[0] = kMeshShadow;
        u.dirAxis[0][0] = seen.x, u.dirAxis[1][0] = seen.y, u.dirAxis[2][0] = seen.z;
        std::memcpy(u.modelView, at.m, sizeof u.modelView);  // (from the origin along z)
        u.proj[0][0] = 320, u.proj[1][1] = -320, u.proj[2][0] = u.proj[2][1] = 2048, u.proj[2][3] = 1;
        u.proj[2][2] = 8000, u.proj[3][2] = .25f * (16777216.f - 8000);
        float view[4][4]{};
        for (int k = 0; k < 3; ++k) view[k][k] = 1;
        l.addMeshUniforms(u, {scene, 7, 0, 3, 0, l.useCamera(scene, view, u.proj, 0), true});
        return l;
    };
    const auto before = list(0), now = list(1.5f);
    stereo::Eye eye;  // (at the origin as well)
    eye.left = -1, eye.right = 1, eye.up = 1, eye.down = -1;
    stereo::anchor.scene = scene;
    for (const bool headset : {false, true}) {
        stereo::current = headset ? &eye : nullptr;
        MeshUniforms row{};
        uint64_t held = 0;
        for (const float fraction : {.2f, .5f, 1.f, .8f}) {
            now.writePose(&row, nullptr, &before, fraction, nullptr, held);
            held = now.contents();  // (from now on the row is there already)
            const Mat4 at = Mat4::FromFloats(&row.modelView[0][0]);
            const Vec3 way = TransformVector({row.dirAxis[0][0], row.dirAxis[1][0], row.dirAxis[2][0]}, at) - light;
            CHECK(std::sqrt(Dot(way, way)) < 1e-4f);
            CHECK((std::memcmp(row.modelView, now.meshUniforms()[0].modelView, sizeof row.modelView) == 0) == (fraction == 1));
        }
    }
    stereo::current = nullptr;
    stereo::anchor = {};
}

// A man's body casts the shadow of a skin, his head that of a rigid mesh. In every picture between two ticks both have to be in
// the same place, or the one slides about on the other. Here they are the same solid on the same bone, for some men who run and
// turn while the camera follows them. `apartDraws`: as for a headset and a tile GPU, one draw for each volume.
void Together(bool apartDraws) {
    using namespace render;
    volumesApart = apartDraws;
    constexpr int kMen = 9;
    const Mat4 rest = PoseMatrix({.18f, .24f, 0, std::sqrt(1 - .09f)}, {.2f, 1.6f, -.1f});  // the bone in the skin's mesh
    Mat4 bind;
    CHECK(Inverse(rest, &bind));
    Scene sc;
    sc.cull = sc.bloomEnabled = false;
    sc.sunDirection = Normalize({.5f, -.7f, .3f});
    sc.materials.resize(1);
    sc.meshes.resize(2 * kMen);
    const Solid body = Lump({.2f, 1.7f, -.1f}, {.15f, .2f, .15f});
    std::vector<Vec3> on;  // its points as the bone has them
    for (const Vec3& p : body.points) on.push_back(TransformPoint(p, bind));
    const size_t each = on.size() * 2;
    for (int man = 0; man < kMen; ++man) {
        Mesh &skin = sc.meshes[size_t(man) * 2], &head = sc.meshes[size_t(man) * 2 + 1];
        skin.flags = head.flags = 1;
        skin.skin = true, skin.bind = {bind};
        Primitive &a = skin.prims.emplace_back(), &b = head.prims.emplace_back();
        a.material = b.material = 0;
        a.kind = PrimitiveKind::ShadowVolume;
        a.shadow = std::make_shared<ShadowVolumeGeometry>(Volume(body));
        auto mesh = std::make_shared<MeshGeometry>();
        Sides(body, [&](const ShadowTriangle& t) {
            for (int k = 0; k < 3; ++k) {
                const auto& f = body.faces[t.face[k]];
                const Vec3 &p = on[t.v[k]], n = Normalize(Cross(on[f[1]] - on[f[0]], on[f[2]] - on[f[0]]));
                mesh->indices.push_back(uint32_t(mesh->vertices.size()));
                mesh->vertices.push_back({{p.x, p.y, p.z}, {n.x, n.y, n.z}});
            }
        });
        mesh->runs.push_back({0, uint32_t(mesh->indices.size()), true});
        auto colours = std::make_shared<MeshColours>();
        colours->rgba.assign(mesh->vertices.size(), 0x80808080u);
        b.kind = PrimitiveKind::Static, b.geometry = mesh, b.colours = colours;
        const int bone = int(sc.nodes.size());
        sc.nodes.resize(sc.nodes.size() + 3);
        sc.nodes[size_t(bone) + 1].mesh = 2 * man, sc.nodes[size_t(bone) + 2].mesh = 2 * man + 1;
        sc.nodes[size_t(bone) + 1].bones = {bone};
        sc.AddObject(bone + 1), sc.AddObject(bone + 2);
    }
    sc.TrackPrimitiveLights();
    const auto tick = [&](int t, DisplayList& list) {
        ZeroCameraView camera;
        camera.proj.m[2][0] = 1.2f;
        camera.view = PoseMatrix({0, std::sin(.04f * float(t)), 0, std::cos(.04f * float(t))}, {.1f * float(t), -1.5f, .3f});
        for (auto& row : camera.view.m) std::swap(row[0], row[2]);
        sc.SetCamera(camera);
        for (int man = 0; man < kMen; ++man) {
            const float turn = .3f * float(man) + .12f * float(t), lean = .1f + .05f * float(t);
            const Vec3 at{float(man % 3 - 1) * 2 + .15f * float(t), 1.6f + .05f * float(t * (man & 1)), 5 + 2 * float(man / 3) - .1f * float(t)};
            const Mat4 pose = Mul(PoseMatrix({std::sin(lean), 0, 0, std::cos(lean)}, {}), PoseMatrix({0, std::sin(turn), 0, std::cos(turn)}, at));
            sc.SetLocal(man * 3, pose), sc.SetLocal(man * 3 + 2, pose);
        }
        list.clear();
        sc.Render(list, {}, nullptr);
    };

    struct Seen { double x, y, w; };
    const auto seen = [](double x, double y, double w) { return Seen{x / w, y / w, w}; };
    std::vector<MeshUniforms> rows;
    std::vector<float> bones;
    std::vector<Vertex> vertices, ends;
    std::vector<uint16_t> corners;
    // The two ends of each point: of the skins in their order, of the rigid ones in theirs
    const auto place = [&](const DisplayList& list, const DisplayList& before, float fraction, std::vector<Seen> (&out)[2]) {
        rows.assign(list.meshUniforms().size(), {}), bones.assign(list.boneMatrices().size(), 0), vertices = list.vertices();
        ends.assign(list.volumeRoom().vertices, {}), corners.assign(list.volumeRoom().indices, 0);
        list.writePose(rows.data(), bones.data(), &before, fraction, vertices.data());
        list.poseVolumes(&before, ends.data(), corners.data());
        out[0].clear(), out[1].clear();
        int man = 0;
        for (const Draw& d : list.draws()) {
            if (d.state.stencil != StencilMode::Increment) continue;
            if (d.kind == DrawKind::Mesh) {
                for (uint32_t o = 0; o < d.mesh.objects && man < kMen; ++o) {
                    const auto& u = rows[d.mesh.uniform + o];
                    CHECK(u.mode[0] == kMeshShadow);
                    for (const Vec3& p : on)
                        for (int far = 0; far < 2; ++far) {
                            const float push = far ? -u.material[0] : 0;
                            const Vec3 at = TransformPoint({p.x + u.dirAxis[0][0] * push, p.y + u.dirAxis[1][0] * push, p.z + u.dirAxis[2][0] * push},
                                                           Mat4::FromFloats(&u.modelView[0][0]));
                            double clip[4];
                            for (int k = 0; k < 4; ++k) clip[k] = double(at.x) * u.proj[0][k] + double(at.y) * u.proj[1][k] + double(at.z) * u.proj[2][k] + u.proj[3][k];
                            out[1].push_back(seen(clip[0] - (2048 - kFrameWidth / 2) * clip[3], clip[1] - (2048 - kFrameHeight / 2) * clip[3], clip[3]));
                        }
                    ++man;
                }
            } else {
                const bool posed = d.kind == DrawKind::Volume;
                const Vertex* v = posed ? ends.data() + list.posed(d).firstVertex : vertices.data() + d.first;
                const size_t n = posed ? d.count * each : d.count;
                for (size_t i = 0; i < n; ++i) out[0].push_back(seen(v[i].x, v[i].y, v[i].w));
            }
        }
        // (the two kinds are drawn in orders of their own: each head to the body next to it)
        std::vector<Seen> sorted = out[1];
        for (size_t body = 0; body + each <= out[0].size(); body += each) {
            const auto off = [&](size_t head) { return std::hypot(out[0][body].x - out[1][head].x, out[0][body].y - out[1][head].y); };
            size_t next = 0;
            for (size_t head = 0; head + each <= out[1].size(); head += each) if (off(head) < off(next)) next = head;
            std::copy_n(out[1].begin() + ptrdiff_t(next), each, sorted.begin() + ptrdiff_t(body));
        }
        out[1].swap(sorted);
        CHECK(man == kMen && out[0].size() == out[1].size() && out[0].size() == kMen * each);
    };
    // The largest distance between the same point of both, in pixels of the frame
    const auto apart = [](const std::vector<Seen> (&at)[2]) {
        double most = 0;
        for (size_t i = 0; i < std::min(at[0].size(), at[1].size()); ++i) {
            CHECK(std::fabs(at[0][i].w - at[1][i].w) < 1e-3 * (1 + std::fabs(at[1][i].w)) || !posedVolumes);
            if (at[1][i].w > .5) most = std::max(most, std::hypot(at[0][i].x - at[1][i].x, at[0][i].y - at[1][i].y));
        }
        return most;
    };
    stereo::Eye eye;
    eye.view.m[3][1] = -1.5f;
    eye.left = -1, eye.right = 1, eye.up = 1, eye.down = -1;
    for (const bool headset : {false, true}) {
        if (headset && !apartDraws) continue;
        stereo::anchor.scene = headset ? sc.Number() : 0;
        stereo::current = headset ? &eye : nullptr;
        std::vector<Seen> at[2], older[2];
        DisplayList lists[2], once[2];
        for (int t = 0; t < 2; ++t) posedVolumes = true, tick(t, lists[t]);
        for (int t = 0; t < 2; ++t) posedVolumes = false, tick(t, once[t]);
        double most = 0, least = 1e9;
        for (const float fraction : {0.f, .1f, .25f, .5f, .75f, .9f, 1.f}) {
            posedVolumes = true;
            place(lists[1], lists[0], fraction, at);
            most = std::max(most, apart(at));
            if (fraction == 0) {
                place(lists[0], lists[0], 1, older);
                for (size_t i = 0; i < at[0].size() && !headset; ++i)
                    if (older[0][i].w > .5) most = std::max(most, std::hypot(at[0][i].x - older[0][i].x, at[0][i].y - older[0][i].y));
            }
            // Where they reach, as the list said when it was made
            for (const Draw& d : lists[1].draws()) {
                if (d.kind != DrawKind::Volume) continue;
                CHECK(bool(d.boxed) == apartDraws);
                if (!d.boxed) continue;
                const auto& box = lists[1].posed(d).box;
                const auto& room = lists[1].movingBoxes()[lists[1].boxed()[d.boxed - 1].box];
                for (int k = 0; k < 3; ++k) CHECK(room.low[k] <= box.low[k] && box.high[k] <= room.high[k]);
            }
            // (once a tick: the newest tick's all the time)
            posedVolumes = false;
            place(once[1], once[0], fraction, at);
            if (fraction < 1) least = std::min(least, apart(at));
        }
        std::printf("a skin's shadow and a rigid one on the same bone%s%s: %.4f pixels apart, placed once a tick up to %.1f at least\n",
                    apartDraws ? ", a draw each" : "", headset ? ", in a headset" : "", most, least);
        CHECK(most < .02 && least > .2);
        // On the tick itself: the volumes of the tick, to the bit
        if (headset) continue;
        place(lists[1], lists[0], 1, at);
        size_t same = 0;
        for (size_t i = 0, k = 0; i < lists[1].draws().size() && k < once[1].draws().size(); ++i, ++k) {
            const Draw &d = lists[1].draws()[i], &o = once[1].draws()[k];
            CHECK(d.state == o.state);
            if (d.kind != DrawKind::Volume || o.kind != DrawKind::Vertices) continue;
            const auto& now = lists[1].posed(d);
            CHECK(now.indexCount == o.indexCount && d.count * each == o.count);
            if (now.indexCount != o.indexCount || d.count * each != o.count) continue;
            bool equal = !std::memcmp(corners.data() + now.firstIndex, once[1].indices().data() + o.firstIndex, o.indexCount * sizeof(uint16_t));
            for (size_t v = 0; v < o.count; ++v) {
                const Vertex &x = ends[now.firstVertex + v], &y = once[1].vertices()[o.first + v];
                equal = equal && !std::memcmp(&x, &y, offsetof(Vertex, fog) + 1) && x.w == y.w;  // (not the gap between the two)
            }
            CHECK(equal);
            same += equal;
        }
        CHECK(same == (apartDraws ? 2 * kMen : 2));
    }
    posedVolumes = volumesApart = false;
    stereo::current = nullptr;
    stereo::anchor = {};
}

// Seams makes no list of the edges. With one: sorted by their ends, each kind has to be there as often the one way as the other
struct Corner {
    uint32_t point, side;
    auto operator<=>(const Corner&) const = default;
};
bool ClosedByList(const std::vector<std::array<Corner, 3>>& triangles) {
    std::map<std::pair<Corner, Corner>, int> ways;
    for (const auto& t : triangles)
        for (int k = 0; k < 3; ++k) {
            const Corner &a = t[size_t(k)], &b = t[size_t(k + 1) % 3];
            if (a.point < b.point) ++ways[{a, b}];
            else if (b.point < a.point) --ways[{b, a}];
        }
    return !triangles.empty() && std::all_of(ways.begin(), ways.end(), [](const auto& edge) { return !edge.second; });
}
void EdgesWithoutAList() {
    const auto pick = [](size_t n) { return uint32_t(rnd() % n); };
    int closed = 0, open = 0;
    for (int round = 0; round < 40000; ++round) {
        // Few points and sides, so that edges meet by chance. Each triangle is there from behind as well: closed
        std::vector<std::array<Corner, 3>> triangles;
        const auto corner = [&] { return Corner{pick(5), pick(3)}; };
        for (uint32_t n = pick(7); n; --n) {
            const Corner a = corner(), b = corner(), c = corner();
            triangles.push_back({a, b, c}), triangles.push_back({b, a, c});
        }
        // Four from the middle for one: closed still, by other edges
        if (!triangles.empty() && pick(2)) {
            const auto [a, b, c] = triangles.front();
            const Corner m{9, pick(3)};
            triangles.front() = {a, b, m}, triangles.push_back({b, c, m}), triangles.push_back({c, a, m});
        }
        std::shuffle(triangles.begin(), triangles.end(), rnd);
        for (auto& t : triangles) std::rotate(t.begin(), t.begin() + pick(3), t.end());
        if (!triangles.empty()) {
            auto& t = triangles[pick(triangles.size())];
            switch (pick(8)) {
            case 0: triangles.pop_back(); break;
            case 1: std::swap(t[0], t[1]); break;
            case 2: t[pick(3)] = corner(); break;
            case 3: t[pick(3)].side = pick(3); break;
            default: break;
            }
        }
        Seams seams;
        for (const auto& [a, b, c] : triangles) seams.add({a.point, a.side}, {b.point, b.side}, {c.point, c.side});
        const bool list = ClosedByList(triangles);
        CHECK(seams.closed() == list);
        ++(list ? closed : open);
    }
    std::printf("edges without a list: %d closed, %d open\n", closed, open);
    CHECK(closed > 10000 && open > 5000);
    // The same bytes get the same number, one other bit another one, in the words as well as in what is left of them
    std::map<uint64_t, int> numbers;
    std::array<unsigned char, 17> bytes{};
    ++numbers[NumberOf(bytes)];
    for (size_t bit = 0; bit < 8 * bytes.size(); ++bit) {
        auto other = bytes;
        other[bit / 8] = static_cast<unsigned char>(1u << bit % 8);
        ++numbers[NumberOf(other)];
        CHECK(NumberOf(other) != NumberOf(bytes) && NumberOf(other) == NumberOf(decltype(other)(other)));
    }
    CHECK(numbers.size() == 1 + 8 * bytes.size());
}
}  // namespace

int main() {
    Holes();
    EdgesWithoutAList();
    Outside();
    Pictures();
    Turning();
    Together(false);
    Together(true);
    if (g_failures) {
        std::fprintf(stderr, "%d failures\n", g_failures);
        return 1;
    }
    std::puts("shadow_tests ok");
    return 0;
}
