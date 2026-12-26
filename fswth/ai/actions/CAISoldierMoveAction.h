#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAISoldierMoveActionSetup : public CAIActionSetup {
public:
    CAISoldierMoveActionSetup(const CAISoldierMoveActionSetup &) = default;
    CAISoldierMoveActionSetup(CAISoldier &SoldierAI, ZeroList<ZeroVector3> &TargetList, const ZeroVector3 &FinalDir,
            TMovePosture Posture, TIdlePosture FinalPosture, CAIActionHandle *pTeamAction, bool ForceAdjust);
    CAISoldierMoveActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierMoveActionSetup &operator=(const CAISoldierMoveActionSetup &) = default;

    CAISoldierMoveAction *_pType{};
    ZeroList<ZeroVector3> _TargetList{};
    ZeroVector3 _FinalDir{};
    TMovePosture _Posture{};
    TIdlePosture _FinalPosture{};
    CAIActionHandle _TeamAction{};
    bool _ForceAdjust{};
};

class CAISoldierMoveAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierMoveActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool LeadOffRunnersClear();

    CAISoldierMoveActionSetup _Data{};
    static CRC _TypeName;
};

}  // namespace fswth
