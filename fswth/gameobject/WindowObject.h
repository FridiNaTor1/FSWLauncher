#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CEffects.h"
#include "fswth/gameobject/GameObject.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/physics/dynamics/CMassPart.h"

namespace fswth {

class CWindowParticleGroup : public CMassParticleGroup {
public:
    bool CastRay(const ZeroVector3 &p0, const ZeroVector3 &p1, ZeroVector3 *pPoint, ZeroVector3 *pNormal);
    CWindowParticleGroup(const CWindowParticleGroup &) = default;
    CWindowParticleGroup(ZeroObject *owner, float y);
    virtual void Evolve(float dt) override;
    CWindowParticleGroup &operator=(const CWindowParticleGroup &) = default;

    float _Y;
    bool _bEvolveComplete;
};

class CWindows : public CGameObject {
public:
    struct Window {
        ZeroObject *obj;
        ZeroVector3 min;
        ZeroVector3 max;
    };

    CWindows(CLoadData *data);
    CWindows(CWindows &Original);
    CWindows(const ZeroObjectData &data);
    virtual ZeroUnknown *CreateClone() override;
    virtual bool ApplyDamage(const DAMAGE, const int, const ZeroVector3 &, const DAMAGE_SCORE_TYPE, CCore *) override;
    virtual void SetupBreakable(int lCurrentHealth, int lMaxHealth, DAMAGE eDamage) override;
    void Cleanup();
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual CLoadSave::TSaveLoadError IsReadyToSave() override;
    CWindows &operator=(const CWindows &) = default;

    ZeroList<CWindows::Window> _Windows;
    ZeroObject *_Ground;
};

class CWindowObject : public CEffect {
public:
    struct Vertex {
        ZeroVector3 pos;
        ZeroVector3 normal;
        short u;
        short v;
    };

    void Tesselate(const ZeroVector3 &v1, const ZeroVector3 &v2, const ZeroVector3 &v3);
    CWindowObject(const CWindowObject &) = default;
    CWindowObject(ZeroObject *original, float y, const ZeroVector3 *pos);
    virtual ~CWindowObject();
    virtual bool Update(float dt) override;
    virtual void Render(ZeroCamera *pCam) override;
    CWindowObject &operator=(const CWindowObject &) = default;

    float _Alpha;
    float _Timeout;
    CWindowParticleGroup *_pParticles;
    ZeroDynArray<CWindowObject::Vertex,16> _Vertices;
    ZeroRenderDescriptor *_pDesc;
    ZeroMaterial *_pMaterial;
};

}  // namespace fswth
