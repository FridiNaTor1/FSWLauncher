#include "game/flags.h"

#include "scene/det_math.h"

#include <algorithm>
#include <cmath>

#include "effects/particles.h"
#include "game/level_data.h"
#include "game/scene_manager.h"
#include "game/zero_world.h"
#include "scene/mesh_data.h"

namespace fsw::game {
using scene::Vec3;

// CreateFlag 0x157418 and CFlag 0x1529f8. The PAL worlds use four
// rectangular grids. Banners hang from a row, pole flags from a column.
void CFlagManager::CreateFlag(ZeroWorld& world, const LevelFlag& record) {
    auto& sc = world.Scene();
    auto& flag = flags.emplace_back();
    flag.origin = record.origin;
    flag.node = world.NewObject();
    const int w = flag.columns = record.columns, h = flag.rows = record.rows;
    flag.spacing = record.spacing;
    auto& node = world.NodeAt(flag.node);
    node.mesh = int(sc.meshes.size());
    auto& prim = sc.meshes.emplace_back().prims.emplace_back();
    scene::SceneMaterial material;
    scene::MaterialDesc desc;
    desc.b5c = 0x24;
    desc.type = 6;
    desc.colour = 0xffffffff;
    desc.surfaceCount = material.surfaceCount = 1;
    auto tex = std::find(sc.surfaceNames.begin(), sc.surfaceNames.end(), record.texture);
    desc.textured = tex != sc.surfaceNames.end();
    if (desc.textured) material.surfaces[0] = int(tex - sc.surfaceNames.begin());
    material.m = scene::CreateMaterial(desc);
    prim.material = sc.AddMaterial(material);
    prim.kind = scene::PrimitiveKind::Static;
    prim.descFlags = 0x110;
    auto colours = std::make_shared<scene::MeshColours>();
    // RenderXBoxMesh converts the descriptor bytes to the 0..128 colour scale.
    constexpr uint32_t c = (200u << 7) / 255u;
    colours->rgba.assign(w * h, 0x80000000u | c << 16 | c << 8 | c);
    prim.colours = colours;
    flag.geometry = std::make_shared<scene::MeshGeometry>();
    prim.geometry = flag.geometry;
    auto& mesh = *flag.geometry;
    mesh.dynamic = true;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            auto& point = flag.points.emplace_back();
            point.position = {record.direction.x * (x * flag.spacing), y * flag.spacing,
                              record.direction.z * (x * flag.spacing)};
            point.anchored = record.banner ? y == 0 : x == 0;
            auto& v = mesh.vertices.emplace_back();
            v.uv[0] = float(x) / (w - 1);
            v.uv[1] = record.banner ? float(y) / (h - 1) : 1.f - float(y) / (h - 1);
            if (x && y) {
                // The strip reverses across each row, including the diagonal.
                const uint32_t b = y * w + x, a = b - w;
                if (y & 1) mesh.indices.insert(mesh.indices.end(), {a - 1, b - 1, a, a, b - 1, b});
                else mesh.indices.insert(mesh.indices.end(), {a, a - 1, b, b, a - 1, b - 1});
            }
        }
    }
    mesh.runs.push_back({0, uint32_t(mesh.indices.size()), false});
    flag.UpdateMesh(world, flag.UpdateBounds(world));
    CSceneManager::Get()->AddSceneObject(world, flag.node, 4);
}

// 0x153718. The renderer receives local vertices relative to the mean
// of the four corners, measured before each simulation step.
Vec3 CFlagManager::Flag::UpdateBounds(ZeroWorld& world) {
    auto& n = world.NodeAt(node);
    Vec3 centre;
    n.dims[0] = n.dims[1] = n.dims[2] = 0;
    for (int i : {0, columns * (rows - 1), columns * rows - 1, columns - 1}) {
        const Vec3 p = points[i].position;
        centre = centre + p * .25f;
        n.dims[0] = std::max(n.dims[0], std::abs(p.x));
        n.dims[1] = std::max(n.dims[1], std::abs(p.y));
        n.dims[2] = std::max(n.dims[2], std::abs(p.z));
    }
    n.radius = 1;
    return centre;
}

void CFlagManager::Flag::UpdateMesh(ZeroWorld& world, Vec3 centre) {
    auto matrix = scene::Mat4{};
    const auto pos = origin + centre;
    matrix.m[3][0] = pos.x;
    matrix.m[3][1] = pos.y;
    matrix.m[3][2] = pos.z;
    world.SetLocal(node, matrix);
    // A submitted copy is immutable until the next vertex upload.
    if (geometry->gpu) render::Meshes().destroy(geometry->gpu);
    geometry->gpu = 0;
    for (size_t i = 0; i < points.size(); ++i) {
        const auto local = points[i].position - centre;
        auto& vertex = geometry->vertices[i];
        vertex.pos[0] = local.x;
        vertex.pos[1] = local.y;
        vertex.pos[2] = local.z;
    }
}

// CFlag::Update 0x153bc0. CPointMass::Update_Forces 0x1520d8 reads all
// old positions before Update_Position 0x1522f0 advances any mass.
void CFlagManager::Flag::Step(ZeroWorld& world, Vec3 wind, float dt) {
    const auto centre = UpdateBounds(world);
    const auto& winds = effects::ParticleManager::Get()->Winds();
    effects::Particle sample{};
    sample.pos = origin;
    for (size_t i = 1; i < winds.size(); ++i) winds[i]->UpdateParticle(sample, dt);
    auto extra = (sample.pos - origin) * 150.f;
    if (Dot(extra, extra) > 400) extra = Normalize(extra) * 20.f;
    wind.y -= .6f;
    wind = wind + extra;
    for (int i = 0; i < columns * rows; ++i) {
        auto& point = points[i];
        if (point.anchored) continue;
        point.force = wind * .1f;
        const auto pull = [&](int j) {
            const auto delta = points[j].position - point.position;
            const float length = std::sqrt(Dot(delta, delta));
            if (length > spacing)
                point.force = point.force + (delta * (1.f / length)) * ((length - spacing) * 50.f);
        };
        if (i + columns < columns * rows) pull(i + columns);
        if (i % columns != columns - 1) pull(i + 1);
        if (i % columns) pull(i - 1);
        if (i >= columns) pull(i - columns);
    }
    for (auto& point : points) {
        if (point.anchored) continue;
        point.velocity = (point.velocity + point.force * .1f) * .99f;
        point.position = point.position + point.velocity * dt;
    }
    UpdateMesh(world, centre);
}

// CFlag::Update skips culled objects. Scene keeps the result of the
// last view on SceneObject, separately from the Zero node's flags.
void CFlagManager::UpdateVisibility(scene::Scene& sc, bool test) {
    for (auto& flag : flags) {
        const auto it = std::find_if(sc.objects.begin(), sc.objects.end(),
                                     [&](const auto& object) { return object.node == flag.node; });
        if (test && it != sc.objects.end()) it->visible = sc.ObjectVisible(*it);
        flag.visible = it != sc.objects.end() && it->visible;
    }
}

// 0x156f08. Direction and gust advance once per game update.
void CFlagManager::Update(ZeroWorld& world, float dt) {
    if (flags.empty() || dt < .001f) return;
    const auto& winds = effects::ParticleManager::Get()->Winds();
    Vec3 base;
    if (!winds.empty())
        if (auto* ambient = dynamic_cast<effects::ParticleDirectionalWind*>(winds.front().get()))
            base = scene::Normalize({ambient->velocity.x, 0, ambient->velocity.z});
    angle += angleStep;
    if (std::abs(angle) > .25f) angleStep = -angleStep;
    gust += gustStep;
    if (std::abs(gust) > 5) gustStep = -gustStep;
    const float c = scene::det::Cos(angle), s = scene::det::Sin(angle);
    const float x = (base.x + gust) * c + base.z * s;
    const float z = -(base.x + gust) * s + base.z * c;
    const float y = -z * s;
    const Vec3 wind{x * c - y * s, x * s + y * c, z * c};
    for (auto& flag : flags) {
        if (!flag.visible || (world.NodeAt(flag.node).flags & 9)) continue;
        flag.Step(world, wind, dt);
    }
}

}  // namespace fsw::game
