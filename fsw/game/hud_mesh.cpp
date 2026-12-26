#include "game/hud_mesh.h"

#include <algorithm>
#include <cmath>

#include "game/hud_config.h"
#include "game/hud_widgets.h"
#include "game/zero_world.h"
#include "interface/crc.h"
#include "main/level.h"
#include "render/draw2d.h"
#include "render/frame_layout.h"
#include "scene/viewport.h"

namespace fsw::game {

void SubmitHUDMesh(const HUDCanvas& c, const scene::Scene& sc, int mesh, const scene::Mat4& m,
                   const scene::ZeroCameraView& camera, uint32_t colour, const HUDPlace* place) {
    if (!c.list || mesh < 0) return;
    scene::ViewportState viewport;
    scene::XbSetCamera(&viewport, camera);
    const LoadedLevel* level = CurrentLevel();
    for (const scene::Primitive& pr : sc.meshes[size_t(mesh)].prims) {
        if (!pr.geometry || pr.material < 0) continue;
        const scene::SceneMaterial& sm = sc.materials[size_t(pr.material)];
        const int surface = sm.surfaceCount > 0 ? sm.surfaces[0] : -1;
        render::Material2D mt;
        // Material-bound surfaces need not appear in the level's named UI lookup.
        if (level && surface >= 0 && size_t(surface) < level->surfaces.size())
            mt = level->surfaces[size_t(surface)].material;
        mt.blend.enable = true;
        mt.space = render::Space2D::Frame;
        mt.anchor = c.anchor;
        mt.wide = place && place->on;  // placed outside the 4:3 frame (the touch screen's D-pad)
        const uint32_t material = sm.m.desc.colour;
        const auto channel = [&](int vertexShift, int materialShift) {
            return (colour >> vertexShift & 0xffu) * (material >> materialShift & 0xffu) / 255u;
        };
        const uint32_t tint = (channel(24, 24) << 24) | (channel(16, 0) << 16) |
                              (channel(8, 8) << 8) | channel(0, 16);
        const auto& vs = pr.geometry->vertices;
        std::vector<Font::Vertex> tri;
        std::vector<float> height;
        tri.reserve(pr.geometry->indices.size());
        for (uint32_t idx : pr.geometry->indices) {
            const render::MeshVertex& mv = vs[idx];
            const scene::Vec3 p = scene::TransformPoint({mv.pos[0], mv.pos[1], mv.pos[2]}, m);
            float x = 0, y = 0;
            if (c.solid) {
                const scene::Vec3 at = scene::TransformPoint(p, c.solid->place);
                x = at.x, y = -at.y;
                height.push_back(at.z);
            } else {
                const float v[] = {p.z, p.y, p.x, 1.0f};  // Camera-relative axes are depth, up, right.
                float projected[4] = {};
                for (int column = 0; column < 4; ++column)
                    for (int row = 0; row < 4; ++row) projected[column] += v[row] * viewport.proj.m[row][column];
                if (projected[3] <= 0.0f) break;
                x = projected[0] / projected[3] - (2048.0f - render::kFrameWidth * 0.5f);
                y = projected[1] / projected[3] - (2048.0f - render::kFrameHeight * 0.5f);
                if (place) place->Apply(x, y);
            }
            uint32_t col = tint;
            if (pr.colours && idx < pr.colours->rgba.size()) {
                const uint32_t vc = pr.colours->rgba[idx];  // R | G << 8 | B << 16 | A << 24, 0x80 = 1.0
                auto ch = [](uint32_t a, uint32_t b) { return std::min(255u, a * b / 0x80u); };
                const uint32_t r = ch(tint >> 16 & 0xff, vc & 0xff), g = ch(tint >> 8 & 0xff, vc >> 8 & 0xff),
                               b = ch(tint & 0xff, vc >> 16 & 0xff), a = ch(tint >> 24, vc >> 24);
                col = a << 24 | r << 16 | g << 8 | b;
            }
            tri.push_back({x, y, col, mv.uv[0], mv.uv[1]});
        }
        if (tri.size() == pr.geometry->indices.size())
            render::DrawTriangles2D(*c.list, mt, tri.data(), tri.size(), nullptr, c.solid ? height.data() : nullptr);
    }
}

void CUIMesh::Load(const ZeroWorld& source, uint32_t name) {
    world = &source;
    root = source.Template(name);
}

void CUIMesh::Submit(const HUDCanvas& canvas, const scene::Mat4& transform, float opacity) const {
    if (!Loaded() || opacity < (1.0f / 256.0f)) return;
    const uint32_t colour = (uint32_t(opacity * 255.0f) << 24) | 0xffffffu;
    const scene::Scene& sc = world->Scene();
    const scene::ZeroCameraView camera = CamRelCamera();
    const auto submit = [&](const auto& self, int first, const scene::Mat4& parent) -> void {
        for (int n = first; n >= 0; n = sc.nodes[size_t(n)].sibling) {
            const scene::Node& node = sc.nodes[size_t(n)];
            const scene::Mat4 local = scene::Mul(node.local, parent);
            SubmitHUDMesh(canvas, sc, node.mesh, local, camera, colour);
            self(self, node.child, local);
        }
    };
    submit(submit, root, transform);
}

void CUIAnimMesh::UpdateTransform(float dt, float target, float scaleSpeed, float angularSpeed,
                                 float baseAngle, const scene::Vec3& position) {
    const float scaleStep = scaleSpeed * dt;
    scale += std::clamp(target - scale, -scaleStep, scaleStep);
    constexpr float kFullTurn = 6.2831855f;
    angle = std::remainder(angle + angularSpeed * dt, kFullTurn);
    const float c = scale * std::cos(baseAngle + angle);
    const float s = scale * std::sin(baseAngle + angle);
    matrix.m[0][0] = c;
    matrix.m[0][2] = -s;
    matrix.m[1][1] = scale;
    matrix.m[2][0] = s;
    matrix.m[2][2] = c;
    matrix.m[3][0] = position.x;
    matrix.m[3][1] = position.y;
    matrix.m[3][2] = position.z;
}

void CHUDBusyIndicator::Init(const ZeroWorld& world) {
    Load(world, CalcStrCRC("busy"));
}

void CHUDBusyIndicator::Update(bool busy, float dt) {
    if (!Loaded()) return;
    const HUDBusyLook& look = HUDConfig().busy;
    if (busy || phase > 0) {
        phase += int(dt * 1020.0f + 1.01f);
        if (phase > 511) phase = 0;
    }
    UpdateTransform(dt, busy ? look.size : 0.0f, look.size * look.fadeSpeed, look.rotationSpeed, look.orientation,
                    look.position);
}

void CHUDBusyIndicator::Submit(const HUDCanvas& canvas) const {
    if (phase <= 0) return;
    const float opacity = float(phase < 255 ? phase : 511 - phase) / 256.0f;
    CUIMesh::Submit(canvas, matrix, opacity);
}

}  // namespace fsw::game
