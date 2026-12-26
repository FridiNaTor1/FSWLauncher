#include "platform/gxm_rigid.h"
#include "scene/rigid_layout.h"
#include "scene/scene.h"

#include <iostream>

using namespace fsw;
using namespace fsw::scene;

namespace {
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " #x "\n"; return false; } } while (false)

Primitive piece(float start, bool cull = true, size_t size = 3) {
    auto g = std::make_shared<MeshGeometry>();
    g->vertices.resize(size);
    g->vertices[0].pos[0] = start;
    g->vertices[1].pos[0] = start + .125f;
    g->vertices[2].pos[0] = start + .25f;
    g->indices = {0, 2, 1, 2, 1, 0};
    g->runs = {{0, 3, cull}, {3, 3, cull}};
    auto c = std::make_shared<MeshColours>();
    c->rgba.resize(size, 0x80102030);
    Primitive p;
    p.kind = PrimitiveKind::Static;
    p.material = 0;
    p.geometry = g;
    p.colours = c;
    return p;
}

bool check() {
    Scene scene;
    scene.materials.resize(2);
    auto& m = scene.materials[0].m;
    auto& mesh = scene.meshes.emplace_back();
    auto& prims = mesh.prims;
    RigidLayout layout;
    CHECK(layout.groups(0).empty());
    prims = {piece(.1f), piece(-43.6f), piece(30, false), piece(44, false)};
    prims[1].lighting = 7;
    layout.prepare(scene, 32);
    auto groups = layout.groups(0);
    CHECK(groups.size() == 2 && layout.groups(1).empty());
    auto& g = groups[0];
    CHECK(g.firstPrim == 0 && g.count == 2 && g.cull == render::CullMode::Back);
    CHECK(groups[1].firstPrim == 2 && groups[1].cull == render::CullMode::None);
    CHECK(g.bounds.ready && prims[1].lighting == 7);
    CHECK(layout.pieces(g)[1].firstIndex == 6 && layout.pieces(g)[1].colours == prims[1].colours);
    for (const auto& p : layout.pieces(g)) {
        const auto& b = p.geometry->bounds;
        CHECK(b.ready);
        CHECK(double(g.bounds.centre.x) - g.bounds.half.x <= double(b.centre.x) - b.half.x);
        CHECK(double(g.bounds.centre.x) + g.bounds.half.x >= double(b.centre.x) + b.half.x);
    }
    auto clone = mesh;
    CHECK(layout.matches(scene, clone, g));
    clone.prims[1].material = 1;
    CHECK(!layout.matches(scene, clone, g));
    clone = mesh;
    clone.prims[0].colours = clone.prims[1].colours;
    CHECK(!layout.matches(scene, clone, g));
    m.states.v[RS_ALPHABLEND] = 1;
    CHECK(!layout.matches(scene, mesh, g));
    m.states.v[RS_ALPHABLEND] = 0;
    m.states.v[RS_CULL] = 1;
    CHECK(!layout.matches(scene, mesh, g));
    layout.prepare(scene, 32);
    CHECK(layout.groups(0).size() == 1 && layout.groups(0)[0].count == 4);

    m.states.v[RS_CULL] = 3;
    for (int bucket : {2, 3, 4, 6, 7, 8}) {
        m.bucket = bucket;
        layout.prepare(scene, 32);
        CHECK(layout.groups(0).empty());
    }
    m.bucket = 1;
    for (int gap = 0; gap < 7; ++gap) {
        prims.assign(5, piece(1));
        auto& middle = prims[2];
        auto source = std::make_shared<MeshGeometry>();
        source->vertices = middle.geometry->vertices;
        source->indices = middle.geometry->indices;
        source->runs = middle.geometry->runs;
        middle.geometry = source;
        switch (gap) {
        case 0: source->dynamic = true; break;
        case 1: source->runs.back().culled = false; break;
        case 2: middle.descFlags = 1; break;
        case 3: middle.kind = PrimitiveKind::Immediate; break;
        case 4: middle.material = -1; break;
        case 5: middle.colours.reset(); break;
        case 6: source->runs[1].first = 1; break;
        }
        layout.prepare(scene, 32);
        groups = layout.groups(0);
        CHECK(groups.size() == 2 && groups[0].count == 2 && groups[1].firstPrim == 3);
    }
    prims.assign(4, piece(1));
    prims[1].material = prims[2].material = 1;
    layout.prepare(scene, 32);
    CHECK(layout.groups(0).size() == 1 && layout.groups(0)[0].firstPrim == 1 && layout.groups(0)[0].count == 2);
    mesh.flags = 1;
    layout.prepare(scene, 32);
    CHECK(layout.groups(0).empty());
    mesh.flags = 0;
    prims.assign(34, piece(0));
    layout.prepare(scene, 32);
    groups = layout.groups(0);
    CHECK(groups.size() == 2 && groups[0].count == 32 && groups[1].firstPrim == 32);
    prims = {piece(0, true, 32000), piece(0, true, 32000), piece(0)};
    layout.prepare(scene, 32);
    CHECK(layout.groups(0).size() == 1 && layout.groups(0)[0].count == 2);
    render::MeshStore store;
    auto id = store.createRigidBatch(layout.parts(layout.groups(0)[0]));
    CHECK(id && store.get(id)->parts.size() == 2);
    std::vector<uint8_t> vertices(64000 * gxm::RigidStream::stride);
    uint16_t indices[12]{};
    gxm::RigidStream(vertices.data()).batch(store.get(id)->parts, indices);
    CHECK(indices[5] == 0 && indices[6] == 32000 && indices[7] == 32002 && indices[11] == 32000);
    store.destroy(id);
    layout.prepare(scene, 0);
    CHECK(layout.groups(0).empty());
    return true;
}
}  // namespace

int main() {
    return check() ? 0 : 1;
}
