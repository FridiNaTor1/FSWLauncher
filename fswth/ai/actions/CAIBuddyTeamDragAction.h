#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIManager.h"

namespace fswth {

enum TActionEndReason : int {
    AER_COMPLETED, AER_ABORTED, AER_ABORTED_CANCEL,
};

class CAIBuddyTeamDragActionSetup : public CAIActionSetup {
public:
    CAIBuddyTeamDragActionSetup(const CAIBuddyTeamDragActionSetup &) = default;
    CAIBuddyTeamDragActionSetup(CAITeam *pTeam, CAIManager::ActionData *pActionData);
    CAIBuddyTeamDragActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAIBuddyTeamDragActionSetup &operator=(const CAIBuddyTeamDragActionSetup &) = default;

    CAIBuddyTeamDragAction *_pType{};
    CAIManager::ActionData _ActionData{};
};

class CAIBuddyTeamDragAction : public CAIAction {
public:
    enum TState : int {
        STATE_INIT, STATE_MOVETOBODY, STATE_GRABBODY, STATE_GRABBINGBODY, STATE_RETURNING,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAIBuddyTeamDragActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason kReason) override;
    virtual CAIFormation *GetTargetFormation() override;
    virtual CAIBuddyTeamDragAction *GetBuddyTeamDragPtr() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void GrabBody();
    void ReleaseBody();
    CCore *GetDragger();
    void ChangeState(CAIBuddyTeamDragAction::TState state);
    bool HaveRoomForFastDrag();
    bool SetupFormation();

    CAIBuddyTeamDragActionSetup _Data{};
    CCore *_pDragger{};
    CAIBuddyTeamDragAction::TState _State{};
    int _DirectionIndex{};
    CAIFormation _TargetFormation{};
    CAIFormation _StartFormation{};
    union {
        struct {
            unsigned int _bBodyGrabbed : 1;
            unsigned int _bFastDrag : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
