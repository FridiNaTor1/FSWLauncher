#include "ui/ui_core.h"
#include "dev_switch.h"
#include "ui/multiplayer.h"
#include "ui/our_art.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>

#include "interface/crc.h"
#include "main/level.h"
#include "main/settings.h"
#include "render/frame_layout.h"
#include "scene/viewport.h"
#include "ui/map_pictures.h"
#include "ui/ui_kbm.h"
#include "ui/ui_menu.h"

using fsw::render::Material2D;
using fsw::render::Space2D;

// ---- CVariant ----

uint32_t ConvertStringToColor(const char* text) {
    int c[4] = {0, 0, 0, 255};
    const char* p = text;
    for (int i = 0; i < 4 && p && *p; ++i) {
        c[i] = std::atoi(p);
        p = std::strchr(p, ',');
        if (p) ++p;
    }
    return uint32_t(c[3] & 0xff) << 24 | uint32_t(c[0] & 0xff) << 16 | uint32_t(c[1] & 0xff) << 8 | uint32_t(c[2] & 0xff);
}

int CVariant::ReadFromCSVString(const char* text) {
    if (!text) return 2;
    char buf[0x400];
    std::strncpy(buf, text, sizeof buf - 1);
    buf[sizeof buf - 1] = 0;
    char* p = buf;
    while (*p == ',') ++p;
    if (!*p) return 0;
    char* typeName = p;
    while (*p && *p != ',') ++p;
    if (!*p) return 6;
    *p = 0;
    const uint32_t t = CalcStrCRC(typeName);
    char* value = p + 1;
    if (!*value) return 6;
    // MarkAndAdvance: the value ends at the next comma
    auto mark = [](char* v) {
        char* e = std::strchr(v, ',');
        if (e) *e = 0;
    };
    switch (t) {
    case kFloat: mark(value); f = float(std::atof(value)); break;
    case kCRC: mark(value); s = value; i = int(CalcStrCRC(value)); break;
    case kString: mark(value); s = value; break;
    case kColor: i = int(ConvertStringToColor(value)); break;  // r,g,b,a: all the remaining fields
    case kInt: mark(value); i = std::atoi(value); break;
    default: return 5;
    }
    type = t;
    return 0;
}

namespace ui {

namespace {
fsw::render::DisplayList* gList = nullptr;
bool gAdditive = false;
uint32_t gTint = 0xffffffffu;
uint32_t gClock = 0;
}  // namespace

fsw::render::DisplayList* DrawList() { return gList; }
void SetDrawList(fsw::render::DisplayList* list) { gList = list; }
void SetAdditivePass(bool on) { gAdditive = on; }
bool AdditivePass() { return gAdditive; }
void SetTint(uint32_t c) { gTint = c; }
uint32_t Tint() { return gTint; }

static uint32_t ApplyTint(uint32_t c) {
    if (gTint == 0xffffffffu) return c;
    uint32_t out = 0;
    for (int sh = 0; sh < 32; sh += 8) out |= ((((c >> sh) & 0xff) * ((gTint >> sh) & 0xff)) / 255) << sh;
    return out;
}
uint32_t SysClock() { return gClock; }
void AdvanceClock(uint32_t ms) { gClock += ms; }

namespace {
// The UI camera (CCamRelStates::SetupStates 0x30a850) as an affine map of the menu plane: every menu vertex lies at
// depth 10, so the projection is linear there.
struct UiCamera {
    float ax = 1, bx = 0, ay = 1, by = 0;  // frame x = ax * ui x + bx, frame y = ay * ui y + by
};
UiCamera MakeUiCamera() {
    // the 4:3 UI projection DAT_0072e8b0: a Zero projection (depth in x; proj[2][0] = cot(h fov / 2) 0x3f988b62,
    // proj[1][1] 0x3fcb6483, proj[0][2] 0x3f8002bb, proj[0][3] = 1, proj[3][2] 0xbdccd12b) times diag(1, s_TVScaleDown,
    // s_TVScaleDown, 1) (s_TVScaleDown 0x70e6bc = 0.75, from the PCSX2 rig). (The 16:9 variant DAT_0072e8f0, used when
    // the camera's aspect is > 1.5, does not apply: the port's frame is always the 4:3 one.)
    constexpr float kTVScaleDown = 0.75f;
    fsw::scene::ZeroCameraView cam;  // half extents / near / far: the camera defaults (319.99 x 239.99)
    std::memset(cam.proj.m, 0, sizeof cam.proj.m);
    cam.proj.m[0][2] = 1.00008333f;
    cam.proj.m[0][3] = 1.0f;
    cam.proj.m[1][1] = 1.58900487f * kTVScaleDown;
    cam.proj.m[2][0] = 1.19175363f * kTVScaleDown;
    cam.proj.m[3][2] = -0.100008331f;
    // CUIReverseProjector::Initialise(10): the plane's half extents
    const float depth = 10.0f, halfW = depth / cam.proj.m[2][0], halfH = depth / cam.proj.m[1][1];
    fsw::scene::ViewportState vp;
    fsw::scene::XbSetCamera(&vp, cam);  // SetProjMatrix (x 1.1, y 1.07) + the view's x / z swap (identity view)
    // a UI point (x, y) -> plane (depth, Y up, Z right) -> Bolt view (Z, Y, depth) -> GS (2048-centred) -> frame
    // (XYOFFSET = 2048 - target / 2, render/mesh_uniforms.h MeshUniforms::frame)
    auto project = [&](float x, float y, float* fx, float* fy) {
        const float v[4] = {halfW * (x / (kScreenW * 0.5f) - 1.0f), halfH * (1.0f - y / (kScreenH * 0.5f)), depth, 1};
        float c[4] = {0, 0, 0, 0};
        for (int j = 0; j < 4; ++j)
            for (int i = 0; i < 4; ++i) c[j] += v[i] * vp.proj.m[i][j];
        *fx = c[0] / c[3] - (2048.0f - fsw::render::kFrameWidth * 0.5f);
        *fy = c[1] / c[3] - (2048.0f - fsw::render::kFrameHeight * 0.5f);
    };
    UiCamera u;
    float x0, y0, x1, y1;
    project(0, 0, &x0, &y0);
    project(kScreenW, kScreenH, &x1, &y1);
    u.ax = (x1 - x0) / kScreenW, u.bx = x0;
    u.ay = (y1 - y0) / kScreenH, u.by = y0;
    return u;
}
}  // namespace

static const UiCamera& Camera() {
    static const UiCamera c = MakeUiCamera();
    return c;
}

FramePoint ProjectUi(float x, float y) {
    const UiCamera& c = Camera();
    return {c.ax * x + c.bx, c.ay * y + c.by};
}

Vec2 UnprojectUi(float fx, float fy) {
    const UiCamera& c = Camera();
    return {(fx - c.bx) / c.ax, (fy - c.by) / c.ay};
}

static void ToFrame(Font::Vertex* v, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        const FramePoint p = ProjectUi(v[i].x, v[i].y);
        v[i].x = p.x, v[i].y = p.y;
    }
}

static Material2D Prepare(const Material2D* m) {
    Material2D out;
    if (m) out = *m;
    else {
        out.texture = 0;
        out.blend.enable = true;
    }
    out.space = Space2D::Frame;
    if (gAdditive) {  // SRCBLEND SRCALPHA, DESTBLEND ONE: Cs * As + Cd
        out.blend.src = fsw::render::BlendFactor::SrcAlpha;
        out.blend.dst = fsw::render::BlendFactor::One;
        out.blend.op = fsw::render::BlendOp::Add;
    }
    return out;
}

void DrawQuad(const Material2D* material, const QuadCorner c[4], uint32_t colour) {
    if (!gList) return;
    const Material2D m = Prepare(material);
    colour = ApplyTint(colour);
    // the 4-vertex strip TL, BL, BR, TR as two triangles
    Font::Vertex v[6] = {{c[0].x, c[0].y, colour, c[0].u, c[0].v}, {c[1].x, c[1].y, colour, c[1].u, c[1].v},
                         {c[2].x, c[2].y, colour, c[2].u, c[2].v}, {c[0].x, c[0].y, colour, c[0].u, c[0].v},
                         {c[2].x, c[2].y, colour, c[2].u, c[2].v}, {c[3].x, c[3].y, colour, c[3].u, c[3].v}};
    ToFrame(v, 6);
    fsw::render::DrawTriangles2D(*gList, m, v, 6);
}

void DrawSideBars(fsw::render::DisplayList& list) {
    int ow = 0, oh = 0;
    kbm::OutputSize(&ow, &oh);
    if (ow <= 0 || oh <= 0) return;
    const float extend = fsw::render::ComputeFrameLayout(ow, oh).hExtend;
    if (extend <= 1.0f) return;
    Material2D m;  // untextured: the vertex colour as it is, opaque
    m.space = Space2D::Frame;
    m.blend.enable = false;
    m.alphaTest = fsw::render::CompareOp::Always;
    m.wide = true;
    const float w = fsw::render::kFrameWidth, h = fsw::render::kFrameHeight, edge = w * 0.5f * (extend - 1.0f);
    // one frame pixel past the output's edges (the scissor clips there): frame pixel centres sit at integer
    // coordinates, so a quad ending exactly on an edge leaves the outermost output row / column uncovered
    fsw::render::DrawQuad2D(list, m, -edge - 1, -1, 0, h + 1, 0, 0, 0, 0, kSideBarColour);
    fsw::render::DrawQuad2D(list, m, w, -1, w + edge + 1, h + 1, 0, 0, 0, 0, kSideBarColour);
}

template <class Ch>
static void DrawTextT(const FontRef& font, float xs, float ys, float outline, float x, float y, const Ch* text, size_t n,
                      uint32_t colour) {
    if (!gList || !font.font || !text) return;
    const Font& f = *font.font;
    // the outline fonts' cache may grow (a new texture) while it adds characters: before the material is copied
    if constexpr (sizeof(Ch) > 1)
        for (size_t i = 0; i < n; ++i) f.glyphW(unsigned(text[i]));
    const Material2D m = Prepare(font.surface ? &font.surface->material : nullptr);
    colour = ApplyTint(colour);
    const float hu = f.halfTexelU(), hv = f.halfTexelV();
    std::vector<Font::Vertex> v;
    auto pass = [&](float px, float py, uint32_t c) {
        for (size_t i = 0; i < n; ++i) {
            const Font::Glyph& g = f.glyphW(unsigned(text[i]));  // past 0xff: the outline fonts' cache or the low byte
            if (g.x1 <= g.x0 || g.y1 <= g.y0) {
                // a space: its half pixel margins alone would show a neighbour's edge in the atlas once scaled up
                px += xs * float(g.advance);
                continue;
            }
            const float l = px + xs * (float(g.x0) - 0.5f), r = px + xs * (float(g.x1) + 0.5f);
            const float t = py + ys * (float(g.y0) - 0.5f), b = py + ys * (float(g.y1) + 0.5f);
            const float u0 = g.u0 - hu, u1 = g.u1 + hu, v0 = g.v0 - hv, v1 = g.v1 + hv;
            v.push_back({l, t, c, u0, v0});
            v.push_back({l, b, c, u0, v1});
            v.push_back({r, b, c, u1, v1});
            v.push_back({l, t, c, u0, v0});
            v.push_back({r, b, c, u1, v1});
            v.push_back({r, t, c, u1, v0});
            px += xs * float(g.advance);
        }
    };
    if (outline > 0.0f) {
        const uint32_t shadow = ((colour >> 24) >> 1) << 24;  // black, alpha / 2
        pass(x, y + outline, shadow);
        pass(x, y - outline, shadow);
        pass(x + outline, y, shadow);
        pass(x - outline, y, shadow);
    }
    pass(x, y, colour);
    ToFrame(v.data(), v.size());
    fsw::render::DrawTriangles2D(*gList, m, v.data(), v.size());
}

void DrawText(const FontRef& font, float xs, float ys, float outline, float x, float y, const char16_t* text, size_t n,
              uint32_t colour) {
    DrawTextT(font, xs, ys, outline, x, y, text, n, colour);
}
void DrawText(const FontRef& font, float xs, float ys, float outline, float x, float y, const char* text, size_t n,
              uint32_t colour) {
    DrawTextT(font, xs, ys, outline, x, y, reinterpret_cast<const unsigned char*>(text), n, colour);
}

int TextWidth(const Font& f, const char16_t* text) {
    int w = 0;
    for (; text && *text; ++text) w += f.glyphW(uint16_t(*text)).advance;
    return w;
}
int TextWidth(const Font& f, const char* text) {
    int w = 0;
    for (; text && *text; ++text) w += f.glyph(int(uint8_t(*text))).advance;
    return w;
}

// 0x1b2694 / 0x1b27c4 truncate the scaled advance before converting pixels.
static float ScaledWidth(int pixels, float scaleX) {
    return ConvertPixelWidth(float(int(float(pixels) * scaleX)));
}

// CUIControl::PadText 0x1b2728. Right-aligned localized strings end at
// the control origin. The narrow overload (0x1b25f8) uses the far edge.
float PadWideText(float x, float width, int textWidthPx, uint32_t justify, bool hdtv, float scaleX) {
    if (justify == kJustifyRight) return x - ScaledWidth(textWidthPx, scaleX) * (hdtv ? 0.75f : 1.0f);
    return PadText(x, width, textWidthPx, justify, hdtv, scaleX);
}

float PadText(float x, float width, int textWidthPx, uint32_t justify, bool hdtv, float scaleX) {
    const float s = hdtv ? 0.75f : 1.0f;
    const float pw = ScaledWidth(textWidthPx, scaleX);
    if (justify == kJustifyCenter) return x + width * 0.5f - pw * s * 0.5f;
    if (justify == kJustifyRight) return x + width * 0.5f + width * s * 0.5f - pw * s;
    return x;
}

}  // namespace ui

// ---- CUIIcon / CUIIcon3D ----

namespace {
bool EqualNoCase(const char* a, const char* b) {
    for (; *a && *b; ++a, ++b)
        if (std::tolower(uint8_t(*a)) != std::tolower(uint8_t(*b))) return false;
    return *a == *b;
}
}  // namespace

bool CUIIcon::_bHDTVCorrectAR = false;

float CUIIcon::GetImagePixWidth() const {
    const XBSurfaceRef* s = Surface();
    return s ? float(s->width) : 0.f;
}

const XBSurfaceRef* CUIIcon::Surface() const {
    // the remade picture; with "Original menu textures" the install's own, where the install has one
    return m_remade && (!m_surface || !ui::OriginalMenuArt()) ? m_remade : m_surface;
}

bool CUIIcon::Load(const char* n) {
    m_surface = m_remade = nullptr;
    name = n ? n : "";
    if (!n || EqualNoCase(n, "none")) return true;
    // The browser's voice / private columns and the co-op voice icons (PAL a headset and a padlock, Xbox a speaker
    // and an envelope, PC its own SHELL_PC_* in the browser): the owner chose the port's own headset / padlock for
    // every install (2026-12-15), in the friends icons' style, so all installs look the same. A mod's port/ui
    // replacement still wins. The trade icon and the on-screen keyboard are the port's own as well (ui/our_art.h).
    auto ours = [](ui::OurArt art) {
        const XBSurfaceRef* s = ui::OurArtReplacement(art);
        return s ? s : ui::OurArtSurface(art);
    };
    if (EqualNoCase(n, "VoiceOn_listbox") || EqualNoCase(n, "voice.tga") || EqualNoCase(n, "voiceon.tga"))
        m_surface = ours(ui::OurArt::BrowserVoice);
    else if (EqualNoCase(n, "VoiceOff_listbox") || EqualNoCase(n, "voiceoff.tga"))
        m_surface = ours(ui::OurArt::BrowserVoiceOff);
    else if (EqualNoCase(n, "GameInviteSent")) m_surface = ours(ui::OurArt::BrowserLock);
    else if (EqualNoCase(n, "TradeAvailable.tga")) m_surface = ui::OurArtSurface(ui::OurArt::TradeAvailable);
    // The friends list rows (icon table 0x4fdf90 2..5): PC lacks them, so every install shows the port's own.
    else if (EqualNoCase(n, "FriendOnline")) m_surface = ui::OurArtSurface(ui::OurArt::FriendOnline);
    else if (EqualNoCase(n, "FriendInviteReceived_listbox"))
        m_surface = ui::OurArtSurface(ui::OurArt::FriendRequestReceived);
    else if (EqualNoCase(n, "FriendInviteSent_listbox")) m_surface = ui::OurArtSurface(ui::OurArt::FriendRequestSent);
    else if (EqualNoCase(n, "GameInviteReceived")) m_surface = ui::OurArtSurface(ui::OurArt::GameInviteReceived);
    else if (EqualNoCase(n, "OnlineEditGrid")) m_surface = ui::OurArtSurface(ui::OurArt::EditGrid);
    else if (EqualNoCase(n, "OnlineEditCursor")) m_surface = ui::OurArtSurface(ui::OurArt::EditCursor);
    else {
        m_surface = XBVideoUseSurface(n);  // CUIIconImage::CreateUIIconImage
        // The remade menu textures (owner 2026-12-15): the same logical size, crisp at any output size. A mod's
        // port/ui/<name>.png replaces the remade picture.
        const ui::OurArt art = ui::RemadeArt(n);
        if (art != ui::OurArt::Count) m_remade = ui::RemadeSurface(art, m_surface);
        // dev (the remake survey, notes/UI_REMAKE.md): FSW_DEV_UISURF=1 logs each menu picture's name once, its size
        // on this install and whether it is remade
        static const bool trace = fsw::DevSwitch("FSW_DEV_UISURF") != nullptr;
        static std::set<std::string> seen;
        if (trace && seen.insert(n).second)
            std::fprintf(stderr, "uisurf: %s %dx%d%s\n", n, m_surface ? m_surface->width : 0, m_surface ? m_surface->height : 0,
                            m_remade ? " remade" : "");
    }
    return Surface() != nullptr;
}

namespace {
bool gZoomForward = false;     // DAT_0070e3d4
bool gZoomRestart = true;      // DAT_0070e3d3
float gZoomTime = 0;           // DAT_0070e3dc
uint32_t gZoomLastClock = 0;   // DAT_0070e3d8
bool gMMIZoom = false;         // MMI_Zoom
}  // namespace

void CUIIcon3D::NewMenuLaunched(bool forward) {
    gZoomForward = forward;
    gZoomRestart = true;
}
bool CUIIcon3D::Zooming() { return gMMIZoom; }
void CUIIcon3D::ResetZoom() {
    gZoomForward = false, gZoomRestart = true, gZoomTime = 0, gZoomLastClock = 0, gMMIZoom = false;
}

void CUIIcon3D::Rect(float* left, float* top, float* right, float* bottom) const {
    const XBSurfaceRef* surface = Surface();
    float w = width, h = height;
    if ((flags & 1) && surface) {
        w = ui::ConvertPixelWidth(1) * float(surface->width);
        h = ui::ConvertPixelHeight(1) * float(surface->height);
    }
    *left = m_pos.x, *top = m_pos.y;
    if (flags & 2) *left -= w * 0.5f;
    if (flags & 4) *top -= h * 0.5f;
    *right = *left + w;
    *bottom = *top + h;
}

void CUIIcon3D::Submit(bool bg, bool bgFirst, bool isCurrent) {
    const XBSurfaceRef* surface = Surface();
    if (!surface) return;
    const bool inShell = CSettings::Get()->inShell;
    if (bg && !bgFirst && !inShell) return;
    CUIMenuManager* mm = MenuManager();
    bool noZoom = !inShell;
    const uint32_t cur = mm->GetCurrentMenuCRC();
    if (cur == 0x559f4eeeu /*StartMenu*/ || cur == 0x7025fd3au /*LoadingShellMenu*/) noZoom = true;
    if (gZoomForward && mm->GetMenuCount() < 2) noZoom = true;
    if (!isCurrent) noZoom = true;
    if (bg) {
        if (!bgFirst && !isCurrent) return;
        if (noZoom && !bgFirst) return;
    }
    float left, top, right, bottom;
    Rect(&left, &top, &right, &bottom);
    const float hw = (right - left) * 0.5f;
    if (_bHDTVCorrectAR) {
        const float c = (left + right) * 0.5f;
        left = c - hw * 0.75f, right = c + hw * 0.75f;
    }
    uint32_t colour = this->colour;
    float c = 0;  // the zoom's texture crop
    if (bg && !noZoom) {
        if (gZoomRestart) gZoomTime = 0, gZoomRestart = false;
        float dt = float(ui::SysClock() - gZoomLastClock) * 0.001f;
        gZoomLastClock = ui::SysClock();
        dt = std::clamp(dt, 0.0f, 1.0f / 60.0f);
        gZoomTime += dt;
        const float f = std::clamp(gZoomTime * 5.0f, 0.0f, 1.0f);
        float zoom = f;
        const float a = gZoomForward ? 1.0f - std::pow(f, 1.5f) : 1.0f - f;
        colour = (colour & 0x00ffffffu) | uint32_t(int(a * 255.0f) & 0xff) << 24;
        if (gZoomForward) zoom = std::pow(f, 0.7f);
        gMMIZoom = zoom != 1.0f;
        if (bgFirst) {
            if (gZoomForward) zoom = 0;
            colour |= 0xff000000u;
        }
        if (!gZoomForward) zoom = 1.0f - zoom;
        c = std::clamp(zoom, 0.0f, 1.0f) * 0.35f;
    } else {
        gMMIZoom = false;
    }
    if (surface->sliceUV > 0 && c == 0) {
        // a nine-part frame (XBSurfaceRef::sliceUV): the band as wide as the original's on the stretched quad
        const float bx = (right - left) * surface->sliceSize, by = (bottom - top) * surface->sliceSize;
        const float xs[4] = {left, left + bx, right - bx, right}, ys[4] = {top, top + by, bottom - by, bottom};
        const float t[4] = {0, surface->sliceUV, 1 - surface->sliceUV, 1};
        for (int j = 0; j < 3; ++j)
            for (int i = 0; i < 3; ++i) {
                const ui::QuadCorner q[4] = {{xs[i], ys[j], t[i], t[j]}, {xs[i], ys[j + 1], t[i], t[j + 1]},
                                             {xs[i + 1], ys[j + 1], t[i + 1], t[j + 1]}, {xs[i + 1], ys[j], t[i + 1], t[j]}};
                ui::DrawQuad(&surface->material, q, colour);
            }
        return;
    }
    Material2D material = surface->material;
    float extent = 1;
    if (const XBSurfaceRef* picture = fillOutput ? ui::WidePicture(surface, name.c_str(), &extent) : nullptr) {
        // the port's wide picture: more to see at the sides, nothing stretched; wider than it is (32:9), enlarged evenly
        material = picture->material;
        const float fill = std::max(1.0f, fsw::maps::OutputExtent() / extent);
        const float l = ui::ProjectUi(left, top).x, r = ui::ProjectUi(right, top).x;
        const float t = ui::ProjectUi(left, top).y, b = ui::ProjectUi(left, bottom).y;
        const float mx = (l + r) * 0.5f, my = (t + b) * 0.5f, hx = (r - l) * 0.5f * extent * fill, hy = (b - t) * 0.5f * fill;
        left = ui::UnprojectUi(mx - hx, 0).x, right = ui::UnprojectUi(mx + hx, 0).x;
        top = ui::UnprojectUi(0, my - hy).y, bottom = ui::UnprojectUi(0, my + hy).y;
        material.wide = true;
    } else if (fillOutput) {
        // the output's width in 4:3 frames (the display options' aspect included): stretched, nothing cropped
        int ow = 0, oh = 0;
        ui::kbm::OutputSize(&ow, &oh);
        const float extend = ow > 0 && oh > 0 ? fsw::render::ComputeFrameLayout(ow, oh).hExtend : 1.0f;
        if (extend > 1.0f) {
            // widened about the frame's centre column, in frame units (the UI camera is affine on the menu plane)
            constexpr float mid = fsw::render::kFrameWidth * 0.5f;
            const float fl = ui::ProjectUi(left, top).x, fr = ui::ProjectUi(right, top).x;
            left = ui::UnprojectUi(mid + (fl - mid) * extend, 0).x;
            right = ui::UnprojectUi(mid + (fr - mid) * extend, 0).x;
            material.wide = true;
        }
    }
    const ui::QuadCorner q[4] = {{left, top, c, c}, {left, bottom, c, 1 - c}, {right, bottom, 1 - c, 1 - c}, {right, top, 1 - c, c}};
    ui::DrawQuad(&material, q, colour);
}
