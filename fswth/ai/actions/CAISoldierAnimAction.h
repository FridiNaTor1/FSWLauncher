#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAISoldierAnimActionSetup : public CAIActionSetup {
public:
    CAISoldierAnimActionSetup(const CAISoldierAnimActionSetup &) = default;
    CAISoldierAnimActionSetup(CAISoldier *pSoldier, TTriggerAnim animation, const ZeroVector3 *pFacing,
            float durationScale, bool bUseIdlePostures, TIdlePosture start, TIdlePosture end, bool inBlend,
            bool outBlend, const char *pName, AnimationSet *pCustomAnimSet);
    CAISoldierAnimActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierAnimActionSetup &operator=(const CAISoldierAnimActionSetup &) = default;

    CAISoldierAnimAction *_pType{};
    TTriggerAnim _Animation{};
    float _DurationScale{};
    ZeroVector3 _PreFacing{};
    TIdlePosture _StartPosture{};
    TIdlePosture _EndPosture{};
    CRC _Name{};
    AnimationSet *_pCustomAnimSet{};
    union {
        union {
            struct {
                unsigned int _bHaveFacing : 1;
                unsigned int _bInBlend : 1;
                unsigned int _bOutBlend : 1;
                unsigned int _bUseStartEndPosture : 1;
            };
            unsigned int _Flags = 0;
        };
    } u;
};

class CAISoldierAnimAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierAnimActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAISoldierAnimActionSetup _Data{};
    float _AnimTimeLeft{};
    union {
        struct {
            unsigned int _bIsTurning : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
