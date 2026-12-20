#pragma once
// MMI::LIGHT / MMI::LIGHTMANAGER (Bolt3d, C:/FSW/Bolt3d/Bolt3d/Camera.cpp) and the light rows they upload for the
// VU1 mesh programs.
//
//   LIGHT::SetDirectional 0x3c6c98  type 1: direction normalised (+0x30), colour clamped to [0, 1] (+0x10)
//   LIGHT::SetOmni 0x3c6d18         type 2: position (+0x20), colour, attenuation c0 + c1 d + c2 d^2 (+0x44..+0x4c)
//   LIGHTMANAGER::Select 0x3c7050   adds a light to the chosen directional (+0x420, max 4) / point (+0x430, max 4)
//                                   lists, flag 2 on the light, manager flag 1 (changed)
//   LIGHTMANAGER::DeselectAll 0x3c70d8
//   LIGHTMANAGER::Choose 0x3c7168   unless unlit (flag 0x10): with flag 4 (XBVideo sets it: the selection is
//                                   manual) the chosen counts are the selected ones; without, every unselected
//                                   directional light is added and the nearest four omni lights whose attenuation
//                                   at the given position is below 10 (sorted by it). Flag 0x20 = upload pending.
//   LIGHTMANAGER::Upload 0x4e1488   the chosen lights for the mesh shading (LightRows; the original writes them as
//                                   VU1 rows 15..26 / 41..46):
//      lit:   ambient; the directional colours (unused ones 0), the point colours; the point lights' c0 / c1 / c2;
//             the directional / point counts (no spot lights); the directional lights' -direction in model space
//             (-dir through the inverse world matrix's 3 x 3, normalised); the point lights' positions in model space
//             (through the whole inverse world matrix).
//      unlit: only the unlit flag (the rest stays as the previous upload left it).
#include <cstdint>
#include <vector>

#include "scene/scene_math.h"

namespace fsw::scene {

struct Light {
    int type = 0;  // 1 directional, 2 omni
    Vec3 colour;   // +0x10
    Vec3 position; // +0x20
    Vec3 direction;  // +0x30
    float c0 = 0, c1 = 0, c2 = 0;  // +0x44..+0x4c
    uint32_t flags = 0;  // +0x64: 2 selected, 4 (excluded when the manager has flag 8), 0x80000001 / 3 off
    void SetDirectional(const Vec3& dir, const Vec3& col);
    void SetOmni(const Vec3& pos, const Vec3& col, float a0, float a1, float a2);
    void SetColor(const Vec3& col);  // clamped to [0, 1]
};

// What Upload hands the mesh shading (model space; one lane per light)
struct LightRows {
    Vec3 ambient;
    bool unlit = false;
    float dirColour[4][3] = {}, pointColour[4][3] = {};
    float c0[4] = {}, c1[4] = {}, c2[4] = {};
    int dirCount = 0, pointCount = 0;
    float dirX[4] = {}, dirY[4] = {}, dirZ[4] = {};
    float pointX[4] = {}, pointY[4] = {}, pointZ[4] = {};
};

class LightManager {
public:
    enum : uint32_t { kChanged = 1, kManual = 4, kUnlit = 0x10, kDirty = 0x20 };

    Vec3 ambient{1, 1, 1};
    uint32_t flags = 1;                // +0x454
    std::vector<Light*> directional;  // +0x10 (up to 4, AddDirectional)
    std::vector<Light*> omni;         // +0x20 (up to 256, AddOmni)

    void SetAmbient(const Vec3& a) { ambient = a; }
    void Select(Light* l);
    void DeselectAll();
    // `position`: where the automatic choice measures the omni lights from (vf31: the object's world position)
    void Choose(const Vec3& position);
    // Upload for an object whose world matrix is `world` (vf28..vf31). Does nothing unless the dirty flag is set.
    void Upload(const Mat4& world, LightRows* rows);

    int DirectionalCount() const { return m_dirCount; }
    int PointCount() const { return m_pointCount; }
    const Light* ChosenDirectional(int i) const { return m_dir[i]; }
    const Light* ChosenPoint(int i) const { return m_point[i]; }

private:
    Light* m_dir[4] = {};    // +0x420
    Light* m_point[4] = {};  // +0x430
    int m_selDir = 0, m_selPoint = 0;      // +0x444, +0x448
    int m_dirCount = 0, m_pointCount = 0;  // +0x44c, +0x450
};

}  // namespace fsw::scene
