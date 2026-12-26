#include "dev_switch.h"
#include "game/vr_equipment.h"
#ifndef __vita__
#include "game/vr_gpsboot.h"
#include "game/vr_grip.h"
#endif
#include "game/hud_gps.h"
#include "game/spatial_hud.h"
#include "game/hud_cmd.h"
#include "game/players.h"
#include "game/input_map.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "managers/cheat_code_manager.h"
#include "game/ai.h"
#include "game/hud_designators.h"
#include "game/camera.h"
#include "game/hud_config.h"
#include "game/hud_widgets.h"
#include "game/movement_cursor.h"
#include "game/objective_manager.h"
#include "game/objects.h"
#include "game/zero_world.h"
#include "interface/crc.h"
#include "main/location.h"
#include "mmi/system.h"
#include "main/settings.h"
#include "platform/xr_preferences.h"
#include "render/draw2d.h"
#include "render/frame_layout.h"
#include "script/script_manager.h"

namespace fsw::game {

namespace {
std::unique_ptr<CHUDGPSManager> panelsByPlayer[2];
ZeroWorld* g_levelWorld = nullptr;
}  // namespace

void CHUDGPSManager::SetLevelWorld(ZeroWorld* w) { g_levelWorld = w; }

// 0x2188f8 (the three CHUDGPS zeroed; CHUDGPSManager::Clear 0x492f08)
CHUDGPSManager* CHUDGPSManager::Get() {
    auto& g_gps = panelsByPlayer[coop::Index()];
    if (!g_gps) g_gps = std::make_unique<CHUDGPSManager>();
    return g_gps.get();
}

void CHUDGPSManager::Destroy() { panelsByPlayer[coop::Index()].reset(); }

// 0x218a00: the panel mesh UI_GPSPanel_01 (LoadMesh into the manager's own object, not cloned), its
// HUD_GPS_locator, the GPSVertexColorMaterial (0x914: the cone's untextured vertex colours; the port's 2D material),
// the three CHUDGPS, the CONSOLE font; the result is the locator's
bool CHUDGPSManager::Setup() {
    world = g_levelWorld;
    if (world) {
        panel = world->NewObject();
        world->LoadMesh(panel, CalcStrCRC("UI_GPSPanel_01"), false);
        locator = world->Find(panel, CalcStrID("HUD_GPS_locator"));
    }
    for (CHUDGPS& g : gps) g.Setup(panels);
    panels.font = FontSysGetFont(CalcStrCRC("CONSOLE"));
    if (stereo::enabled) equipment::prepare();
#ifndef __vita__
    gpsboot::boot.level();
#endif
    return locator >= 0;
}

// 0x218bf8
void CHUDGPSManager::Update(float dt) {
    for (CHUDGPS& g : gps) g.Update(dt);
}

// 0x218c58: the soldier's team (UIGetTeamID of his AI's team) takes the GPS into his hand
void CHUDGPSManager::GrabGPS(CSoldier* s, int uiTeam) {
    if (unsigned(uiTeam - 1) >= 3u) return;
    CHUDGPS& g = ForTeam(uiTeam);
    g.AttachToSoldier(s);
    g.flags |= 2;
}

// 0x218d10
void CHUDGPSManager::ReleaseGPS(CSoldier*, int uiTeam) {
    if (unsigned(uiTeam - 1) >= 3u) return;
    CHUDGPS& g = ForTeam(uiTeam);
    g.AttachToSoldier(nullptr);
    g.flags &= ~2u;
}

// 0x216428: the map area between the spawn locators LCNorthWest and LCSouthEast (x, z), the default view, the text
// scale (CHUDGPSVis::Setup first: the picture's; the "RulesTest" / "QuinnTest2" level names change nothing)
bool CHUDGPS::Setup(CHUDGPSPanels& panels) {
    if (!SetupVis(panels)) return false;
    const HUDGPSLook& look = HUDConfig().gps;
    script::CScriptManager* sm = script::CScriptManager::Get();
    const script::CSpawnLocator* nw = sm->GetSpawnLocator("LCNorthWest");
    const script::CSpawnLocator* se = sm->GetSpawnLocator("LCSouthEast");
    if (nw && se) {
        areaMin[0] = nw->pos.x, areaMin[1] = nw->pos.z;
        areaMax[0] = se->pos.x, areaMax[1] = se->pos.z;
    }
    SetWorldViewDims(look.view[0], look.view[1]);
    iconSize[0] = look.textScale[0], iconSize[1] = look.textScale[1];
    return true;
}

// 0x216760: while held, the blink flips every blinkTime
void CHUDGPS::Update(float dt) {
    if (!((flags >> 1) & 1)) return;
    blinkTimer -= dt;
    if (blinkTimer <= 0.0f) {
        blink = !blink;
        blinkTimer = HUDConfig().gps.blinkTime;
    }
}

// 0x216f28
void CHUDGPS::AttachToSoldier(CSoldier* s) { holder = s; }

// 0x216f80: the view centre clamped into the area (when the view fits; 0.5001 of the view from each side)
void CHUDGPS::View(const scene::Vec3& p) {
    const float x0 = areaMin[0] + dims[0] * 0.5001f, x1 = areaMax[0] - dims[0] * 0.5001f;
    const float z0 = areaMin[1] + dims[1] * 0.5001f, z1 = areaMax[1] - dims[1] * 0.5001f;
    if (!(x0 <= x1 && z0 <= z1)) return;
    float x = p.x, z = p.z;
    if (x < x0) x = x0;
    else if (x1 < x) x = x1;
    if (z < z0) z = z0;
    else if (z1 < z) z = z1;
    centre[0] = x, centre[1] = z;
}

// 0x2170b8: the view at most kHcfGPSViewMax of the area, the centre clamped again
void CHUDGPS::SetWorldViewDims(float w, float h) {
    dims[0] = w, dims[1] = h;
    const float k = HUDConfig().Float(kHcfGPSViewMax);
    const float mw = (areaMax[0] - areaMin[0]) * k, mh = (areaMax[1] - areaMin[1]) * k;
    if (mw < dims[0]) dims[0] = mw;
    if (mh < dims[1]) dims[1] = mh;
    View({centre[0], 0.0f, centre[1]});
}

// 0x217168: the right stick scrolls the view (CSettings' camera inversions, DeadzoneHelper), L1 zooms with the
// 0.55 / 0.45 hysteresis
void CHUDGPS::HandleAxes(CHUDCmd&, int axes, float x, float y, float dt) {
    const HUDGPSLook& look = HUDConfig().gps;
    if (axes == 2) {
        float cx = centre[0], cz = centre[1];
        // Undo the same player's camera inversion for map scrolling.
        const auto inversion = CInputMapManager::CameraSettings();
        float sx = inversion.horizontal ? -x : x;
        if (DeadzoneHelper(&sx)) cx += look.scroll[0] * dims[0] * sx * dt;
        float sy = inversion.vertical ? -y : y;
        if (DeadzoneHelper(&sy)) cz += look.scroll[1] * dims[1] * sy * dt;
        View({cx, 0.0f, cz});
    } else if (axes == 4) {
        if (0.55f < x && !zoomed) {
            SetWorldViewDims(look.zoom[0], look.zoom[1]);
            zoomed = true;
        } else if (x < 0.45f && zoomed) {
            SetWorldViewDims(look.view[0], look.view[1]);
            zoomed = false;
        }
    }
}

void CHUDGPS::Drag(scene::Vec3 way) {
    if (page == 0) View({centre[0] - way.x * dims[0] / (2 * xr::Receiver::wide), 0, centre[1] + way.y * dims[1] / (2 * xr::Receiver::high)});
}

// ---- the picture

namespace {
// a locator-space point through the matrix set last and the video camera into the 640 x 448 frame
bool ToFrame(const GPSCanvas& c, const scene::Vec3& local, float* fx, float* fy) {
    const scene::Vec3 p = scene::TransformPoint(local, c.mat);
    const float v[4] = {p.x, p.y, p.z, 1.0f};
    float e[4] = {0, 0, 0, 0}, q[4] = {0, 0, 0, 0};
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i) e[j] += v[i] * c.vp.view.m[i][j];
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i) q[j] += e[i] * c.vp.proj.m[i][j];
    if (q[3] <= 1e-6f) return false;
    *fx = q[0] / q[3] - (2048.0f - render::kFrameWidth * 0.5f);
    *fy = q[1] / q[3] - (2048.0f - render::kFrameHeight * 0.5f);
    return true;
}

render::Material2D FrameMaterial(const XBSurfaceRef* s) {
    render::Material2D m;
    if (s) m = s->material;
    m.blend.enable = true;
    m.space = render::Space2D::Frame;
    m.anchor = render::Anchor::Centre;  // (the video camera's picture: the widened view keeps the 4:3 middle)
    return m;
}

// triangles of locator-space points (x, y, z, colour, u, v)
struct LocalVertex {
    scene::Vec3 p;
    uint32_t colour;
    float u, v;
};
void Draw(GPSCanvas& c, const render::Material2D& m, const LocalVertex* lv, size_t n) {
    if (!c.list || n == 0) return;
    std::vector<Font::Vertex> out(n);
    if (stereo::immersive()) {
        render::DisplayList surface;
        // Map and icons use locator XZ, text uses YZ. Preserve native UV clipping.
        const bool text=std::any_of(lv,lv+n,[](const auto& a){ return a.p.y!=0; });
        for (size_t i=0;i<n;++i) {
            auto p=lv[i].p;
            out[i]={text ? p.y : p.x,-p.z,lv[i].colour,lv[i].u,lv[i].v};
        }
        render::DrawTriangles2D(surface,m,out.data(),n);
        auto plane=xr::frame(c.mat.Row(text ? 1 : 0),c.mat.Row(2),{},c.mat.Translation());
        spatial::mount(*c.list,surface,plane,1,0,0);
        return;
    }
    for (size_t i = 0; i < n; ++i) {
        float x = 0, y = 0;
        if (!ToFrame(c, lv[i].p, &x, &y)) return;
        out[i] = {x, y, lv[i].colour, lv[i].u, lv[i].v};
    }
    render::DrawTriangles2D(*c.list, m, out.data(), out.size());
}

// CHUDIconPanel::SubmitXZUV: a quad in the locator's XZ plane (type 6, the four corners in order)
void SubmitXZUV(GPSCanvas& c, const render::Material2D& m, const float a[4], const float uv[4], uint32_t colour) {
    const LocalVertex q[4] = {{{a[0], 0, a[1]}, colour, uv[0], uv[1]},
                              {{a[2], 0, a[1]}, colour, uv[2], uv[1]},
                              {{a[2], 0, a[3]}, colour, uv[2], uv[3]},
                              {{a[0], 0, a[3]}, colour, uv[0], uv[3]}};
    const LocalVertex t[6] = {q[0], q[1], q[2], q[0], q[2], q[3]};
    Draw(c, m, t, 6);
}
void SubmitXZUV(GPSCanvas& c, const XBSurfaceRef* s, const float a[4], const float uv[4], uint32_t colour) {
    if (s) SubmitXZUV(c, FrameMaterial(s), a, uv, colour);
}

// Font::Draw3D after Font::UpdateWorldMatrix: glyphs in the locator's YZ plane from the pen (y down the lines, z
// along them), each quad half a font pixel larger than its box, the texture window half a texel larger
void DrawText3D(GPSCanvas& c, const FontRef& f, float xs, float ys, float penY, float penZ, const char16_t* text,
                uint32_t colour) {
    if (!f.font || !text) return;
    const Font& font = *f.font;
    for (const char16_t* t = text; *t; ++t) font.glyphW(uint16_t(*t));  // the outline fonts' cache may grow first
    const float hu = font.halfTexelU(), hv = font.halfTexelV();
    std::vector<LocalVertex> v;
    float z = penZ;
    for (const char16_t* t = text; *t; ++t) {
        const Font::Glyph& g = font.glyphW(uint16_t(*t));
        if (g.x1 <= g.x0 || g.y1 <= g.y0) {  // a space (ui_core.cpp DrawTextT)
            z += xs * float(g.advance);
            continue;
        }
        const float l = z + xs * (float(g.x0) - 0.5f), r = z + xs * (float(g.x1) + 0.5f);
        const float top = penY - ys * (float(g.y0) - 0.5f), bot = penY - ys * (float(g.y1) + 0.5f);
        const float u0 = g.u0 - hu, u1 = g.u1 + hu, v0 = g.v0 - hv, v1 = g.v1 + hv;
        const LocalVertex a{{0, top, l}, colour, u0, v0}, b{{0, bot, l}, colour, u0, v1},
            cc{{0, bot, r}, colour, u1, v1}, d{{0, top, r}, colour, u1, v0};
        v.insert(v.end(), {a, b, cc, a, cc, d});
        z += xs * float(g.advance);
    }
    Draw(c, FrameMaterial(f.surface), v.data(), v.size());
}

// CTransform::SetAreaTranform: scale = the sizes' ratio, offset = to.min - from.min x scale
void AreaTransform(const float from[4], const float to[4], float t[4]) {
    const float w = from[2] - from[0], h = from[3] - from[1];
    if (w == 0.0f || h == 0.0f) return;
    t[0] = (to[2] - to[0]) / w, t[1] = (to[3] - to[1]) / h;
    t[2] = to[0] - from[0] * t[0], t[3] = to[1] - from[1] * t[1];
}

constexpr float kUnitArea[4] = {0, 0, 1, 1};     // DAT_00726c60
constexpr float kViewArea[4] = {-1, -1, 1, 1};   // DAT_00726c70

scene::Vec3 Norm(float x, float y, float z) {
    const float l = std::sqrt(x * x + y * y + z * z);
    const float k = l != 0.0f ? 1.0f / l : 0.0f;
    return {x * k, y * k, z * k};
}
}  // namespace

scene::Mat4 CHUDGPS::CalcMat(const scene::Mat4& m, float sx, float sy) {
    scene::Mat4 r = m;
    const scene::Vec3 a = Norm(m.m[0][0], m.m[0][1], m.m[0][2]) * sx, b = Norm(m.m[1][0], m.m[1][1], m.m[1][2]),
                      d = Norm(m.m[2][0], m.m[2][1], m.m[2][2]) * sy;
    r.m[0][0] = a.x, r.m[0][1] = a.y, r.m[0][2] = a.z;
    r.m[1][0] = b.x, r.m[1][1] = b.y, r.m[1][2] = b.z;
    r.m[2][0] = d.x, r.m[2][1] = d.y, r.m[2][2] = d.z;
    return r;
}

scene::Mat4 CHUDGPS::CalcTextMat(const scene::Mat4& m, float sx, float sy) {
    scene::Mat4 r = m;
    const scene::Vec3 a = Norm(m.m[1][0], m.m[1][1], m.m[1][2]), b = Norm(m.m[2][0], m.m[2][1], m.m[2][2]) * -sx,
                      d = Norm(m.m[0][0], m.m[0][1], m.m[0][2]) * sy;
    r.m[0][0] = a.x, r.m[0][1] = a.y, r.m[0][2] = a.z;
    r.m[1][0] = b.x, r.m[1][1] = b.y, r.m[1][2] = b.z;
    r.m[2][0] = d.x, r.m[2][1] = d.y, r.m[2][2] = d.z;
    return r;
}

// 0x218f20: the icon panels by THUDGPSIcon and the map's (once; the panels are shared statics in the original)
bool CHUDGPS::SetupVis(CHUDGPSPanels& p) {
    if (flags & 1) return false;
    const HUDGPSLook& look = HUDConfig().gps;
    for (int i = 1; i < 19; ++i)
        if (look.panelNames[i] && *look.panelNames[i] && !p.icons[i]) p.icons[i] = XBVideoUseSurface(look.panelNames[i]);
    if (!p.map) p.map = XBVideoUseSurface("HUD_GPS");
    flags |= 1;
    return true;
}

void CHUDGPS::CalcTransforms() {
    const float area[4] = {areaMin[0], areaMin[1], areaMax[0], areaMax[1]};
    AreaTransform(area, kUnitArea, uvT);
    AreaTransform(viewArea, kViewArea, viewT);
}

bool CHUDGPS::IsVisible(const scene::Vec3& p) const {
    const float x = viewT[0] * p.x + viewT[2], z = viewT[1] * p.z + viewT[3];
    const float hw = iconSize[0] * 0.5f, hh = iconSize[1] * 0.5f;
    return std::max(x - hw, kViewArea[0]) <= std::min(x + hw, kViewArea[2]) &&
           std::max(z - hh, kViewArea[1]) <= std::min(z + hh, kViewArea[3]);
}

// 0x218fd0: the HUD_GPS texture's window = the shown part of the area, over the whole -1..1 square
void CHUDGPS::SubmitMapTexture(GPSCanvas& c, const CHUDGPSPanels& p) const {
    if (!((flags >> 1) & 1) || !p.map) return;
    const float uv[4] = {uvT[0] * viewArea[0] + uvT[2], uvT[1] * viewArea[1] + uvT[3], uvT[0] * viewArea[2] + uvT[2],
                         uvT[1] * viewArea[3] + uvT[3]};
    SubmitXZUV(c, p.map, kViewArea, uv, 0xffffffffu);
}

// 0x219118: a triangle from the camera's map point along its heading (reach x its forward, +- half width x its
// side, in view units), the apex coloured, the far side clear, clipped to the square (HUDClipPoly2D against
// z >= -1, x <= 1, z <= 1, x >= -1), drawn as a fan with the GPSVertexColorMaterial
void CHUDGPS::SubmitCone(GPSCanvas& c, const scene::Mat4& cam, const float colour[4]) const {
    const HUDGPSLook& look = HUDConfig().gps;
    const float fl = std::sqrt(cam.m[0][0] * cam.m[0][0] + cam.m[0][2] * cam.m[0][2]);
    const float sl = std::sqrt(cam.m[2][0] * cam.m[2][0] + cam.m[2][2] * cam.m[2][2]);
    const float fk = fl != 0.0f ? 1.0f / fl : 0.0f, sk = sl != 0.0f ? 1.0f / sl : 0.0f;
    const float ax = viewT[0] * cam.m[3][0] + viewT[2], az = viewT[1] * cam.m[3][2] + viewT[3];
    const float fx = ax + cam.m[0][0] * fk * look.coneLength[0], fz = az + cam.m[0][2] * fk * look.coneLength[0];
    const float sx = cam.m[2][0] * sk * look.coneLength[1], sz = cam.m[2][2] * sk * look.coneLength[1];
    struct P {
        float x, z, c[4];
    };
    std::vector<P> poly = {{ax, az, {colour[0], colour[1], colour[2], colour[3]}},
                           {fx + sx, fz + sz, {0, 0, 0, 0}},
                           {fx - sx, fz - sz, {0, 0, 0, 0}}};
    // the four edges: a point on each and its inward normal
    const float edges[4][4] = {{-1, -1, 0, 1}, {1, 1, -1, 0}, {1, 1, 0, -1}, {-1, -1, 1, 0}};
    for (const auto& e : edges) {
        std::vector<P> out;
        const size_t n = poly.size();
        for (size_t i = 0; i < n; ++i) {
            const P& a = poly[i];
            const P& b = poly[(i + 1) % n];
            const float da = (a.x - e[0]) * e[2] + (a.z - e[1]) * e[3], db = (b.x - e[0]) * e[2] + (b.z - e[1]) * e[3];
            if (da >= 0) out.push_back(a);
            if ((da >= 0) != (db >= 0)) {
                const float t = da / (da - db);
                P m{a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t, {}};
                for (int k = 0; k < 4; ++k) m.c[k] = a.c[k] + (b.c[k] - a.c[k]) * t;
                out.push_back(m);
            }
        }
        poly.swap(out);
        if (poly.size() < 3) return;
    }
    auto col = [](const float* f) {
        auto b = [](float v) { return uint32_t(int(v * 255.0f)) & 0xffu; };
        return b(f[3]) << 24 | b(f[0]) << 16 | b(f[1]) << 8 | b(f[2]);
    };
    std::vector<LocalVertex> tri;
    for (size_t i = 1; i + 1 < poly.size(); ++i)
        for (const P* q : {&poly[0], &poly[i], &poly[i + 1]}) tri.push_back({{q->x, 0, q->z}, col(q->c), 0, 0});
    Draw(c, FrameMaterial(nullptr), tri.data(), tri.size());
}

// 0x219a50: a world point by the view transform, centred (flags 0x11)
void CHUDGPS::SubmitIcon(GPSCanvas& c, const CHUDGPSPanels& p, int icon, const scene::Vec3& w) const {
    SubmitIcon(c, p, icon, viewT[0] * w.x + viewT[2], viewT[1] * w.z + viewT[3], 0x11);
}

// 0x219ae8: an icon of +0x24's size at (x, z) (flags 1 / 2: centred / right of x, 0x10 / 0x20 on z), clipped to the
// square with its texture window cut the same way
void CHUDGPS::SubmitIcon(GPSCanvas& c, const CHUDGPSPanels& p, int icon, float x, float z, unsigned fl) const {
    if (!((flags >> 1) & 1) || unsigned(icon) >= 19u || iconSize[0] < 0.0001f || iconSize[1] < 0.0001f) return;
    if (!p.icons[icon]) return;
    if (fl & 1) x -= iconSize[0] * 0.5f;
    else if (fl & 2) x -= iconSize[0];
    if (fl & 0x10) z -= iconSize[1] * 0.5f;
    else if (fl & 0x20) z -= iconSize[1];
    const float r[4] = {x, z, x + iconSize[0], z + iconSize[1]};
    const float cl[4] = {std::max(r[0], kViewArea[0]), std::max(r[1], kViewArea[1]), std::min(r[2], kViewArea[2]),
                         std::min(r[3], kViewArea[3])};
    if (!(cl[0] <= cl[2] && cl[1] <= cl[3])) return;
    float uv[4] = {0, 0, 1, 1};
    if (r[0] < cl[0]) uv[0] = (cl[0] - r[0]) / iconSize[0];
    if (r[1] < cl[1]) uv[1] = (cl[1] - r[1]) / iconSize[1];
    if (cl[2] < r[2]) uv[2] = (cl[2] - r[0]) / iconSize[0];
    if (cl[3] < r[3]) uv[3] = (cl[3] - r[1]) / iconSize[1];
    if (!(0.0001f <= cl[2] - cl[0] && 0.0001f <= cl[3] - cl[1] && 0.0001f <= uv[2] - uv[0] && 0.0001f <= uv[3] - uv[1]))
        return;
    // QoL: the button pictures (A / B / X / Y) as the active device's prompt glyphs (hud_config's prompt table)
    const char* name = HUDConfig().gps.panelNames[icon];
    render::Material2D m;
    float win[4];
    bool keycap = false;
    if (name && InputPromptGlyph(name, &m, win, &keycap)) {
        m.blend.enable = true;
        m.space = render::Space2D::Frame;
        m.anchor = render::Anchor::Centre;
        // the picture's window (clipped to the map square) inside the glyph's atlas window, widened by the atlas'
        // 16-texel gutters (a 112-texel glyph in a 144 cell) so the glyph keeps a transparent margin like the pictures
        const float gu = (win[2] - win[0]) * (16.0f / 112.0f), gv = (win[3] - win[1]) * (16.0f / 112.0f);
        win[0] -= gu, win[2] += gu, win[1] -= gv, win[3] += gv;
        const float u0 = win[0] + (win[2] - win[0]) * uv[0], u1 = win[0] + (win[2] - win[0]) * uv[2];
        const float v0 = win[1] + (win[3] - win[1]) * uv[1], v1 = win[1] + (win[3] - win[1]) * uv[3];
        const float g[4] = {u0, v0, u1, v1};
        if (keycap) {
            // the dark plate behind a keycap (DrawInputPrompt's PromptRect), 80 % of the key
            const float cx = (cl[0] + cl[2]) * 0.5f, cz = (cl[1] + cl[3]) * 0.5f;
            const float hx = (cl[2] - cl[0]) * 0.4f, hz = (cl[3] - cl[1]) * 0.4f;
            const LocalVertex q[4] = {{{cx - hx, 0, cz - hz}, 0xff202020u, 0, 0}, {{cx + hx, 0, cz - hz}, 0xff202020u, 0, 0},
                                      {{cx + hx, 0, cz + hz}, 0xff202020u, 0, 0}, {{cx - hx, 0, cz + hz}, 0xff202020u, 0, 0}};
            const LocalVertex t[6] = {q[0], q[1], q[2], q[0], q[2], q[3]};
            Draw(c, FrameMaterial(nullptr), t, 6);
        }
        SubmitXZUV(c, m, cl, g, 0xffffffffu);
        return;
    }
    SubmitXZUV(c, p.icons[icon], cl, uv, 0xffffffffu);
}

void CHUDGPS::Look(GPSCanvas& c, const scene::Mat4& locator) {
    const HUDGPSLook& look = HUDConfig().gps;
    viewArea[0] = centre[0] - dims[0] * 0.5f, viewArea[1] = centre[1] - dims[1] * 0.5f;
    viewArea[2] = centre[0] + dims[0] * 0.5f, viewArea[3] = centre[1] + dims[1] * 0.5f;
    CalcTransforms();
    scene::Mat4 m = CalcMat(locator, look.mapScale[0]*c.size, look.mapScale[1]*c.size);
    const float lift = HUDConfig().Float(kHcfGPSMapLift);
    for (int i = 0; i < 3; ++i) m.m[3][i] += m.m[2][i] * lift;
    c.mat = m;  // ZeroVideo::SetMatrices
}

void CHUDGPS::Unroll(GPSCanvas& c, const CHUDGPSPanels& p, const scene::Mat4& locator, float part) {
    if (!p.map) return;
    Look(c, locator);
    const float top = uvT[1] * viewArea[1] + uvT[3], end = uvT[1] * viewArea[3] + uvT[3];
    const float area[4] = {kViewArea[0], kViewArea[1], kViewArea[2], kViewArea[1] + (kViewArea[3] - kViewArea[1]) * part};
    const float uv[4] = {uvT[0] * viewArea[0] + uvT[2], top, uvT[0] * viewArea[2] + uvT[2], top + (end - top) * part};
    SubmitXZUV(c, p.map, area, uv, 0xffffffffu);
}

// 0x2173a0
void CHUDGPS::SubmitMap(GPSCanvas& c, const CHUDGPSPanels& p, const scene::Mat4& locator, const CHUDGPSIconInfo* icons,
                        unsigned iconCount, int index) {
    const HUDGPSLook& look = HUDConfig().gps;
    Look(c, locator);
    SubmitMapTexture(c, p);
    // the cone: the camera manager's current camera (vtable +0x7c)
    SubmitCone(c, CCameraManager::Get()->CurrentMatrix(), look.coneColour);
    if (!blink) return;
    iconSize[0] = look.iconSize[0], iconSize[1] = look.iconSize[1];
    // (the team's leader idle: ZeroVideo render state 8 = 8 around the icons, and 9 = 2: the depth states of the
    // original's 3D draw; the port's projected 2D quads have none)
    (void)index;
    for (int i = 0; i < 3; ++i) {
        if (i == 1 && g_HACKGPSNoBravo) continue;
        const CAITeam* t = CAIManager::Get()->GetTeamFromUI(i + 1);
        if (t && t->leader && t->leader->human) SubmitIcon(c, p, look.teamIcons[i], t->leader->human->lodPos);
    }
    if (CCheatCodeManager::Get()->IsCheatSet(CCheatCodeManager::EnemyGPS)) {
        // SubmitEnemiesCheat 0x2185f8 uses actual positions even without a sighting.
        const auto* ai = CAIManager::Get();
        for (const auto* actor : ai->GetHumanTargetList()) {
            if (!actor || !actor->human || actor->side != 1 || actor->IsDeadOrKnockedOut()) continue;
            const auto pos = actor->GetWorldPos();
            if (IsVisible(pos)) SubmitIcon(c, p, 6, pos);
        }
        for (const auto* vehicle : ai->GetVehicleTargetList()) {
            if (!vehicle || vehicle->side != 1 || vehicle->out || !vehicle->world || vehicle->node < 0) continue;
            const auto pos = vehicle->world->World(vehicle->node).Translation();
            if (IsVisible(pos)) SubmitIcon(c, p, 9, pos);
        }
    } else {
        // CreateEnemyData 0x20de38 assigns type 1 to people, 4 to vehicles.
        for (const auto& enemy : CHUDDesignatorManager::Get()->Enemies()) {
            if (enemy.deathRemaining > 0) continue;
            const auto& pos = enemy.GPSContact().position;
            if (IsVisible(pos)) SubmitIcon(c, p, enemy.GPSIcon(), pos);
        }
    }
    // SubmitMap uses the same icon for all unconfirmed recon reports.
    for (const auto& contact : CHUDDesignatorManager::Get()->ReconContacts())
        if (IsVisible(contact.position)) SubmitIcon(c, p, 6, contact.position);
    // SubmitMap 0x2173a0 visits registered aid stations, then enabled
    // checkpoints, before the script icons and active objectives.
    const auto submitZone = [&](uint32_t name, int icon) {
        if (!name) return;
        if (const auto* box = script::CScriptManager::Get()->GetTriggerBox(name)) {
            const auto pos = box->transform.Translation();
            if (IsVisible(pos)) SubmitIcon(c, p, icon, pos);
        }
    };
    const auto* cursor = CMovementCursor::Get();
    for (const auto& station : cursor->stations) submitZone(station.box, 0x10);
    submitZone(cursor->SavePointBox(), 0xf);
    for (unsigned i = 0; i < iconCount; ++i) SubmitIcon(c, p, icons[i].icon, icons[i].pos);
    const CObjectiveManager* om = CObjectiveManager::Get();
    for (unsigned i = 0; i < om->GetCount(); ++i)
        if (om->IsActive(i)) SubmitIcon(c, p, 0xe, om->GetObjectivePosition(i));
    iconSize[0] = look.textScale[0], iconSize[1] = look.textScale[1];
}

// 0x217ae8: the title (+0x2f0's LNG key, word wrapped at the HUD's GPS width) and the active objectives' texts
void CHUDGPS::SubmitObjectivesText(GPSCanvas& c, const CHUDGPSPanels& p, const scene::Mat4& locator, uint32_t title) {
    if (!p.font.font) return;
    const CHUDConfig& hc = HUDConfig();
    c.mat = CalcTextMat(locator, hc.gps.textMatScale*c.size, hc.gps.textMatScale*c.size);
    // (a camera aspect above 1.5 scales the glyphs' height by 0.9 and starts a line lower: the port's video camera
    // is 4:3)
    const float xs = hc.Float(kHcfGPSFontX), ys = hc.Float(kHcfGPSFontY);
    const float step = -ys * float(p.font.font->headerByte(5));
    float y = hc.Float(kHcfGPSTextY);
    const float z = hc.Float(kHcfGPSTextZ);
    char16_t lines[0x100];
    auto block = [&](uint32_t key, uint32_t colour) {
        const char16_t* s = LocationGetString(key);
        unsigned used = 0;
        if (!s || !HUDWordWrap(p.font.font, s, hc.Int(kHciGPSWrap), lines, 0x100, &used)) return;
        for (const char16_t* l = lines; l < lines + used;) {
            if (*l) DrawText3D(c, p.font, xs, ys, y, z, l, colour);
            y += step;
            while (*l++) {
            }
        }
        y += step;
    };
    block(title, hc.Colour(kHccGPSTitle));
    const CObjectiveManager* om = CObjectiveManager::Get();
    for (unsigned i = 0; i < om->GetCount(); ++i)
        if (om->IsActive(i) && om->GetObjectiveDescription(i)) block(om->GetObjectiveDescription(i), hc.Colour(kHccGPSObjective));
}

// 0x217ee8: the three button icons and their texts
void CHUDGPS::SubmitHelp(GPSCanvas& c, const CHUDGPSPanels& p, const scene::Mat4& locator) {
    if (!p.font.font) return;
    const CHUDConfig& hc = HUDConfig();
    const float k = hc.gps.textMatScale*c.size;
    c.mat = CalcMat(locator, k, k);
    const float step = (hc.Float(kHcfGPSFontY) + hc.Float(kHcfGPSFontY)) * float(p.font.font->headerByte(5));
    if (stereo::immersive()) {
        const bool hands=xr::displaySample.hand[1-xr::gpsHand].tracked;
        c.mat=CalcTextMat(locator,k,k);
        float y=hc.Float(kHcfGPSHelpY)+hc.Float(kHcfGPSTextLift);
        const char16_t* keys[]={hands ? u"Pinch" : u"RT", hands ? u"Fist" : u"B", hands ? u"Pair" : u"A"};
        auto line=[&](const char16_t* text) {
            DrawText3D(c,p.font,hc.Float(kHcfGPSFontX),hc.Float(kHcfGPSFontY),y,hc.Float(kHcfGPSTextZ),
                       text,hc.Colour(kHccGPSHelp));
            y-=step;
        };
        for (int i=0;i<3;++i) {
            auto* action=LocationGetString(hc.gps.helpText[i]);
            line((std::u16string(keys[i])+u"   "+(action ? action : u"")).c_str());
        }
        line(hands ? u"Drag the map to pan" : u"Right stick to pan");
        line(hands ? u"Tap it to zoom" : u"Left trigger to zoom");
        return;
    }
    float iz = -hc.Float(kHcfGPSHelpY);
    for (int i = 0; i < 3; ++i, iz += step) SubmitIcon(c, p, hc.gps.helpIcons[i], hc.Float(kHcfGPSHelpIconX), iz, 0);
    c.mat = CalcTextMat(locator, k, k);
    float y = hc.Float(kHcfGPSHelpY) + hc.Float(kHcfGPSTextLift);
    for (int i = 0; i < 3; ++i, y -= step)
        DrawText3D(c, p.font, hc.Float(kHcfGPSFontX), hc.Float(kHcfGPSFontY), y, hc.Float(kHcfGPSHelpTextZ),
                   LocationGetString(hc.gps.helpText[i]), hc.Colour(kHccGPSHelp));
}

// 0x218158: the Y button and "for help", on the map / objectives pages the A button and the other page's name
void CHUDGPS::SubmitPressYForHelp(GPSCanvas& c, const CHUDGPSPanels& p, const scene::Mat4& locator) {
    if (!p.font.font) return;
    const CHUDConfig& hc = HUDConfig();
    const float k = hc.gps.textMatScale;
    c.mat = CalcMat(locator, k, k);
    const float iz = -hc.Float(kHcfGPSPressY);
    SubmitIcon(c, p, 0xd, hc.Float(kHcfGPSPressIconX), iz, 0);
    if (unsigned(page) < 2) SubmitIcon(c, p, 10, hc.Float(kHcfGPSPageIconX), iz, 0);
    c.mat = CalcTextMat(locator, k, k);
    const float y = hc.Float(kHcfGPSPressY) + hc.Float(kHcfGPSTextLift);
    const float xs = hc.Float(kHcfGPSFontX), ys = hc.Float(kHcfGPSFontY);
    DrawText3D(c, p.font, xs, ys, y, hc.Float(kHcfGPSPressTextZ), LocationGetString(hc.gps.pressYText),
               hc.Colour(kHccGPSHelp));
    if (page == 0 || page == 1)
        DrawText3D(c, p.font, xs, ys, y, hc.Float(kHcfGPSPageTextZ), LocationGetString(hc.gps.pageText[page]),
                   hc.Colour(kHccGPSHelp));
}

// 0x2165a8 (after the manager has put the panel at the holder's hand and drawn it)
void CHUDGPS::Submit(GPSCanvas& c, const CHUDGPSPanels& p, const scene::Mat4& locator, const CHUDGPSIconInfo* icons,
                     unsigned iconCount, uint32_t title, int index) {
    if (stereo::immersive() && fsw::DevSwitch("FSW_DEV_XR_LOG"))
        std::fprintf(stderr,"XR GPS hand %d page %d zoom %d centre %.2f %.2f width %.2f icons %d\n",
                     xr::gpsHand,page,zoomed,centre[0],centre[1],dims[0],blink);
    if (page == 1) SubmitObjectivesText(c, p, locator, title);
    else if (page == 0) SubmitMap(c, p, locator, icons, iconCount, index);
    else if (page == 2) SubmitHelp(c, p, locator);
    if (stereo::immersive()) {
        const auto& hc=HUDConfig();
        float scale=hc.gps.textMatScale*c.size;
        c.mat=CalcTextMat(locator,scale,scale);
        const bool hands=xr::displaySample.hand[1-xr::gpsHand].tracked;
        const char16_t* keys=hands ? u"Drag  Pan     Tap  Zoom     Pinch  Page" :
                               xr::indexButtons ? u"RT  Page  L-B  Help  R-A  Recon" :
                                                  u"RT  Page    Y  Help    A  Recon";
        DrawText3D(c,p.font,hc.Float(kHcfGPSFontX),hc.Float(kHcfGPSFontY),
                   hc.Float(kHcfGPSPressY)+hc.Float(kHcfGPSTextLift),hc.Float(kHcfGPSTextZ),
                   keys,hc.Colour(kHccGPSHelp));
    } else SubmitPressYForHelp(c, p, locator);
}

#ifndef __vita__
namespace {
// Seconds until the soldier's animation hands the GPS over (its event GrabGPS), below 0 while no queued one does
float Unfolds(const CHuman& man) {
    float wait = 0;
    for (const auto& a : man.queue) {
        if (!a.anim.anim) continue;
        for (const auto& e : a.anim.anim->events)
            if (e.id == 0x355b4d44u && a.time <= e.time * a.duration) return wait + e.time * a.duration - a.time;
        // (an idle that something follows ends at once: SkipQueuedIdles)
        const bool idle = a.mode == HumanAnim::IDLE || a.mode == HumanAnim::CUSTOM_IDLE;
        if (!idle) wait += a.duration - a.time;
    }
    return -1;
}
}  // namespace
#endif

// 0x218b60 / CHUDGPS::Submit's first half: for every GPS in a hand, the panel object takes the holder's
// Left_Grab_Bone world matrix and is drawn at once (ZeroObject::Render(4)), then the page on its locator
void CHUDGPSManager::Submit(render::DisplayList& list) {
    if (!world || locator < 0 || panel < 0) return;
    scene::Scene& sc = world->Scene();
    GPSCanvas c;
    c.list = &list;
    scene::XbSetCamera(&c.vp, sc.Camera());
    // A headset's player holds it himself (vr_grip.h). Put away, it goes to the hip at once: the soldier takes another second for it.
    const auto held=[&]() -> std::optional<scene::Mat4> {
#ifndef __vita__
        const auto& s=xr::displaySample;
        grip::update(s);
        if (!s.focused || !grip::receiverShown) return {};
        const auto screen=Mul(grip::receiver,s.reference);
        if (scene::ik::distance(screen.Translation()-spatial::head().Translation())<.08f) return {};
        equipment::receiver(list,screen);
        return screen;
#else
        return {};
#endif
    };
    [[maybe_unused]] bool shown=false;  // (the headset's)
#ifndef __vita__
    const auto starts=[&](const scene::Mat4& screen) {
        auto* hud=CHUDCmd::Get();
        auto& g=ForTeam(hud->GetCurrTeam());
        const auto* reader=hud->gpsSoldier;
        if (!gpsboot::boot.running() || !reader) return;
        c.size=xr::Receiver::wide/HUDConfig().gps.mapScale[0];
        const auto target=xr::frame(screen.Row(0),screen.Row(2),screen.Row(1)*-1,TransformPoint({0,0,.004f},screen));
        g.Look(c,target);
        const auto at=reader->GetWorldPos();
        const float lift=HUDConfig().Float(kHcfGPSMapLift);
        gpsboot::Map map;
        map.u0=g.uvT[0]*g.viewArea[0]+g.uvT[2], map.v0=g.uvT[1]*g.viewArea[1]+g.uvT[3];
        map.u1=g.uvT[0]*g.viewArea[2]+g.uvT[2], map.v1=g.uvT[1]*g.viewArea[3]+g.uvT[3];
        map.up=-lift*xr::Receiver::high;
        map.x=(g.viewT[0]*at.x+g.viewT[2])*xr::Receiver::wide;
        map.y=-(g.viewT[1]*at.z+g.viewT[3]+lift)*xr::Receiver::high;
        map.east=int(at.x-g.areaMin[0]), map.north=int(g.areaMax[1]-at.z);
        map.page=g.page==0;
        gpsboot::draw(list,screen,panels.font,map,[&](float part) { g.Unroll(c,panels,target,part); });
    };
#endif
    for (int i = 0; i < 3; ++i) {
        CHUDGPS& g = gps[i];
        if (!((g.flags >> 1) & 1) || !g.holder || !g.holder->world) continue;
        const int bone = g.holder->world->Find(g.holder->node, CalcStrID("Left_Grab_Bone"));
        if (bone < 0) continue;
        auto transform=g.holder->world->World(bone);
        c.size=1;
        auto saved=world->NodeAt(panel).local;
        if (stereo::immersive() && g.holder->node==stereo::anchor.observer) {
            shown=true;
            render::CarriedScope carried(list);
            const auto screen=held();
            if (!screen) continue;
            // Fit the original XZ viewport to the new LCD, keeping the
            // same scale for icons, objectives, the cone and help.
            c.size=xr::Receiver::wide/HUDConfig().gps.mapScale[0];
            auto target=xr::frame(screen->Row(0),screen->Row(2),screen->Row(1)*-1,
                                  TransformPoint({0,0,.004f},*screen));
            g.Submit(c,panels,target,icons,iconCount,title,i);
#ifndef __vita__
            starts(*screen);
#endif
            continue;
        }
        world->SetLocal(panel,transform);
        sc.RenderNow(panel, list, nullptr);
        g.Submit(c, panels, world->World(locator), icons, iconCount, title, i);
        if (stereo::immersive()) world->SetLocal(panel,saved);
    }
    // The soldier takes two to three seconds to unfold it. Until then it is in the player's hand and starts up.
#ifndef __vita__
    if (!stereo::immersive()) return;
    auto& boot=gpsboot::boot;
    const auto* reader=CHUDCmd::Get()->gpsSoldier;
    const bool draws=boot.update(xr::gpsOpen,shown,!shown && xr::gpsOpen && reader && reader->human ? Unfolds(*reader->human) : -1,xr::displaySample.time);
    static bool logs=fsw::DevSwitch("FSW_DEV_XR_LOG")!=nullptr;
    if (logs && boot.shown && !boot.after) MMI::BootLog("GPS: the map came %.2f s after it was taken, the start-up was at %.3f",xr::displaySample.time-boot.since,boot.reached);
    if (!shown && (xr::gpsOpen || draws)) {
        render::CarriedScope carried(list);
        if (const auto screen=held(); screen && draws) starts(*screen);
    }
#endif
}

}  // namespace fsw::game
