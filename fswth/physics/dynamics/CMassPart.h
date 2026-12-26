#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CMPZeroPolyObjWrap {
public:
    ZeroVector3 *_pV0;
    ZeroVector3 *_pV1;
    ZeroVector3 *_pV2;
};

class CMassParticle {
public:
    CMassParticle(const CMassParticle &) = default;
    CMassParticle(float mass, void *pConnection, unsigned short eType);
    virtual ~CMassParticle();
    virtual void Evolve(float t);
    virtual void UpdateVisualObj(const ZeroMatrix *pOwnerWorldMatrix);
    void SetPosition(ZeroVector3);
    ZeroVector3 GetPosition();
    void AddForce(ZeroVector3);
    virtual void AddImpulse(ZeroVector3);
    void SetInitalVelocity(ZeroVector3);
    void ODEDeriveStatesEuler(float t);
    void CalculateAuxilaries(float t);
    // The port's: off a surface it runs into, with friction; false: it moves away
    bool Bounce(const ZeroVector3 &kPoint, const ZeroVector3 &kNormal, float fGap);
    CMassParticle &operator=(const CMassParticle &) = default;

    unsigned short _eType;
    CMassParticle *_pNext;
    float _mass;
    float _ooMass;
    float _epsilon;
    float _startDelay;
    float _restCoeff;
    ZeroVector3 _lastFramePosition;
    ZeroVector3 _position;
    ZeroVector3 _velocity;
    ZeroVector3 _linearMomentum;
    ZeroVector3 _force;
    bool _bEvolveComplete;
    bool _bInContact;
    union {
        CMPZeroPolyObjWrap *_pZeroPolyObjWrap;
        ZeroObject *_pZeroObject;
    };
};

class COriMassParticle : public CMassParticle {
public:
    COriMassParticle(const COriMassParticle &) = default;
    COriMassParticle(float mass, void *pConnection, unsigned short eType);
    virtual void Evolve(float t) override;
    virtual void UpdateVisualObj(const ZeroMatrix *pOwnerWorldMatrix) override;
    virtual void AddImpulse(ZeroVector3, ZeroVector3);
    virtual void AddImpulse(ZeroVector3) override;
    void SetOrientation(ZeroVector3);
    ZeroVector3 GetOrientation();
    COriMassParticle &operator=(const COriMassParticle &) = default;

    ZeroVector3 _angularVelocity;
    ZeroVector3 _eulerOrientation;
    float _angularDamping;
    ZeroMatrix _matrix;
    float _angularImpactCoeff;
};

class COffsetOriMassParticle : public COriMassParticle {
public:
    COffsetOriMassParticle(const COffsetOriMassParticle &) = default;
    COffsetOriMassParticle(float mass, void *pConnection, unsigned short eType);
    virtual void UpdateVisualObj(const ZeroMatrix *pOwnerWorldMatrix) override;
    void SetOffset(const ZeroVector3 &);
    const ZeroVector3 &GetOffset();
    COffsetOriMassParticle &operator=(const COffsetOriMassParticle &) = default;

    ZeroVector3 _Offset;
};

class CMassParticleGroup {
public:
    CMassParticleGroup(const CMassParticleGroup &) = default;
    CMassParticleGroup(unsigned short eType, ZeroObject *owner);
    virtual void Evolve(float t);
    void AddMassParticle(CMassParticle *pPart);
    bool RemoveMassParticle(CMassParticle *pPart);
    void DebugRender(ZeroCamera *pCam);
    virtual ~CMassParticleGroup();
    CMassParticleGroup &operator=(const CMassParticleGroup &) = default;

    ZeroVector3 _position;
    unsigned short _eGroupType;
    CMassParticle *_pRoot;
    ZeroVector3 _extents;
    float _radius;
    float _timescale;
    bool _bEnvInteractor;
    ZeroObject *_pZeroOwner;
    ZeroList<ZeroVector3 *> _segmentVertexList;
};

class CMassParticleCreator {
public:
    static CMassParticle *CreateObjParticle(ZeroObject *pObj, float mass, unsigned short eType);
    static COriMassParticle *CreateOriObjParticle(ZeroObject *pObj, float mass, unsigned short eType);
    static CMassParticleGroup *CreateOriPolyGroup(ZeroObject *pObj, float mass);
};

}  // namespace fswth
