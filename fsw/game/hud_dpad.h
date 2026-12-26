#pragma once
// The D-pad guide and the weapon panel (C:/FSW/FSW/HUD/DPadGuide/CHUDDPad.cpp, SLES_531.14).
//   CHUDDPad::Get 0x214168          the singleton (0x2b0 bytes, DAT_00710c50; constructor 0x214bc8 -> Initialise)
//   Initialise 0x214cd8             Setup; the 43 icon panels (CHUDIconPanel::Load 0x1fb348 by the table 0x4fe6b8,
//                                   +0xa4..); ClearTextures; +0x1ec scale, +0x1e0 position (on an aspect above 1.5
//                                   the side moved left); CalcMat; team 1, nothing selected
//   Setup 0x215420                  LoadMesh("HUD_FINAL"), its node "DPAD" (+0), then its 13 locators (+4 BULLET,
//                                   +0x18 PERCENT, +0x1c DIGIT3 .. +0x24 DIGIT1, +0x38 / +0x3c GRENADE_1 / 2, +0x48
//                                   N, +0x4c W, +0x50 S, +0x54 E, +0x98 CENTER)
//   Update 0x2157a0 (CHUDCmd::Update with +0x130): the ammunition baseline (+0x218: the inventory template's
//                                   rounds), ClearTextures, the panel alphas, UpdateTeam, UpdateState, UpdateInventory,
//                                   UpdateHealthTimers, the selected panel's alpha, the tilt (+0x1f0 / +0x1f4) toward
//                                   the selected panel's side
//   UpdateState 0x215b20            the grenade picture's frame (+0x210, every 0.5 s); the pictures of the mode
//                                   (+0x1fc: 0 soldiers, else grenades); the direction flags +0x220..+0x223 from the
//                                   selected panel (+0x204 soldiers / +0x208 grenades)
//   UpdateAmmo 0x2160f8             GetAmmoCount 0x216010 (the team inventory's rounds per cent of the baseline; 100
//                                   with g_bHACKTrainingFillAmmo) -> the three digits and the per cent sign
//   UpdateGrenades 0x2161a0         the selected grenade's count (two digits, at most 99)
//   CalcMat 0x214e88                +0x1a0 = rotation(+0x1f4 about the side axis) x rotation(+0x1f0 about the up
//                                   axis) x rotation(+0x1f8) x scale + position (the mesh); +0x160 = scale + position
//                                   (the weapon and ammo readout)
//   UpdateCenter 0x215358           the camera's projection (XBCamera::GetProjMatrix: the camera-relative pass's,
//                                   DAT_0072e8b0) with [0][0] = side / depth, [0][1] = up / depth, [3][0] = -side,
//                                   [3][1] = -up of +0x1e0: centred on the guide
//   Submit 0x2141b8 (CHUDCmd::SubmitCameraRelative): hidden with +0x224 (the zoom); the weapon picture at BULLET,
//                                   the digits (blinking / coloured when low), the DPAD mesh (s_RINameColor, alpha
//                                   0x70e9de x the HUD alpha 5) at DPAD x +0x1a0, the centre back, per panel its back,
//                                   its role picture (or the injury picture and its fill) and in grenade mode the
//                                   grenade digits; these panels use the tilted matrix. CHUDIconPanel::Submit
//                                   0x1fb400 projects the locator's quad (0, +-h, +-w), U along the side, V down.
//   SetSelectedSoldier 0x215d00     role 2 -> panel 2 (S), 1 -> 3 (E), 3 -> 1 (W), else 0 (N)
//   SetSelectedGrenade 0x215d58     item 2 -> 3, 1 -> 1, 4 -> 2, else 0
//   GetIndex 0x215db0               (UI team - 1) x 4 + UI role - 1, -1 past 9
//   Injured 0x215ea0 / Healed 0x215f08 / GetInjuryStats 0x215f58 / UpdateHealthTimers 0x216250 / IsInjured 0x2162d0
//                                   the ten soldiers' injury timers (CMissionScript's OnInjured / OnCritical /
//                                   OnDisabled / OnNeedAid / OnAided)
// One object, as the original's singleton (a second player's guide would be a second object).
#include <cstdint>

#include "game/hud_widgets.h"
#include "scene/scene_math.h"

namespace fsw::game {

class ZeroWorld;
class CAISoldier;

// gp-0x7113 0x70e9dd (LessonBase's lessons set it): GetAmmoCount gives 100
extern bool g_bHACKTrainingFillAmmo;

class CHUDDPad {
public:
    static CHUDDPad* Get();
    // the level's world (Setup's LoadMesh); a new mission's object: the constructor + Initialise
    void Reset(ZeroWorld* w);
    void Initialise();
    bool Verify() const;
    void Update(float dt, int team);
    void Submit(const HUDCanvas& c);

    int SetSelectedSoldier(int role);
    void SetSelectedGrenade(int item);
    int GetIndex(const CAISoldier* s) const;
    void Injured(const CAISoldier* s, float time, float elapsed);
    void Healed(const CAISoldier* s);
    bool GetInjuryStats(const CAISoldier* s, float* time, float* elapsed) const;
    int GetAmmoCount(int team);
    bool IsInjured(int panel, float* fill) const;

    // the state the callers set (CHUDCmd, the grenade / GPS states)
    int mode = 0;            // +0x1fc (0 soldiers, else the grenade choice)
    int team = 1;            // +0x200 (UpdateTeam)
    int selected = 0;        // +0x204 (the soldiers' panel)
    int selectedGrenade = 0; // +0x208 (the grenades' panel)
    int grenadeItem = 0;     // +0x20c (TInvenItem)
    int frame = 0;           // +0x210 (the grenade picture's frame)
    float frameTimer = 0;    // +0x214
    bool hidden = false;     // +0x224 (the zoom, cineractive mode)
    uint32_t teamThreeCount = 1;  // +0x228 (team 3's panels: only Initialise writes it)

    // exposed for tests
    float tilt[3] = {0, 0, 0};  // +0x1f0 (about the up axis), +0x1f4 (about the side axis), +0x1f8
    int texture(int slot) const { return m_tex[slot]; }
    const scene::Mat4& MeshMatrix() const { return m_meshMat; }
    const scene::Mat4& IconMatrix() const { return m_iconMat; }
    const XBSurfaceRef* WeaponIcon() const { return m_icons[m_tex[0x10 / 4]]; }
    const XBSurfaceRef* Icon(int texture) const { return m_icons[texture]; }  // (an index into HUDDPadLook::textures)
    float AmmoPercent() const { return m_ammo; }
    // Projects a camera-relative point to frame pixels and returns its reciprocal depth.
    float Project(const scene::Vec3& p, float* fx, float* fy) const;
    void UpdateCenter();
    void CalcMat();

    // QoL (Android touch, notes/TOUCH.md): while the touch screen is in use the guide is drawn 1.3 times as big in the
    // screen's bottom-left corner (the only HUD part leaving the 4:3 layout) and the ammunition readout keeps its 4:3
    // place but sits on the bottom edge (right of the guide when they would meet). Touch() is where the guide was
    // drawn last (output pixels: its centre and the radius of its arms), for the touch controls' D-pad presses.
    struct TouchArea {
        bool valid = false;
        float x = 0, y = 0, r = 0;
    };
    const TouchArea& Touch() const { return m_touchArea; }
    static constexpr float kTouchScale = 1.3f;

private:
    void Setup();
    void ClearTextures();
    void UpdateState(float dt);
    void UpdateInventory();
    void UpdateAmmo();
    void UpdateGrenades();
    void UpdateHealthTimers(float dt);
    void SubmitIcon(const HUDCanvas& c, const scene::Mat4& base, int node, int tex, float z0, float y0, float z1,
                    float y1, float u0, float u1, float v0, float v1, uint32_t colour) const;
    void SubmitMesh(const HUDCanvas& c, const scene::Mat4& transform, uint32_t colour) const;
    // the frame-unit box (x0, y0, x1, y1) of a locator's icon quad, grown into `box`
    void IconBounds(const scene::Mat4& base, int node, float half0, float half1, float box[4]) const;
    void TouchPlacement(const HUDCanvas& c, const scene::Mat4& tilted, const scene::Mat4& ammo, HUDPlace* pad,
                        HUDPlace* readout);
    TouchArea m_touchArea;
    mutable HUDPlace m_place;  // the placement SubmitIcon / SubmitMesh apply (TouchPlacement; off otherwise)

    ZeroWorld* m_world = nullptr;
    int m_dpad = -1;          // +0
    int m_bullet = -1;        // +4
    int m_digitLoc[4] = {-1, -1, -1, -1};  // +0x18 PERCENT, DIGIT3, DIGIT2, DIGIT1
    int m_grenadeLoc[2] = {-1, -1};        // +0x38
    int m_panelLoc[4] = {-1, -1, -1, -1};  // +0x48 N, W, S, E
    int m_centreLoc = -1;     // +0x98
    // +8..+0x9c: the texture slots (indices into the icon panels): +8 / +0xc / +0x10 (the weapon picture), +0x28..
    // +0x34 the digits, +0x40 / +0x44 the grenade digits, +0x58 + i x 0xc (back, role, picture) per panel, +0x9c the
    // centre; kept by byte offset / 4 as the original's code reads them
    int m_tex[0x28] = {};
    float m_alpha[4] = {};    // +0x88
    const XBSurfaceRef* m_icons[0x2c] = {};  // +0xa0 (CHUDIconPanel: index 0 unused)
    const XBSurfaceRef* m_remade[0x2c] = {};  // port: the remade panel / frame pictures (notes/UI_REMAKE.md)
    scene::Mat4 m_iconMat;    // +0x160
    scene::Mat4 m_meshMat;    // +0x1a0
    float m_pos[3] = {0, 0, 0};  // +0x1e0
    float m_scale = 1;        // +0x1ec
    float m_ammoBase = 0;     // +0x218
    float m_ammo = 0;         // +0x21c
    bool m_dir[4] = {};       // +0x220..+0x223
    struct Injury {
        bool on = false;
        float elapsed = 0, time = 0;
    } m_injury[10];           // +0x22c
    scene::Mat4 m_proj;       // UpdateCenter's projection (Zero form)
    bool m_meshColourSet = false;  // DAT_00710c5c
    uint32_t m_meshColour = 0;     // DAT_00710c58
};

}  // namespace fsw::game
