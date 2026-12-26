#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/cinematics/CEventAnimSetPtr.h"

namespace fswth {

class CAITeamPickupActionSetup : public CAIActionSetup {
public:
    CAITeamPickupActionSetup(const CAITeamPickupActionSetup &) = default;
    CAITeamPickupActionSetup(CAITeam *pTeam, CAIManager::ActionData *pActionData, bool bDrop);
    CAITeamPickupActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamPickupActionSetup &operator=(const CAITeamPickupActionSetup &) = default;

    CAITeamPickupAction *_pType{};
    CAIManager::ActionData _ActionData{};
    union {
        struct {
            unsigned int _bDrop : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAITeamPickupAction : public CAIAction {
public:
    enum TState : int {
        STATE_INIT, STATE_MOVETOBODY, STATE_MOVINGTOBODY, STATE_CHECKANDGATHERBODY, STATE_SECURING, STATE_PICKINGUP,
        STATE_DROPBODY, STATE_DROPPINGBODY,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamPickupActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason kReason) override;
    virtual void ChildDied(CAIAction *pAction, TActionEndReason kReason) override;
    virtual CAIFormation *GetTargetFormation() override;
    static CCore *ChooseCarrier(CAITeam *pTeam, int kBuddyTeam, bool bDrop);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    static bool FindPickupPosition(CAISoldier *pCarrier, CAISoldier *pBody, ZeroVector3 &outA, ZeroVector3 &outDir,
            int &outDirectionIndex);
    static bool ComputeBodyFormation(CAITeam *pTeam, int kBuddyTeam, bool bLiveForm, CAISoldier *pCarrier,
            CAISoldier *pBody, const ZeroVector3 &vOrigin, CAIFormation &outFormation, int &outDirectionIndex);
    virtual CAITeamPickupAction *GetTeamPickupPtr() override;
    bool SetupFormation();

    CAITeamPickupActionSetup _Data{};
    CCore *_pCarrier{};
    CAITeamPickupAction::TState _State{};
    CAIFormation _TargetFormation{};
    int _DirectionIndex{};
    float _SecureTime{};
    CEventAnimSetPtr _EventAnimSet{};
    union {
        struct {
            unsigned int _bCinematicStarted : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
