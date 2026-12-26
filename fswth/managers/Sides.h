#pragma once
#include <cstdint>

#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVector4.h"
#include "fswth/managers/occlusion.h"

namespace fswth {

class ZeroSkinMesh;

// What lies beside the picture isn't drawn, and nothing is prepared for it: half of what stands or lies near the camera, for a
// thing of the game is in the picture as soon as one corner of a box around all of it is. The planes through the eye and the
// picture's four edges, and the one across the eye, of the camera that the video has when this is made. Without
// picture::Options::occlusion nothing lies beside it: on other platforms pictures between two steps move the camera
class Sides {
public:
    Sides();
    // A ball, or one on its way from one place to another. A negative radius: nobody has measured it
    bool IsBeside(const ZeroVector3 &centre, float fRadius) const { return IsBeside(centre, centre, fRadius); }
    bool IsBeside(const ZeroVector3 &from, const ZeroVector3 &to, float fRadius) const;
    // All that ZeroObject::Render draws of a thing and its children, each mesh by itself: a rigid one by the ball around it, a skin
    // by a ball for each bone (XBRenderCookie::MeasureBones). For either thread: it only reads
    bool IsBesideInParts(const ZeroObject &object) const;
    // A shadow volume, with all of its way along the sun down to where it ends (XBVideo::GetShadowEnd)
    bool IsShadowBeside(const ZeroObject &shadow, const ZeroVector3 &sun, float fEnd) const;

private:
    static constexpr int PLANES = 5;
    struct Plane {
        ZeroVector3 inward;  // of the length 1
        float distance;
    };
    // The planes of `left` that a ball lies wholly beyond
    uint32_t FindBeyond(uint32_t left, const ZeroVector3 &from, const ZeroVector3 &to, float fRadius) const;
    template <typename F> uint32_t FindBeyond(const ZeroObject &object, F &&way) const;

    Plane _Planes[PLANES];
    bool _bOn;
};

// The ball around a skin as this picture has it: ZeroSkinMesh::Render was there. w <= 0: nobody has measured it
ZeroVector4 GetSkinBall(const ZeroSkinMesh &skin);
// How far what ZeroObject::RenderDynamic draws of a thing lies from the place it is drawn at. Negative: nobody knows, or it is
// in the water's mirror as well
float GetReach(const ZeroObject &object);

// What a shadow volume can reach: the ball around the thing on its way along the sun, down to where the volume ends
// (XBVideo::GetShadowEnd)
struct ShadowWay {
    ShadowWay(const ZeroVector3 &centre, float fRadius, float fEnd, const ZeroVector3 &sun);
    bool Meets(const ZeroVector3 &centre, float fRadius) const;
    // A box along the axes of the world. The two are looked at along these, and across the way and each of them: from one of
    // these there is room between them, or else they are taken to meet
    bool Meets(const occlusion::Bounds &box) const;

    ZeroVector3 middle, half;  // of the way
    ZeroVector3 across;        // how far the ball reaches along the half way's cross product with each of the axes
    float radius;              // negative: nobody has measured the thing
};

}  // namespace fswth
