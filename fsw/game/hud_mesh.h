#pragma once

#include <cstdint>

#include "scene/scene_math.h"

namespace fsw::scene {
class Scene;
struct ZeroCameraView;
}  // namespace fsw::scene

namespace fsw::game {
class ZeroWorld;
struct HUDCanvas;
struct HUDPlace;

void SubmitHUDMesh(const HUDCanvas& canvas, const scene::Scene& scene, int mesh,
                   const scene::Mat4& matrix, const scene::ZeroCameraView& camera, uint32_t colour, const HUDPlace* place = nullptr);

// CUIMesh::Load / Submit (0x1fe5f8 / 0x1fe670), drawn in the camera-relative HUD pass.
class CUIMesh {
protected:
    void Load(const ZeroWorld& world, uint32_t name);
    void Submit(const HUDCanvas& canvas, const scene::Mat4& matrix, float opacity) const;
    bool Loaded() const { return root >= 0; }

private:
    const ZeroWorld* world = nullptr;
    int root = -1;
};

// CUIAnimMesh::Update (0x1fe8d0), with the scale and Y-axis rotation used by the busy indicator.
class CUIAnimMesh : protected CUIMesh {
protected:
    void UpdateTransform(float dt, float target, float scaleSpeed, float angularSpeed,
                         float baseAngle, const scene::Vec3& position);
    scene::Mat4 matrix;
    float scale = 0.0f;

private:
    float angle = 0.0f;
};

class CHUDBusyIndicator : private CUIAnimMesh {
public:
    void Init(const ZeroWorld& world);
    void Update(bool busy, float dt);
    void Submit(const HUDCanvas& canvas) const;
    int Phase() const { return phase; }
    float Scale() const { return scale; }

private:
    int phase = 0;
};

}  // namespace fsw::game
