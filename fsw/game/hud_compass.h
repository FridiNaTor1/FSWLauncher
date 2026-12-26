#pragma once
// CUICompass (fsw/ui/uicompass.cpp, SLES_531.14 0x1d0250..0x1d1a20; Get 0x1d03d8): the heading strip at the top of the
// screen, drawn by DrawInterfaces' last pass (FUN_0030b000) with the video camera.
//   Render 0x1d0428: disabled (+0x30 = 0): the compass box hidden (SetState 1), the objective box hidden, +0x34 = 0.
//     Else (the "CONSOLE" font present; not when the view points straight up or down): the width +0 = the camera's
//     2 x half width less 80, the side lists cleared, CUIIcon::_bHDTVCorrectAR on, then RenderMarks (the heading
//     atan2(row 0 x, row 0 z) in degrees), RenderObjective, RenderDownedSoldier (not in co-op rules 2),
//     RenderSideLists, _bHDTVCorrectAR off.
//   RenderMarks 0x1d05c8: the 32 ticks within +-fov / 2 of the heading: x = centre + angle x width / fov, y = +8 + curve
//     x cos(angle pi / fov) (the VU0 sine / cosine microprogram 0xd88), the colour's and the shadow's alpha x that
//     cosine x GetHUDAlpha(0); a line down 5 / 8 / 11 long, every fourth with its direction letter (Font::DrawShadow,
//     centred) under it; lines with the line material through the identity matrices (the 2D space).
//   RenderObjective 0x1d0a90: each active objective (not straight above / below the camera): the one nearest the view
//     (ground plane cosine above the HUD table's 0.99, the largest) gives its short description and the distance from
//     CHUDCmd's viewed soldier (+0x134, GetWorldPos) to it; on the strip (MapOnCompass) its icon (1) with
//     GetHUDAlpha(3), off it the left / right side list. A distance above 0.0001: SetPrimaryText("%05.1fm"),
//     SetState(3) and, for a new description, CHUDObjectiveBox::ShowText(LocationGetString); else SetState(2) and
//     the objective box hidden.
//   MapOnCompass 0x1d13a8, DrawIcon 0x1d1670 (CUIIcon::Submit 0x1d51c8: the viewport fraction x 640 x 480 floored, the
//     icon size a fraction of the viewport, x 0.75 wide about its centre with _bHDTVCorrectAR), AddtoSideLists
//     0x1d17b0 (four sorted entries per side), RenderSideLists 0x1d1840.
// The port splits Render: Update runs RenderObjective's choices once per logic tick (the boxes' state, the icons'
// places, the side lists) and Submit draws (the marks, the icons, the lists), so the simulation and the drawing stay
// separate; with one frame per tick that is the original's order (the HUD's Update, then DrawInterfaces).
#include <cstdint>
#include <string>
#include <vector>

#include "game/hud_widgets.h"
#include "render/thing.h"
#include "scene/scene_math.h"

namespace fsw::game {

class CUICompass {
public:
    static CUICompass* Get();
    void Reset();
    // `view` the video camera's matrix, `hw` / `hh` its half width / height (ZeroCamera +0x90 / +0x94)
    void Update(const scene::Mat4& view, float hw, float hh);
    void Submit(const HUDCanvas& c) const;

    // MapOnCompass: `d` the direction from the camera; true and the strip point (2D space) when within the strip;
    // false: x = 0 when left of it, else x stays as given
    bool MapOnCompass(const scene::Mat4& view, float halfW, float halfH, const scene::Vec3& d, float* x,
                      float* y) const;
    // AddtoSideLists: the side's four entries kept sorted by type
    void AddtoSideLists(int side, int type);

    struct Side {
        bool used = false;
        int type = 0;
    };
    struct Icon {
        float x = 0, y = 0;  // 2D space
        int type = 0;        // CUICompass's icon (1 the objective)
        uint64_t of = 0;     // (the port: whose, for the pictures between two ticks: render::MarkerScope::key)
    };
    bool enabled = true;           // +0x30
    uint32_t shownDesc = 0;        // +0x34 the description the objective box shows
    std::u16string shownWords;     // (QoL) its text then
    render::Thing strip;           // (the port: whose its marks, letters and objectives are: render::MarkerScope::key)
    Side sides[2][4];              // +0x38
    // the last Update's view (the strip, the icons on it)
    bool drawn = false;
    float heading = 0;             // degrees
    float width = 0;               // +0
    float halfW = 319.99f, halfH = 239.99f;
    std::vector<Icon> icons;
};

// "%05.1fm" (0x6c83c0): the compass box's distance
void CompassDistanceText(float metres, char16_t* out, unsigned cap);

}  // namespace fsw::game
