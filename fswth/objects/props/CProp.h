#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/objects/CLODObject.h"
#include "fswth/physics/CHavokMOPP.h"

namespace fswth {

struct WLDProp {
    ZeroMatrix matrix;
    CRC name;
    CRC mesh;
    int color;
    int cell;
    float health;
    float maxHealth;
    float lodDistance;
    bool degradable;
    bool ownGroup;
    bool pinned;
    bool hasActor;
    bool killCover;
    unsigned char dmgFlags;
    unsigned char gfxFlags;
};

struct WLDStationaryWeapon : public WLDProp {
    alignas(16) CRC weapon;  // behind the padding of WLDProp, as in the files
};

class CDoorSwing {
public:
    CDoorSwing(ZeroObject *, float, const ZeroVector3 &, float);
    bool Update(float dt);

    ZeroObject *_pDoor;
    float _fTotalRotation;
    float _fDoorTimeRemaining;
    ZeroVector3 _vAxis;
    float _fDoorSpeed;
    bool _bFinished;
    bool _bClosing;
};

class CPropMopp : public CHavokMopp {
public:
    CPropMopp(ZeroObject *pObject);
    ZeroObject *GetReference() const;

    ZeroObject *_pReference;
};

class CProp : public CLODObject {
public:
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    virtual const char *GetDebugName() const override;
    CProp(CProp &) = default;
    CProp();
    void InitInstance(const WLDStationaryWeapon *pDesc);
    void InitInstance(const WLDProp *pDesc, bool clone);
    void InitInstance(const WLDProp *pDesc);
    virtual void SetHidden(bool bHidden) override;
    virtual void Update(float dt, bool bForceUpdateCell);
    virtual void PreRender();
    CAIActor *GetAIActor() const;
    virtual CMountedWeapon *GetMountedWeapon() const;
    void SetDynamicCell(CAIDynamicCell *);
    CAIDynamicCell *GetDynamicCell() const;
    bool AddDoorSwing(const ZeroVector3 &vAxis, float fVelocity, float fTotalRotation, CRC, bool);
    bool AddDoorSwingOpen(const ZeroVector3 &vAxis, float fVelocity, float fTotalRotation, CRC, bool);
    bool AddDoorSwingClose(CRC, bool, float);
    HK_MATERIAL GetMaterial() const;
    void SetTint(const ZeroColor &);
    void AddMopp(CPropMopp *);
    const ZeroList<CPropMopp *> &GetMoppList() const;
    virtual bool EnableHavok(bool bForce);
    virtual bool DisableHavok();
    void CreateSmoke(bool bLite);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Render(uint32_t nFlags) override;
    virtual ~CProp();
    void SetupDynamicCell(CAIDynamicCell *pDynamicCell);
    void SetupHavok(const WLDProp *pDesc);
    virtual bool Kill() override;
    void KillDynamicCell();
    void UpdateSmoke(float dt);
    void UpdateDoors(float dt);
    CProp &operator=(const CProp &) = default;

    ZeroList<CDoorSwing *> _kDoorList;
    CAIActor *_pAIActor;
    CAIDynamicCell *_pDynamicCell;
    CMountedWeapon *_pMountedWeapon;
    ZeroVector3 _LastFramePos;
    ZeroVector3 _LastKnownHavokPos;
    ZeroVector3 _LastKnownHavokDir;
    ZeroList<CPropMopp *> _kMoppList;
    bool _bSmoke;
    ZeroVector3 _kSmokePosition;
    CParticleEffect *_pSmokeEffect;
    CSoundController *_pSmokeController;
    float _fSmokeTime;
    ZeroColor _kMaterialPaint;
    static const ZeroRttiInfo rtti;
};

}  // namespace fswth
