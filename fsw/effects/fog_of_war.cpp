#include "dev_switch.h"
#include "game/players.h"
#include "scene/det_math.h"

#include "effects/fog_of_war.h"

#include <cmath>
#include <cstdlib>

#include "game/ai.h"
#include "game/ai_tuning.h"
#include "game/objects.h"
#include "game/zero_world.h"
#include "interface/crc.h"
#include "render/display_list.h"
#include "render/frame_layout.h"
#include "render/fs_effects.h"
#include "scene/scene.h"

namespace fsw::effects {

using scene::Vec3;

CFogOfWar* CFogOfWar::Get() {
    static CFogOfWar s_fow[2];
    return &s_fow[coop::Index()];
}

// 0x2ba948: +0x5ec = 1, +0xc = 0.33 (unused on this path), initAll (descriptor, material, the two unit shapes; +5
// once they exist), enable(false)
CFogOfWar::CFogOfWar() {
    buildPlayerView();
    buildPlayerBounds();
    m_initialised = true;
    m_enabled = false;
}

void CFogOfWar::Reset() {
    m_team = 1;
    m_enabled = false;
}

// 0x2bacc8: point 0 the apex (0, 0, 0), point 1 (0, 0, 0) (moved 250 m along the axis by updateVolumes: the cap's
// centre), then the unit circle from angle 0 in steps of 0.6283185 (VU0 0xd88: cos, sin) while the angle stays below
// 6.283185; ten fan triangles (0, i + 2, next) and (1, next, i + 2), next = i + 3 wrapping from 12 to 2
void CFogOfWar::buildPlayerView() {
    m_view.assign(2, Vec3{});
    for (float a = 0.0f; a < 6.283185f; a += 0.6283185f) m_view.push_back({scene::det::Cos(a), scene::det::Sin(a), 0.0f});
    m_view.resize(12);  // the indices use points 0..11
    m_viewIdx.clear();
    for (uint16_t u = 0; u < 10; ++u) {
        const uint16_t b = u + 2;
        uint16_t c = u + 3;
        if (c > 0xb) c = u - 7;
        m_viewIdx.insert(m_viewIdx.end(), {0, b, c, 1, c, b});
    }
}

// 0x2bae40: points 0 (0, 0, 0) and 1 (0, 1, 0) (the caps' centres), then pairs (cos a, 0, sin a), (cos a, 1, sin a) in
// steps of 0.31415924 while a < 6.283185; per step s = 2 i the caps (0, a, s + 2), (1, s + 3, b) and the side (s + 2,
// a, s + 3), (s + 3, a, a + 1) with a = s + 4 (wrapping past 0x28 to s - 0x24), b = s + 5 (past 0x29 to s - 0x23)
void CFogOfWar::buildPlayerBounds() {
    m_bounds = {Vec3{0, 0, 0}, Vec3{0, 1, 0}};
    for (float a = 0.0f; a < 6.283185f; a += 0.31415924f) {
        m_bounds.push_back({scene::det::Cos(a), 0.0f, scene::det::Sin(a)});
        m_bounds.push_back({scene::det::Cos(a), 1.0f, scene::det::Sin(a)});
    }
    m_bounds.resize(42);
    m_boundsIdx.clear();
    for (uint16_t u = 0; u < 20; ++u) {
        const uint16_t s = uint16_t(u * 2);
        uint16_t a = s + 4, b = s + 5;
        if (a > 0x28) a = s - 0x24;
        if (b > 0x29) b = s - 0x23;
        m_boundsIdx.insert(m_boundsIdx.end(), {0, a, uint16_t(s + 2), 1, uint16_t(s + 3), b, uint16_t(s + 2), a,
                                               uint16_t(s + 3), uint16_t(s + 3), a, uint16_t(a + 1)});
    }
}

// updateVolumes 0x2bb070, the geometry: the cone from the eye: point 0 the eye, the others (x r, y r, 0) along the
// look matrix's rows 0 / 1 plus row 2 x 250, r = tan(acos(fovDot)) x 250, plus the eye; the cylinder: (x 2.75, y 4.25
// - 0.25, z 2.75) plus the feet. Indices offset by 0x36 per soldier (cone 0.., cylinder 12..)
std::vector<Vec3> CFogOfWar::BuildVolumes(const std::vector<Viewer>& viewers) const {
    std::vector<Vec3> out;
    const size_t n = viewers.size() < 5 ? viewers.size() : 5;
    out.reserve(n * 300);
    std::vector<Vec3> pts(54);
    for (size_t k = 0; k < n; ++k) {
        const Viewer& v = viewers[k];
        const float ang = scene::det::Acos(v.fovDot);  // MMI::Trig_Acos
        const float r = scene::det::Sin(ang) / scene::det::Cos(ang) * 250.0f;
        const Vec3 r0 = v.look.Row(0), r1 = v.look.Row(1), r2 = v.look.Row(2);
        pts[0] = {m_view[0].x + v.eye.x, m_view[0].y + v.eye.y, m_view[0].z + v.eye.z};
        for (int i = 1; i < 12; ++i) {
            const float x = m_view[size_t(i)].x * r, y = m_view[size_t(i)].y * r, z = m_view[size_t(i)].z;
            const Vec3 p{x * r0.x + y * r1.x + z * r2.x + r2.x * 250.0f, x * r0.y + y * r1.y + z * r2.y + r2.y * 250.0f,
                         x * r0.z + y * r1.z + z * r2.z + r2.z * 250.0f};
            pts[size_t(i)] = {p.x + v.eye.x, p.y + v.eye.y, p.z + v.eye.z};
        }
        for (int i = 0; i < 42; ++i) {
            const Vec3& b = m_bounds[size_t(i)];
            pts[size_t(12 + i)] = {b.x * 2.75f + v.feet.x, (b.y * 4.25f + v.feet.y) - 0.25f, b.z * 2.75f + v.feet.z};
        }
        for (uint16_t i : m_viewIdx) out.push_back(pts[i]);
        for (uint16_t i : m_boundsIdx) out.push_back(pts[size_t(12 + i)]);
    }
    return out;
}

// CAITeam::GatherFireSectorCones 0x251910 copies up to five soldier records
// (+0x120, stride 0x24) to team +0x140. Read the corresponding members
// directly. IsDead 0x49aa70 skips state 6 but retains both KO states.
std::vector<CFogOfWar::Viewer> CFogOfWar::Viewers(game::ZeroWorld& world) const {
    std::vector<Viewer> out;
    const game::CAITeam* t = game::CAIManager::Get()->GetTeamFromUI(m_team);
    if (!t) return out;
    const uint32_t cerv = CalcStrID("sld1_ct_cervB");
    for (const game::CAISoldier* s : t->soldiers) {
        if (out.size() == 5) break;
        if (!s || !s->human || s->human->node < 0 || s->human->bodyState == 6) continue;
        Viewer v;
        v.feet = s->GetFeetPos();
        // CAISoldier::GetEyePos 0x24ba08: CHuman::GetHeadPos's x / z (the cervB node, CSoldier +0x23c), the feet's
        // y + 1.9
        v.eye = v.feet;
        const int head = world.Find(s->human->node, cerv);
        if (head >= 0) {
            v.look = world.World(head);
            v.eye.x = v.look.m[3][0], v.eye.z = v.look.m[3][2];
        } else {
            v.look = world.World(s->human->node);
        }
        v.eye.y = v.feet.y + 1.9f;
        // Both branches retain the head orientation. An active sector
        // supplies its stored origin and cosine, even after the actor moves.
        if (s->coneOn) {
            v.eye = s->coneOrigin;
            v.fovDot = s->coneCos;
        } else {
            v.fovDot = game::CAITuning::Get()->scanningFovdot;
        }
        out.push_back(v);
    }
    return out;
}

void CFogOfWar::Render(game::ZeroWorld& world, scene::Scene& sc, render::DisplayList& list,
                       const render::FrameLayout& layout, scene::RenderStats* st) {
    // Dev only, kept apart: FSW_DEV_FOW=1 draws the fog of war without the HUD's soldier states
    static const bool dev = [] {
        const char* e = fsw::DevSwitch("FSW_DEV_FOW");
        return e && *e == '1';
    }();
    if (!Enabled() && !dev) return;
    const std::vector<Vec3> corners = BuildVolumes(Viewers(world));
    // renderVolumes: nothing when no soldier is left (the descriptor's vertex count 0)
    if (corners.empty()) return;
    // Render: ZeroCamera::SetZoom with the far plane 1500 for the pass, back to the sky's visibility range after
    const float far = sc.CameraFar();
    sc.SetCameraFar(1500.0f);
    sc.FogOfWarVolumes(corners, list, st);
    sc.SetCameraFar(far);
    const auto frame = render::FxFrameFor(layout);
    list.addEffect(sc.ps2Picture ? render::FowPasses(render::FowParams{}, frame) : render::PcFowPasses(frame));
}

}  // namespace fsw::effects
