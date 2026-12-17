#pragma once
// The front end's basic pieces (C:/FSW/FSW/UI, SLES_531.14):
//   CVariant (C:/FSW/LIBRARIES/.../Variant.cpp: ReadFromCSVString 0x15e4e8, the CSV value types "float", "int",
//     "crc", "string", "color"), CUIReverseProjector (Convert / ConvertWidth / ConvertHeight / ConvertPixelWidth /
//     ConvertPixelHeight), CUIIcon / CUIIcon3D (Load, Submit 0x1d57e0: the textured quad and the menu zoom), the UI
//     side of Font::Draw3D 0x40ef60 and CUIControl::PadText.
//
// Coordinates. CUIReverseProjector maps a menu position (u, v: fractions of the 640 x 480 screen) to a 3D point on the
// plane 10 units in front of the UI camera: (10, halfH - 2 halfH v, 2 halfW u - halfW), halfW / halfH = 10 / the UI
// projection's scales (Initialise 0x1d4328: 11.188 / 8.391). The port keeps menu geometry in screen units on that
// plane ("UI units": u * 640, v * 480; ConvertWidth(w) = 640 w, ConvertPixelWidth(1) = 1 UI unit) and projects every
// corner as the original's 3D draw does (ProjectUi): CCamRelStates::SetupStates 0x30a850 sets the UI projection
// through XBVideo::SetProjMatrix, which scales x by 1.1 and y by 1.07 like every 3D view (engine/scene/viewport.h),
// so the menus fill the frame with the same overscan margin as the 2D ortho path, not 1:1.
#include <cstdint>
#include <string>
#include <vector>

#include "interface/font.h"
#include "render/display_list.h"
#include "render/draw2d.h"

struct XBSurfaceRef;
struct FontRef;

// CVariant: a typed value as the CSV files give it (type = the CRC of the type name).
struct CVariant {
    enum : uint32_t {
        kFloat = 0xb7f76aa0u,   // "float"
        kCRC = 0x776c796eu,     // "crc"
        kString = 0xcebc116au,  // "string"
        kColor = 0xc908780fu,   // "color"
        kInt = 0xf77336c5u,     // "int"
    };
    uint32_t type = 0;
    int i = 0;        // int / crc / colour (ZeroColor 0xAARRGGBB)
    float f = 0;
    std::string s;    // string (and the name of a crc)
    // 0 on success; 5 unknown type, 6 malformed (the original's codes)
    int ReadFromCSVString(const char* text);
    void SetCRC(uint32_t crc) { type = kCRC, i = int(crc); }
    void SetFloat(float v) { type = kFloat, f = v; }
    void SetInt(int v) { type = kInt, i = v; }
};

// ConvertStringToColor: "r,g,b,a" (0..255) -> ZeroColor 0xAARRGGBB.
uint32_t ConvertStringToColor(const char* text);

namespace ui {

inline constexpr float kScreenW = 640.0f, kScreenH = 480.0f;
// CUIReverseProjector in UI units (see above)
struct Vec2 { float x = 0, y = 0; };
inline Vec2 Convert(float u, float v) { return {u * kScreenW, v * kScreenH}; }
inline float ConvertWidth(float w) { return w * kScreenW; }
inline float ConvertHeight(float h) { return h * kScreenH; }
inline float ConvertPixelWidth(float p) { return ConvertWidth(p / kScreenW); }
inline float ConvertPixelHeight(float p) { return ConvertHeight(p / kScreenH); }

// The UI camera: a point in UI units on the menu plane -> frame pixels (640 x 448), see above.
struct FramePoint { float x, y; };
FramePoint ProjectUi(float x, float y);
// The inverse: a frame pixel -> UI units on the menu plane (the mouse's hit tests, ui_kbm.h).
Vec2 UnprojectUi(float fx, float fy);

// The frame being built (MenuManager's DrawMenuInterfaces -> the display list).
fsw::render::DisplayList* DrawList();
void SetDrawList(fsw::render::DisplayList* list);
// Port (owner 2026-12-17): the side bars a 4:3 picture leaves on a wider output (frame_layout.h hExtend) filled with
// one dark gray, drawn opaque before the page. The owner's colour: #11110F on screen with the default PC tone
// (render/display_remap.h PcGammaChannel: frame 33 -> 17, 31 -> 15), so the frame value 33, 33, 31; the other tones
// show that frame value their own way like every other pixel. ZeroColor 0xAARRGGBB (an untextured draw keeps RGB).
inline constexpr uint32_t kSideBarColour = 0xff21211fu;
// Nothing on 4:3 and narrower outputs. Callers skip it for full-screen movies (black bars) and while a message box
// darkens the screen (the overlay then covers the bars' black like the page's, so they meet without a seam).
void DrawSideBars(fsw::render::DisplayList& list);

// A quad: corners top-left, bottom-left, bottom-right, top-right with their texture coordinates (CUIIcon3D::Submit's
// order), ZeroColor colour. `material` null: untextured.
struct QuadCorner { float x, y, u, v; };
void DrawQuad(const fsw::render::Material2D* material, const QuadCorner c[4], uint32_t colour);

// The blink pass (CUIMenu::Render: XBVideo render states 0xe = 5 / 0xf = 2 around the focused control's second draw):
// while set, DrawQuad / DrawText blend additively (Cs * As + Cd).
void SetAdditivePass(bool on);
bool AdditivePass();
// XBVideo's constant colour (+0x124) that modulates every vertex colour (the blink pass scales it); 0xffffffff = none
void SetTint(uint32_t colour);
uint32_t Tint();

// Font::Draw3D with the UI camera: glyphs `xs` / `ys` UI units per font pixel (ConvertPixelWidth(1) = 1, x 0.75 on a
// 16:9 TV), pen at the top-left (x, y), each glyph quad half a pixel larger than its box and its texture coordinates
// half a texel larger; outline > 0: four black copies (alpha / 2) offset by +-outline first. Wide text: the low byte of
// each character indexes the font.
void DrawText(const FontRef& font, float xs, float ys, float outline, float x, float y, const char16_t* text, size_t n,
              uint32_t colour);
void DrawText(const FontRef& font, float xs, float ys, float outline, float x, float y, const char* text, size_t n,
              uint32_t colour);
// Font::Width in pixels
int TextWidth(const Font& f, const char16_t* text);
int TextWidth(const Font& f, const char* text);

// CUIControl::PadText: the x where `width`-wide text of `textWidthPx` pixels starts for the justification (CRC of
// "center" / "right", anything else left). `hdtv`: the 0.75 font scale of a 16:9 TV.
float PadWideText(float x, float width, int textWidthPx, uint32_t justify, bool hdtv, float scaleX = 1);
float PadText(float x, float width, int textWidthPx, uint32_t justify, bool hdtv, float scaleX = 1);

inline constexpr uint32_t kJustifyCenter = 0x76ab5539u;  // "center"
inline constexpr uint32_t kJustifyRight = 0xe2ddd72bu;   // "right"
inline constexpr uint32_t kJustifyLeft = 0xba190163u;    // "Left"

// The menu clock: ZeroTime::GetSysClock (milliseconds since the shell started, VBlank-driven) and the step.
uint32_t SysClock();
void AdvanceClock(uint32_t ms);

}  // namespace ui

// CUIIcon: an image by name (the level's XBSurface), size, colour, texture window.
class CUIIcon {
public:
    static bool _bHDTVCorrectAR;  // set by CUIMenu::Render on a 16:9 camera (never in the 4:3 port)
    // Load(name): "none" (any case) -> no image; else the surface of that name (UseSurface: without its extension
    // too). False when the level has no such surface.
    bool Load(const char* name);
    void SetSurface(const XBSurfaceRef* surface) { name.clear(); m_surface = surface, m_remade = nullptr; }
    float GetImagePixWidth() const;  // 0x1d5630
    bool HasImage() const { return Surface() != nullptr; }
    // the picture drawn: the remade one (ui/our_art.h RemadeArt) unless "Original menu textures" is on
    const XBSurfaceRef* Surface() const;
    float width = 0.1f, height = 0.1f;  // +8 / +0xc (UI units)
    uint32_t colour = 0xffffffffu;      // +0x10
    float u0 = 0, u1 = 1, v0 = 0, v1 = 1;  // +0x18 / +0x1c / +0x20 / +0x24
    uint32_t flags = 0;                 // 1 size in pixels x image size, 2 centre x, 4 centre y
    std::string name;

protected:
    const XBSurfaceRef* m_surface = nullptr;
    const XBSurfaceRef* m_remade = nullptr;  // the remade picture standing in for m_surface (same logical size)
};

// CUIIcon3D: an icon at a 3D position (here: UI units, top-left).
class CUIIcon3D : public CUIIcon {
public:
    void SetPos(ui::Vec2 p) { m_pos = p; }
    ui::Vec2 Pos() const { return m_pos; }
    // Submit(camera, pixel w, pixel h, background, backgroundFirst, isCurrent): the quad; a menu background
    // (`background`) also runs the menu zoom (see NewMenuLaunched). `alphaScale`: the control's alpha.
    void Submit(bool background, bool backgroundFirst, bool isCurrent);
    // CUIIcon3D::NewMenuLaunched: a menu was launched forward (true) or reached going back: restarts the zoom.
    static void NewMenuLaunched(bool forward);
    // MMI_Zoom: true while a menu zoom runs (ShellHandler skips the menu input then).
    static bool Zooming();
    static void ResetZoom();
    // Port (owner 2026-12-16): a menu background drawn stretched across a wider output (frame_layout.h hExtend):
    // its quad widened about the frame's centre and clipped to the whole output instead of the 4:3 frame. On 4:3
    // and narrower outputs nothing changes. CUIMenu::Render sets it for the shell's full-frame background art.
    bool fillOutput = false;
    // The quad Submit draws (UI units, before the HDTV squeeze and fillOutput): position, size and the centring flags.
    void Rect(float* left, float* top, float* right, float* bottom) const;

private:
    ui::Vec2 m_pos;
};
