#pragma once

#include <vector>

#include "scene/scene.h"

namespace fsw::effects {

// CProjector::FillDescriptor (0x2c1aa8) clips the static collision triangles
// once. The origin is the box centre and row 0 points along the projection.
std::vector<scene::ImmediateVertex> BuildProjection(
    const scene::Mat4& projector, const scene::Vec3& halfSize, float bias);

}  // namespace fsw::effects
