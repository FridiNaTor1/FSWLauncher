#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CCollisionBone {
public:
    CCollisionBone(const CCollisionBone &) = default;
    CCollisionBone();
    const ZeroVector3 &GetStart() const;
    const ZeroVector3 &GetEnd() const;
    CCollisionBone &operator=(const CCollisionBone &) = default;

    ZeroObject *locObj[2];
    float cylinderRadius;
    CRC name;
};

class CPhysicalCharacter {
public:
    CPhysicalCharacter(const CPhysicalCharacter &) = default;
    CPhysicalCharacter();
    CPhysicalCharacter(CHuman *pOwner, float cylinderRadius, ZeroVector3, float);
    virtual ~CPhysicalCharacter();
    virtual void Evolve(float t);
    void Reset();
    bool TraceLine(ZeroVector3, ZeroVector3, ZeroVector3 &, float &, CCollisionBone **) const;
    CHuman *GetOwner() const;
    void Activate();
    void DeActivate();
    bool IsActive() const;
    float GetRadius() const;
    void SetPosition(const ZeroVector3 &);
    const ZeroVector3 &GetPosition() const;
    void Save(CBitStream *pStream);
    void Load(CBitStream *pStream);
    CPhysicalCharacter &operator=(const CPhysicalCharacter &) = default;

    CHuman *_pOwner;
    float _mass;
    float _ooMass;
    float _cylinderRadius;
    int _nFramesInAir;
    bool _bIsOnGround;
    bool _bActive;
    bool _bIsProne;
    ZeroVector3 _lastFramePosition;
    ZeroVector3 _velocity;
    ZeroVector3 _position;
    ZeroVector3 _linearMomentum;
};

extern bool g_bForceUpdateCharacters;

}  // namespace fswth
