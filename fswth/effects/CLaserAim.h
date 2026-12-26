#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CEffects.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CLaserAim : public CEffect {
public:
    CLaserAim(const CLaserAim &) = default;
    CLaserAim(CWeapon *pWeapon, ZeroObject *pLaserObject);
    virtual ~CLaserAim();
    void SetTarget(CCore *pCore);
    virtual bool Update(float dt) override;
    virtual void Render(ZeroCamera *pCamera) override;
    virtual void Enable(bool bEnable);
    bool IsEnabled();
    ZeroVector3 GetLaserDest();
    static void Cleanup();
    void SetWeapon(CWeapon *);
    CLaserAim &operator=(const CLaserAim &) = default;

    CWeapon *_pWeapon;
    ZeroObject *_pLaserObject;
    ZeroVector3 _laserDir;
    ZeroVector3 _laserDest;
    float _fLaserAtTarget;
    float _fLaserTimer;
    CCore *_pTargetCore;
    float _fTimeSinceCoreTarget;
    bool _bEnabled;
    static ZeroMaterial *s_pMaterial;
};

}  // namespace fswth
