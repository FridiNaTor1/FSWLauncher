#include "fswth/managers/Sides.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <typeinfo>
#include <vector>

#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSkinMesh.h"
#include "fswth/objects/foliage/CBillboardTree.h"
#include "fswth/objects/voxel/CVoxelObject.h"
#include "fswth/runtime/picture.h"

namespace fswth {

// What of a number's last places and a weight's rounding may be missing
static constexpr float ROUNDING = 0.01f;

Sides::Sides() : _bOn(picture::g_Options.occlusion) {
    const ZeroMatrix &clip = XBVideo::GetVideo()->_ViewProjMatrix;
    static constexpr int W = 3;
    static constexpr struct {
        int row;
        float side;
    } PLANE[PLANES] = {{0, 1.0f}, {0, -1.0f}, {1, 1.0f}, {1, -1.0f}, {0, 0.0f}};
    for (int i = 0; i < PLANES; i++) {
        const auto at = [&](int k) { return clip[W][k] + PLANE[i].side * clip[PLANE[i].row][k]; };
        const ZeroVector3 inward(at(0), at(1), at(2));
        const float length = inward.GetLength(), scale = length > 0.0f ? 1.0f / length : 0.0f;
        _Planes[i] = {inward * scale, at(3) * scale};
    }
}

inline uint32_t Sides::FindBeyond(uint32_t left, const ZeroVector3 &from, const ZeroVector3 &to, float fRadius) const {
    for (uint32_t rest = left; rest; rest &= rest - 1) {
        const Plane &plane = _Planes[std::countr_zero(rest)];
        if (!(std::max(plane.inward.Dot(from), plane.inward.Dot(to)) + plane.distance < -fRadius))
            left &= ~(rest & -rest);
    }
    return left;
}

static constexpr uint32_t ALL = 0x1f;

bool Sides::IsBeside(const ZeroVector3 &from, const ZeroVector3 &to, float fRadius) const {
    return _bOn && fRadius >= 0.0f && FindBeyond(ALL, from, to, fRadius);
}

// How much longer the longest axis is made
static float GetScale(const ZeroMatrix &m) {
    const auto square = [](const auto &axis) { return axis.x * axis.x + axis.y * axis.y + axis.z * axis.z; };
    const float most = std::max({square(m.front___), square(m.up___), square(m.right___)});
    return most > 1.001f ? std::sqrt(most) : 1.0f;
}

// Empty: nobody has measured them
static const std::vector<ZeroVector4> &GetBoneBalls(const ZeroSkinMesh &skin, short nPrim) {
    static const std::vector<ZeroVector4> none;
    const auto &balls = static_cast<const XBRenderCookie *>(skin._paPrimitives[nPrim]->cookie)->_BoneBalls;
    return balls.size() <= static_cast<size_t>(skin._paBones.GetCount()) ? balls : none;
}

// The planes beyond which all balls around an object's own mesh lie, each on the way that it is given
template <typename F> uint32_t Sides::FindBeyond(const ZeroObject &object, F &&way) const {
    const ZeroMesh &mesh = *object._pMesh;
    ZeroVector3 from, to;
    if (mesh.IsRigid()) {  // (its own size: the object's is that of all its children too, or of what the physics made of it)
        if (!(mesh._kExtents.w > 0.0f))
            return 0;
        const float radius = mesh._kExtents.w * GetScale(object._WorldMtx) + ROUNDING;
        way(object._WorldMtx.TransformVector(mesh._kExtentOffset), radius, from, to);
        return FindBeyond(ALL, from, to, radius);
    }
    if (mesh.GetTypeID() != ZeroSkinMesh::rtti.typeId)
        return 0;
    const auto &skin = static_cast<const ZeroSkinMesh &>(mesh);
    if (!skin._paBones.GetCount())
        return 0;
    // One bone tells nearly all: where that one isn't beside the picture the skin isn't either, and no pose takes a corner farther
    // from it than twice the size that the skin was made with (the men's: 1.4 m, of 2.6)
    const ZeroVector3 first = skin._paBones[0]->_WorldMtx.posit___;
    way(first, 0.0f, from, to);
    uint32_t left = FindBeyond(ALL, from, to, 0.0f);
    if (!left || !(mesh._kExtents.w > 0.0f))
        return 0;
    const float reach = 2.0f * mesh._kExtents.w;
    way(first, reach, from, to);
    if (const uint32_t all = FindBeyond(left, from, to, reach))
        return all;
    for (short i = 0; i < skin._paPrimitives.GetCount(); i++) {
        const auto &balls = GetBoneBalls(skin, i);
        if (balls.empty())
            return 0;
        for (short k = 0; k < static_cast<short>(balls.size()); k++) {
            const ZeroVector4 &ball = balls[static_cast<size_t>(k)];
            if (ball.w < 0.0f)
                continue;
            const ZeroMatrix &pose = skin._pBasePoses[k], &bone = skin._paBones[k]->_WorldMtx;
            const float radius = ball.w * GetScale(pose) * GetScale(bone) + ROUNDING;
            way(bone.TransformVector(pose.TransformVector(static_cast<const ZeroVector3 &>(ball))), radius, from, to);
            left = FindBeyond(left, from, to, radius);
            if (!left)
                return 0;
        }
    }
    return left;
}

bool Sides::IsBesideInParts(const ZeroObject &object) const {
    const uint32_t flags = object.ReadFlags();
    // Its parts don't know yet which of them are seen; or it is drawn in another way
    if (!_bOn || flags & (ZeroObject::FLAG_HIDDEN_CHANGED | ZeroObject::FLAG_PALETTE_MESH) || typeid(object) == typeid(CVoxelObject) ||
            typeid(object) == typeid(CBillboardTree))
        return false;
    if (object._pMesh && !(object._pMesh->_Flags & 1) &&
            !FindBeyond(object, [](const ZeroVector3 &centre, float, ZeroVector3 &from, ZeroVector3 &to) { from = to = centre; }))
        return false;
    for (const ZeroObject *child = object.GetChild(); child; child = child->GetSibling())
        if (!(child->ReadFlags() & (ZeroObject::FLAG_SKIPPED | ZeroObject::FLAGS_INVISIBLE)) && !IsBesideInParts(*child))
            return false;
    return true;
}

// The way of a shadow volume's ball along the sun: to where the volume ends, and from there if a part of it lies below
static void GetShadowWay(const ZeroVector3 &centre, float fRadius, float fEnd, const ZeroVector3 &sun, ZeroVector3 &from, ZeroVector3 &to) {
    const float along = 1.0f / std::max(-sun.y, 0.01f), height = centre.y - fEnd;
    from = centre + sun * (std::min(height - fRadius, 0.0f) * along);
    to = centre + sun * (std::max(height + fRadius, 0.0f) * along);
}

bool Sides::IsShadowBeside(const ZeroObject &shadow, const ZeroVector3 &sun, float fEnd) const {
    return _bOn && FindBeyond(shadow, [&](const ZeroVector3 &centre, float radius, ZeroVector3 &from, ZeroVector3 &to) {
        GetShadowWay(centre, radius, fEnd, sun, from, to);
    });
}

ShadowWay::ShadowWay(const ZeroVector3 &centre, float fRadius, float fEnd, const ZeroVector3 &sun) : radius(fRadius) {
    ZeroVector3 from, to;
    GetShadowWay(centre, fRadius, fEnd, sun, from, to);
    half = (to - from) * 0.5f;
    middle = from + half;
    const auto reach = [&](float a, float b) { return fRadius * std::sqrt(a * a + b * b); };
    across.Set(reach(half.y, half.z), reach(half.z, half.x), reach(half.x, half.y));
}

bool ShadowWay::Meets(const ZeroVector3 &centre, float fRadius) const {
    const ZeroVector3 to = centre - middle;
    const float square = half.Dot(half), reach = fRadius + radius;
    const ZeroVector3 off = to - half * (square > 0.0f ? std::clamp(to.Dot(half) / square, -1.0f, 1.0f) : 0.0f);
    return off.Dot(off) < reach * reach;
}

bool ShadowWay::Meets(const occlusion::Bounds &box) const {
    const ZeroVector3 off = box.centre - middle, &size = box.half;
    const float x = std::fabs(half.x), y = std::fabs(half.y), z = std::fabs(half.z);
    return std::fabs(off.x) <= size.x + x + radius && std::fabs(off.y) <= size.y + y + radius && std::fabs(off.z) <= size.z + z + radius &&
           std::fabs(off.y * half.z - off.z * half.y) <= size.y * z + size.z * y + across.x &&
           std::fabs(off.z * half.x - off.x * half.z) <= size.z * x + size.x * z + across.y &&
           std::fabs(off.x * half.y - off.y * half.x) <= size.x * y + size.y * x + across.z;
}

ZeroVector4 GetSkinBall(const ZeroSkinMesh &skin) {
    ZeroVector3 low(INFINITY, INFINITY, INFINITY), high(-INFINITY, -INFINITY, -INFINITY);
    for (short i = 0; i < skin._paPrimitives.GetCount(); i++) {
        const auto &balls = GetBoneBalls(skin, i);
        if (balls.empty())
            return ZeroVector4(0.0f, 0.0f, 0.0f, 0.0f);
        for (size_t k = 0; k < balls.size(); k++) {
            if (balls[k].w < 0.0f)
                continue;
            const ZeroMatrix &m = skin._MatrixPalette[k];
            const ZeroVector3 at = m.TransformVector(static_cast<const ZeroVector3 &>(balls[k]));
            const float radius = balls[k].w * GetScale(m) + ROUNDING;
            low.Set(std::min(low.x, at.x - radius), std::min(low.y, at.y - radius), std::min(low.z, at.z - radius));
            high.Set(std::max(high.x, at.x + radius), std::max(high.y, at.y + radius), std::max(high.z, at.z + radius));
        }
    }
    if (!(low.x <= high.x))
        return ZeroVector4(0.0f, 0.0f, 0.0f, 0.0f);
    const ZeroVector3 middle = (low + high) * 0.5f;
    return ZeroVector4(middle, (high - middle).GetLength());
}

static float GetReach(const ZeroObject &object, const ZeroMatrix &place) {
    float reach = 0.0f;
    if (const ZeroMesh *mesh = object._pMesh; mesh && !(mesh->_Flags & 1)) {
        if (!mesh->IsRigid() || !(mesh->_kExtents.w > 0.0f) || object._Flags & ZeroObject::FLAG_REFLECT)
            return -1.0f;
        for (short i = 0; i < mesh->_paMaterials.GetCount(); i++)
            if (mesh->_paMaterials[i]->_AttribFlags & 0x2000000)  // (XBVideo::IsMirrored)
                return -1.0f;
        reach = place.TransformVector(mesh->_kExtentOffset).GetLength() + mesh->_kExtents.w * GetScale(place);
    }
    for (const ZeroObject *child = object.GetChild(); child; child = child->GetSibling()) {
        if (child->_Flags & ZeroObject::FLAG_SKIPPED)
            continue;
        const float further = GetReach(*child, child->_LocalMtx * place);
        if (further < 0.0f)
            return -1.0f;
        reach = std::max(reach, further);
    }
    return reach;
}

float GetReach(const ZeroObject &object) {
    return GetReach(object, GetIdentityMatrix());
}

}  // namespace fswth
