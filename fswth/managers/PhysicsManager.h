#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CPhysicsManager {
public:
    CPhysicsManager();
    ~CPhysicsManager();
    static CPhysicsManager &Get();
    void Setup();
    void Cleanup();
    void Update(float t);
    ZeroRenderDescriptor *FindSegment(ZeroVector3 &p1, ZeroVector3 &p2, ZeroObject *&pObj, ZeroMaterial *&pMtl);
    void DebugRender(ZeroCamera *);
    ZeroVector3 &GetHitPoint();
    bool TraceLineNoDyn(ZeroVector3, ZeroVector3, ZeroVector3 *, ZeroVector3 *, bool);
    bool TraceLine(ZeroVector3, ZeroVector3, ZeroVector3 *, ZeroVector3 *, float *);
    bool TraceLine(ZeroVector3, ZeroVector3, ZeroVector3 *, ZeroVector3 *, bool, bool);
    // Whether a body is in the way, or smoke: TraceLine() for who doesn't need the place
    static bool IsBlocked(const ZeroVector3 &p0, const ZeroVector3 &p1, bool bTestSmoke);

    bool _ShowRayhit;
    bool _bGlowbox;
    ZeroVector3 _HitPoint;
    const char *_pszLookingAtName;
    HK_MATERIAL _eLookingAtMaterial;
    CPhysicalWorld *_pPhysWorld;
    ZeroVector3 _dv;
};

}  // namespace fswth
