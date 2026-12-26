#pragma once
// The HUD widgets (C:/FSW/FSW/HUD, SLES_531.14) the port draws, their state and the drawing helpers:
//   HUDLinearUpdate 0x1fd650 / HUDLinearSetup 0x1fd6c8 (every fade and move: a value going to a target at a speed),
//   HUDFlash 0x1fd798 / GetHUDAlpha 0x1fd7b0 / UpdateHUDFlash 0x1fd820 (a HUD part blinking: 0x724ef0[kind] = time),
//   HUDCalcTextArea 0x1fd2d0 (a text's box centred on a point), HUDWordWrap 0x1fd118,
//   CHUDFrame (Update 0x1fa8c0, Submit 0x1fa950, SetArea 0x1fb178: a box with a translucent inside and corner pieces),
//   CHUDText::Submit 0x1fc720 and CHUDTextWordWrap (Submit 0x1fc888, SetPos 0x1fca38, SetText 0x1fca68, ClearText
//   0x1fcb20, CalcWidth 0x1fcb60, UpdateArea 0x1fcc10),
//   CHUDInfoText (HUDInfoText() 0x725208: Update 0x2011e8, Submit 0x201378, SetBackText 0x2014d0, SetBackTextForTeam
//   0x201668, SetForeText 0x201740, HideForeText 0x2018a0, HideAll 0x2019a8, Show 0x201ac0, CalcFrameArea 0x201bf8),
//   CHUDObjectiveBox (HUDObjectiveBox() 0x7255a8: Setup 0x2022d0, Update 0x202308, Submit 0x202410, ShowText 0x2024c0,
//   Hide 0x202658, SetHiddenArea 0x2026d0),
//   CHUDCompassBox (HUDCompassBox() 0x724f74: Update 0x1ffe48, Submit 0x1ffeb0, SetState 0x1fff90, SetPrimaryText
//   0x200368, CalcFrameArea 0x200438: the box under the compass with the distance to the objective in view),
//   CHUDIconPanelEx / CTrainingManager (the training icons: AddTrainingIcon 0x2f2430, RenderTrainingIcons 0x2f2250,
//   CHUDIconPanel::Submit 0x1fb400).
// The 2D widgets draw in XBVideo's 640 x 480 orthographic space (render/draw2d.h) as PS2VertexRecord does with the
// HUD's screen-space vertices; the training icons are camera-relative quads (CCamRelStates). Every placement, size,
// time and colour comes from the HUD table (game/hud_config.h). Updates (the 50 Hz simulation) and Submits (drawing)
// are separate.
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "game/hud_config.h"
#include "game/ragdoll.h"
#include "main/level.h"
#include "platform/key_names.h"
#include "scene/viewport.h"

namespace fsw::render {
class DisplayList;
}

namespace fsw::scene { struct RenderStats; }

namespace fsw::game {
inline int KeyAtlasCell(int key) { return keys::atlasCell(key); }

class CProp;
class ZeroWorld;

// ---- the helpers
void HUDLinearUpdate(float& value, float target, float speed, float dt);
void HUDLinearSetup(float& value, float target, float& targetOut, float& speedOut, float time);

// HUD_FLASH: the parts HUDFlash makes blink (0x724ef0, six entries; 4: the info text, 5: the D-pad)
constexpr int kHUDFlashCount = 6;
extern float g_HUDFlash[kHUDFlashCount];
void HUDFlash(int kind, float time);
float GetHUDAlpha(int kind);  // (cos(4 pi t) + 1) / 2: 1 when not flashing
void UpdateHUDFlash(float dt);

struct HUDArea {  // ZeroArea<int>
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
struct HUDAreaF {  // ZeroArea<float>
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
// The box of `text` in `font` centred on (x, y): Font::Width / 2 to each side, the font's line height (header byte 5)
// / 2 up and down; the bare point when there is no font or text.
HUDArea HUDCalcTextArea(const char16_t* text, const Font* font, int x, int y);
// Breaks `text` into lines of at most `width` pixels at spaces / tabs (a word longer than a line is cut), each line
// NUL-terminated in `out` (capacity `outLen` characters); `used` = the characters written. False when nothing fits.
bool HUDWordWrap(const Font* font, const char16_t* text, int width, char16_t* out, unsigned outLen, unsigned* used);

// QoL (Android touch, notes/TOUCH.md): a widget moved and scaled in frame units after projection, before its anchor:
// x -> (x - ox) x scale + tx (y likewise). Off: drawn where the original puts it.
struct HUDPlace {
    bool on = false;
    float scale = 1, ox = 0, oy = 0, tx = 0, ty = 0;
    void Apply(float& x, float& y) const {
        if (!on) return;
        x = (x - ox) * scale + tx;
        y = (y - oy) * scale + ty;
    }
};

// A headset shows a part of the HUD as a thing with depth: `place` takes the camera-relative axes (depth, up, right) to
// metres on a face (right, up, towards the eyes), whose list spatial::mount puts into the level (y down there, as in a frame).
struct HUDSolid {
    scene::Mat4 place;
    int near = -1, pressed = -1;  // the panel (N, W, S, E) before a finger, and the one it presses
    float sink = 0;               // how far a pressed one goes in (along the depth)
    float light = 1;              // how bright: a display in the dark is turned down
    float back = 1;               // how much darker than the original's the cells are inside,
    int layers = 1;               // whose picture lets some of the level through: so many times
    float rest = 0;               // the least opacity of what is not chosen
    float tilt = 1;               // how much of the lean towards the chosen one
    float glow = 0;               // how much whiter the chosen one is
    int none = -1;                // a panel that is of no use here
    // The middle and the width of the weapon and of its per cent, which stand by themselves
    scene::Vec3 weapon, ammo;
    float weaponWide = 0, ammoWide = 0;
    float edge = 0, edgeAlpha = 0;  // their dark edge, in metres
    bool edged = false;
    scene::Vec3 Around(int i) const {
        const float d = edge * 0.70710678f;
        return {i & 1 ? d : -d, i & 2 ? d : -d, 0};
    }
};

// What a Submit draws into: the frame's display list, the widget's widescreen anchor.
struct HUDCanvas {
    render::DisplayList* list = nullptr;
    render::Anchor anchor = render::Anchor::Centre;
    const HUDSolid* solid = nullptr;
};

class CHUDSubtitleManager {
public:
    void AddSubtitle(uint32_t speaker, int soundIndex, float duration);
    void Update(float dt);
    void Submit(const HUDCanvas& canvas) const;

private:
    struct Line {
        float elapsed = 0, duration = 0, alpha = 0;
        char16_t text[128] = {};
    };
    std::array<Line, 15> lines{};
    size_t newest = 0, count = 0;
};
extern CHUDSubtitleManager HUDSubtitles;

class CHUDFrame {
public:
    void Clear() { *this = CHUDFrame{}; }
    void Update(float dt);
    void SetArea(const HUDAreaF& a, float time);
    // line: the corner pieces' thickness, corner: their length; fill / line colours scaled by the frame's alpha
    void Submit(const HUDCanvas& c, float line, float cornerX, float cornerY, uint32_t fill, uint32_t border) const;
    // the HUD table's frame look (CHUDCompassBox / CHUDInfoText / CHUDObjectiveBox::Submit)
    void SubmitDefault(const HUDCanvas& c) const;

    float cur[4] = {};     // +0x00 left, top, right, bottom
    float target[4] = {};  // +0x10
    float speed[4] = {};   // +0x20
    float alpha = 0, alphaTarget = 0, alphaSpeed = 0;  // +0x30 / +0x34 / +0x38
};

struct CHUDText {  // 0x114
    int x = 0, y = 0;  // +0 the pen (the text area's top left)
    float alpha = 0, alphaTarget = 0, alphaSpeed = 0;  // +8 / +0xc / +0x10
    char16_t text[0x80] = {};                          // +0x14
    void Update(float dt) { HUDLinearUpdate(alpha, alphaTarget, alphaSpeed, dt); }
    void Submit(const HUDCanvas& c, const FontRef& font, uint32_t colour) const;
};

class CHUDTextWordWrap {
public:
    enum : uint32_t { kCentreX = 1, kRight = 2, kCentreY = 0x10, kBottom = 0x20 };
    void Clear();
    void SetPos(int x, int y);
    void SetText(const char16_t* text);
    void ClearText();
    int CalcWidth() const;
    void UpdateArea();
    void Submit(const HUDCanvas& c, uint32_t colour) const;
    std::vector<std::u16string> Lines() const;  // (tests)

    FontRef font;                      // +0
    int wrapWidth = 0;                 // +4
    int x = 0, y = 0;                  // +8 the anchor point
    int width = 0, height = 0;         // +0x10 / +0x14
    uint32_t flags = 0;                // +0x18 the justification
    HUDArea area;                      // +0x1c
    float alpha = 0, alphaTarget = 0, alphaSpeed = 0;  // +0x2c / +0x30 / +0x34
    char16_t buffer[0x100] = {};       // +0x38
    unsigned used = 0;                 // (+0x238: the end of the lines)
};

class CHUDInfoText : public CHUDFrame {
public:
    void Reset();
    void Update(float dt);
    void Submit(const HUDCanvas& c) const;
    void SetBackText(const char16_t* text);
    void SetBackTextForTeam(int team);
    void SetForeText(const char16_t* text, float time);
    void HideForeText();
    void HideAll();
    void Show();
    HUDAreaF CalcFrameArea(const HUDArea& a) const;

    CHUDText lines[3];        // +0x3c: two back lines (the team's, cross-faded) and the fore line (+0x264)
    uint32_t colours[3] = {};  // +0x378
    int back = 0;             // +0x384 (900) the back line shown
    int state = 0;            // +0x388: 0 hidden, 1 the back line, 2 the fore line
    FontRef font;             // +0x38c
    float foreTime = 0;       // +0x390
    uint32_t flashColour = 0;  // +0x394
    float flashTime = 0;      // +0x398
};
CHUDInfoText& HUDInfoText();

class CHUDObjectiveBox : public CHUDFrame {
public:
    void Reset();
    void Setup();
    void Update(float dt);
    void Submit(const HUDCanvas& c) const;
    void ShowText(const char16_t* text);
    void Hide();
    void SetHiddenArea(float time);

    CHUDTextWordWrap text;  // +0x3c
    int state = 0;          // +0x278: 1 hidden, 2 opening, 3 shown, 4 closing
    float timer = 0;        // +0x27c
};
CHUDObjectiveBox& HUDObjectiveBox();

// THUDCompassBoxState: 1 hidden, 2 the empty box, 3 the primary text, 4 the secondary text (0: before the first)
class CHUDCompassBox {
public:
    void Reset();  // the constructor 0x1ffdd8 (the fonts stay: InitHandlerSetup's)
    void Update(float dt);
    void Submit(const HUDCanvas& c) const;
    void SetState(int s);
    void SetPrimaryText(const char16_t* text);
    HUDAreaF CalcFrameArea(const HUDArea& a) const;

    FontRef font, font2;          // +0 / +4
    int state = 1;                // +8
    CHUDText primary, secondary;  // +0xc / +0x120
    HUDAreaF primaryArea, secondaryArea;  // +0x234 / +0x244 (the frame's area for states 3 / 4)
    CHUDFrame frame;              // +0x254
};
CHUDCompassBox& HUDCompassBox();

// CHUDIconPanelEx (0xb0; 0x2f0078..): a training icon ("p<NAME>Icon.tga", CHUDIconPanel::Load) drawn by
// RenderTrainingIcons through the camera-relative matrices at its matrix (+0x10, AddTrainingIcon: the identity moved
// iconDepth forward). Init 0x2f00c8, SetCorners 0x2f0298 (y scaled by +0x60), SetVisible 0x2f02b8 (+5), Update
// 0x2f02c0 (+8 blink, +0xc its counter, +6 the phase, +4 drawn = visible && phase).
struct CHUDIconPanelEx {
    explicit CHUDIconPanelEx(const char* tex);
    std::string texture;              // +100
    const XBSurfaceRef* surface = nullptr;  // +0 (CUIIconImage::CreateUIIconImage: the level's surface)
    bool drawn = true;                // +4
    bool visible = false;             // +5
    bool phase = true;                // +6
    int blink = 0, counter = 0;       // +8 / +0xc
    float depth = 2.0f;               // +0x10 the matrix (its translation's depth)
    float left = 0, top = 0, right = 0, bottom = 0;  // +0x50 .. +0x5c
    float yScale = 0.75f;             // +0x60
    void SetVisible(bool v) { visible = v; }
    void SetCorners(float l, float t, float r, float b) { left = l, top = t * yScale, right = r, bottom = b * yScale; }
    void Update(float dt);
};

// CTrainingManager: the training icons (AddTrainingIcon, RenderTrainingIcons) and its Update.
class CTrainingCursor {
public:
    void MarkFormation(ZeroWorld& world, const scene::Vec3& pos, bool useFormationHeight);
    void SetVisible(bool visible) { m_visible = visible; }
    void SetActive(bool active) { m_active = active; }
    void Submit(ZeroWorld& world, render::DisplayList& list, scene::RenderStats* stats) const;

private:
    std::array<scene::Vec3, 4> m_positions{};
    std::array<int, 3> m_meshes{-1, -1, -1};  // leader, other members when unmatched and matched
    bool m_visible = false;
    bool m_active = false;
};

// CTrainingArrow 0x2f0318 (0x7c bytes): a mesh scene object whose scale pulses per axis. Each axis grows by its rate
// (+0x1c..) for its grow frames (+0x40/+0x48/+0x50), shrinks by the contraction (+0x28.., CalculatateContraction
// 0x2f0530) for its shrink frames (+0x44/+0x4c/+0x54), then snaps back to its base scale (+0x60..).
struct CTrainingArrow {
    CTrainingArrow(ZeroWorld& world, const scene::Vec3& pos, uint32_t mesh);
    void CalculatateContraction();
    void Update();
    int mesh = -1;                             // +4
    bool hidden = false;                       // the object's flag 0x200000000 (+0x18 bit 33)
    scene::Vec3 position{};                    // the object's row 3
    std::array<bool, 3> growing{true, true, true};  // +0x18..+0x1a
    std::array<float, 3> rate{1.1f, 1.1f, 1.1f};    // +0x1c..+0x24
    std::array<float, 3> contraction{};             // +0x28..+0x30
    std::array<int, 3> counter{};                   // +0x34..+0x3c
    std::array<int, 3> growFrames{8, 4, 8}, shrinkFrames{8, 8, 8};  // +0x40/+0x48/+0x50, +0x44/+0x4c/+0x54
    std::array<float, 3> base{1, 1, 1};             // +0x60..+0x68 (the object's diagonal at creation)
    std::array<float, 3> scale{1, 1, 1};            // the object's diagonal
};

class CTrainingManager {
public:
    static CTrainingManager* Get();
    void Reset();
    CHUDIconPanelEx* AddTrainingIcon(const char* texture);
    void AddTrainingProp(const char* name);
    const CProp* FindTrainingProp(const char* instanceName) const;
    void SetTrainingPropRaised(const char* instanceName, bool raised);
    bool TrainingPropDown(uint32_t name) const;
    bool TrainingPropRaised(uint32_t name) const;
    void ApplyTrainingForce(const scene::Vec3& pos, float radius, float strength);
    void ApplyTrainingHavokExplosion(const scene::Vec3& pos, float size, float force);
    void ClearTrainingProps();
    void UpdateProps();
    void Update(float dt);
    void RenderTrainingIcons(const HUDCanvas& c) const;
    // AddTrainingCircle 0x2f2b30: a CTrainingArrow with 10 grow / 5 shrink frames and rates 1.06 / 1 / 1.06
    CTrainingArrow* AddTrainingCircle(ZeroWorld& world, const scene::Vec3& pos, uint32_t mesh);
    // the circles are scene objects (CSceneManager::AddSceneObject, list 4)
    void SubmitArrows(ZeroWorld& world, render::DisplayList& list, scene::RenderStats* stats) const;
    CTrainingCursor& Cursor() { return m_cursor; }
    const std::vector<CHUDIconPanelEx*>& Icons() const { return m_icons; }

private:
    struct TrainingProp {
        std::string instanceName;
        const CProp* prop;
        scene::Mat4 placed;
        int body = -1;
        float tilt = -0.78539f;
        bool raised = false;
        bool released = false;
        scene::Mat4 rootFromBody{};
        std::optional<scene::Mat4> forcedPose{};
        CRagdoll solver{};
        bool down = false;
    };

    CTrainingCursor m_cursor;
    std::vector<TrainingProp> m_props;
    std::vector<CHUDIconPanelEx*> m_icons;
    std::vector<std::unique_ptr<CHUDIconPanelEx>> m_store;
    std::vector<std::unique_ptr<CTrainingArrow>> m_arrows;  // +0x2c count, +0x30 / +0x34 list
};


// QoL: the Kenney prompt glyph that replaces an original button picture (hud_config's prompt table) when the prompt
// takes one key / button: its atlas material and texture window (u0, v0, u1, v1, top-down). `keycap`: a keyboard key
// (drawn over a dark plate). False when the picture is not a prompt, takes several keys or no atlas is loaded.
bool InputPromptGlyph(const std::string& texture, render::Material2D* m, float uv[4], bool* keycap);

// A camera-relative point (right, up, depth) through CCamRelStates' projection (DAT_0072e8b0) -> frame pixels.
void CamRelToFrame(float right, float up, float depth, float* fx, float* fy);
// CCamRelStates::SetupStates' camera: the 4:3 projection DAT_0072e8b0 (XBCamera::GetProjMatrix during the pass), the
// view the identity
scene::ZeroCameraView CamRelCamera();

// CHUDCmd::InitHandlerSetup's widget half: the table's defaults, the "CONSOLE" font into the info text and the
// objective box, the info text's fore colour, CHUDObjectiveBox::Setup.
void HUDWidgetsSetup();
// DrawInterfaces' camera-relative pass (FUN_0030af30): RenderTrainingIcons, then CHUDCmd::SubmitCameraRelative's
// widgets (busy indicator, D-pad guide, info text, compass box and objective box);
// then FUN_0030b000's compass strip (CUICompass).
void SubmitHUD(render::DisplayList& list);
void SubmitHeadset(render::DisplayList& list);
void SubmitReplay(const HUDCanvas& c, uint32_t time, uint32_t duration, bool paused, bool fast);

}  // namespace fsw::game
