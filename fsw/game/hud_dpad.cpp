#include "game/players.h"
#include "game/dev_squad.h"
#include "game/dev_protection.h"
#include "game/hud_dpad.h"

#include "game/hud_mesh.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "dev_switch.h"
#include "game/ai.h"
#include "game/cinematic.h"
#include "game/hud_designators.h"
#include "game/inven.h"
#include "game/rules_manager.h"
#include "game/zero_world.h"
#include "interface/font.h"
#include "main/settings.h"
#include "render/draw2d.h"
#include "render/frame_layout.h"
#include "scene/viewport.h"
#include "ui/our_art.h"
#include "ui/ui_kbm.h"
#include "game/kbm_input.h"
#include "render/display_list.h"
#include "interface/crc.h"

namespace fsw::game {

bool g_bHACKTrainingFillAmmo = false;

namespace {
// DAT_0070e9dc: the digits' blink, toggled by every Submit below `blinkAmmo` (one for the game, as the original's)
bool g_digitBlink = false;

// ZeroColor (0xAARRGGBB) with the alpha byte from a 0..1 factor x 255, clamped (Submit's pattern)
uint32_t WithAlpha(uint32_t c, float a) {
    float v = a * 255.0f;
    if (v < 0.0f) v = 0.0f;
    else if (255.0f < v) v = 255.0f;
    return (c & 0x00ffffffu) | (uint32_t(int(v)) & 0xffu) << 24;
}
}  // namespace

CHUDDPad* CHUDDPad::Get() {
    static CHUDDPad d[2];
    return &d[coop::Index()];
}

void CHUDDPad::Reset(ZeroWorld* w) {
    g_bHACKTrainingFillAmmo = false;
    *this = CHUDDPad();
    m_world = w;
}

// 0x215420
void CHUDDPad::Setup() {
    m_dpad = m_bullet = m_centreLoc = -1;
    for (int& n : m_digitLoc) n = -1;
    for (int& n : m_grenadeLoc) n = -1;
    for (int& n : m_panelLoc) n = -1;
    if (!m_world) return;
    const int hud = m_world->LoadMesh(-1, CalcStrCRC("HUD_FINAL"), false);
    if (hud < 0) return;
    m_dpad = m_world->Find(hud, CalcStrID("DPAD"));
    if (m_dpad < 0 || m_world->NodeAt(m_dpad).mesh < 0) return;
    // DAT_00726b98: the names and their slots in the original's order; ZeroBaseNode::Find from DPAD (its post order
    // reaches DPAD itself), stopping at the first one missing
    int self = -1;
    struct Loc {
        const char* name;
        int* slot;
    } const kLocs[] = {
        {"DPAD", &self},
        {"DPAD_LOCATOR_N", &m_panelLoc[0]},       {"DPAD_LOCATOR_S", &m_panelLoc[2]},
        {"DPAD_LOCATOR_W", &m_panelLoc[1]},       {"DPAD_LOCATOR_E", &m_panelLoc[3]},
        {"DPAD_LOCATOR_PERCENT", &m_digitLoc[0]}, {"DPAD_LOCATOR_DIGIT3", &m_digitLoc[1]},
        {"DPAD_LOCATOR_DIGIT2", &m_digitLoc[2]},  {"DPAD_LOCATOR_DIGIT1", &m_digitLoc[3]},
        {"DPAD_LOCATOR_GRENADE_1", &m_grenadeLoc[0]}, {"DPAD_LOCATOR_GRENADE_2", &m_grenadeLoc[1]},
        {"DPAD_LOCATOR_BULLET", &m_bullet},       {"DPAD_LOCATOR_CENTER", &m_centreLoc},
    };
    const int dpad = m_dpad;
    for (const Loc& l : kLocs) {
        *l.slot = m_world->Find(dpad, CalcStrID(l.name));
        if (*l.slot < 0) break;
    }
    m_dpad = self;
}

// 0x2156f8
bool CHUDDPad::Verify() const {
    if (m_dpad < 0 || !m_world || m_world->NodeAt(m_dpad).mesh < 0 || m_bullet < 0) return false;
    for (int n : m_digitLoc)
        if (n < 0) return false;
    for (int n : m_grenadeLoc)
        if (n < 0) return false;
    for (int n : m_panelLoc)
        if (n < 0) return false;
    return m_centreLoc >= 0;
}

// 0x214c18 (slots by byte offset / 4)
void CHUDDPad::ClearTextures() {
    for (int i = 0; i < 3; ++i) m_tex[0x8 / 4 + i] = 0;
    for (int i = 0; i < 4; ++i) m_tex[0x28 / 4 + i] = 0;
    for (int p = 0; p < 4; ++p) {
        for (int k = 0; k < 3; ++k) m_tex[(0x58 + p * 0xc) / 4 + k] = 0;
        m_tex[(0x58 + p * 0xc) / 4] = 0x27 + p;
    }
    for (int i = 0; i < 2; ++i) m_tex[0x40 / 4 + i] = 0x27;
    m_tex[0x9c / 4] = 0x2b;
}

// 0x214cd8
void CHUDDPad::Initialise() {
    const HUDDPadLook& k = HUDConfig().dpad;
    Setup();
    for (int i = 1; i < 0x2c; ++i) {
        m_icons[i] = XBVideoUseSurface(k.textures[i]);
        const ui::OurArt art = ui::RemadeArt(k.textures[i]);  // port: the simple panels drawn again, sharp at any size
        m_remade[i] = art != ui::OurArt::Count && m_icons[i] ? ui::RemadeSurface(art, m_icons[i]) : nullptr;
    }
    ClearTextures();
    m_iconMat = scene::Mat4();
    m_scale = k.scale;
    m_pos[0] = k.position[0], m_pos[1] = k.position[1], m_pos[2] = k.position[2];
    // (aspect above 1.5: m_pos[2] -= k.wideShift; the port draws the 4:3 picture and anchors the guide at the left)
    tilt[0] = tilt[1] = tilt[2] = 0;
    CalcMat();
    mode = 0;
    team = 1;
    selected = selectedGrenade = 0;
    for (Injury& j : m_injury) j = Injury();
    m_dir[2] = false;
    teamThreeCount = 1;
    m_dir[3] = m_dir[0] = m_dir[1] = false;
    hidden = false;
    m_ammoBase = 0;
}

// 0x214e88: the rotations by the VU0 sine / cosine (0xd88: x the sine, y the cosine)
void CHUDDPad::CalcMat() {
    const float s1 = std::sin(tilt[1]), c1 = std::cos(tilt[1]);
    scene::Mat4 a;  // +0x1f4: in the depth / up plane
    a.m[0][0] = c1, a.m[0][1] = s1;
    a.m[1][0] = -s1, a.m[1][1] = c1;
    const float s0 = std::sin(tilt[0]), c0 = std::cos(tilt[0]);
    scene::Mat4 b;  // +0x1f0: in the depth / side plane
    b.m[0][0] = c0, b.m[0][2] = -s0;
    b.m[2][0] = s0, b.m[2][2] = c0;
    const float s2 = std::sin(tilt[2]), c2 = std::cos(tilt[2]);
    scene::Mat4 c;  // +0x1f8: in the up / side plane
    c.m[1][1] = c2, c.m[1][2] = s2;
    c.m[2][1] = -s2, c.m[2][2] = c2;
    m_meshMat = scene::Mul(scene::Mul(a, b), c);
    for (int r = 0; r < 3; ++r)
        for (int j = 0; j < 3; ++j) m_meshMat.m[r][j] *= m_scale;
    m_meshMat.m[3][0] = m_pos[0], m_meshMat.m[3][1] = m_pos[1], m_meshMat.m[3][2] = m_pos[2], m_meshMat.m[3][3] = 1;
    m_iconMat = scene::Mat4();
    for (int r = 0; r < 3; ++r)
        for (int j = 0; j < 3; ++j) m_iconMat.m[r][j] *= m_scale;
    m_iconMat.m[3][0] = m_pos[0], m_iconMat.m[3][1] = m_pos[1], m_iconMat.m[3][2] = m_pos[2], m_iconMat.m[3][3] = 1;
}

// 0x215358
void CHUDDPad::UpdateCenter() {
    m_proj = CamRelCamera().proj;
    m_proj.m[0][0] = m_pos[2] / m_pos[0];
    m_proj.m[0][1] = m_pos[1] / m_pos[0];
    m_proj.m[3][0] = -m_pos[2];
    m_proj.m[3][1] = -m_pos[1];
}

float CHUDDPad::Project(const scene::Vec3& p, float* fx, float* fy) const {
    scene::ZeroCameraView cam = CamRelCamera();
    cam.proj = m_proj;
    scene::ViewportState vp;
    scene::XbSetCamera(&vp, cam);
    const float v[4] = {p.z, p.y, p.x, 1};  // the view's x <-> z (SetDirtyTransforms; the view is the identity)
    float c[4] = {0, 0, 0, 0};
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i) c[j] += v[i] * vp.proj.m[i][j];
    *fx = c[0] / c[3] - (2048.0f - render::kFrameWidth * 0.5f);
    *fy = c[1] / c[3] - (2048.0f - render::kFrameHeight * 0.5f);
    return 1.0f / c[3];
}

// 0x2157a0
void CHUDDPad::Update(float dt, int t) {
    const HUDDPadLook& k = HUDConfig().dpad;
    if (m_ammoBase == 0.0f) m_ammoBase = float(CInvenManager::Get()->Template().GetQuantity(0));
    ClearTextures();
    for (float& a : m_alpha) a = k.alphaOther;
    team = t;  // UpdateTeam 0x215b18
    UpdateState(dt);
    UpdateInventory();
    if (const char* at = fsw::DevSwitch("FSW_DEV_WOUNDED")) {  // UI role, seconds, seconds gone: the guide shows him so
        int role = 0;
        float time = 0, gone = 0;
        if (std::sscanf(at, "%d,%f,%f", &role, &time, &gone) == 3 && role >= 1 && role <= 4)
            m_injury[(team - 1) * 4 + role - 1] = {true, gone, time};
    }
    UpdateHealthTimers(dt);
    m_alpha[mode == 0 ? selected : selectedGrenade] = k.alphaSelected;
    // the tilt toward the selected panel: north / south turn +0x1f4 once +0x1f0 is back at 0, west / east turn
    // +0x1f0 once +0x1f4 is; the other one goes back (the compiled clamps: the decay ends at 0 within one step)
    constexpr float kEps = 1.0e-4f;  // 0x38d1b717
    float& t0 = tilt[0];
    float& t1 = tilt[1];
    if (m_dir[2] || m_dir[3]) {
        const float a = t0;
        if (std::fabs(a) < kEps) {
            t0 = 0;
            if (m_dir[2]) t1 += k.tiltSpeed[1] * dt;
            if (m_dir[3]) t1 -= k.tiltSpeed[1] * dt;
            float v = t1;
            if (v < -k.tiltMax[1]) v = -k.tiltMax[1];
            else if (k.tiltMax[1] < v) v = k.tiltMax[1];
            t1 = v;
        } else if (kEps < a) {
            float v = a - k.tiltSpeed[0] * dt;
            t0 = v;
            if (v < -k.tiltMax[0]) v = -k.tiltMax[0];
            else if (0.0f < v) v = 0.0f;
            t0 = v;
        } else {
            float v = a - k.tiltSpeed[0] * dt;
            t0 = v;
            if (v < 0.0f) v = 0.0f;
            else if (k.tiltMax[0] < v) v = k.tiltMax[0];
            t0 = v;
        }
    }
    if (m_dir[0] || m_dir[1]) {
        const float b = t1;
        if (std::fabs(b) < kEps) {
            t1 = 0;
            if (m_dir[0]) t0 += k.tiltSpeed[0] * dt;
            if (m_dir[1]) t0 -= k.tiltSpeed[0] * dt;
            float v = t0;
            if (v < -k.tiltMax[0]) v = -k.tiltMax[0];
            else if (k.tiltMax[0] < v) v = k.tiltMax[0];
            t0 = v;
        } else if (kEps < b) {
            float v = b - k.tiltSpeed[1] * dt;
            t1 = v;
            if (v < -k.tiltMax[1]) v = -k.tiltMax[1];
            else if (0.0f < v) v = 0.0f;
            t1 = v;
        } else {
            float v = b + k.tiltSpeed[1] * dt;
            t1 = v;
            if (v < 0.0f) v = 0.0f;
            else if (k.tiltMax[1] < v) v = k.tiltMax[1];
            t1 = v;
        }
    }
}

// 0x215b20
void CHUDDPad::UpdateState(float dt) {
    const HUDDPadLook& k = HUDConfig().dpad;
    frameTimer += dt;
    if (k.stateCycle <= frameTimer) {
        frameTimer = 0;
        if (2u < unsigned(++frame)) frame = 0;
    }
    int sel;
    if (mode != 0) {
        m_tex[0x60 / 4] = 6;
        m_tex[0x6c / 4] = 9;
        m_tex[0x78 / 4] = 0xc;
        m_tex[0x84 / 4] = 0xf;
        for (int i = 0; i < 4; ++i)
            if (i == selectedGrenade) m_tex[(0x60 + i * 0xc) / 4] += frame;
        sel = selectedGrenade;
    } else {
        m_tex[0x10 / 4] = 0x1d;
        m_tex[0x60 / 4] = 2;
        m_tex[0xc / 4] = 0;
        if (team == 3) {
            // UpdateState compares CSettings +0x1008 to gp-0x7108 (4).
            if (CSettings::Get()->missionIndex != 4) {
                m_tex[0x6c / 4] = 0;
                m_tex[0x78 / 4] = 0;
                m_tex[0x84 / 4] = teamThreeCount < 2 ? 0 : 5;
            } else {
                m_tex[0x78 / 4] = 0;
                m_tex[0x84 / 4] = teamThreeCount < 3 ? 0 : 5;
                m_tex[0x6c / 4] = teamThreeCount < 2 ? 0 : 3;
            }
        } else {
            m_tex[0x6c / 4] = 3;
            m_tex[0x78 / 4] = 4;
            m_tex[0x84 / 4] = 5;
        }
        m_tex[0x68 / 4] = 0x24;
        m_tex[0x5c / 4] = 0x23;
        m_tex[0x74 / 4] = 0x25;
        m_tex[0x80 / 4] = 0x26;
        if (RosterModified(team)) {
            const auto* t = CAIManager::Get()->GetTeamFromUI(team);
            for (int p = 0; p < 4; ++p)
                if (!t || std::none_of(t->soldiers.begin(), t->soldiers.end(), [p](const CAISoldier* s) {
                    return HUDGetUIRole(s) == 4 - p && !s->IsDeadOrKnockedOut();
                })) m_tex[(0x60 + p * 0xc) / 4] = 0;
        }
        sel = selected;
    }
    m_dir[0] = m_dir[1] = m_dir[2] = m_dir[3] = false;
    if (sel == 1) m_dir[0] = true;
    else if (sel == 0) m_dir[2] = true;
    else if (sel == 2) m_dir[3] = true;
    else if (sel == 3) m_dir[1] = true;
}

// 0x215d00 (the return value: the original's, unused by its caller)
int CHUDDPad::SetSelectedSoldier(int role) {
    if (role == 2) return selected = 2, 1;
    if (role < 3) {
        if (role != 1) return selected = 0, 3;
        return selected = 3, 3;
    }
    if (role != 3) return selected = 0, 4;
    return selected = 1, 1;
}

// 0x215d58
void CHUDDPad::SetSelectedGrenade(int item) {
    selectedGrenade = item == 2 ? 3 : item == 1 ? 1 : item == 4 ? 2 : 0;
    grenadeItem = item;
}

// 0x215db0: the soldier's team (vtable 0x124 / 0x14c: its fire team, by name) and its UI role
int CHUDDPad::GetIndex(const CAISoldier* s) const {
    if (!s || !s->team) return -1;
    int t;
    switch (s->team->crc) {
    case 0x61404271u: t = 1; break;
    case 0x65815fc6u: t = 2; break;
    case 0x68c2791fu: t = 3; break;
    default: return -1;
    }
    const int i = (t - 1) * 4 + HUDGetUIRole(s) - 1;
    return i < 10 ? i : -1;
}

// 0x215ea0
void CHUDDPad::Injured(const CAISoldier* s, float time, float elapsed) {
    const int i = GetIndex(s);
    if (i < 0) return;
    m_injury[i].on = true;
    m_injury[i].elapsed = elapsed;
    m_injury[i].time = time;
}

// 0x215f08
void CHUDDPad::Healed(const CAISoldier* s) {
    const int i = GetIndex(s);
    if (i < 0) return;
    m_injury[i] = Injury();
}

// 0x215f58
bool CHUDDPad::GetInjuryStats(const CAISoldier* s, float* time, float* elapsed) const {
    const int i = GetIndex(s);
    if (i < 0 || !m_injury[i].on) return false;
    *elapsed = m_injury[i].elapsed;
    *time = m_injury[i].time;
    return true;
}

// 0x215fd8
void CHUDDPad::UpdateInventory() {
    if (mode == 0) UpdateAmmo();
    else UpdateGrenades();
}

// 0x216010
int CHUDDPad::GetAmmoCount(int t) {
    if (g_bHACKTrainingFillAmmo) return 100;
    if (m_ammoBase == 0.0f) m_ammoBase = float(CInvenManager::Get()->Template().GetQuantity(0));
    const int q = CInvenManager::Get()->GetTeamInven(t)->GetQuantity(0);
    int n = int(float(q) / m_ammoBase * 100.0f);
    if (n < 0) n = 0;
    else if (100 < n) n = 100;
    return n;
}

// 0x2160f8 (gp-0x7114: cleared above `blinkAmmo`, the blink's phase)
void CHUDDPad::UpdateAmmo() {
    const int n = GetAmmoCount(team);
    m_ammo = float(n);
    m_tex[0x2c / 4] = n % 10 + 0x12;
    const int h = n / 10 / 10;
    m_tex[0x30 / 4] = n / 10 % 10 + 0x12;
    m_tex[0x34 / 4] = unsigned(h - 1) < 9u ? h + 0x12 : 0;
    m_tex[0x40 / 4] = 0;
    m_tex[0x28 / 4] = 0x1c;
    m_tex[0x44 / 4] = 0;
    if (HUDConfig().dpad.blinkAmmo < m_ammo) g_digitBlink = false;
}

// 0x2161a0
void CHUDDPad::UpdateGrenades() {
    if (grenadeItem == 3) {
        m_tex[0x44 / 4] = 0;
        m_tex[0x40 / 4] = 0;
    } else {
        const int q = CInvenManager::Get()->GetTeamInven(team)->GetQuantity(grenadeItem);
        const int n = q < 0 ? 0 : q < 100 ? q : 99;
        m_tex[0x44 / 4] = n % 10 + 0x12;
        m_tex[0x40 / 4] = n / 10 % 10 + 0x12;
    }
    m_tex[0x34 / 4] = 0;
    m_tex[0x28 / 4] = 0;
    m_tex[0x2c / 4] = 0;
    m_tex[0x30 / 4] = 0;
}

// 0x216250 (not while a cineractive cinematic runs: CCinematicManager +0x50)
void CHUDDPad::UpdateHealthTimers(float dt) {
    if (infiniteDowns || CCinematicManager::Get()->Cineractive()) return;
    for (Injury& j : m_injury)
        if (j.on) j.elapsed += dt;
}

// 0x2162d0: panel 0 (N) -> role 4, 1 (W) -> 3, 2 (S) -> 2, 3 (E) -> 1 of the current team
bool CHUDDPad::IsInjured(int panel, float* fill) const {
    int i = (team - 1) * 4;
    if (panel == 1) i += 2;
    else if (panel == 0) i += 3;
    else if (panel == 2) i += 1;
    else if (panel != 3) return false;
    if (i < 10 && i >= 0 && m_injury[i].on && 0.0f < m_injury[i].time) {
        *fill = 1.0f - m_injury[i].elapsed / m_injury[i].time;
        return true;
    }
    return false;
}

// CHUDIconPanel::Submit 0x1fb400 / 0x1fb608 at the locator: the quad (0, y0..y1, z0..z1) through the locator's
// U u0..u1 along the side, V v1 (bottom) .. v0 (top).
void CHUDDPad::SubmitIcon(const HUDCanvas& c, const scene::Mat4& base, int node, int tex, float z0, float y0,
                         float z1, float y1, float u0, float u1, float v0, float v1, uint32_t colour) const {
    if (!c.list || tex <= 0 || tex >= 0x2c || !m_icons[tex]) return;
    const scene::Mat4 m = scene::Mul(m_world->NodeAt(node).local, base);
    const scene::Vec3 p[4] = {{0, y0, z0}, {0, y1, z0}, {0, y1, z1}, {0, y0, z1}};
    const float u[4] = {u0, u0, u1, u1}, v[4] = {v1, v0, v0, v1};
    float x[4], y[4], depth[4];  // (reciprocal; for a headset the height before the face)
    for (int i = 0; i < 4; ++i) {
        if (c.solid) {
            const scene::Vec3 at = scene::TransformPoint(scene::TransformPoint(p[i], m), c.solid->place);
            x[i] = at.x, y[i] = -at.y, depth[i] = at.z;
            continue;
        }
        depth[i] = Project(scene::TransformPoint(p[i], m), &x[i], &y[i]);
        m_place.Apply(x[i], y[i]);
    }
    Font::Vertex q[6];
    float cornerDepth[6];
    const int order[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; ++i) {
        const int corner = order[i];
        q[i] = {x[corner], y[corner], colour, u[corner], v[corner]};
        cornerDepth[i] = depth[corner];
    }
    // the remade picture unless "Original menu textures" is on (read per draw: the option applies at once)
    const XBSurfaceRef* surface = m_remade[tex] && !ui::OriginalMenuArt() ? m_remade[tex] : m_icons[tex];
    render::Material2D mt = surface->material;
    mt.blend.enable = true;
    mt.space = render::Space2D::Frame;
    mt.anchor = c.anchor;
    mt.wide = m_place.on;  // touch: placed in the screen's corner, outside the 4:3 frame on a wide screen
    if (c.solid && c.solid->edged) {
        // (one draw: the picture in the dark at its four corners, then in its colour)
        Font::Vertex all[30];
        float height[30];
        for (int i = 0; i < 30; ++i) {
            all[i] = q[i % 6], height[i] = cornerDepth[i % 6];
            if (i >= 24) continue;
            const scene::Vec3 off = c.solid->Around(i / 6);
            all[i].x += off.x, all[i].y += off.y;
            all[i].colour = uint32_t(float(colour >> 24) * c.solid->edgeAlpha) << 24;
        }
        render::DrawTriangles2D(*c.list, mt, all, 30, nullptr, height);
        return;
    }
    render::DrawTriangles2D(*c.list, mt, q, 6, c.solid ? nullptr : cornerDepth, c.solid ? cornerDepth : nullptr);
}

// The DPAD mesh uses the guide's projection and its own tilt matrix.
void CHUDDPad::SubmitMesh(const HUDCanvas& c, const scene::Mat4& transform, uint32_t colour) const {
    const scene::Scene& sc = m_world->Scene();
    const scene::Node& n = sc.nodes[size_t(m_dpad)];
    scene::ZeroCameraView camera = CamRelCamera();
    camera.proj = m_proj;
    SubmitHUDMesh(c, sc, n.mesh, transform, camera, colour, &m_place);
}

// 0x2141b8 keeps the team panels on Authentic and skips the ammo readout.
void CHUDDPad::Submit(const HUDCanvas& c) {
    const HUDDPadLook& k = HUDConfig().dpad;
    const float hud = GetHUDAlpha(5);
    m_touchArea.valid = false;
    if (hidden) return;
    UpdateCenter();
    const float leans[] = {tilt[0], tilt[1]};
    if (c.solid) tilt[0] *= c.solid->tilt, tilt[1] *= c.solid->tilt;
    CalcMat();
    tilt[0] = leans[0], tilt[1] = leans[1];
    if (!Verify()) return;
    const scene::Mat4& local = m_world->NodeAt(m_dpad).local;
    const scene::Mat4 board = scene::Mul(local, m_meshMat);
    // the touch screen's placement (TouchPlacement): the guide and the readout each get their own
    HUDPlace padPlace, ammoPlace;
    if (kbm::Touch() && !coop::Split() && !c.solid) TouchPlacement(c, board, scene::Mul(local, m_iconMat), &padPlace, &ammoPlace);
    // (a headset's display is turned down in the dark, and a cell answers to the finger)
    const auto shown = [&](uint32_t colour) {
        if (!c.solid) return colour;
        const auto channel = [&](int shift) { return uint32_t(std::min(float(colour >> shift & 0xffu) * c.solid->light, 255.0f)) << shift; };
        return (colour & 0xff000000u) | channel(16) | channel(8) | channel(0);
    };
    const uint32_t nameColour = shown(HUDConfig().designators.colour);  // s_RINameColor
    uint32_t col = nameColour | 0xff000000u;
    if (mode == 0 && CRulesManager::CurrentDifficulty() != CRulesManager::Difficulty::iron) {
        m_place = ammoPlace;
        const scene::Mat4 ammo = scene::Mul(local, m_iconMat);
        col = WithAlpha(col, k.weaponAlpha * hud);
        const int w = m_tex[0x10 / 4];
        HUDSolid parts[2];
        HUDCanvas weapon = c, digits = c;
        if (c.solid) {
            const auto apart = [&](HUDSolid& to, scene::Vec3 middle, float half, scene::Vec3 at, float wide) {
                to = *c.solid;
                to.edged = true;
                for (auto& row : to.place.m)
                    for (float& v : row) v *= wide / (2 * half * m_scale * std::fabs(c.solid->place.m[2][0]));
                to.place.m[3][0] = to.place.m[3][1] = to.place.m[3][2] = 0;
                const scene::Vec3 off = at - scene::TransformPoint(middle, to.place);
                to.place.m[3][0] = off.x, to.place.m[3][1] = off.y, to.place.m[3][2] = off.z, to.place.m[3][3] = 1;
            };
            const auto where = [&](int node) { return scene::TransformPoint(m_world->NodeAt(node).local.Translation(), ammo); };
            scene::Vec3 first{}, last{};
            for (int i = 0, n = 0; i < 4; ++i)
                if (m_tex[0x28 / 4 + i]) {
                    const auto at = where(m_digitLoc[i]);
                    if (!n || at.z < first.z) first = at;
                    if (!n++ || at.z > last.z) last = at;
                }
            apart(parts[0], where(m_bullet), k.weaponSize[0], c.solid->weapon, c.solid->weaponWide);
            // (as wide as with three figures, however many there are)
            const float three = std::fabs(where(m_digitLoc[0]).z - where(m_digitLoc[3]).z) / 2 / m_scale + k.digitSize;
            apart(parts[1], (first + last) * .5f, three, c.solid->ammo, c.solid->ammoWide);
            weapon.solid = &parts[0], digits.solid = &parts[1];
        }
        if (w != 0 && m_icons[w])
            SubmitIcon(weapon, ammo, m_bullet, w, -k.weaponSize[0], -k.weaponSize[1], k.weaponSize[0], k.weaponSize[1],
                       0, 1, 0, 1, col);
        if (m_ammo < k.lowAmmo) col = shown(k.lowAmmoColour);
        if (m_ammo < k.blinkAmmo) g_digitBlink = !g_digitBlink;
        // (before the eyes the flicker of every other picture is no blink: there with the steps of the items' pictures)
        if (c.solid ? m_ammo >= k.blinkAmmo || frame : !g_digitBlink)
            for (int i = 0; i < 4; ++i) {
                col = WithAlpha(col, k.digitAlpha * hud);
                const int t = m_tex[0x28 / 4 + i];
                if (t != 0 && m_icons[t])
                    SubmitIcon(digits, ammo, m_digitLoc[i], t, -k.digitSize, -k.digitSize, k.digitSize, k.digitSize,
                               0, 1, 0, 1, col);
            }
        col = nameColour;
    }
    // the mesh's colour: s_RINameColor as at the first Submit, its alpha byte 0x70e9de x the HUD alpha
    if (!m_meshColourSet && !c.solid) m_meshColour = nameColour, m_meshColourSet = true;
    const uint32_t meshAlpha = (uint32_t(int(float(k.meshAlpha) * hud)) & 0xffu) << 24;
    if (!c.solid) m_meshColour = (m_meshColour & 0x00ffffffu) | meshAlpha;
    m_place = padPlace;
    SubmitMesh(c, board, c.solid ? (nameColour & 0x00ffffffu) | meshAlpha : m_meshColour);
    const uint32_t back = WithAlpha(0xffffffu, k.backAlpha * hud * (c.solid ? c.solid->back : 1));
    if (m_tex[0x9c / 4] != 0 && m_icons[m_tex[0x9c / 4]])
        SubmitIcon(c, board, m_centreLoc, m_tex[0x9c / 4], -k.centreSize, -k.centreSize, k.centreSize, k.centreSize,
                   0, 1, 0, 1, back);
    const float s = k.panelSize;
    // (what stands in the cells has the dark edge too)
    HUDSolid edged;
    HUDCanvas sign = c;
    if (c.solid) edged = *c.solid, edged.edged = true, sign.solid = &edged;
    for (int p = 0; p < 4; ++p) {
        const int b0 = (0x58 + p * 0xc) / 4;
        scene::Mat4 tilted = board;
        float lit = c.solid ? std::max(m_alpha[p], c.solid->rest) : m_alpha[p];
        if (c.solid && c.solid->none == p) lit = 0.3f;
        else if (c.solid && c.solid->pressed == p) tilted.m[3][0] += c.solid->sink, lit = 1;
        else if (c.solid && c.solid->near == p) lit = std::max(lit, 0.9f);
        const uint32_t before = col;
        if (c.solid && c.solid->glow > 0 && p == (mode == 0 ? selected : selectedGrenade)) {
            const auto whiter = [&](int shift) {
                const float v = float(col >> shift & 0xffu);
                return uint32_t(v + (255.0f * std::min(c.solid->light, 1.0f) - v) * c.solid->glow) << shift;
            };
            col = (col & 0xff000000u) | whiter(16) | whiter(8) | whiter(0);
        }
        // (the original tests the role picture's panel (+0x5c) and draws the back's (+0x58); the items have no back,
        // but in a headset the level behind them may be bright)
        if (m_tex[b0] != 0 && m_icons[m_tex[c.solid ? b0 : b0 + 1]])
            for (int layer = c.solid ? c.solid->layers : 1; layer > 0; --layer)
                SubmitIcon(c, tilted, m_panelLoc[p], m_tex[b0], -s, -s, s, s, 0, 1, 0, 1, back);
        if (mode == 0) {
            float fill = 0;
            if (!IsInjured(p, &fill)) {
                col = WithAlpha(col, lit * hud);
                if (m_tex[b0 + 2] != 0 && m_icons[m_tex[b0 + 2]])
                    SubmitIcon(sign, tilted, m_panelLoc[p], m_tex[b0 + 2], -s, -s, s, s, 0, 1, 0, 1, col);
            } else {
                fill = std::clamp(fill, 0.0f, 1.0f);
                col = WithAlpha(col, k.injuredAlpha * hud);
                m_tex[b0 + 1] = p + 0x1e;
                if (m_icons[p + 0x1e]) SubmitIcon(sign, tilted, m_panelLoc[p], p + 0x1e, -s, -s, s, s, 0, 1, 0, 1, col);
                m_tex[b0 + 2] = 0x22;
                // the fill rising from the bottom (0x1fb608: V from 1 - fill to 1)
                if (m_icons[0x22])
                    SubmitIcon(sign, tilted, m_panelLoc[p], 0x22, -s, -s, s, -s + (s + s) * fill, 0, 1, 1.0f - fill,
                               1, col);
            }
        } else {
            col = WithAlpha(col, lit * hud);
            if (m_tex[b0 + 2] != 0 && m_icons[m_tex[b0 + 2]])
                SubmitIcon(sign, tilted, m_panelLoc[p], m_tex[b0 + 2], -s, -s, s, s, 0, 1, 0, 1, col);
            for (int g = 0; g < 2; ++g) {
                col = WithAlpha(col, k.grenadeAlpha * hud);
                const int t = m_tex[0x40 / 4 + g];
                if (t != 0 && m_icons[t])
                    SubmitIcon(c, tilted, m_grenadeLoc[g], t, -k.grenadeDigitSize, -k.grenadeDigitSize,
                               k.grenadeDigitSize, k.grenadeDigitSize, 0, 1, 0, 1, col);
            }
        }
        if (c.solid) col = before;
    }
}

// (Submit leaves m_place on until its next call; only Submit draws through SubmitIcon / SubmitMesh)
void CHUDDPad::IconBounds(const scene::Mat4& base, int node, float half0, float half1, float box[4]) const {
    if (node < 0) return;
    const scene::Mat4 m = scene::Mul(m_world->NodeAt(node).local, base);
    for (float a : {-half0, half0})
        for (float b : {-half1, half1}) {
            float x, y;
            Project(scene::TransformPoint({0, b, a}, m), &x, &y);
            box[0] = std::min(box[0], x), box[1] = std::min(box[1], y);
            box[2] = std::max(box[2], x), box[3] = std::max(box[3], y);
        }
}

// QoL (Android touch): the guide's box (its four panels) scaled by kTouchScale with its bottom-left corner a margin
// from the screen's (whatever the HUD aspect: the renderer's anchor offset is taken back out), the readout's box moved
// down to the screen's bottom margin and right of the guide if they would overlap. Margin: 2 % of the height.
void CHUDDPad::TouchPlacement(const HUDCanvas& c, const scene::Mat4& tilted, const scene::Mat4& ammo, HUDPlace* pad,
                              HUDPlace* readout) {
    int outW = 0, outH = 0;
    ui::kbm::OutputSize(&outW, &outH);
    if (outW <= 0 || outH <= 0 || !c.list) return;
    const render::FrameLayout l = render::ComputeFrameLayout(outW, outH);
    const float anchor = render::AnchorOffsetX(l, c.anchor, c.list->hudAspect);
    const float margin = float(outH) * 0.02f;
    // output pixels <-> frame units (before the anchor offset)
    const auto toFrameX = [&](float ox) { return (ox - l.centreX) / l.scaleX + render::kFrameWidth * 0.5f - anchor; };
    const auto toFrameY = [&](float oy) { return (oy - l.centreY) / l.scaleY + render::kFrameHeight * 0.5f; };
    const auto toOutX = [&](float fx) { return (fx + anchor - render::kFrameWidth * 0.5f) * l.scaleX + l.centreX; };
    const auto toOutY = [&](float fy) { return (fy - render::kFrameHeight * 0.5f) * l.scaleY + l.centreY; };
    const HUDDPadLook& k = HUDConfig().dpad;
    float box[4] = {1e9f, 1e9f, -1e9f, -1e9f};
    for (int p = 0; p < 4; ++p) IconBounds(tilted, m_panelLoc[p], k.panelSize, k.panelSize, box);
    if (box[0] > box[2]) return;
    const float s = kTouchScale;
    const float cx = (box[0] + box[2]) * 0.5f, cy = (box[1] + box[3]) * 0.5f;
    const float halfW = (box[2] - box[0]) * 0.5f * s, halfH = (box[3] - box[1]) * 0.5f * s;
    pad->on = true;
    pad->scale = s;
    pad->ox = cx, pad->oy = cy;
    pad->tx = toFrameX(margin) + halfW;
    pad->ty = toFrameY(float(outH) - margin) - halfH;
    m_touchArea.valid = true;
    m_touchArea.x = toOutX(pad->tx);
    m_touchArea.y = toOutY(pad->ty);
    m_touchArea.r = std::max(halfW * l.scaleX, halfH * l.scaleY);
    // the readout: the weapon picture and the digits
    float a[4] = {1e9f, 1e9f, -1e9f, -1e9f};
    IconBounds(ammo, m_bullet, k.weaponSize[0], k.weaponSize[1], a);
    for (int i = 0; i < 4; ++i) IconBounds(ammo, m_digitLoc[i], k.digitSize, k.digitSize, a);
    if (a[0] > a[2]) return;
    readout->on = true;
    readout->ox = readout->oy = 0;
    readout->ty = toFrameY(float(outH) - margin) - a[3];
    // where the corner's D-pad reaches into the 4:3 picture (a narrow screen), the readout sits on top of it instead
    // (at the bottom next to it, it would run into the team's name)
    const float padRight = toFrameX(m_touchArea.x + m_touchArea.r + margin);  // (the same anchor as the readout)
    if (a[0] < padRight) readout->ty = toFrameY(m_touchArea.y - m_touchArea.r - margin) - a[3];
}

}  // namespace fsw::game
