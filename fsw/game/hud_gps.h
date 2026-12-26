#pragma once
// The GPS (fsw/hud/gps; SLES_531.14), its logic: CHUDGPSManager (Get 0x2188f8, Setup 0x218a00, Update 0x218bf8,
// GrabGPS 0x218c58, ReleaseGPS 0x218d10) holds one CHUDGPS (0x74) per UI team 1..3 (index 0 Alpha, 1 Bravo, 2 the
// third asset); CHUDGPS (Setup 0x216428, Update 0x216760, AttachToSoldier 0x216f28, View 0x216f80, SetWorldViewDims
// 0x2170b8, HandleAxes 0x217168): the map area between the spawn locators LCNorthWest / LCSouthEast, the shown part
// (+0x54 centre, +0x5c size: s_GPSViewDims 251.43 x 171.43 m, zoomed 94.29 x 64.29 (L1), at most the HUD table's
// +0x14c (0.9) of the area), the page +0x4c (0 the map, 1 the objectives, 2 the help (Square) back to +0x50), the
// blink +0x70 every 0.25 s while the soldier holds it (+0 bit 1).
// The picture (CHUDGPSManager::Submit 0x218b60 from ProcessGame after the scene, before DrawInterfaces): the
// UI_GPSPanel_01 mesh at the holder's Left_Grab_Bone (Render(4)), then per page on its HUD_GPS_locator: CHUDGPS::Submit
// 0x2165a8 -> SubmitMap 0x2173a0 (CHUDGPSVis::SubmitMap 0x218fd0: the HUD_GPS texture's view window; SubmitCone
// 0x219118: the camera's cone; while blinking the team icons, the active objectives), SubmitObjectivesText 0x217ae8,
// SubmitHelp 0x217ee8, then SubmitPressYForHelp 0x218158. The quads lie in the locator's XZ plane (CalcMat 0x2167b0,
// CHUDIconPanel::SubmitXZUV 0x1fb8c0), the text in its YZ plane (CalcTextMat 0x216b48, Font::Draw3D); the port
// projects them through the video camera into the frame (as CUIIcon3D does with the UI camera) and draws them with
// the icons' and the font's 2D materials.
#include <cstdint>

#include "main/level.h"
#include "scene/scene_math.h"
#include "scene/scene.h"
#include "scene/viewport.h"

namespace fsw::render {
class DisplayList;
}

namespace fsw::game {

class CAISoldier;
class CHUDCmd;
class CSoldier;
class ZeroWorld;

// What the GPS draws with: the frame's list, the video camera's transforms, the matrix set last
// (ZeroVideo::SetMatrices)
struct GPSCanvas {
    render::DisplayList* list = nullptr;
    scene::ViewportState vp;
    scene::Mat4 mat;
    float size=1;
};

// CHUDGPSIconInfo (0x10): an extra map icon (CHUDGPSManager +0x1e4, count +0x2e4)
struct CHUDGPSIconInfo {
    int icon = 0;
    scene::Vec3 pos{};
};

// The CHUDGPSVis icons (DAT_00726c80, 19 by THUDGPSIcon; table 0x4fe768) and the map (DAT_00710ca0 "HUD_GPS")
struct CHUDGPSPanels {
    const XBSurfaceRef* icons[19] = {};
    const XBSurfaceRef* map = nullptr;
    FontRef font;  // CHUDGPSManager +0x2ec: CONSOLE
};

class CHUDGPS {
public:
    bool Setup(CHUDGPSPanels& p);
    bool SetupVis(CHUDGPSPanels& p);                 // CHUDGPSVis::Setup 0x218f20 (once: +0 bit 0)
    void Update(float dt);
    void AttachToSoldier(CSoldier* s);
    void View(const scene::Vec3& p);
    void SetWorldViewDims(float w, float h);
    void HandleAxes(CHUDCmd& h, int axes, float x, float y, float dt);
    void Drag(scene::Vec3 way);  // a headset's finger takes the map along: metres on the device, to the right and up

    // the picture
    void Submit(GPSCanvas& c, const CHUDGPSPanels& p, const scene::Mat4& locator, const CHUDGPSIconInfo* icons,
                unsigned iconCount, uint32_t title, int index);
    void SubmitMap(GPSCanvas& c, const CHUDGPSPanels& p, const scene::Mat4& locator, const CHUDGPSIconInfo* icons,
                   unsigned iconCount, int index);
    void Look(GPSCanvas& c, const scene::Mat4& locator);  // SubmitMap's first part: which part of the area, and where
    // the map alone, its upper `part` (vr_gpsboot.h)
    void Unroll(GPSCanvas& c, const CHUDGPSPanels& p, const scene::Mat4& locator, float part);
    void SubmitObjectivesText(GPSCanvas& c, const CHUDGPSPanels& p, const scene::Mat4& locator, uint32_t title);
    void SubmitHelp(GPSCanvas& c, const CHUDGPSPanels& p, const scene::Mat4& locator);
    void SubmitPressYForHelp(GPSCanvas& c, const CHUDGPSPanels& p, const scene::Mat4& locator);
    // CHUDGPSVis
    void CalcTransforms();                                       // 0x219df0
    bool IsVisible(const scene::Vec3& p) const;                  // 0x219950
    void SubmitMapTexture(GPSCanvas& c, const CHUDGPSPanels& p) const;  // 0x218fd0
    void SubmitCone(GPSCanvas& c, const scene::Mat4& cam, const float colour[4]) const;  // 0x219118
    void SubmitIcon(GPSCanvas& c, const CHUDGPSPanels& p, int icon, const scene::Vec3& world) const;  // 0x219a50
    void SubmitIcon(GPSCanvas& c, const CHUDGPSPanels& p, int icon, float x, float z, unsigned flags) const;  // 0x219ae8
    // CalcMat: rows 0 / 2 normalised x scale x / y, row 1 normalised; CalcTextMat: row 0 = row 1, row 1 = -row 2 x
    // scale x, row 2 = row 0 x scale y (all normalised); the translation kept
    static scene::Mat4 CalcMat(const scene::Mat4& m, float sx, float sy);
    static scene::Mat4 CalcTextMat(const scene::Mat4& m, float sx, float sy);

    uint32_t flags = 0;                  // +0 (bit 1: held by the soldier)
    // CHUDGPSVis::Wipe 0x219e38. Setup replaces these only with both locators present.
    float areaMin[2] = {-1000, -1000};           // +4 / +8 (x, z of LCNorthWest)
    float areaMax[2] = {1000, 1000};           // +0xc / +0x10 (LCSouthEast)
    float viewArea[4] = {-500, -500, 500, 500};  // +0x14 (Wipe; SubmitMap: the shown part, x0 z0 x1 z1)
    float iconSize[2] = {0.13f, 0.13f};  // +0x24 (Wipe; Setup 0x726c58, the map's icons 0x726c50)
    float uvT[4] = {1, 1, 0, 0};         // +0x2c: CTransform area -> (0, 0, 1, 1): scale x z, offset x z
    float viewT[4] = {1, 1, 0, 0};       // +0x3c: the view area -> (-1, -1, 1, 1)
    int page = 0;                        // +0x4c
    int prevPage = 0;                    // +0x50
    float centre[2] = {0, 0};            // +0x54 / +0x58 (x, z)
    float dims[2] = {0, 0};              // +0x5c / +0x60
    bool zoomed = false;                 // +0x64
    CSoldier* holder = nullptr;          // +0x68 (the original keeps the holder's Left_Grab_Bone node, for the picture)
    float blinkTimer = 0;                // +0x6c
    bool blink = false;                  // +0x70
};

class CHUDGPSManager {
public:
    static CHUDGPSManager* Get();
    static void Destroy();
    bool Setup();
    void Update(float dt);
    void GrabGPS(CSoldier* s, int uiTeam);
    void ReleaseGPS(CSoldier* s, int uiTeam);
    // CHUDGPSState's index: team 1 -> 0, 2 -> 1, anything else 2
    static int Index(int uiTeam) { return uiTeam == 1 ? 0 : uiTeam == 2 ? 1 : 2; }
    CHUDGPS& ForTeam(int uiTeam) { return gps[Index(uiTeam)]; }
    // the picture: the level's world the next Setup loads the panel into (kept over Destroy), drawn for every held GPS
    static void SetLevelWorld(ZeroWorld* w);
    void Submit(render::DisplayList& list);
    CHUDGPS gps[3];
    ZeroWorld* world = nullptr;
    int panel = -1;                      // +0x160: UI_GPSPanel_01's object
    int locator = -1;                    // +0x1e0: HUD_GPS_locator
    CHUDGPSIconInfo icons[16];           // +0x1e4 (nothing in the port fills them yet)
    unsigned iconCount = 0;              // +0x2e4
    uint32_t title = 0;                  // +0x2f0: localisation key for the overall mission description
    CHUDGPSPanels panels;
};

}  // namespace fsw::game
