#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIManager.h"

namespace fswth {

class CAITeamPreBoundActionSetup : public CAIActionSetup {
public:
    CAITeamPreBoundActionSetup(const CAITeamPreBoundActionSetup &) = default;
    CAITeamPreBoundActionSetup(CAITeam *pTeam, int kMovingBuddyTeam, CAIManager::ActionData *pActionData);
    CAITeamPreBoundActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamPreBoundActionSetup &operator=(const CAITeamPreBoundActionSetup &) = default;

    CAITeamPreBoundAction *_pType{};
    CAIManager::ActionData _ActionData{};
    int _MovingBuddyTeam{};
};

class CAITeamPreBoundAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamPreBoundActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason kReason) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    static bool PreBoundNeeded(CAITeam *pTeam, CAIManager::ActionData *pData);

    CAITeamPreBoundActionSetup _Data{};
    static CRC _TypeName;
};

}  // namespace fswth
