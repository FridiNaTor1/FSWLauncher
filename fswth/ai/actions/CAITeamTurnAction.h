#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAITeamTurnActionSetup : public CAIActionSetup {
public:
    CAITeamTurnActionSetup(const CAITeamTurnActionSetup &) = default;
    CAITeamTurnActionSetup(CAITeam *pTeam, ZeroVector3 &Facing);
    CAITeamTurnActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamTurnActionSetup &operator=(const CAITeamTurnActionSetup &) = default;

    CAITeamTurnAction *_pType{};
    ZeroVector3 _Facing{};
};

class CAITeamTurnAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamTurnActionSetup *pSetup);
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAITeamTurnActionSetup _Data{};
    float _StartDelays[5]{};
    static CRC _TypeName;
};

}  // namespace fswth
