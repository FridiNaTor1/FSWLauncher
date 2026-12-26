#include "game/players.h"
#include "game/hud_compass.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "game/ai.h"
#include "game/hud_cmd.h"
#include "game/objective_manager.h"
#include "game/objects.h"
#include "game/movement_cursor.h"
#include "script/script_manager.h"
#include "interface/crc.h"
#include "main/location.h"
#include "render/draw2d.h"

namespace fsw::game {

namespace {
constexpr float kPi = 3.1415927f;
constexpr int kObjectiveMarks = 256;  // render::MarkerScope::key: more than the strip has marks and letters

uint32_t ScaleAlpha(uint32_t c, float s) {  // (char)(int)(A x s): the colour's alpha scaled
    return (c & 0x00ffffffu) | uint32_t(uint8_t(int(float(c >> 24) * s))) << 24;
}

// the view's heading on the ground plane (atan2(row 0 x, row 0 z)); false straight up / down
bool Heading(const scene::Mat4& view, float* rad) {
    const float x = view.m[0][0], z = view.m[0][2];
    if (std::fabs(x) < 0.0001f && std::fabs(z) < 0.0001f) return false;
    *rad = std::atan2(x, z);
    return true;
}
}  // namespace

CUICompass* CUICompass::Get() {
    static CUICompass c[2];
    return &c[coop::Index()];
}

void CUICompass::Reset() { *this = CUICompass{}; }

// 0x1d13a8
bool CUICompass::MapOnCompass(const scene::Mat4& view, float hw, float hh, const scene::Vec3& d, float* x,
                              float* y) const {
    const HUDCompassLook& k = HUDConfig().compass;
    const float vx = view.m[0][0], vz = view.m[0][2];
    if (std::fabs(vx) < 0.0001f && std::fabs(vz) < 0.0001f && std::fabs(d.x) < 0.0001f && std::fabs(d.z) < 0.0001f)
        return false;
    float a = (std::atan2(vx, vz) - std::atan2(d.x, d.z)) * k.degPerRad;
    if (a < -180.0f) a += 360.0f;
    if (180.0f < a) a -= 360.0f;
    const float half = k.fov * 0.5f;
    if (a < -half) {
        *x = 0.0f;
        return false;
    }
    if (half < a) return false;
    const float c = std::cos(a * kPi * (1.0f / k.fov));
    int px = int(hw + a * width * (1.0f / k.fov));
    const int maxX = int((hw + hw) - float(k.clampX));
    px = px < k.clampX ? k.clampX : (maxX < px ? maxX : px);
    int py = int(k.y + k.curve * c);
    const int maxY = int((hh + hh) - float(k.clampY));
    py = py < k.clampY ? k.clampY : (maxY < py ? maxY : py);
    *x = float(px);
    *y = float(py);
    return true;
}

// 0x1d17b0
void CUICompass::AddtoSideLists(int side, int type) {
    Side* l = sides[side];
    for (int i = 0; i < 4; ++i) {
        if (!l[i].used) {
            l[i].used = true;
            l[i].type = type;
            return;
        }
        if (l[i].type == type) return;
        if (type < l[i].type && i < 3) {
            l[i + 1].used = true;
            l[i + 1].type = l[i].type;
            l[i].type = type;
            return;
        }
    }
}

// Render 0x1d0428's logic: the side lists, RenderObjective's choice and the boxes
void CUICompass::Update(const scene::Mat4& view, float hw, float hh) {
    drawn = false;
    icons.clear();
    if (!enabled) {
        HUDCompassBox().SetState(1);
        HUDObjectiveBox().Hide();
        shownDesc = 0;
        return;
    }
    const HUDCompassLook& k = HUDConfig().compass;
    halfW = hw, halfH = hh;
    width = (hw + hw) - float(k.widthMargin);
    float h = 0;
    if (!Heading(view, &h)) return;
    for (auto& side : sides)
        for (Side& s : side) s = Side{};
    heading = h * k.degPerRad;
    drawn = true;

    // RenderObjective 0x1d0a90
    const float inView = HUDConfig().Float(kHcfCompassObjectiveCos);
    const scene::Vec3 eye = view.Row(3);
    float vx = view.m[0][0], vz = view.m[0][2];
    const float vl = std::sqrt(vx * vx + vz * vz);
    const float vi = vl != 0.0f ? 1.0f / vl : 0.0f;
    vx *= vi, vz *= vi;
    float best = -1.0f, dist = 0.0f;
    uint32_t desc = 0;
    const CObjectiveManager* om = CObjectiveManager::Get();
    for (unsigned i = 0; i < om->GetCount(); ++i) {
        if (!om->IsActive(i)) continue;
        const scene::Vec3 p = om->GetObjectivePosition(i);
        const scene::Vec3 d = p - eye;
        if (std::fabs(d.x) < 0.0001f && std::fabs(d.z) < 0.0001f) continue;
        const float dl = std::sqrt(d.x * d.x + d.z * d.z);
        const float di = dl != 0.0f ? 1.0f / dl : 0.0f;
        const float dot = d.x * di * vx + d.z * di * vz;
        if (inView < dot && best < dot) {
            desc = om->GetObjectiveShortDescription(i);
            if (const CAISoldier* v = CHUDCmd::Get()->viewed; v && v->human) {
                const scene::Vec3 e = p - v->human->lodPos;  // (GetWorldPos 0x49a9e8: the human's +0x43c)
                dist = std::sqrt(scene::Dot(e, e));
            }
            best = dot;
        }
        float x = width, y = 0.0f;
        if (MapOnCompass(view, hw, hh, d, &x, &y)) icons.push_back({x, y, 1, render::MarkerScope::key(strip, kObjectiveMarks + int(i))});
        else AddtoSideLists((hw + hw) * 0.5f <= x ? 1 : 0, 1);
    }
    if (0.0001f < dist) {
        char16_t text[64];
        CompassDistanceText(dist, text, 64);
        HUDCompassBox().SetPrimaryText(text);
        HUDCompassBox().SetState(3);
        // (QoL: also when its wording changes: it names the buttons of the device in use)
        const char16_t* words = LocationGetString(desc);
        if (desc != shownDesc || (words && std::u16string_view(words) != shownWords)) {
            HUDObjectiveBox().ShowText(words);
            shownDesc = desc;
            shownWords = words ? words : u"";
        }
    } else {
        HUDCompassBox().SetState(2);
        HUDObjectiveBox().Hide();
        shownDesc = 0;
    }
    // RenderDownedSoldier 0x1d1020. When carrying, show the registered aid station.
    for (auto* s : CAIManager::Get()->AllSoldiers()) {
        if (!s->human || s->side != 0 || !(s->actorFlags & 2) || s->human->bodyState != 4) continue;
        scene::Vec3 pos = s->GetWorldPos();
        int icon = 2;
        if (s->human->carrier) {
            const auto* station = CMovementCursor::FindNearestCasevac(eye);  // 0x1d1020: nearest to the camera
            const auto* box = station ? script::CScriptManager::Get()->GetTriggerBox(station->box) : nullptr;
            if (!box) continue;
            pos = box->transform.Translation();
            icon = 3;
        }
        float x = width, y = 0;
        if (MapOnCompass(view, hw, hh, pos - eye, &x, &y)) icons.push_back({x, y, icon, render::MarkerScope::key(s->marks, icon)});
        else AddtoSideLists(hw <= x ? 1 : 0, icon);
    }
}

namespace {
// DrawIcon 0x1d1670 -> CUIIcon::Submit 0x1d51c8 (the camera's viewport 0..639 x 0..479)
void DrawIcon(const HUDCanvas& c, const char* texture, float alpha, float px, float py, float hw, float hh) {
    const HUDCompassLook& k = HUDConfig().compass;
    const XBSurfaceRef* surface = XBVideoUseSurface(texture);
    if (!surface || !c.list) return;
    const float vw = std::round((hw + 0.01f) * 2.0f), vh = std::round((hh + 0.01f) * 2.0f);
    float x0 = std::floor(vw * (px * (0.5f / hw))), y0 = std::floor(vh * (py * (0.5f / hh)));
    const float w = vw * k.iconSize, ht = vh * k.iconSize;
    float x1 = x0 + w;
    const float y1 = y0 + ht;
    // _bHDTVCorrectAR: the width x 0.75 about the centre
    const float cx = (x0 + x1) * 0.5f, hwid = w * k.iconAspect * 0.5f;
    x0 = cx - hwid, x1 = cx + hwid;
    const int a = std::clamp(int(alpha * 255.0f), 0, 255);
    const uint32_t colour = uint32_t(a) << 24 | 0x00ffffffu;
    render::Material2D m = surface->material;
    m.blend.enable = true;
    m.space = render::Space2D::Ortho;
    m.anchor = c.anchor;
    render::DrawQuad2D(*c.list, m, x0, y0, x1, y1, 0, 0, 1, 1, colour);
}
}  // namespace

// RenderMarks 0x1d05c8, the objectives' icons, RenderSideLists 0x1d1840
void CUICompass::Submit(const HUDCanvas& c) const {
    if (!drawn || !c.list) return;
    const FontRef font = FontSysGetFont(CalcStrCRC("CONSOLE"));
    if (!font.font) return;
    const HUDCompassLook& k = HUDConfig().compass;
    const float hud = GetHUDAlpha(0);
    const float screen = halfW + halfW;
    std::vector<Font::Vertex> lines, text;
    std::vector<std::pair<int, uint32_t>> letters;  // which mark's, and where they start
    std::vector<int> marks;
    for (int i = 0; i < k.marks; ++i) {
        float a = heading - float(i) * k.markStep;
        if (a < -180.0f) a += 360.0f;
        if (180.0f < a) a -= 360.0f;
        if (a < -k.fov * 0.5f || k.fov * 0.5f < a) continue;
        const float cs = std::cos(a * kPi * (1.0f / k.fov));
        const float x = screen * 0.5f + a * width * (1.0f / k.fov);
        const float y = k.y + k.curve * cs;
        const uint32_t colour = ScaleAlpha(k.colour, cs * hud), shadow = ScaleAlpha(k.shadow, cs * hud);
        const float len = (i & 3) == 0 ? k.tick[2] : (i & 1) == 0 ? k.tick[1] : k.tick[0];
        marks.push_back(i);
        lines.push_back({x, y, colour, 0, 0});
        lines.push_back({x, y + len, colour, 0, 0});
        if ((i & 3) == 0) {
            const char* s = k.dirs[i >> 2];
            const unsigned n = unsigned(std::char_traits<char>::length(s));
            const std::u16string w(s, s + n);
            const int tw = font.font->Width(reinterpret_cast<const uint16_t*>(w.c_str()), int(n));
            letters.push_back({i, uint32_t(text.size())});
            font.font->DrawShadow(text, int(x - float(tw / 2)), int(y + len), s, n, colour, shadow);
        }
    }
    // Between two ticks each mark goes with the camera, and what a turn is on the strip does not depend on where it is.
    const float perRadian = k.degPerRad * width * (1.0f / k.fov) * (render::OrthoToFrame(1, 0).x - render::OrthoToFrame(0, 0).x);
    const auto turns = [&](uint32_t first, size_t count, int which) {
        c.list->recordHeading(first, uint32_t(count), perRadian, render::MarkerScope::key(strip, which));
    };
    render::Material2D lm;
    lm.texture = 0;
    lm.space = render::Space2D::Ortho;
    lm.anchor = c.anchor;
    uint32_t at = uint32_t(c.list->vertices().size());
    if (!lines.empty()) render::DrawLines2D(*c.list, lm, lines.data(), lines.size());
    for (size_t i = 0; i < marks.size(); ++i) turns(at + uint32_t(i) * 2, 2, marks[i]);
    if (!text.empty()) {
        render::Material2D tm = font.surface ? font.surface->material : render::Material2D{};
        tm.blend.enable = true;
        tm.space = render::Space2D::Ortho;
        tm.anchor = c.anchor;
        at = uint32_t(c.list->vertices().size());
        render::DrawTriangles2D(*c.list, tm, text.data(), text.size());
        for (size_t i = 0; i < letters.size(); ++i)
            turns(at + letters[i].second, (i + 1 < letters.size() ? letters[i + 1].second : text.size()) - letters[i].second,
                  k.marks + letters[i].first);
    }
    const float flash = GetHUDAlpha(3);
    for (const Icon& i : icons) {
        at = uint32_t(c.list->vertices().size());
        DrawIcon(c, k.icons[i.type], flash, i.x, i.y, halfW, halfH);
        c.list->recordHeading(at, uint32_t(c.list->vertices().size()) - at, perRadian, i.of);
    }
    // RenderSideLists: the left list at (sideX, sideY), the right one mirrored (its icon's width in from the edge)
    const float rx = (screen - k.sideX) - k.iconSize * screen;
    for (int side = 0; side < 2; ++side)
        for (int row = 0; row < 4; ++row) {
            const Side& s = sides[side][row];
            if (!s.used) continue;
            const float alpha = s.type == 1 ? flash : 1.0f;
            const float x = side == 0 ? k.sideX : rx, y = k.sideY + float(row) * k.sideStep;
            const HUDCanvas edge{c.list, side == 0 ? render::Anchor::Left : render::Anchor::Right};
            DrawIcon(edge, k.icons[s.type + (side == 0 ? 3 : 6)], alpha, x, y, halfW, halfH);
        }
}

void CompassDistanceText(float metres, char16_t* out, unsigned cap) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%05.1fm", double(metres));
    unsigned i = 0;
    for (; buf[i] && i + 1 < cap; ++i) out[i] = char16_t(buf[i]);
    out[i] = 0;
}

}  // namespace fsw::game
