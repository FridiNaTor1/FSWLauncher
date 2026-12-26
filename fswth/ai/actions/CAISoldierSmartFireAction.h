#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAISoldierSmartFireActionSetup : public CAIActionSetup {
public:
    CAISoldierSmartFireActionSetup(const CAISoldierSmartFireActionSetup &) = default;
    CAISoldierSmartFireActionSetup(CAISoldier *pSoldier, const ZeroVector3 &Target, bool bStanding, bool bFullAuto,
            TBulletType BulletType, float *pFocusDot, bool bSuppression, bool bStopWhenFinished, bool bGetLOS,
            TFiring firingMode, bool bUsePool, float shotDelay, WEAPON_TYPE DesiredWeapon, bool bReturnWhenFinished,
            bool bFindCover, CAIThreat *pThreat);
    CAISoldierSmartFireActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierSmartFireActionSetup &operator=(const CAISoldierSmartFireActionSetup &) = default;

    CAISoldierSmartFireAction *_pType{};
    ZeroVector3 _Target{};
    TBulletType _BulletType{};
    float _FocusDot{};
    float _ShotDelay{};
    TFiring _FiringMode{};
    WEAPON_TYPE _DesiredWeapon{};
    CAIThreat *_pThreat{};
    union {
        struct {
            unsigned int _bStanding : 1;
            unsigned int _bFullAuto : 1;
            unsigned int _bFocus : 1;
            unsigned int _bSuppression : 1;
            unsigned int _bStopWhenFinished : 1;
            unsigned int _bGetLOS : 1;
            unsigned int _bUsePool : 1;
            unsigned int _bUseDesiredWeapon : 1;
            unsigned int _bReturnWhenFinished : 1;
            unsigned int _bFindCover : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAISoldierSmartFireAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierSmartFireActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void SetPrevPosture();

    CAISoldierSmartFireActionSetup _Data{};
    CAIActionHandle _GetPositionAction{};
    union {
        struct {
            unsigned int _bCornerFire : 1;
            unsigned int _bCoverFire : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
