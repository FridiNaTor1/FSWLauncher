#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAISoldierGrenadeActionSetup : public CAIActionSetup {
public:
    CAISoldierGrenadeActionSetup(const CAISoldierGrenadeActionSetup &) = default;
    CAISoldierGrenadeActionSetup(CAISoldier *pSoldier, const ZeroVector3 &Direction, const ZeroVector3 *Origin,
            const ZeroVector3 *Target, bool bHighToss, TUISideOffset offset, GRENADE_TYPE grenadeType);
    CAISoldierGrenadeActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierGrenadeActionSetup &operator=(const CAISoldierGrenadeActionSetup &) = default;

    CAISoldierGrenadeAction *_pType{};
    ZeroVector3 _Origin{};
    ZeroVector3 _Direction{};
    ZeroVector3 _Target{};
    TUISideOffset _Offset{};
    GRENADE_TYPE _GrenadeType{};
    union {
        struct {
            unsigned int _bOriginSet : 1;
            unsigned int _bTargetSet : 1;
            unsigned int _bHighToss : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAISoldierGrenadeAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierGrenadeActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool End(TActionEndReason kReason) override;
    virtual bool Process(float dt) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual CAISoldierGrenadeAction *GetSoldierGrenadePtr() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool IsGrenadeOut();
    ZeroVector3 GetDirection();

    CAISoldierGrenadeActionSetup _Data{};
    ZeroVector3 _ReturnDir{};
    union {
        struct {
            unsigned int _bGrenadeOut : 1;
            unsigned int _bFinalTurn : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
