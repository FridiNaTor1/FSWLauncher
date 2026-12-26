#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAISoldierUseCoverActionSetup : public CAIActionSetup {
public:
    CAISoldierUseCoverActionSetup(const CAISoldierUseCoverActionSetup &) = default;
    CAISoldierUseCoverActionSetup(CAISoldier *pSoldier, TCoverType DesiredType, bool bFullAuto, bool bProneAllowed,
            bool bDumbMode, ZeroVector3 *pImaginaryThreat, bool bFireAtPath, bool bStandAtCorner, bool bSuppress,
            int nShots);
    CAISoldierUseCoverActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierUseCoverActionSetup &operator=(const CAISoldierUseCoverActionSetup &) = default;

    CAISoldierUseCoverAction *_pType{};
    TCoverType _DesiredType{};
    ZeroVector3 _ImaginaryThreatPos{};
    int _nShots{};
    union {
        struct {
            unsigned int _bFullAuto : 1;
            unsigned int _bProneAllowed : 1;
            unsigned int _bDumbMode : 1;
            unsigned int _bUseImaginaryThreat : 1;
            unsigned int _bFireAtPath : 1;
            unsigned int _bStandAtCorner : 1;
            unsigned int _bSuppress : 1;
            unsigned int _bHoldFire : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAISoldierUseCoverAction : public CAIAction {
public:
    enum TState : int {
        STATE_IDLE, STATE_FINDINGCORNER, STATE_MOVINGTOCORNER, STATE_FIRING,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierUseCoverActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAISoldierUseCoverActionSetup _Data{};
    CAISoldierUseCoverAction::TState _State{};
    CAIActionHandle _TakeCoverH{};
    CAIActionHandle _ShootH{};
    ZeroVector3 _LastKnownThreatPos{};
    union {
        struct {
            unsigned int _bHadCover : 1;
            unsigned int _bExpectCover : 1;
            unsigned int _bGettingCover : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
